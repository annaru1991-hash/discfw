#include "mpdc.h"
#include "ui.h"

#include <disc/lyrics.h>
#include <disc/settings.h>
#include <disc/text.h>
#include <stdlib.h>
#include <string.h>

#define LEAD_MS 150
#define HOLD_MS 4000
#define LINE_W 280
#define FADE_H 70
#define TAP_GUARD_MS 200

struct cv {
	lv_obj_t *root, *tv, *t0, *t1, *img, *list, *note, *dots, *dot[2];
	lv_timer_t *timer;
	const struct lyr_found *lyr;
	int cur, page, want;
	lv_point_t down;
	bool closed, tap_ok, synced;
	int64_t scroll_at, hold_until;
	int angle;
	lv_timer_t *spin;
	bool spin_on;
	int64_t spin_start;
};

static void spin_dots(struct cv *v);

static struct cv *open_cv;

static int64_t now(void)
{
	return mono_ms();
}

static void style_dots(struct cv *v)
{
	for (int i = 0; i < 2; i++)
		lv_obj_set_style_bg_color(v->dot[i], i == v->page ? lv_color_white() : lv_color_hex(0x505050), 0);
}

static bool has_lyrics(struct cv *v)
{
	return !lv_obj_is_hidden(v->t1);
}

static bool following(struct cv *v)
{
	return !v->closed && v->page == 1 && v->lyr && v->synced && app.mpd.state == PS_PLAY && app.sys.screen_on;
}

static void recolor(struct cv *v, int i, bool on)
{
	lv_obj_t *l;

	if (i < 0 || i >= (int)lv_obj_get_child_count(v->list))
		return;
	l = lv_obj_get_child(v->list, i);
	lv_obj_set_style_text_color(l, on ? lv_color_white() : lv_color_hex(0x707070), 0);
}

static void center_on(struct cv *v, int i, bool anim)
{
	lv_area_t la, pa;
	lv_obj_t *l;

	if (i < 0 || i >= (int)lv_obj_get_child_count(v->list))
		return;
	l = lv_obj_get_child(v->list, i);
	lv_obj_get_coords(l, &la);
	lv_obj_get_coords(v->list, &pa);
	lv_obj_scroll_to_y(v->list, lv_obj_get_scroll_y(v->list) + (la.y1 + la.y2) / 2 - (pa.y1 + pa.y2) / 2,
			   anim ? LV_ANIM_ON : LV_ANIM_OFF);
}

static int line_at(const struct lyrics *l, unsigned ms)
{
	int lo = 0, hi = l->n - 1, r = -1;

	while (lo <= hi) {
		int m = (lo + hi) / 2;
		if (l->v[m].ms <= ms)
			r = m, lo = m + 1;
		else
			hi = m - 1;
	}
	return r;
}

static void follow(struct cv *v, bool force_scroll)
{
	const struct lyrics *l;
	unsigned e;
	int i;

	if (!v->lyr || !v->synced)
		return;
	l = &v->lyr->l;
	e = mpd_elapsed_now() + LEAD_MS;
	i = line_at(l, e);
	if (i != v->cur) {
		bool near = v->cur >= 0 && i >= 0 && abs(i - v->cur) <= 3;
		recolor(v, v->cur, false);
		recolor(v, i, true);
		v->cur = i;
		if (now() >= v->hold_until)
			center_on(v, i < 0 ? 0 : i, near && app.sys.screen_on);
	} else if (force_scroll && now() >= v->hold_until) {
		center_on(v, i < 0 ? 0 : i, false);
	}
	if (v->timer) {
		unsigned next = i + 1 < l->n ? l->v[i + 1].ms : e + 1000;
		unsigned wait = next > e ? next - e : 40;
		lv_timer_set_period(v->timer, wait < 40 ? 40 : wait > 1000 ? 1000 : wait);
	}
}

static void tick(lv_timer_t *t)
{
	follow(lv_timer_get_user_data(t), false);
}

static void update_timer(struct cv *v)
{
	if (following(v)) {
		if (!v->timer)
			v->timer = lv_timer_create(tick, 200, v);
		follow(v, false);
	} else if (v->timer) {
		lv_timer_delete(v->timer);
		v->timer = NULL;
	}
}

static void want_page(struct cv *v, int p)
{
	if (p != v->want) {
		v->want = p;
		state_set_int("np.cover_page", p);
	}
}

static void set_page(struct cv *v, int p, bool anim)
{
	if (p == 1 && !has_lyrics(v))
		p = 0;
	v->page = p;
	lv_tileview_set_tile_by_index(v->tv, p, 0, anim ? LV_ANIM_ON : LV_ANIM_OFF);
	style_dots(v);
	spin_dots(v);
	update_timer(v);
	if (p == 1)
		follow(v, true);
}

