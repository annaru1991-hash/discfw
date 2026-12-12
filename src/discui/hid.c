#include "app.h"
#include "ui.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define MAX_DEVS 4
#define MOUSE_DIV 2
#define ACTIVITY_MS 500
#define LONG_BITS (8 * sizeof(long))
#define CUR_W 16
#define CUR_H 31
#define OUTLINE 1.2f
#define SS 4

enum { M_SHIFT = 3, M_CTRL = 12, M_ALT = 48 };

struct hid {
	int fd, dx, dy, wheel, left;
	bool used, mouse, kbd, caps, back;
	unsigned mods;
	char name[16];
};

static struct hid devs[MAX_DEVS];
static int px = SCR_R, py = SCR_R, rx, ry;
static bool held;
static int64_t last_activity;
static lv_obj_t *cursor;
static uint32_t cursor_px[CUR_W * CUR_H];
static lv_image_dsc_t cursor_img;

static const char keymap[][3] = {
	[KEY_1] = "1!",	 [KEY_2] = "2@",	 [KEY_3] = "3#",	  [KEY_4] = "4$",	 [KEY_5] = "5%",
	[KEY_6] = "6^",	 [KEY_7] = "7&",	 [KEY_8] = "8*",	  [KEY_9] = "9(",	 [KEY_0] = "0)",
	[KEY_MINUS] = "-_", [KEY_EQUAL] = "=+",	 [KEY_Q] = "qQ",	  [KEY_W] = "wW",	 [KEY_E] = "eE",
	[KEY_R] = "rR",	 [KEY_T] = "tT",	 [KEY_Y] = "yY",	  [KEY_U] = "uU",	 [KEY_I] = "iI",
	[KEY_O] = "oO",	 [KEY_P] = "pP",	 [KEY_LEFTBRACE] = "[{",  [KEY_RIGHTBRACE] = "]}", [KEY_A] = "aA",
	[KEY_S] = "sS",	 [KEY_D] = "dD",	 [KEY_F] = "fF",	  [KEY_G] = "gG",	 [KEY_H] = "hH",
	[KEY_J] = "jJ",	 [KEY_K] = "kK",	 [KEY_L] = "lL",	  [KEY_SEMICOLON] = ";:",  [KEY_APOSTROPHE] = "'\"",
	[KEY_GRAVE] = "`~", [KEY_BACKSLASH] = "\\|", [KEY_Z] = "zZ",	  [KEY_X] = "xX",	 [KEY_C] = "cC",
	[KEY_V] = "vV",	 [KEY_B] = "bB",	 [KEY_N] = "nN",	  [KEY_M] = "mM",	 [KEY_COMMA] = ",<",
	[KEY_DOT] = ".>",	 [KEY_SLASH] = "/?",	 [KEY_KPASTERISK] = "**", [KEY_SPACE] = "  ",	 [KEY_KP7] = "77",
	[KEY_KP8] = "88",	 [KEY_KP9] = "99",	 [KEY_KPMINUS] = "--",	  [KEY_KP4] = "44",	 [KEY_KP5] = "55",
	[KEY_KP6] = "66",	 [KEY_KPPLUS] = "++",	 [KEY_KP1] = "11",	  [KEY_KP2] = "22",	 [KEY_KP3] = "33",
	[KEY_KP0] = "00",	 [KEY_KPDOT] = "..",	 [KEY_102ND] = "\\|",	  [KEY_KPSLASH] = "//",
};

static const float arrow[][2] = { { 0.5f, 0.5f },	  { 0.5f, 21.75f },  { 4.95f, 19.91f }, { 9.34f, 30.26f },
				   { 13.94f, 28.31f }, { 9.55f, 17.96f }, { 15.5f, 15.5f } };
#define N_ARROW (int)(sizeof(arrow) / sizeof(arrow[0]))

static float seg_dist(float x, float y, const float *a, const float *b)
{
	float dx = b[0] - a[0], dy = b[1] - a[1];
	float t = ((x - a[0]) * dx + (y - a[1]) * dy) / (dx * dx + dy * dy);

	t = t < 0 ? 0 : t > 1 ? 1 : t;
	dx = a[0] + t * dx - x;
	dy = a[1] + t * dy - y;
	return sqrtf(dx * dx + dy * dy);
}

static int arrow_at(float x, float y)
{
	bool in = false;
	float d = 1e9f;

	for (int i = 0, j = N_ARROW - 1; i < N_ARROW; j = i++) {
		const float *a = arrow[i], *b = arrow[j];
		if ((a[1] > y) != (b[1] > y) && x < (b[0] - a[0]) * (y - a[1]) / (b[1] - a[1]) + a[0])
			in = !in;
		float s = seg_dist(x, y, a, b);
		if (s < d)
			d = s;
	}
	return !in ? 0 : d < OUTLINE ? 1 : 2;
}

