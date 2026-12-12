#include "discsys.h"

#include <dirent.h>
#include <disc/settings.h>
#include <errno.h>
#include <fcntl.h>
#include <glib-unix.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <syslog.h>
#include <unistd.h>

#define MAX_DEVS 8
#define LONG_BITS (8 * sizeof(long))

struct dev {
	int fd;
	guint src;
	char node[16];
};

static const int codes[] = { KEY_VOLUMEUP, KEY_VOLUMEDOWN, KEY_MUTE, KEY_PLAYPAUSE, KEY_MEDIA, KEY_PLAYCD, KEY_PAUSECD, KEY_STOPCD, KEY_NEXTSONG, KEY_PREVIOUSSONG };

static struct dev devs[MAX_DEVS];
static guint long_src, repeat_src, click_src;
static int held = -1, clicks;

static void fire(const char *a)
{
	struct kvbuf b;

	if (sys.shutting_down)
		return;
	if (sys.screen != SCR_OFF)
		screen_activity();
	kv_init(&b);
	kv_raw(&b, "!key");
	kv_str(&b, "key", "usb");
	kv_str(&b, "press", "short");
	kv_str(&b, "action", a);
	ev_kv(&b);
	action_run(a);
}

static void stop(guint *src)
{
	if (*src)
		g_source_remove(*src);
	*src = 0;
}

static const char *vol_action(void)
{
	return held == KEY_VOLUMEUP ? "vol_up" : "vol_down";
}

static gboolean on_repeat(gpointer data)
{
	(void)data;
	fire(vol_action());
	return G_SOURCE_CONTINUE;
}

static gboolean on_long(gpointer data)
{
	(void)data;
	long_src = 0;
	fire(vol_action());
	repeat_src = g_timeout_add(set_get_int("keys.repeat_ms"), on_repeat, NULL);
	return G_SOURCE_REMOVE;
}

static gboolean on_clicks(gpointer data)
{
	(void)data;
	click_src = 0;
	fire(clicks == 1 ? "play_pause" : clicks == 2 ? "next" : "prev");
	clicks = 0;
	return G_SOURCE_REMOVE;
}

static void play_if(bool want_playing)
{
	if ((sys.play == PS_PLAY) != want_playing)
		fire("play_pause");
}

static void on_key(int code, int value)
{
	if (value == 0 && code == held) {
		held = -1;
		stop(&long_src);
		stop(&repeat_src);
	}
	if (value != 1)
		return;
	switch (code) {
	case KEY_VOLUMEUP:
	case KEY_VOLUMEDOWN:
		stop(&long_src);
		stop(&repeat_src);
		held = code;
		fire(vol_action());
		long_src = g_timeout_add(set_get_int("keys.long_ms"), on_long, NULL);
		break;
	case KEY_PLAYPAUSE:
	case KEY_MEDIA:
		clicks++;
		stop(&click_src);
		click_src = g_timeout_add(set_get_int("keys.double_ms"), on_clicks, NULL);
		break;
	case KEY_MUTE:
		fire("play_pause");
		break;
	case KEY_PLAYCD:
		play_if(true);
		break;
	case KEY_PAUSECD:
	case KEY_STOPCD:
		play_if(false);
		break;
	case KEY_NEXTSONG:
		fire("next");
		break;
	case KEY_PREVIOUSSONG:
		fire("prev");
		break;
	}
}

static void dev_close(struct dev *d)
{
	logmsg(LOG_INFO, "USB buttons on %s gone", d->node);
	if (d->src)
		g_source_remove(d->src);
	close(d->fd);
	memset(d, 0, sizeof(*d));
	held = -1;
	stop(&long_src);
	stop(&repeat_src);
}

static gboolean on_input(gint fd, GIOCondition cond, gpointer data)
{
	struct dev *d = data;
	struct input_event ev[16];
	ssize_t n;

	(void)fd;
	while ((n = read(d->fd, ev, sizeof(ev))) > 0)
		for (size_t i = 0; i < (size_t)n / sizeof(ev[0]); i++)
			if (ev[i].type == EV_KEY)
				on_key(ev[i].code, ev[i].value);
	if ((n < 0 && errno != EAGAIN) || n == 0 || (cond & (G_IO_HUP | G_IO_ERR))) {
		d->src = 0;
		dev_close(d);
		return G_SOURCE_REMOVE;
	}
	return G_SOURCE_CONTINUE;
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

static bool has_keys(int fd)
{
	unsigned long bits[KEY_MAX / LONG_BITS + 1] = { 0 };

	if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) < 0)
		return false;
	for (size_t i = 0; i < G_N_ELEMENTS(codes); i++)
		if (bits[codes[i] / LONG_BITS] >> (codes[i] % LONG_BITS) & 1)
			return true;
	return false;
}

static bool is_open(const char *node)
{
	for (int i = 0; i < MAX_DEVS; i++)
		if (devs[i].fd > 0 && !strcmp(devs[i].node, node))
			return true;
	return false;
}

static void scan(void)
{
	DIR *dir = opendir("/dev/input");
	struct dirent *e;
	char path[300], name[64];
	struct dev *d;
	int fd;

	while (dir && (e = readdir(dir))) {
		if (strncmp(e->d_name, "event", 5) || strlen(e->d_name) >= sizeof(d->node) || is_open(e->d_name) || !is_usb(e->d_name))
			continue;
		for (d = devs; d < devs + MAX_DEVS && d->fd > 0; d++)
			;
		if (d == devs + MAX_DEVS)
			break;
		snprintf(path, sizeof(path), "/dev/input/%s", e->d_name);
		if ((fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) < 0)
			continue;
		if (!has_keys(fd)) {
			close(fd);
			continue;
		}
		if (ioctl(fd, EVIOCGNAME(sizeof(name)), name) < 0)
			snprintf(name, sizeof(name), "?");
		d->fd = fd;
		snprintf(d->node, sizeof(d->node), "%.15s", e->d_name);
		d->src = g_unix_fd_add(fd, G_IO_IN | G_IO_HUP | G_IO_ERR, on_input, d);
		logmsg(LOG_INFO, "USB buttons on %s: %s", d->node, name);
	}
	if (dir)
		closedir(dir);
}

static gboolean on_inotify(gint fd, GIOCondition cond, gpointer data)
{
	char buf[1024] __attribute__((aligned(__alignof__(struct inotify_event))));
	bool any = false;

	(void)cond;
	(void)data;
	while (read(fd, buf, sizeof(buf)) > 0)
		any = true;
	if (any)
		scan();
	return G_SOURCE_CONTINUE;
}

void usbkeys_init(void)
{
	int fd;

	if (sys.fake_hw)
		return;
	fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
	if (fd >= 0 && inotify_add_watch(fd, "/dev/input", IN_CREATE) >= 0) {
		g_unix_fd_add(fd, G_IO_IN, on_inotify, NULL);
	} else {
		logmsg(LOG_ERR, "inotify /dev/input: %s", g_strerror(errno));
		if (fd >= 0)
			close(fd);
	}
	scan();
}