static void show_note(struct cv *v, const char *text)
{
	lv_label_set_text(v->note, text ? text : "");
	lv_obj_set_hidden(v->note, !text);
}

static int missing_glyphs(const char *s, const lv_font_t *f, int *letters)
{
	int miss = 0;
	uint32_t cp;
	lv_font_glyph_dsc_t g;

	while ((cp = utf8_next(&s))) {
		if (cp <= ' ' || cp == 0x266a)
			continue;
		(*letters)++;
		miss += !lv_font_get_glyph_dsc(f, &g, cp, 0);
	}
	return miss;
}

static void rebuild(struct cv *v)
{
	const struct lyr_found *f = lyrics_current();
	const lv_font_t *font = app.font.m;
	int lh = lv_font_get_line_height(font), miss = 0, letters = 0;

	v->lyr = f;
	v->cur = -1;
	v->synced = f && f->l.synced;
	lv_obj_clean(v->list);
	lv_obj_scroll_to_y(v->list, 0, LV_ANIM_OFF);
	if (!f) {
		lv_obj_set_hidden(v->list, false);
		show_note(v, lyrics_pending() ? "…" : "No lyrics");
		return;
	}
	show_note(v, NULL);
	lv_obj_set_style_pad_top(v->list, v->synced ? SCR_H / 2 - lh / 2 : 70, 0);
	lv_obj_set_style_pad_bottom(v->list, v->synced ? SCR_H / 2 - lh / 2 : 90, 0);
	for (int i = 0; i < f->l.n; i++) {
		lv_obj_t *l = lv_label_create(v->list);
		const char *t = f->l.v[i].text;
		lv_obj_set_width(l, LINE_W);
		lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
		lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_set_style_text_font(l, font, 0);
		lv_obj_set_style_text_color(l, lv_color_hex(v->synced ? 0x707070 : 0xd0d0d0), 0);
		lv_label_set_text(l, v->synced && !t[0] ? "♪" : t);
		miss += missing_glyphs(t, font, &letters);
	}
	lv_obj_set_hidden(v->list, letters && miss * 2 > letters);
	if (letters && miss * 2 > letters)
		show_note(v, "This script can't be shown");
	lv_obj_update_layout(v->list);
	follow(v, true);
}

static void update_lyrics(struct cv *v)
{
	bool any = lyrics_current() != NULL;

	if (!any && !app.mpd.cur.uri[0])
		return;
	if (lyrics_current() != v->lyr || (!any && v->list && lv_obj_get_child_count(v->list)))
		rebuild(v);
	else if (!any)
		show_note(v, lyrics_pending() ? "…" : "No lyrics");
	if (any && !has_lyrics(v)) {
		lv_obj_set_hidden(v->t1, false);
		lv_obj_set_hidden(v->dots, false);
		lv_obj_update_layout(v->tv);
		if (v->page >= 0)
			set_page(v, v->want, false);
	} else if (!any && !lyrics_pending() && has_lyrics(v)) {
		if (v->page == 1)
			set_page(v, 0, false);
		lv_obj_set_hidden(v->t1, true);
		lv_obj_set_hidden(v->dots, true);
	}
	spin_dots(v);
	update_timer(v);
}

static void update_cover(struct cv *v)
{
	const lv_image_dsc_t *c = cover_current();

	c = c ? c : cover_placeholder();
	lv_image_set_src(v->img, c);
	lv_image_set_pivot(v->img, c->header.w / 2, c->header.h / 2);
}

static void spin_cb(lv_timer_t *t)
{
	struct cv *v = lv_timer_get_user_data(t);
	int rpm = set_get_int("ui.spin_rpm");

	if (v->spin_on && v->page == 0 && app.mpd.state == PS_PLAY && app.sys.screen_on) {
		int64_t elapsed = mono_ms() - v->spin_start;
		v->angle = (int)(elapsed * (rpm > 0 ? rpm : 8) * 6 / 100 % 3600);
		lv_image_set_rotation(v->img, v->angle);
	}
}

static void spin_dots(struct cv *v)
{
	lv_obj_set_hidden(v->dots, (v->spin_on && v->page == 0) || !has_lyrics(v));
}

static void toggle_spin(lv_event_t *e)
{
	struct cv *v = lv_event_get_user_data(e);
	int fps = set_get_int("ui.anim_fps");

	v->spin_on = !v->spin_on;
	if (v->spin_on) {
		v->spin_start = mono_ms();
		if (!v->spin)
			v->spin = lv_timer_create(spin_cb, 1000 / (fps > 0 ? fps : 10), v);
		ui_toast("Vinyl spin on");
	} else {
		if (v->spin) {
			lv_timer_delete(v->spin);
			v->spin = NULL;
		}
		v->angle = 0;
		lv_image_set_rotation(v->img, 0);
		ui_toast("Vinyl spin off");
	}
	spin_dots(v);
}