static void cursor_build(void)
{
	for (int y = 0; y < CUR_H; y++)
		for (int x = 0; x < CUR_W; x++) {
			int n[3] = { 0 };
			for (int s = 0; s < SS * SS; s++)
				n[arrow_at(x + ((float)(s % SS) + 0.5f) / SS, y + ((float)(s / SS) + 0.5f) / SS)]++;
			uint32_t a = (n[1] + n[2]) * 255 / (SS * SS), w = n[1] + n[2] ? n[2] * 255 / (n[1] + n[2]) : 0;
			cursor_px[y * CUR_W + x] = a << 24 | w << 16 | w << 8 | w;
		}
	cursor_img.header.magic = LV_IMAGE_HEADER_MAGIC;
	cursor_img.header.cf = LV_COLOR_FORMAT_ARGB8888;
	cursor_img.header.w = CUR_W;
	cursor_img.header.h = CUR_H;
	cursor_img.header.stride = CUR_W * 4;
	cursor_img.data = (const uint8_t *)cursor_px;
	cursor_img.data_size = sizeof(cursor_px);
}

static void release(void)
{
	if (!held)
		return;
	held = false;
	input_inject(px, py, false);
}

static void cursor_update(void)
{
	bool any = false;

	for (int i = 0; i < MAX_DEVS; i++)
		any |= devs[i].used && devs[i].mouse;
	if (!any) {
		release();
		if (cursor)
			lv_obj_set_hidden(cursor, true);
		return;
	}
	if (!cursor) {
		cursor_build();
		cursor = lv_image_create(lv_layer_sys());
		lv_image_set_src(cursor, &cursor_img);
		lv_obj_set_clickable(cursor, false);
		lv_obj_set_floating(cursor, true);
		lv_obj_set_ignore_layout(cursor, true);
	}
	lv_obj_set_hidden(cursor, false);
	lv_obj_set_pos(cursor, px, py);
}

bool hid_cursor(int *x, int *y)
{
	*x = px;
	*y = py;
	return cursor && !lv_obj_is_hidden(cursor);
}

static void activity(void)
{
	int64_t now = mono_ms();

	if (now - last_activity < ACTIVITY_MS)
		return;
	last_activity = now;
	sysc_send("screen activity");
}

static bool scrolls(lv_obj_t *o)
{
	return lv_obj_is_scrollable(o) && (lv_obj_get_scroll_dir(o) & LV_DIR_VER) &&
	       lv_obj_get_scroll_top(o) + lv_obj_get_scroll_bottom(o) > 0;
}

static lv_obj_t *scroller_in(lv_obj_t *layer, lv_point_t *p)
{
	for (lv_obj_t *o = lv_indev_search_obj(layer, p); o; o = lv_obj_get_parent(o))
		if (scrolls(o))
			return o;
	return NULL;
}

static lv_obj_t *scroller_at(int x, int y)
{
	lv_point_t p = { x, y };
	lv_obj_t *o = scroller_in(lv_layer_top(), &p);

	if (o || ui_modal_active() || shade_is_open())
		return o;
	return scroller_in(lv_screen_active(), &p);
}

static void scroll_key(int code)
{
	lv_obj_t *o;
	int dy;

	if (code != KEY_UP && code != KEY_DOWN && code != KEY_PAGEUP && code != KEY_PAGEDOWN && code != KEY_HOME && code != KEY_END)
		return;
	if (!(o = scroller_at(SCR_R, SCR_R)))
		return;
	if (code == KEY_UP || code == KEY_DOWN)
		dy = ROW_PITCH;
	else if (code == KEY_PAGEUP || code == KEY_PAGEDOWN)
		dy = lv_obj_get_height(o) - ROW_PITCH;
	else
		dy = code == KEY_HOME ? lv_obj_get_scroll_top(o) : lv_obj_get_scroll_bottom(o);
	if (code == KEY_DOWN || code == KEY_PAGEDOWN || code == KEY_END)
		dy = -dy;
	lv_obj_scroll_by_bounded(o, 0, dy, LV_ANIM_OFF);
}

static unsigned mod_bit(int code)
{
	switch (code) {
	case KEY_LEFTSHIFT:
		return 1;
	case KEY_RIGHTSHIFT:
		return 2;
	case KEY_LEFTCTRL:
		return 4;
	case KEY_RIGHTCTRL:
		return 8;
	case KEY_LEFTALT:
		return 16;
	case KEY_RIGHTALT:
		return 32;
	}
	return 0;
}

