#include "discsys.h"

#include <disc/settings.h>
#include <mpd/client.h>
#include <stdio.h>
#include <string.h>
#include <syslog.h>

#define BT_HOLD_MS 6000
#define START_MS 3000
#define ERR_PAUSE_MS 10000

static const char *const mpd_names[] = { [OUT_DAC] = "DAC", [OUT_BT] = "BT", [OUT_USB] = "USB" };
static const char *const labels[] = { [OUT_DAC] = "dac", [OUT_BT] = "bt", [OUT_USB] = "usb" };

static guint run_src, later_src;
static gint64 started_at, bt_lost_at, err_pause_at;
static bool bt_had;

const char *output_name(enum output o)
{
	return labels[o];
}

static int read_outputs(struct mpd_connection *c, int ids[3], bool on[3])
{
	struct mpd_output *o;

	for (int i = 0; i < 3; i++) {
		ids[i] = -1;
		on[i] = false;
	}
	if (!mpd_send_outputs(c))
		return -1;
	while ((o = mpd_recv_output(c))) {
		for (int i = 0; i < 3; i++) {
			if (strcmp(mpd_output_get_name(o), mpd_names[i]))
				continue;
			ids[i] = mpd_output_get_id(o);
			on[i] = mpd_output_get_enabled(o);
		}
		mpd_output_free(o);
	}
	return mpd_response_finish(c) ? 0 : -1;
}

static bool bt_held(gint64 now)
{
	return sys.output == OUT_BT && (bt_switching() || (sys.bt_dev[0] && now - bt_lost_at < BT_HOLD_MS));
}

static enum output wanted(const int ids[3], gint64 now)
{
	if (!strcmp(sys.usbdac.state, "ready") && ids[OUT_USB] >= 0)
		return OUT_USB;
	if ((bt_sink_ready() || bt_held(now)) && ids[OUT_BT] >= 0)
		return OUT_BT;
	return OUT_DAC;
}

static bool pause_on_loss(enum output o)
{
	return set_get_bool(o == OUT_USB ? "audio.pause_usb_loss" : "audio.pause_bt_loss");
}

static gboolean run(gpointer data);

static gboolean later_due(gpointer data)
{
	(void)data;
	later_src = 0;
	output_update();
	return G_SOURCE_REMOVE;
}

static void run_later(gint64 ms)
{
	if (later_src)
		g_source_remove(later_src);
	later_src = g_timeout_add(ms < 1 ? 1 : (guint)ms, later_due, NULL);
}

static void switch_to(struct mpd_connection *c, enum output want, const int ids[3], const bool on[3])
{
	mpd_command_list_begin(c, false);
	mpd_send_enable_output(c, ids[want]);
	for (int i = 0; i < 3; i++)
		if (i != (int)want && on[i])
			mpd_send_disable_output(c, ids[i]);
	mpd_command_list_end(c);
	if (!mpd_response_finish(c))
		mpdc_report("outputs");
}

static void announce_loss(enum output from, bool paused)
{
	char msg[96];

	if (from != OUT_USB)
		return;
	snprintf(msg, sizeof(msg), "USB DAC disconnected%s", paused ? ", paused" : "");
	ev_toast(msg);
}

static gboolean run(gpointer data)
{
	struct mpd_connection *c;
	int ids[3];
	bool on[3], playing, lost, resume, bt = bt_sink_ready();
	gint64 now = now_ms();
	enum output want, have = sys.output;
	int enabled = 0;

	(void)data;
	run_src = 0;
	if (bt_had && !bt)
		bt_lost_at = now;
	bt_had = bt;
	if (sys.mode != MODE_PLAYER || !(c = mpdc()) || read_outputs(c, ids, on)) {
		mpdc_report("outputs");
		return G_SOURCE_REMOVE;
	}
	want = wanted(ids, now);
	for (int i = 0; i < 3; i++)
		enabled += on[i];
	if (bt_held(now) && !bt && !bt_switching())
		run_later(bt_lost_at + BT_HOLD_MS - now);
	if (on[want] && enabled == 1) {
		if (want == OUT_BT && bt && err_pause_at && now - err_pause_at < ERR_PAUSE_MS && now - bt_lost_at < BT_HOLD_MS + ERR_PAUSE_MS) {
			err_pause_at = 0;
			logmsg(LOG_INFO, "bluetooth back, resuming");
			mpd_run_clearerror(c);
			if (!mpd_run_play(c))
				mpdc_report("play");
		}
		return G_SOURCE_REMOVE;
	}
	if (want < have && now - started_at < START_MS) {
		run_later(started_at + START_MS - now);
		return G_SOURCE_REMOVE;
	}
	playing = sys.play == PS_PLAY;
	lost = want < have;
	resume = lost ? !pause_on_loss(have) && (playing || (err_pause_at && now - err_pause_at < ERR_PAUSE_MS)) : playing;
	if (playing && !mpd_run_pause(c, true))
		mpdc_report("pause");
	switch_to(c, want, ids, on);
	if (lost && !mpd_run_clearerror(c))
		mpdc_report("clearerror");
	err_pause_at = 0;
	volume_output_changed();
	if (resume && !mpd_run_play(c))
		mpdc_report("play");
	logmsg(LOG_INFO, "output -> %s%s", mpd_names[want], lost ? resume ? " (resumed)" : " (paused)" : "");
	if (lost)
		announce_loss(have, !resume);
	return G_SOURCE_REMOVE;
}