static void on_event(uint32_t evs, void *ctx)
{
	struct cv *v = ctx;

	if (v->closed)
		return;
	if (evs & EV_COVER)
		update_cover(v);
	if (evs & EV_LYRICS)
		update_lyrics(v);
	if (evs & EV_STATUS)
		follow(v, true);
	if (evs & (EV_STATUS | EV_SYS))
		update_timer(v);
}

static void pressed(lv_event_t *e)
{
	struct cv *v = lv_event_get_user_data(e);
	v->tap_ok = !lv_obj_is_scrolling(v->tv) && now() - v->scroll_at > TAP_GUARD_MS;
	if (lv_indev_active())
		lv_indev_get_point(lv_indev_active(), &v->down);
}

static void tapped(lv_event_t *e)
{
	struct cv *v = lv_event_get_user_data(e);
	lv_point_t p = v->down;

	if (lv_indev_active())
		lv_indev_get_point(lv_indev_active(), &p);
	if (v->tap_ok && !v->closed && abs(p.x - v->down.x) < 20 && abs(p.y - v->down.y) < 20)
		ui_modal_close();
}

static void list_scroll(lv_event_t *e)
{
	struct cv *v = lv_event_get_user_data(e);
	if (lv_indev_active()) {
		v->scroll_at = now();
		v->hold_until = now() + HOLD_MS;
	}
}

static void tv_scroll(lv_event_t *e)
{
	struct cv *v = lv_event_get_user_data(e);
	v->scroll_at = now();
}

static void tv_scroll_end(lv_event_t *e)
{
	struct cv *v = lv_event_get_user_data(e);
	int p = lv_obj_get_scroll_x(v->tv) > SCR_W / 2 ? 1 : 0;

	if (lv_indev_active() && lv_indev_get_state(lv_indev_active()) == LV_INDEV_STATE_PRESSED)
		return;
	if (p != v->page) {
		v->page = p;
		want_page(v, p);
		style_dots(v);
		update_timer(v);
		if (p == 1) {
			v->hold_until = 0;
			follow(v, true);
		}
	}
}

static void long_pressed(lv_event_t *e)
{
	struct cv *v = lv_event_get_user_data(e);
	lv_point_t p;
	lv_area_t a;

	if (!v->lyr || !v->synced || !lv_indev_active())
		return;
	lv_indev_get_point(lv_indev_active(), &p);
	for (uint32_t i = 0; i < lv_obj_get_child_count(v->list) && (int)i < v->lyr->l.n; i++) {
		lv_obj_get_coords(lv_obj_get_child(v->list, i), &a);
		if (p.y >= a.y1 - 4 && p.y <= a.y2 + 4) {
			lv_obj_set_style_text_color(lv_obj_get_child(v->list, i), app.accent, 0);
			v->hold_until = 0;
			mpdc_seek_ms(v->lyr->l.v[i].ms);
			follow(v, true);
			return;
		}
	}
}

static void dots_clicked(lv_event_t *e)
{
	struct cv *v = lv_event_get_user_data(e);
	want_page(v, !v->page);
	set_page(v, v->want, true);
}

static void cv_closed(void *ctx)
{
	struct cv *v = ctx;

	v->closed = true;
	if (v->timer) {
		lv_timer_delete(v->timer);
		v->timer = NULL;
	}
	if (v->spin) {
		lv_timer_delete(v->spin);
		v->spin = NULL;
	}
	if (open_cv == v)
		open_cv = NULL;
}

static void cv_delete(lv_event_t *e)
{
	struct cv *v = lv_event_get_user_data(e);

	if (v->timer)
		lv_timer_delete(v->timer);
	if (v->spin)
		lv_timer_delete(v->spin);
	if (open_cv == v)
		open_cv = NULL;
	free(v);
}