static uint32_t text_key(const struct hid *d, int code)
{
	switch (code) {
	case KEY_BACKSPACE:
		return LV_KEY_BACKSPACE;
	case KEY_DELETE:
		return LV_KEY_DEL;
	case KEY_LEFT:
		return LV_KEY_LEFT;
	case KEY_RIGHT:
		return LV_KEY_RIGHT;
	case KEY_HOME:
		return LV_KEY_HOME;
	case KEY_END:
		return LV_KEY_END;
	case KEY_ENTER:
	case KEY_KPENTER:
		return LV_KEY_ENTER;
	}
	if (code >= (int)(sizeof(keymap) / sizeof(keymap[0])) || !keymap[code][0] || (d->mods & (M_CTRL | M_ALT)))
		return 0;
	bool shift = d->mods & M_SHIFT;
	if (keymap[code][0] >= 'a' && keymap[code][0] <= 'z')
		shift ^= d->caps;
	return (unsigned char)keymap[code][shift];
}

static void key(struct hid *d, int code, int value)
{
	unsigned bit = mod_bit(code);
	uint32_t c;

	if (bit) {
		d->mods = value ? d->mods | bit : d->mods & ~bit;
		return;
	}
	if (code == KEY_CAPSLOCK && value == 1)
		d->caps = !d->caps;
	if (!value || !app.sys.screen_on)
		return;
	activity();
	if (app.sys.locked)
		return;
	if (code == KEY_ESC) {
		if (value == 1)
			nav_back();
		return;
	}
	c = text_key(d, code);
	if (c == LV_KEY_ENTER && value != 1)
		return;
	if (c && ui_text_key(c))
		return;
	scroll_key(code);
}

static void move(int dx, int dy)
{
	int x, y, ox, oy, r = SCR_R - 1;

	rx += dx;
	ry += dy;
	x = px + rx / MOUSE_DIV;
	y = py + ry / MOUSE_DIV;
	rx %= MOUSE_DIV;
	ry %= MOUSE_DIV;
	ox = x - SCR_R;
	oy = y - SCR_R;
	if (ox * ox + oy * oy > r * r) {
		float k = r / sqrtf((float)(ox * ox + oy * oy));
		x = SCR_R + (int)(ox * k);
		y = SCR_R + (int)(oy * k);
	}
	px = x;
	py = y;
	if (cursor)
		lv_obj_set_pos(cursor, px, py);
}

static void mouse_report(struct hid *d)
{
	int dx = d->dx, dy = d->dy, wheel = d->wheel, left = d->left;
	bool back = d->back;

	d->dx = d->dy = d->wheel = 0;
	d->left = -1;
	d->back = false;
	if (!app.sys.screen_on) {
		release();
		return;
	}
	if (!dx && !dy && !wheel && left < 0 && !back)
		return;
	activity();
	if (dx || dy)
		move(dx, dy);
	if (left >= 0 && left != held) {
		held = left;
		input_inject(px, py, held);
	} else if (held && (dx || dy)) {
		input_inject(px, py, true);
	}
	if (back && !held)
		nav_back();
	if (wheel && !held && !app.sys.locked) {
		lv_obj_t *o = scroller_at(px, py);
		if (o)
			lv_obj_scroll_by_bounded(o, 0, wheel * ROW_PITCH, LV_ANIM_OFF);
	}
}

static void hid_event(struct hid *d, int type, int code, int value)
{
	if (type == EV_REL && d->mouse) {
		if (code == REL_X)
			d->dx += value;
		else if (code == REL_Y)
			d->dy += value;
		else if (code == REL_WHEEL)
			d->wheel += value;
	} else if (type == EV_KEY && d->mouse && code == BTN_LEFT) {
		d->left = value != 0;
	} else if (type == EV_KEY && d->mouse && (code == BTN_RIGHT || code == BTN_SIDE || code == BTN_BACK)) {
		d->back |= value == 1;
	} else if (type == EV_KEY && d->kbd && code < BTN_MISC) {
		key(d, code, value);
	} else if (type == EV_SYN && code == SYN_REPORT && d->mouse) {
		mouse_report(d);
	}
}

static void attach(struct hid *d, int fd, const char *name, bool mouse, bool kbd, bool caps)
{
	*d = (struct hid){ .fd = fd, .left = -1, .used = true, .mouse = mouse, .kbd = kbd, .caps = caps };
	snprintf(d->name, sizeof(d->name), "%s", name);
	cursor_update();
}

static void detach(struct hid *d)
{
	if (d->fd >= 0) {
		loop_unwatch(d->fd);
		close(d->fd);
	}
	*d = (struct hid){ .fd = -1 };
	cursor_update();
}

