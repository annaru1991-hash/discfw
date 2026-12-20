#pragma once
#include <disc/kv.h>
#include <glib.h>
#include <stdbool.h>
#include <stdint.h>

enum play_state { PS_UNKNOWN, PS_STOP, PS_PLAY, PS_PAUSE };
enum screen_state { SCR_ON, SCR_DIM, SCR_OFF };
enum output { OUT_DAC, OUT_BT, OUT_USB };
enum boot_mode { MODE_PLAYER, MODE_STORAGE, MODE_USBDAC, MODE_BTRX, MODE_AIRPLAY, MODE_RTP };

struct bat {
	bool valid;
	int cap, mv, ma, temp;
	bool skip;
	char state[16], vbus[16], stage[16];
};

struct usbdac {
	char state[16], id[16], name[64];
	bool hw;
};

struct rx {
	char status[16], title[128], artist[128], album[128], name[64];
	int rate;
	bool visible;
};

struct bt_track {
	bool valid;
	char title[128], artist[128], album[128];
	unsigned no, total, dur_ms;
};

struct airplay {
	char state[16], client[64], title[128], artist[128], album[128], name[64], ssid[64], ip[20];
	bool active, remote;
};

struct rtp {
	char state[16], name[64], peer[64], addr[20], out[8], ssid[64], ip[20];
	int rate, bits;
};

struct sys {
	GMainLoop *loop;
	bool fake_hw;
	enum boot_mode mode;
	bool mode_always;
	int uac_rate;
	struct bat bat;
	bool powered;
	enum screen_state screen;
	bool locked;
	enum play_state play;
	int volume;
	enum output output;
	int jack;
	int outputs_enabled;
	char bt_dev[24];
	char bt_name[64];
	char bt_codec[16];
	int bt_bat;
	struct usbdac usbdac;
	int sleep_left_s;
	bool shutting_down;
	gint64 last_activity;
	gint64 wifi_used, bt_used;
	struct rx rx;
	struct airplay ap;
	struct rtp rtp;
};

extern struct sys sys;

gint64 now_ms(void);
void logmsg(int prio, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

void server_init(void);
void ev_send(const char *line);
void ev_kv(struct kvbuf *b);
void ev_toast(const char *text);
bool server_ui_connected(void);
void server_ping_ui(void);

void cfg_init(void);
int cfg_set(const char *key, const char *val);
void cfg_flush(void);
void cfg_list(struct kvbuf *out, const char *prefix);
void cfg_schema(struct kvbuf *out, const char *prefix);
int cfg_time_set(long t, char *err, size_t errlen);

void state_init(void);
int state_get_int(const char *key, int def);
void state_set_int(const char *key, int val);
const char *state_get_str(const char *key);
void state_set_str(const char *key, const char *val);
void state_del(const char *key);
void state_rewrite(const char *prefix, const char *old, const char *val);
void state_flush(void);

void mpdc_init(void);
struct mpd_connection *mpdc(void);
bool mpdc_ok(void);
bool mpdc_connected(void);
void mpdc_report(const char *what);
void mpdc_refresh(bool player);
void mpdc_apply_order(void);
void mpdc_apply_replaygain(void);
void mpdc_apply_crossfade(void);

void library_init(void);
void library_on_mpd(void);
bool library_update(const char *reason);
bool library_mounted(void);

void hw_init(void);
void bt_init(void);
void bt_play_state(void);
void bt_track(const struct bt_track *t);
void bt_position(int ms);
int bt_command(const char *verb, const char *mac, const char *arg, struct kvbuf *out, char *err, size_t errlen);
bool bt_abs_ready(void);
bool bt_busy(void);
bool bt_rx_playing(void);
bool bt_sink_ready(void);
bool bt_switching(void);
void bt_rx_action(const char *a);
int bt_abs_level(void);
void bt_abs_set(int level);
int wifi_command(const char *verb, const char *ssid, const char *pass, bool hidden, struct kvbuf *out, char *err, size_t errlen);
void wifi_psk(const char *pass, const char *ssid, char out[65]);
bool wifi_saved(void);
void wifi_link(char *ssid, size_t ssid_len, char *ip, size_t ip_len);
int hw_request(const char *cmd, char *reply, size_t len);
void hw_volpct(int pct);
void hw_usbvol(int pct);
int hw_jack_command(const char *verb, const char *arg, struct kvbuf *out, char *err, size_t errlen);

void output_init(void);
void output_update(void);
void output_on_play(enum play_state prev, bool err);
void output_usb_event(const char *line);
void output_usb_fields(struct kvbuf *b);
void usbkeys_init(void);
int output_command(const char *verb, const char *arg, struct kvbuf *out, char *err, size_t errlen);
const char *output_name(enum output o);

void mode_init(void);
const char *mode_name(void);
bool mode_usb(void);
void mode_on_bat(void);
int mode_request(const char *name, const char *when, char *err, size_t errlen);
void mode_uac(int rate);

void airplay_init(void);
void airplay_fields(struct kvbuf *b);
void airplay_action(const char *a);
bool airplay_playing(void);
int airplay_command(const char *verb, const char *line, struct kvbuf *out, char *err, size_t errlen);

void rtp_init(void);
void rtp_fields(struct kvbuf *b);
void rtp_action(const char *a);
bool rtp_playing(void);
int rtp_command(const char *verb, const char *line, struct kvbuf *out, char *err, size_t errlen);

void volume_init(void);
void volume_on_mpd_connect(void);
void volume_reapply(void);
void volume_on_mixer(int pct);
void volume_step(int delta);
void volume_set(int pct);
void volume_output_changed(void);
void volume_device_changed(enum output o);
void volume_abs_sync(void);
void volume_abs_done(int err);
void volume_on_headset(int level);
const char *volume_abs_status(void);

void keys_init(void);
bool keys_power_held(void);
int input_find(const char *name, char *path, size_t len);
void keys_simulate(const char *key, const char *press);
bool action_run(const char *name);

void screen_init(void);
void screen_set(enum screen_state s, bool lock);
void screen_toggle(void);
void screen_unlock(void);
void screen_activity(void);
void screen_ui_drawn(void);
void screen_ui_started(void);
void screen_reschedule(void);
void screen_brightness_changed(void);

void power_init(void);
void power_on_bat(void);
void power_on_play_state(void);
void power_sleep_timer(int minutes);
void power_off(bool reboot);
const char *power_profile(void);
int power_profile_int(const char *field);
void power_status(struct kvbuf *b);
int power_charge_full(bool on);

void ota_init(void);
void ota_fields(struct kvbuf *b);
int ota_command(const char *verb, struct kvbuf *out, char *err, size_t errlen);
bool ota_busy(void);
bool ota_installing(void);
void ota_ui_hello(void);
void ota_channel_changed(void);

void hw_fake_bat(const char *fields);

void eq_init(void);
void eq_apply(void);
void eq_flush(void);
void eq_bt_changed(void);
int eq_command(const char *verb, const char *line, struct kvbuf *out, char *err, size_t errlen);