void output_update(void)
{
	if (!run_src)
		run_src = g_idle_add(run, NULL);
}

void output_on_play(enum play_state prev, bool err)
{
	if (prev == PS_PLAY && sys.play != PS_PLAY && err)
		err_pause_at = now_ms();
	else if (sys.play == PS_PLAY)
		err_pause_at = 0;
}

static void usb_parse(const char *line, struct usbdac *u)
{
	memset(u, 0, sizeof(*u));
	kv_get(line, "state", u->state, sizeof(u->state));
	kv_get(line, "id", u->id, sizeof(u->id));
	kv_get(line, "name", u->name, sizeof(u->name));
	u->hw = kv_get_int(line, "hw", 0);
	if (!u->state[0])
		snprintf(u->state, sizeof(u->state), "off");
}

void output_usb_event(const char *line)
{
	struct usbdac was = sys.usbdac;
	struct kvbuf b;
	char msg[96];

	usb_parse(line, &sys.usbdac);
	if (!strcmp(was.state, sys.usbdac.state) && !strcmp(was.id, sys.usbdac.id) && was.hw == sys.usbdac.hw)
		return;
	logmsg(LOG_INFO, "USB DAC %s %s%s", sys.usbdac.state, sys.usbdac.name, sys.usbdac.hw ? " (hardware volume)" : "");
	if (!strcmp(sys.usbdac.state, "ready") && strcmp(was.state, "ready")) {
		snprintf(msg, sizeof(msg), "USB DAC: %s%s", sys.usbdac.name, sys.usbdac.hw ? "" : " (software volume)");
		ev_toast(msg);
	} else if (!strcmp(sys.usbdac.state, "unsupported") && strcmp(was.state, "unsupported")) {
		ev_toast("USB device not supported");
	}
	if (!strcmp(sys.usbdac.state, "ready") && (strcmp(was.id, sys.usbdac.id) || was.hw != sys.usbdac.hw))
		volume_device_changed(OUT_USB);
	kv_init(&b);
	kv_raw(&b, "!usbdac");
	output_usb_fields(&b);
	ev_kv(&b);
	output_update();
}

void output_usb_fields(struct kvbuf *b)
{
	kv_str(b, "usbdac", sys.usbdac.state);
	kv_str(b, "usbname", sys.usbdac.name);
	kv_int(b, "usbhw", sys.usbdac.hw);
}

int output_command(const char *verb, const char *arg, struct kvbuf *out, char *err, size_t errlen)
{
	char line[160];
	struct kvbuf b;

	if (!strcmp(verb, "attach") && sys.fake_hw) {
		snprintf(line, sizeof(line), "state=ready id=1234:5678 name=Fake%%20USB%%20DAC hw=%d", !strcmp(arg, "hw"));
		output_usb_event(line);
	} else if (!strcmp(verb, "detach") && sys.fake_hw) {
		output_usb_event("state=off");
	} else if (verb[0]) {
		snprintf(err, errlen, sys.fake_hw ? "usage: usb [attach [hw]|detach]" : "usage: usb");
		return -1;
	}
	kv_init(&b);
	kv_raw(&b, "= usb");
	kv_str(&b, "state", sys.usbdac.state);
	kv_str(&b, "id", sys.usbdac.id);
	kv_str(&b, "name", sys.usbdac.name);
	kv_int(&b, "hw", sys.usbdac.hw);
	kv_str(&b, "out", output_name(sys.output));
	kv_end(&b);
	kv_append(out, b.s);
	kv_free(&b);
	return 0;
}

void output_init(void)
{
	started_at = now_ms();
	if (!sys.usbdac.state[0])
		snprintf(sys.usbdac.state, sizeof(sys.usbdac.state), "off");
}