static struct hid *find(const char *name)
{
	for (int i = 0; i < MAX_DEVS; i++)
		if (devs[i].used && !strcmp(devs[i].name, name))
			return &devs[i];
	return NULL;
}

static struct hid *free_slot(void)
{
	for (int i = 0; i < MAX_DEVS; i++)
		if (!devs[i].used)
			return &devs[i];
	return NULL;
}

static void on_dev(int fd, short revents, void *ctx)
{
	struct hid *d = ctx;
	struct input_event ev[32];
	ssize_t n;

	while ((n = read(fd, ev, sizeof(ev))) > 0)
		for (size_t i = 0; i < (size_t)n / sizeof(ev[0]); i++)
			hid_event(d, ev[i].type, ev[i].code, ev[i].value);
	if (n == 0 || (n < 0 && errno != EAGAIN) || (revents & (POLLHUP | POLLERR))) {
		fprintf(stderr, "discui: input %s gone\n", d->name);
		detach(d);
	}
}

static bool bit_set(const unsigned long *b, int n)
{
	return (b[n / LONG_BITS] >> (n % LONG_BITS)) & 1;
}

static bool is_usb(const char *node)
{
	char path[96], bus[8] = "";
	FILE *f;

	snprintf(path, sizeof(path), "/sys/class/input/%s/device/id/bustype", node);
	if (!(f = fopen(path, "r")))
		return false;
	if (!fgets(bus, sizeof(bus), f))
		bus[0] = 0;
	fclose(f);
	return !strncmp(bus, "0003", 4);
}

static void open_node(const char *node)
{
	unsigned long keys[KEY_MAX / LONG_BITS + 1] = { 0 }, rel[REL_MAX / LONG_BITS + 1] = { 0 }, leds[LED_MAX / LONG_BITS + 1] = { 0 };
	char path[64], name[64] = "?";
	struct hid *d;
	bool mouse, kbd;
	int fd;

	snprintf(path, sizeof(path), "/dev/input/%s", node);
	if (!is_usb(node) || (fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) < 0)
		return;
	ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys);
	ioctl(fd, EVIOCGBIT(EV_REL, sizeof(rel)), rel);
	mouse = bit_set(rel, REL_X) && bit_set(rel, REL_Y) && bit_set(keys, BTN_LEFT);
	kbd = bit_set(keys, KEY_A) && bit_set(keys, KEY_Z) && bit_set(keys, KEY_SPACE);
	if ((!mouse && !kbd) || !(d = free_slot())) {
		close(fd);
		return;
	}
	ioctl(fd, EVIOCGLED(sizeof(leds)), leds);
	ioctl(fd, EVIOCGNAME(sizeof(name)), name);
	fprintf(stderr, "discui: input %s: %s%s%s\n", node, name, mouse ? " mouse" : "", kbd ? " keyboard" : "");
	attach(d, fd, node, mouse, kbd, bit_set(leds, LED_CAPSL));
	loop_watch(fd, POLLIN, on_dev, d);
}

static void scan(void)
{
	DIR *dir = opendir("/dev/input");
	struct dirent *e;

	while (dir && (e = readdir(dir)))
		if (!strncmp(e->d_name, "event", 5) && strlen(e->d_name) < sizeof(devs[0].name) && !find(e->d_name))
			open_node(e->d_name);
	if (dir)
		closedir(dir);
}

static void on_inotify(int fd, short revents, void *ctx)
{
	char buf[1024] __attribute__((aligned(__alignof__(struct inotify_event))));
	bool any = false;

	(void)revents;
	(void)ctx;
	while (read(fd, buf, sizeof(buf)) > 0)
		any = true;
	if (any)
		scan();
}

int hid_dbg(const char *op, const char *kind, int type, int code, int value)
{
	bool mouse = !strcmp(kind, "mouse"), kbd = !strcmp(kind, "kbd");
	struct hid *d = find(kind);

	if (!mouse && !kbd)
		return -1;
	if (!strcmp(op, "add")) {
		if (!d && !(d = free_slot()))
			return -1;
		attach(d, -1, kind, mouse, kbd, false);
	} else if (!strcmp(op, "del")) {
		if (d)
			detach(d);
	} else if (!strcmp(op, "ev") && d) {
		hid_event(d, type, code, value);
	} else {
		return -1;
	}
	return 0;
}

void hid_init(void)
{
	int fd;

	if (app.host)
		return;
	fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (fd >= 0 && inotify_add_watch(fd, "/dev/input", IN_CREATE) >= 0) {
		loop_watch(fd, POLLIN, on_inotify, NULL);
	} else {
		perror("discui: inotify /dev/input");
		if (fd >= 0)
			close(fd);
	}
	scan();
}