static lv_obj_t *fade(lv_obj_t *parent, bool top)
{
	lv_obj_t *o = lv_obj_create(parent);

	lv_obj_remove_style_all(o);
	lv_obj_set_size(o, SCR_W, FADE_H);
	lv_obj_align(o, top ? LV_ALIGN_TOP_MID : LV_ALIGN_BOTTOM_MID, 0, 0);
	lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
	lv_obj_set_style_bg_color(o, lv_color_black(), 0);
	lv_obj_set_style_bg_grad_color(o, lv_color_black(), 0);
	lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_VER, 0);
	lv_obj_set_style_bg_main_opa(o, top ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
	lv_obj_set_style_bg_grad_opa(o, top ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
	lv_obj_set_clickable(o, false);
	return o;
}

static void tap_handlers(lv_obj_t *o, struct cv *v)
{
	lv_obj_set_clickable(o, true);
	lv_obj_add_event_cb(o, pressed, LV_EVENT_PRESSED, v);
	lv_obj_add_event_cb(o, tapped, LV_EVENT_SHORT_CLICKED, v);
}

void coverview_open(int page)
{
	struct cv *v;

	if (open_cv)
		return;
	v = calloc(1, sizeof(*v));
	v->cur = -1;
	v->page = -1;
	v->root = ui_modal(cv_closed, v);
	lv_obj_add_event_cb(v->root, cv_delete, LV_EVENT_DELETE, v);

	v->tv = lv_tileview_create(v->root);
	lv_obj_set_size(v->tv, SCR_W, SCR_H);
	lv_obj_set_style_bg_opa(v->tv, LV_OPA_TRANSP, 0);
	lv_obj_set_scrollbar_mode(v->tv, LV_SCROLLBAR_MODE_OFF);
	lv_obj_add_event_cb(v->tv, tv_scroll, LV_EVENT_SCROLL, v);
	lv_obj_add_event_cb(v->tv, tv_scroll_end, LV_EVENT_SCROLL_END, v);
	v->t0 = lv_tileview_add_tile(v->tv, 0, 0, LV_DIR_RIGHT);
	v->t1 = lv_tileview_add_tile(v->tv, 1, 0, LV_DIR_LEFT);
	lv_obj_set_scrollable(v->t0, false);
	lv_obj_set_scrollable(v->t1, false);
	tap_handlers(v->t0, v);
	lv_obj_add_event_cb(v->t0, toggle_spin, LV_EVENT_LONG_PRESSED, v);

	v->img = lv_image_create(v->t0);
	lv_obj_center(v->img);
	lv_obj_set_clickable(v->img, false);

	v->list = lv_obj_create(v->t1);
	lv_obj_remove_style_all(v->list);
	lv_obj_set_size(v->list, SCR_W, SCR_H);
	lv_obj_set_flex_flow(v->list, LV_FLEX_FLOW_COLUMN);
	lv_obj_set_flex_align(v->list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_row(v->list, 10, 0);
	lv_obj_set_scroll_dir(v->list, LV_DIR_VER);
	lv_obj_set_scrollbar_mode(v->list, LV_SCROLLBAR_MODE_OFF);
	tap_handlers(v->list, v);
	lv_obj_add_event_cb(v->list, long_pressed, LV_EVENT_LONG_PRESSED, v);
	lv_obj_add_event_cb(v->list, list_scroll, LV_EVENT_SCROLL, v);
	fade(v->t1, true);
	fade(v->t1, false);
	v->note = ui_label(v->t1, app.font.m, "");
	lv_obj_set_style_text_color(v->note, lv_color_hex(0x909090), 0);
	lv_obj_center(v->note);
	lv_obj_set_clickable(v->note, false);

	v->dots = lv_obj_create(v->root);
	lv_obj_remove_style_all(v->dots);
	lv_obj_set_size(v->dots, 44, 24);
	lv_obj_align(v->dots, LV_ALIGN_BOTTOM_MID, 0, -6);
	lv_obj_set_flex_flow(v->dots, LV_FLEX_FLOW_ROW);
	lv_obj_set_flex_align(v->dots, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
	lv_obj_set_style_pad_column(v->dots, 10, 0);
	lv_obj_set_ext_click_area(v->dots, 16);
	lv_obj_add_event_cb(v->dots, dots_clicked, LV_EVENT_CLICKED, v);
	for (int i = 0; i < 2; i++) {
		v->dot[i] = lv_obj_create(v->dots);
		lv_obj_remove_style_all(v->dot[i]);
		lv_obj_set_size(v->dot[i], 8, 8);
		lv_obj_set_style_radius(v->dot[i], LV_RADIUS_CIRCLE, 0);
		lv_obj_set_style_bg_opa(v->dot[i], LV_OPA_COVER, 0);
		lv_obj_set_clickable(v->dot[i], false);
	}

	lv_obj_set_hidden(v->t1, true);
	lv_obj_set_hidden(v->dots, true);
	open_cv = v;
	update_cover(v);
	app_listen(v->root, EV_COVER | EV_LYRICS | EV_STATUS | EV_SYS, on_event, v);
	update_lyrics(v);
	v->want = state_get_int("np.cover_page", 0) == 1;
	if (page < 0)
		page = lyrics_current() && (v->want || !cover_current()) ? 1 : 0;
	else
		want_page(v, page);
	set_page(v, page, false);
}

int coverview_page(void)
{
	return open_cv ? open_cv->page : -1;
}

int coverview_line(void)
{
	return open_cv ? open_cv->cur : -1;
}
