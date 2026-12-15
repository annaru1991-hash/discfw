#include "mpdc.h"
#include "ui.h"

#include <disc/conn.h>
#include <disc/m3u.h>
#include <disc/mpddb.h>
#include <disc/paths.h>
#include <disc/strpool.h>
#include <disc/text.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#define TIMEOUT_MS 3000
#define LOAD_TIMEOUT_MS 30000
#define CONNECT_MS 200
#define BATCH 500
#define PAGE 1000
#define IDLE_MASK (MPD_IDLE_PLAYER | MPD_IDLE_MIXER | MPD_IDLE_OPTIONS | MPD_IDLE_QUEUE | MPD_IDLE_STORED_PLAYLIST | MPD_IDLE_DATABASE | MPD_IDLE_UPDATE)

static struct mpd_connection *cmd, *idle;
static lv_timer_t *retry;
static unsigned expected_queue_version;
static char origin[1100];

static char *xstrdup(const char *s)
{
	return strdup(s ? s : "");
}

static char *item_str(struct items *it, const char *s)
{
	return it->pool ? strpool_add(it->pool, s) : xstrdup(s);
}

static char *item_shared(struct items *it, const char *s)
{
	return it->pool ? strpool_intern(it->pool, s) : xstrdup(s);
}

static void item_free(const struct items *it, struct item *x)
{
	if (it->pool)
		return;
	free(x->uri);
	free(x->title);
	free(x->artist);
	free(x->album);
	free(x->albumartist);
}

static void items_pooled(struct items *it)
{
	memset(it, 0, sizeof(*it));
	it->pool = strpool_new();
}

void items_free(struct items *it)
{
	for (int i = 0; i < it->n; i++)
		item_free(it, &it->v[i]);
	free(it->v);
	strpool_free(it->pool);
	memset(it, 0, sizeof(*it));
}

static struct item *items_grow(struct items *it)
{
	if (it->n == it->cap) {
		it->cap = it->cap ? it->cap * 2 : 64;
		it->v = realloc(it->v, it->cap * sizeof(*it->v));
	}
	return &it->v[it->n++];
}

static void items_add(struct items *it, const struct mpd_song *s)
{
	struct item *x = items_grow(it);
	const char *t;

	x->uri = item_str(it, mpd_song_get_uri(s));
	t = mpd_song_get_tag(s, MPD_TAG_TITLE, 0);
	x->title = t ? item_str(it, t) : NULL;
	x->artist = item_shared(it, mpd_song_get_tag(s, MPD_TAG_ARTIST, 0));
	x->album = item_shared(it, mpd_song_get_tag(s, MPD_TAG_ALBUM, 0));
	x->albumartist = item_shared(it, mpd_song_get_tag(s, MPD_TAG_ALBUM_ARTIST, 0));
	t = mpd_song_get_tag(s, MPD_TAG_DATE, 0);
	x->year = t ? year_of(t) : 0;
	x->dur_ms = mpd_song_get_duration_ms(s);
	x->id = mpd_song_get_id(s);
	x->added = (long)mpd_song_get_added(s);
	t = mpd_song_get_tag(s, MPD_TAG_DISC, 0);
	x->disc = t ? atoi(t) : 0;
	t = mpd_song_get_tag(s, MPD_TAG_TRACK, 0);
	x->track = t ? atoi(t) : 0;
}

static const char *label_of(const struct item *it)
{
	const char *slash = strrchr(it->uri, '/');

	if (it->title && it->title[0])
		return it->title;
	return slash ? slash + 1 : it->uri;
}

const char *song_label(const struct item *it, char *buf, size_t len)
{
	snprintf(buf, len, "%s", label_of(it));
	return buf;
}

static void copy_tag(char *dst, size_t len, const struct mpd_song *s, enum mpd_tag_type t)
{
	const char *v = mpd_song_get_tag(s, t, 0);
	snprintf(dst, len, "%s", v ? v : "");
}

void song_fill(struct song *dst, const struct mpd_song *s)
{
	snprintf(dst->uri, sizeof(dst->uri), "%s", mpd_song_get_uri(s));
	copy_tag(dst->title, sizeof(dst->title), s, MPD_TAG_TITLE);
	copy_tag(dst->artist, sizeof(dst->artist), s, MPD_TAG_ARTIST);
	copy_tag(dst->album, sizeof(dst->album), s, MPD_TAG_ALBUM);
	copy_tag(dst->albumartist, sizeof(dst->albumartist), s, MPD_TAG_ALBUM_ARTIST);
	copy_tag(dst->date, sizeof(dst->date), s, MPD_TAG_DATE);
	copy_tag(dst->genre, sizeof(dst->genre), s, MPD_TAG_GENRE);
	copy_tag(dst->track, sizeof(dst->track), s, MPD_TAG_TRACK);
	copy_tag(dst->disc, sizeof(dst->disc), s, MPD_TAG_DISC);
	dst->duration_ms = mpd_song_get_duration_ms(s);
	dst->pos = mpd_song_get_pos(s);
	dst->id = mpd_song_get_id(s);
	if (!dst->title[0]) {
		const char *slash = strrchr(dst->uri, '/');
		snprintf(dst->title, sizeof(dst->title), "%.*s", (int)sizeof(dst->title) - 1, slash ? slash + 1 : dst->uri);
	}
}

#define IDLE_PING_MS 20000

static int64_t cmd_used;

struct mpd_connection *mpdc(void)
{
	int64_t now = mono_ms();

	if (!idle)
		return NULL;
	if (cmd && mpd_connection_get_error(cmd) == MPD_ERROR_SUCCESS && now - cmd_used > IDLE_PING_MS && !(mpd_send_command(cmd, "ping", NULL) && mpd_response_finish(cmd))) {
		mpd_connection_free(cmd);
		cmd = NULL;
	}
	cmd_used = now;
	if (cmd && mpd_connection_get_error(cmd) == MPD_ERROR_SUCCESS)
		return cmd;
	if (cmd && mpd_connection_clear_error(cmd))
		return cmd;
	if (cmd)
		mpd_connection_free(cmd);
	cmd = mpd_connection_new(MPD_SOCK, 0, TIMEOUT_MS);
	if (cmd && mpd_connection_get_error(cmd) != MPD_ERROR_SUCCESS) {
		mpd_connection_free(cmd);
		cmd = NULL;
	}
	if (cmd)
		mpd_connection_set_keepalive(cmd, true);
	return cmd;
}

bool mpdc_check(const char *what)
{
	if (!cmd)
		return false;
	if (mpd_connection_get_error(cmd) == MPD_ERROR_SUCCESS)
		return true;
	fprintf(stderr, "mpd %s: %s\n", what, mpd_connection_get_error_message(cmd));
	snprintf(app.mpd.error, sizeof(app.mpd.error), "%s", mpd_connection_get_error_message(cmd));
	if (!mpd_connection_clear_error(cmd)) {
		mpd_connection_free(cmd);
		cmd = NULL;
	}
	return false;
}

static enum ps map_state(enum mpd_state s)
{
	return s == MPD_STATE_PLAY ? PS_PLAY : s == MPD_STATE_PAUSE ? PS_PAUSE : s == MPD_STATE_STOP ? PS_STOP : PS_UNKNOWN;
}

void mpdc_refresh(void)
{
	struct mpd_connection *c = mpdc();
	struct mpd_status *s;
	struct mpd_song *song;
	const struct mpd_audio_format *af;
	uint32_t ev = EV_STATUS;
	int prev_id = app.mpd.song_id;
	bool prev_updating = app.mpd.updating;
	unsigned prev_qv = app.mpd.queue_version;
	bool prev_opts[4] = { app.mpd.repeat, app.mpd.random, app.mpd.single, app.mpd.consume };

	if (!c)
		return;
	s = mpd_run_status(c);
	if (!s) {
		mpdc_check("status");
		return;
	}
	app.mpd.connected = true;
	app.mpd.state = map_state(mpd_status_get_state(s));
	app.mpd.elapsed_ms = mpd_status_get_elapsed_ms(s);
	app.mpd.elapsed_at = mono_ms();
	app.mpd.total_ms = mpd_status_get_total_time(s) * 1000;
	app.mpd.song_pos = mpd_status_get_song_pos(s);
	app.mpd.song_id = mpd_status_get_song_id(s);
	app.mpd.queue_len = mpd_status_get_queue_length(s);
	app.mpd.queue_version = mpd_status_get_queue_version(s);
	app.mpd.repeat = mpd_status_get_repeat(s);
	app.mpd.random = mpd_status_get_random(s);
	app.mpd.single = mpd_status_get_single_state(s) != MPD_SINGLE_OFF;
	app.mpd.consume = mpd_status_get_consume(s);
	app.mpd.kbps = mpd_status_get_kbit_rate(s);
	app.mpd.update_id = mpd_status_get_update_id(s);
	app.mpd.updating = app.mpd.update_id != 0;
	af = mpd_status_get_audio_format(s);
	app.mpd.rate = af ? af->sample_rate : 0;
	app.mpd.bits = af ? af->bits : 0;
	app.mpd.channels = af ? af->channels : 0;
	snprintf(app.mpd.error, sizeof(app.mpd.error), "%s", mpd_status_get_error(s) ? mpd_status_get_error(s) : "");
	mpd_status_free(s);
	if (app.mpd.song_id != prev_id || app.mpd.queue_version != prev_qv) {
		song = app.mpd.song_id >= 0 ? mpd_run_current_song(c) : NULL;
		char prev_uri[sizeof(app.mpd.cur.uri)];
		snprintf(prev_uri, sizeof(prev_uri), "%s", app.mpd.cur.uri);
		if (song) {
			song_fill(&app.mpd.cur, song);
			mpd_song_free(song);
		} else {
			mpdc_check("currentsong");
			memset(&app.mpd.cur, 0, sizeof(app.mpd.cur));
			app.mpd.cur.pos = app.mpd.cur.id = -1;
		}
		if (app.mpd.song_id != prev_id || strcmp(prev_uri, app.mpd.cur.uri)) {
			ev |= EV_SONG;
			cover_request(app.mpd.cur.uri);
			lyrics_request(&app.mpd.cur);
		}
	}
	if (app.mpd.cur.duration_ms && !app.mpd.total_ms)
		app.mpd.total_ms = app.mpd.cur.duration_ms;
	if (app.mpd.queue_version != prev_qv) {
		ev |= EV_QUEUE;
		if (expected_queue_version && app.mpd.queue_version != expected_queue_version && origin[0]) {
			origin[0] = 0;
			state_set("queue.origin", "");
		}
		expected_queue_version = 0;
	}
	if (prev_updating != app.mpd.updating)
		ev |= EV_UPDATE;
	if (prev_opts[0] != app.mpd.repeat || prev_opts[1] != app.mpd.random || prev_opts[2] != app.mpd.single ||
	    prev_opts[3] != app.mpd.consume)
		ev |= EV_OPTIONS;
	app_notify(ev);
}

static void idle_lost(void);

static void on_idle(int fd, short revents, void *ctx)
{
	enum mpd_idle ev;
	uint32_t out = 0;

	(void)fd;
	(void)ctx;
	if (revents & (POLLERR | POLLHUP)) {
		idle_lost();
		return;
	}
	ev = mpd_recv_idle(idle, false);
	if (!ev && mpd_connection_get_error(idle) != MPD_ERROR_SUCCESS) {
		idle_lost();
		return;
	}
	if (ev & MPD_IDLE_STORED_PLAYLIST)
		out |= EV_PLAYLISTS;
	if (ev & MPD_IDLE_DATABASE)
		out |= EV_DB;
	if (out)
		app_notify(out);
	if (ev & (MPD_IDLE_PLAYER | MPD_IDLE_MIXER | MPD_IDLE_OPTIONS | MPD_IDLE_QUEUE | MPD_IDLE_UPDATE))
		mpdc_refresh();
	if (!mpd_send_idle_mask(idle, IDLE_MASK))
		idle_lost();
}

static void idle_lost(void)
{
	if (idle) {
		loop_unwatch(mpd_connection_get_fd(idle));
		mpd_connection_free(idle);
	}
	idle = NULL;
	if (cmd)
		mpd_connection_free(cmd);
	cmd = NULL;
	app.mpd.connected = false;
	app.mpd.state = PS_UNKNOWN;
	app_notify(EV_STATUS);
	lv_timer_resume(retry);
}

static void try_connect(lv_timer_t *t)
{
	(void)t;
	idle = mpd_connection_new(MPD_SOCK, 0, CONNECT_MS);
	if (idle && mpd_connection_get_error(idle) == MPD_ERROR_SUCCESS)
		mpd_connection_set_timeout(idle, TIMEOUT_MS);
	if (!idle || mpd_connection_get_error(idle) != MPD_ERROR_SUCCESS || !mpdc() || !mpd_send_idle_mask(idle, IDLE_MASK)) {
		if (idle)
			mpd_connection_free(idle);
		idle = NULL;
		return;
	}
	loop_watch(mpd_connection_get_fd(idle), POLLIN, on_idle, NULL);
	lv_timer_pause(retry);
	app.mpd.song_id = -2;
	mpdc_refresh();
	app_notify(EV_QUEUE | EV_PLAYLISTS | EV_DB);
}

void mpdc_init(void)
{
	const char *link = disc_run_path("sdfile");
	const char *o = state_get("queue.origin");

	if (access(link, F_OK) && symlink(disc_music_root(), link))
		perror(link);
	snprintf(origin, sizeof(origin), "%s", o ? o : "");
	app.mpd.song_id = -2;
	retry = lv_timer_create(try_connect, 1000, NULL);
	try_connect(NULL);
}

void mpdc_toggle(void)
{
	struct mpd_connection *c = mpdc();

	if (!c)
		return;
	if (app.mpd.state == PS_PLAY)
		mpd_run_pause(c, true);
	else if (app.mpd.state == PS_PAUSE)
		mpd_run_pause(c, false);
	else
		mpd_run_play(c);
	mpdc_check("toggle");
}

void mpdc_next(void)
{
	if (mpdc())
		mpd_run_next(cmd);
	mpdc_check("next");
}

void mpdc_prev(void)
{
	if (mpdc())
		mpd_run_previous(cmd);
	mpdc_check("previous");
}

void mpdc_play_pos(int pos)
{
	if (mpdc())
		mpd_run_play_pos(cmd, pos);
	mpdc_check("play");
}

void mpdc_seek_ms(unsigned ms)
{
	if (mpdc())
		mpd_run_seek_current(cmd, ms / 1000.0f, false);
	mpdc_check("seek");
	app.mpd.elapsed_ms = ms;
	app.mpd.elapsed_at = mono_ms();
}

const char *mpdc_order(void)
{
	if (app.mpd.single)
		return app.mpd.repeat ? "single" : "once";
	if (app.mpd.random)
		return "random";
	return app.mpd.repeat ? "seq" : "noloop";
}

void mpdc_set_order(const char *o)
{
	struct mpd_connection *c = mpdc();

	if (!c)
		return;
	mpd_command_list_begin(c, false);
	mpd_send_repeat(c, !strcmp(o, "seq") || !strcmp(o, "random") || !strcmp(o, "single"));
	mpd_send_random(c, !strcmp(o, "random"));
	mpd_send_single(c, !strcmp(o, "single") || !strcmp(o, "once"));
	mpd_command_list_end(c);
	mpd_response_finish(c);
	mpdc_check("order");
}

char *mpdc_uri_for_path(const char *abs)
{
	const char *root = disc_music_root();
	size_t n = strlen(root);

	if (!strncmp(abs, root, n) && (abs[n] == '/' || !abs[n]))
		return strdup(abs[n] ? abs + n + 1 : "");
	return NULL;
}

char *mpdc_path_for_uri(const char *uri)
{
	const char *link = disc_run_path("sdfile");
	char buf[2048];

	if (!strncmp(uri, "file://", 7) || uri[0] == '/') {
		if (uri[0] != '/')
			uri += 7;
		size_t n = strlen(link);
		if (!strncmp(uri, link, n) && uri[n] == '/')
			snprintf(buf, sizeof(buf), "%s%s", disc_music_root(), uri + n);
		else
			snprintf(buf, sizeof(buf), "%s", uri);
		return strdup(buf);
	}
	if (strstr(uri, "://"))
		return NULL;
	snprintf(buf, sizeof(buf), "%s/%s", disc_music_root(), uri);
	return strdup(buf);
}

static int cmp_str(const void *a, const void *b)
{
	return strcmp(*(char *const *)a, *(char *const *)b);
}

static int db_songs_in(const char *reldir, char ***out)
{
	struct mpd_connection *c = mpdc();
	struct mpd_entity *e;
	char **v = NULL;
	int n = 0, cap = 0;

	*out = NULL;
	if (!c || !mpd_send_list_meta(c, reldir))
		return -1;
	while ((e = mpd_recv_entity(c))) {
		if (mpd_entity_get_type(e) == MPD_ENTITY_TYPE_SONG) {
			if (n == cap) {
				cap = cap ? cap * 2 : 64;
				v = realloc(v, cap * sizeof(char *));
			}
			v[n++] = strdup(mpd_song_get_uri(mpd_entity_get_song(e)));
		}
		mpd_entity_free(e);
	}
	if (!mpdc_check("lsinfo")) {
		for (int i = 0; i < n; i++)
			free(v[i]);
		free(v);
		return -1;
	}
	if (n > 1)
		qsort(v, n, sizeof(char *), cmp_str);
	*out = v;
	return n;
}

int mpdc_listall(const char *rel, char ***paths, bool **is_dir)
{
	struct mpd_connection *c = mpdc();
	struct mpd_pair *p;
	int n = 0, cap = 0;

	*paths = NULL;
	*is_dir = NULL;
	if (!c || !mpd_send_list_all(c, rel))
		return mpdc_check("listall"), -1;
	while ((p = mpd_recv_pair(c))) {
		bool d = !strcmp(p->name, "directory");
		if (d || !strcmp(p->name, "file")) {
			if (n == cap) {
				cap = cap ? cap * 2 : 256;
				*paths = realloc(*paths, cap * sizeof(char *));
				*is_dir = realloc(*is_dir, cap * sizeof(bool));
			}
			(*paths)[n] = strdup(p->value);
			(*is_dir)[n++] = d;
		}
		mpd_return_pair(c, p);
	}
	if (!mpdc_check("listall")) {
		for (int i = 0; i < n; i++)
			free((*paths)[i]);
		free(*paths);
		free(*is_dir);
		*paths = NULL;
		*is_dir = NULL;
		return -1;
	}
	return n;
}

bool mpdc_folder_scanned(const char *abs_dir)
{
	char *rel = mpdc_uri_for_path(abs_dir), **songs;
	int n;

	if (!rel)
		return false;
	n = db_songs_in(rel, &songs);
	free(rel);
	for (int i = 0; i < n; i++)
		free(songs[i]);
	free(songs);
	return n >= 0;
}

int mpdc_resolve(const char *dir, char *const *names, int n, char ***uris_out)
{
	char *rel = mpdc_uri_for_path(dir), **db, **uris, buf[2048];
	int ndb, missing = 0;

	uris = calloc(n + 1, sizeof(char *));
	ndb = rel ? db_songs_in(rel, &db) : -1;
	for (int i = 0; i < n; i++) {
		if (rel && rel[0])
			snprintf(buf, sizeof(buf), "%s/%s", rel, names[i]);
		else
			snprintf(buf, sizeof(buf), "%s", names[i]);
		const char *key = buf;
		if (ndb > 0 && bsearch(&key, db, ndb, sizeof(char *), cmp_str)) {
			uris[i] = strdup(buf);
		} else {
			missing++;
			char full[2200];
			if (rel)
				snprintf(full, sizeof(full), "file://%s/%s%s%s", disc_run_path("sdfile"), rel, rel[0] ? "/" : "", names[i]);
			else
				snprintf(full, sizeof(full), "file://%s/%s", dir, names[i]);
			uris[i] = strdup(full);
		}
	}
	for (int i = 0; i < ndb; i++)
		free(db[i]);
	if (ndb > 0)
		free(db);
	free(rel);
	*uris_out = uris;
	return missing;
}

static int recv_values(struct mpd_connection *c, const char *key, const char *what, char ***out)
{
	struct mpd_pair *p;
	char **v = NULL;
	int n = 0, cap = 0;

	while ((p = mpd_recv_pair_named(c, key))) {
		if (n == cap) {
			cap = cap ? cap * 2 : 16;
			v = realloc(v, cap * sizeof(char *));
		}
		v[n++] = strdup(p->value);
		mpd_return_pair(c, p);
	}
	if (!mpdc_check(what)) {
		for (int i = 0; i < n; i++)
			free(v[i]);
		free(v);
		*out = NULL;
		return -1;
	}
	*out = v;
	return n;
}

int mpdc_subdirs(const char *rel, char ***names)
{
	struct mpd_connection *c = app.mpd.connected ? mpdc() : NULL;
	int n;

	*names = NULL;
	if (!c || !mpd_send_command(c, "lsinfo", rel, NULL))
		return -1;
	n = recv_values(c, "directory", "lsinfo", names);
	for (int i = 0; i < n; i++) {
		const char *slash = strrchr((*names)[i], '/');
		if (slash)
			memmove((*names)[i], slash + 1, strlen(slash));
	}
	return n;
}

int mpdc_playlist_files(const char *uri, char ***uris)
{
	struct mpd_connection *c = app.mpd.connected ? mpdc() : NULL;

	*uris = NULL;
	if (!c || !mpd_send_command(c, "listplaylist", uri, NULL))
		return -1;
	return recv_values(c, "file", "listplaylist", uris);
}

int mpdc_dir_tracks(const char *rel, char ***names, char ***labels)
{
	struct mpd_connection *c = app.mpd.connected ? mpdc() : NULL;
	struct mpd_song *s;
	int n = 0, cap = 0;

	*names = *labels = NULL;
	if (!c || !mpd_send_list_meta(c, rel))
		return -1;
	while ((s = mpd_recv_song(c))) {
		const char *uri = mpd_song_get_uri(s), *slash = strrchr(uri, '/');
		const char *title = mpd_song_get_tag(s, MPD_TAG_TITLE, 0), *track = mpd_song_get_tag(s, MPD_TAG_TRACK, 0);
		char label[600];
		int nr = track ? atoi(track) : 0;

		if (nr > 0)
			snprintf(label, sizeof(label), "%02d. %s", nr, title ? title : "");
		else
			snprintf(label, sizeof(label), "%s", title ? title : slash ? slash + 1 : uri);
		if (n == cap) {
			cap = cap ? cap * 2 : 16;
			*names = realloc(*names, cap * sizeof(char *));
			*labels = realloc(*labels, cap * sizeof(char *));
		}
		(*names)[n] = strdup(slash ? slash + 1 : uri);
		(*labels)[n++] = strdup(label);
		mpd_song_free(s);
	}
	if (!mpdc_check("lsinfo")) {
		for (int i = 0; i < n; i++) {
			free((*names)[i]);
			free((*labels)[i]);
		}
		free(*names);
		free(*labels);
		*names = *labels = NULL;
		return -1;
	}
	return n;
}

void mpdc_update(const char *abs_dir)
{
	char *rel = mpdc_uri_for_path(abs_dir);

	if (rel && mpdc())
		mpd_run_update(cmd, rel[0] ? rel : NULL);
	mpdc_check("update");
	free(rel);
}

static int add_batch(struct mpd_connection *c, char *const *uris, int n, bool *ok)
{
	int added = 0, i = 0;

	while (i < n) {
		int m = n - i < BATCH ? n - i : BATCH, done = m;
		mpd_command_list_begin(c, false);
		for (int j = 0; j < m; j++)
			mpd_send_add(c, uris[i + j]);
		mpd_command_list_end(c);
		if (!mpd_response_finish(c)) {
			if (mpd_connection_get_error(c) != MPD_ERROR_SERVER) {
				mpdc_check("add");
				break;
			}
			done = (int)mpd_connection_get_server_error_location(c);
			if (done >= m)
				done = m - 1;
			mpdc_check("add");
		}
		for (int j = 0; j < done; j++)
			ok[i + j] = true;
		added += done;
		i += done < m ? done + 1 : m;
	}
	return added;
}

unsigned mpdc_set_origin(const char *o)
{
	struct mpd_connection *c = mpdc();
	struct mpd_status *s;

	snprintf(origin, sizeof(origin), "%s", o ? o : "");
	state_set("queue.origin", origin);
	if (c && (s = mpd_run_status(c))) {
		expected_queue_version = mpd_status_get_queue_version(s);
		mpd_status_free(s);
	}
	return expected_queue_version;
}

int mpdc_play_uris(char *const *uris, int n, int start, const char *o)
{
	struct mpd_connection *c = mpdc();
	bool *ok;
	int pos = 0;

	if (!c)
		return -1;
	ok = calloc(n ? n : 1, sizeof(bool));
	mpd_run_clear(c);
	mpdc_check("clear");
	add_batch(c, uris, n, ok);
	for (int i = 0; i < start && i < n; i++)
		pos += ok[i];
	free(ok);
	mpdc_set_origin(o);
	if (start < 0)
		mpd_run_play(c);
	else
		mpd_run_play_pos(c, pos);
	return mpdc_check("play") ? 0 : -1;
}

int mpdc_append_uris(char *const *uris, int n)
{
	struct mpd_connection *c = mpdc();
	bool *ok;
	int added;

	if (!c)
		return -1;
	ok = calloc(n ? n : 1, sizeof(bool));
	added = add_batch(c, uris, n, ok);
	free(ok);
	return added;
}

static bool playlist_write(const char *name, char *const *uris, int n, bool append)
{
	bool ok = m3u_write(disc_data_path("mpd/playlists"), name, uris, n, append ? M3U_APPEND : M3U_REPLACE);

	if (ok)
		app_notify(EV_PLAYLISTS);
	return ok;
}

static bool playlist_rewrite(const char *name, const struct items *it)
{
	char **uris = malloc((it->n ? it->n : 1) * sizeof(*uris));
	bool ok;

	if (!uris)
		return false;
	for (int i = 0; i < it->n; i++)
		uris[i] = it->v[i].uri;
	ok = playlist_write(name, uris, it->n, false);
	free(uris);
	return ok;
}

static bool queue_reorder(const struct items *it)
{
	struct mpd_connection *c = mpdc();

	if (!c)
		return false;
	for (int i = 0; i < it->n; i += BATCH) {
		mpd_command_list_begin(c, false);
		for (int j = i; j < it->n && j < i + BATCH; j++)
			mpd_send_move_id(c, it->v[j].id, j);
		mpd_command_list_end(c);
		if (!mpd_response_finish(c))
			return mpdc_check("moveid");
	}
	return true;
}

bool mpdc_sort_queue(const char *criteria)
{
	struct items q;
	char loaded[1100], o[1100];
	bool ok;

	if (mpdc_queue(&q) < 0)
		return false;
	items_sort(&q, criteria);
	snprintf(loaded, sizeof(loaded), "%s", app_loaded_playlist());
	snprintf(o, sizeof(o), "%s", origin);
	ok = queue_reorder(&q);
	if (ok && loaded[0])
		ok = playlist_rewrite(loaded, &q);
	mpdc_set_origin(o);
	items_free(&q);
	return ok;
}

bool mpdc_sort_playlist(const char *name, const char *criteria)
{
	struct items it;
	bool ok;

	if (!strcmp(name, app_loaded_playlist()))
		return mpdc_sort_queue(criteria);
	if (mpdc_playlist_songs(name, &it) < 0)
		return false;
	items_sort(&it, criteria);
	ok = playlist_rewrite(name, &it);
	items_free(&it);
	return ok;
}

const char *mpdc_queue_origin(void)
{
	return origin;
}

const char *app_loaded_playlist(void)
{
	return strncmp(origin, "playlist:", 9) ? "" : origin + 9;
}

static void remember_queue_name(const char *name)
{
	snprintf(origin, sizeof(origin), "playlist:%s", name);
	state_set("queue.origin", origin);
}

int mpdc_list_len(const char *playlist)
{
	struct mpd_connection *c;
	struct mpd_pair *p;
	char path[1200];
	int n = 0;

	if (!playlist)
		return mpdc_queue_len();
	snprintf(path, sizeof(path), "%s/%s.m3u", disc_data_path("mpd/playlists"), playlist);
	if ((n = m3u_count(path)) >= 0)
		return n;
	n = 0;
	if (!(c = mpdc()) || !mpd_send_playlistlength(c, playlist))
		return mpdc_check("playlistlength"), -1;
	if ((p = mpd_recv_pair_named(c, "songs"))) {
		n = atoi(p->value);
		mpd_return_pair(c, p);
	}
	mpd_response_finish(c);
	return mpdc_check("playlistlength") ? n : -1;
}

static bool range_into(const char *playlist, unsigned start, unsigned end, struct items *out)
{
	struct mpd_connection *c = mpdc();
	const char *what = playlist ? "listplaylistinfo" : "playlistinfo";
	struct mpd_song *s;

	if (!c || !(playlist ? mpd_send_list_playlist_range_meta(c, playlist, start, end) : mpd_send_list_queue_range_meta(c, start, end)))
		return mpdc_check(what);
	while ((s = mpd_recv_song(c))) {
		items_add(out, s);
		mpd_song_free(s);
	}
	return mpdc_check(what);
}

int mpdc_list_range(const char *playlist, unsigned start, unsigned end, struct items *out)
{
	memset(out, 0, sizeof(*out));
	if (!range_into(playlist, start, end, out)) {
		items_free(out);
		return -1;
	}
	return out->n;
}

static int list_all(const char *playlist, struct items *out)
{
	int n = mpdc_list_len(playlist);

	items_pooled(out);
	for (int i = 0; i < n; i += PAGE)
		if (!range_into(playlist, i, i + PAGE < n ? i + PAGE : n, out)) {
			items_free(out);
			return -1;
		}
	return n < 0 ? -1 : out->n;
}

int mpdc_queue(struct items *out)
{
	return list_all(NULL, out);
}

bool mpdc_queue_delete(int pos)
{
	return mpdc() && mpd_run_delete(cmd, pos) ? true : mpdc_check("delete");
}

bool mpdc_queue_delete_range(int start, int end)
{
	return mpdc() && mpd_run_delete_range(cmd, start, end) ? true : mpdc_check("delete");
}

bool mpdc_queue_move(int from, int to)
{
	return mpdc() && mpd_run_move(cmd, from, to) ? true : mpdc_check("move");
}

bool mpdc_queue_clear(void)
{
	bool r = mpdc() && mpd_run_clear(cmd) ? true : mpdc_check("clear");
	mpdc_set_origin("");
	return r;
}

static int pl_rank(const char *name, char **order, int n)
{
	for (int i = 0; i < n; i++)
		if (!strcmp(order[i], name))
			return i;
	return n;
}

static char **pl_order;
static int pl_order_n;

static int cmp_pl(const void *a, const void *b)
{
	const char *x = *(char *const *)a, *y = *(char *const *)b;
	int rx = pl_rank(x, pl_order, pl_order_n), ry = pl_rank(y, pl_order, pl_order_n);

	if (rx != ry)
		return rx < ry ? -1 : 1;
	return nat_cmp(x, y);
}

static int split_tabs(const char *s, char ***out)
{
	char **v = NULL, *dup = strdup(s ? s : ""), *save = NULL, *tok;
	int n = 0;

	for (tok = strtok_r(dup, "\t", &save); tok; tok = strtok_r(NULL, "\t", &save)) {
		v = realloc(v, (n + 1) * sizeof(char *));
		v[n++] = strdup(tok);
	}
	free(dup);
	*out = v;
	return n;
}

int mpdc_playlists(char ***names)
{
	struct mpd_connection *c = mpdc();
	struct mpd_playlist *p;
	char **v = NULL;
	int n = 0;

	*names = NULL;
	if (!c || !mpd_send_list_playlists(c))
		return mpdc_check("listplaylists"), -1;
	while ((p = mpd_recv_playlist(c))) {
		v = realloc(v, (n + 1) * sizeof(char *));
		v[n++] = strdup(mpd_playlist_get_path(p));
		mpd_playlist_free(p);
	}
	if (!mpdc_check("listplaylists"))
		return -1;
	pl_order_n = split_tabs(state_get("pl.order"), &pl_order);
	if (n > 1)
		qsort(v, n, sizeof(char *), cmp_pl);
	for (int i = 0; i < pl_order_n; i++)
		free(pl_order[i]);
	free(pl_order);
	pl_order = NULL;
	*names = v;
	return n;
}

void mpdc_playlist_order_set(char **names, int n)
{
	size_t len = 1;
	char *s;

	for (int i = 0; i < n; i++)
		len += strlen(names[i]) + 1;
	s = calloc(1, len);
	for (int i = 0; i < n; i++) {
		strcat(s, names[i]);
		if (i + 1 < n)
			strcat(s, "\t");
	}
	state_set("pl.order", s);
	free(s);
}

int mpdc_playlist_songs(const char *name, struct items *out)
{
	return list_all(name, out);
}

int mpdc_playlist_append(const char *name, char *const *uris, int n)
{
	if (!playlist_write(name, uris, n, true))
		return -1;
	if (!strcmp(name, app_loaded_playlist()))
		mpdc_append_uris(uris, n);
	return n;
}

int mpdc_playlist_create(const char *name, char *const *uris, int n)
{
	return playlist_write(name, uris, n, false) ? n : -1;
}

bool mpdc_playlist_rename(const char *from, const char *to)
{
	bool r = mpdc() && mpd_run_rename(cmd, from, to) ? true : mpdc_check("rename");
	if (r && !strcmp(app_loaded_playlist(), from))
		remember_queue_name(to);
	return r;
}

bool mpdc_playlist_delete(const char *name)
{
	return mpdc() && mpd_run_rm(cmd, name) ? true : mpdc_check("rm");
}

bool mpdc_playlist_remove(const char *name, int pos)
{
	bool r = mpdc() && mpd_run_playlist_delete(cmd, name, pos) ? true : mpdc_check("playlistdelete");
	if (r && !strcmp(name, app_loaded_playlist()))
		mpdc_queue_delete(pos);
	return r;
}

bool mpdc_playlist_move(const char *name, int from, int to)
{
	bool r = mpdc() && mpd_run_playlist_move(cmd, name, from, to) ? true : mpdc_check("playlistmove");
	if (r && !strcmp(name, app_loaded_playlist()))
		mpdc_queue_move(from, to);
	return r;
}

bool mpdc_playlist_play(const char *name, int pos)
{
	struct mpd_connection *c = mpdc();
	char key[300], buf[1100];
	const char *mode;
	bool ok;

	if (!c)
		return false;
	mpd_run_clear(c);
	mpd_connection_set_timeout(c, LOAD_TIMEOUT_MS);
	ok = mpd_run_load(c, name);
	mpd_connection_set_timeout(c, TIMEOUT_MS);
	if (!ok)
		return mpdc_check("load");
	snprintf(buf, sizeof(buf), "playlist:%s", name);
	mpdc_set_origin(buf);
	snprintf(key, sizeof(key), "pl.mode.%s", name);
	mode = state_get(key);
	if (mode && *mode)
		mpdc_set_order(mode);
	mpd_run_play_pos(c, pos < 0 ? 0 : pos);
	return mpdc_check("play");
}

bool mpdc_playlist_save_queue(const char *name)
{
	struct mpd_connection *c = mpdc();

	if (!c)
		return false;
	if (mpd_run_save_queue(c, name, MPD_QUEUE_SAVE_MODE_CREATE))
		return true;
	if (mpd_connection_get_server_error(c) != MPD_SERVER_ERROR_EXIST)
		return mpdc_check("save");
	mpdc_check("save");
	return (c = mpdc()) && mpd_run_save_queue(c, name, MPD_QUEUE_SAVE_MODE_REPLACE) ? true : mpdc_check("save");
}

void mpdc_playlist_name_for(char *out, size_t len, const char *rel)
{
	char base[512];
	char **names;
	size_t o = 0;
	int n, suffix = 1;

	for (const char *p = rel; *p && o + 4 < sizeof(base); p++) {
		if (*p == '/') {
			memcpy(base + o, "∕", 3);
			o += 3;
		} else {
			base[o++] = *p;
		}
	}
	base[o] = 0;
	if (!base[0])
		snprintf(base, sizeof(base), "SD card");
	n = mpdc_playlists(&names);
	snprintf(out, len, "%s", base);
	for (bool clash = true; clash; suffix++) {
		clash = false;
		for (int i = 0; i < n; i++)
			if (!strcmp(names[i], out))
				clash = true;
		if (clash)
			snprintf(out, len, "%s (%d)", base, suffix + 1);
	}
	for (int i = 0; i < n; i++)
		free(names[i]);
	free(names);
}

void names_free(struct names *nm)
{
	for (int i = 0; i < nm->n; i++) {
		free(nm->v[i]);
		free(nm->key[i]);
	}
	free(nm->v);
	free(nm->key);
	memset(nm, 0, sizeof(*nm));
}

static const struct names *sort_names;

static int cmp_name_key(const void *a, const void *b)
{
	int x = *(const int *)a, y = *(const int *)b, c = strcmp(sort_names->v[x], sort_names->v[y]);
	return c ? c : nat_cmp(sort_names->key[x], sort_names->key[y]);
}

static int cmp_key(const void *a, const void *b)
{
	int x = *(const int *)a, y = *(const int *)b, c = nat_cmp(sort_names->key[x], sort_names->key[y]);
	return c ? c : nat_cmp(sort_names->v[x], sort_names->v[y]);
}

static void names_order(struct names *nm)
{
	int *idx = malloc((nm->n + 1) * sizeof(int)), k = 0;
	char **v = malloc((nm->n + 1) * sizeof(char *)), **key = malloc((nm->n + 1) * sizeof(char *));

	for (int i = 0; i < nm->n; i++)
		idx[i] = i;
	sort_names = nm;
	qsort(idx, nm->n, sizeof(int), cmp_name_key);
	for (int i = 0; i < nm->n; i++) {
		if (k && !strcmp(nm->v[idx[i]], nm->v[idx[k - 1]])) {
			free(nm->v[idx[i]]);
			free(nm->key[idx[i]]);
			continue;
		}
		idx[k++] = idx[i];
	}
	qsort(idx, k, sizeof(int), cmp_key);
	for (int i = 0; i < k; i++) {
		v[i] = nm->v[idx[i]];
		key[i] = nm->key[idx[i]];
	}
	free(nm->v);
	free(nm->key);
	free(idx);
	nm->v = v;
	nm->key = key;
	nm->n = k;
}

int mpdc_list_tag(enum mpd_tag_type tag, enum mpd_tag_type sort_tag, const char *expr, struct names *out)
{
	struct mpd_connection *c = mpdc();
	struct mpd_pair *p;
	const char *name = mpd_tag_name(tag);
	char key[512] = "";
	int cap = 0;

	memset(out, 0, sizeof(*out));
	if (!c || !mpd_search_db_tags(c, tag))
		return mpdc_check("list"), -1;
	if (expr)
		mpd_search_add_expression(c, expr);
	if (sort_tag != MPD_TAG_UNKNOWN)
		mpd_search_add_group_tag(c, sort_tag);
	if (!mpd_search_commit(c))
		return mpdc_check("list"), -1;
	while ((p = mpd_recv_pair(c))) {
		if (strcasecmp(p->name, name)) {
			snprintf(key, sizeof(key), "%s", p->value);
		} else if (p->value[0]) {
			if (out->n == cap) {
				cap = cap ? cap * 2 : 64;
				out->v = realloc(out->v, cap * sizeof(char *));
				out->key = realloc(out->key, cap * sizeof(char *));
			}
			out->v[out->n] = strdup(p->value);
			out->key[out->n++] = strdup(key[0] ? key : p->value);
		}
		mpd_return_pair(c, p);
	}
	if (!mpdc_check("list")) {
		names_free(out);
		return -1;
	}
	if (out->n)
		names_order(out);
	return out->n;
}

void albums_free(struct albums *a)
{
	for (int i = 0; i < a->n; i++) {
		free(a->v[i].name);
		free(a->v[i].artist);
	}
	free(a->v);
	memset(a, 0, sizeof(*a));
}

static int cmp_album_id(const void *a, const void *b)
{
	const struct album *x = a, *y = b;
	int c = strcmp(x->name, y->name);
	return c ? c : strcmp(x->artist, y->artist);
}

static bool list_albums(struct mpd_connection *c, const char *expr, struct albums *out)
{
	struct mpd_pair *p;
	char artist[512] = "";
	int year = 0;

	if (!mpd_search_db_tags(c, MPD_TAG_ALBUM))
		return false;
	if (expr)
		mpd_search_add_expression(c, expr);
	mpd_search_add_group_tag(c, MPD_TAG_DATE);
	mpd_search_add_group_tag(c, MPD_TAG_ALBUM_ARTIST);
	if (!mpd_search_commit(c))
		return false;
	while ((p = mpd_recv_pair(c))) {
		if (!strcasecmp(p->name, "AlbumArtist")) {
			snprintf(artist, sizeof(artist), "%s", p->value);
		} else if (!strcasecmp(p->name, "Date")) {
			year = year_of(p->value);
		} else if (!strcasecmp(p->name, "Album") && p->value[0]) {
			if (out->n == out->cap) {
				out->cap = out->cap ? out->cap * 2 : 64;
				out->v = realloc(out->v, out->cap * sizeof(*out->v));
			}
			out->v[out->n++] = (struct album){ strdup(p->value), strdup(artist), year };
		}
		mpd_return_pair(c, p);
	}
	return mpd_connection_get_error(c) == MPD_ERROR_SUCCESS;
}

int mpdc_albums(const char *const *exprs, int n_exprs, struct albums *out)
{
	struct mpd_connection *c = mpdc();
	int k = 0;

	memset(out, 0, sizeof(*out));
	for (int i = 0; i < n_exprs; i++)
		if (!c || !list_albums(c, exprs[i], out)) {
			mpdc_check("list");
			albums_free(out);
			return -1;
		}
	if (out->n > 1)
		qsort(out->v, out->n, sizeof(*out->v), cmp_album_id);
	for (int i = 0; i < out->n; i++) {
		struct album *a = &out->v[i];
		if (k && !cmp_album_id(a, &out->v[k - 1])) {
			struct album *keep = &out->v[k - 1];
			if (a->year && (!keep->year || a->year < keep->year))
				keep->year = a->year;
			free(a->name);
			free(a->artist);
			continue;
		}
		out->v[k++] = *a;
	}
	out->n = k;
	return k;
}

const char *item_album_artist(const struct item *it)
{
	return it->albumartist[0] ? it->albumartist : it->artist;
}

static int uri_cmp(const struct item *x, const struct item *y)
{
	int c = nat_cmp(x->uri, y->uri);
	return c ? c : strcmp(x->uri, y->uri);
}

static int cmp_album_order(const void *a, const void *b)
{
	const struct item *x = a, *y = b;
	int c = nat_cmp(item_album_artist(x), item_album_artist(y));

	if (c)
		return c;
	if (x->year != y->year)
		return x->year < y->year ? -1 : 1;
	if ((c = nat_cmp(x->album, y->album)))
		return c;
	if (x->disc != y->disc)
		return x->disc < y->disc ? -1 : 1;
	if (x->track != y->track)
		return x->track < y->track ? -1 : 1;
	return uri_cmp(x, y);
}

static int cmp_title_order(const void *a, const void *b)
{
	const struct item *x = a, *y = b;
	int c = nat_cmp(label_of(x), label_of(y));

	if (c || (c = nat_cmp(x->artist, y->artist)) || (c = nat_cmp(x->album, y->album)))
		return c;
	return uri_cmp(x, y);
}

static bool fetch(struct mpd_connection *c, const char *expr, unsigned window, struct items *out)
{
	struct mpd_song *s;
	unsigned start = 0;

	for (;;) {
		unsigned end = window ? window : start + PAGE, got = 0;
		if (!mpd_search_db_songs(c, true))
			return false;
		mpd_search_add_expression(c, expr);
		mpd_search_add_window(c, start, end);
		if (!mpd_search_commit(c))
			return false;
		while ((s = mpd_recv_song(c))) {
			items_add(out, s);
			mpd_song_free(s);
			got++;
		}
		if (mpd_connection_get_error(c) != MPD_ERROR_SUCCESS)
			return false;
		if (window || got < end - start)
			return true;
		start = end;
	}
}

static int songs_of(const char *const *exprs, int n_exprs, unsigned window, struct items *out,
		    int (*cmp)(const void *, const void *))
{
	struct mpd_connection *c = mpdc();
	int k = 0;

	items_pooled(out);
	for (int i = 0; i < n_exprs; i++)
		if (!c || !fetch(c, exprs[i], window, out)) {
			mpdc_check("find");
			items_free(out);
			return -1;
		}
	if (out->n > 1)
		qsort(out->v, out->n, sizeof(struct item), cmp);
	for (int i = 0; i < out->n; i++) {
		if (k && !strcmp(out->v[i].uri, out->v[k - 1].uri)) {
			item_free(out, &out->v[i]);
			continue;
		}
		out->v[k++] = out->v[i];
	}
	out->n = k;
	return k;
}

int mpdc_songs(const char *expr, unsigned window, struct items *out)
{
	return songs_of(&expr, 1, window, out, cmp_album_order);
}

int mpdc_songs_any(const char *const *exprs, int n_exprs, struct items *out)
{
	return songs_of(exprs, n_exprs, 0, out, cmp_album_order);
}

static void item_from_db(struct items *it, struct item *x, const struct mpddb_song *s)
{
	x->uri = item_str(it, s->uri);
	x->title = s->title ? item_str(it, s->title) : NULL;
	x->artist = item_shared(it, s->artist);
	x->album = item_shared(it, s->album);
	x->albumartist = item_shared(it, s->albumartist);
	x->year = s->date ? year_of(s->date) : 0;
	x->dur_ms = s->dur_ms;
	x->added = s->added;
	x->id = 0;
	x->disc = s->disc ? atoi(s->disc) : 0;
	x->track = s->track ? atoi(s->track) : 0;
}

static void item_swap(struct item *a, struct item *b)
{
	struct item t = *a;

	*a = *b;
	*b = t;
}

static void heap_up(struct item *v, int i)
{
	for (; i && v[(i - 1) / 2].added > v[i].added; i = (i - 1) / 2)
		item_swap(&v[(i - 1) / 2], &v[i]);
}

static void heap_down(struct item *v, int n, int i)
{
	for (;;) {
		int m = i, l = 2 * i + 1, r = l + 1;
		if (l < n && v[l].added < v[m].added)
			m = l;
		if (r < n && v[r].added < v[m].added)
			m = r;
		if (m == i)
			return;
		item_swap(&v[m], &v[i]);
		i = m;
	}
}

struct scan {
	struct items *out;
	bool (*keep)(const struct mpddb_song *s);
	int newest;
};

static void scan_song(void *ctx, const struct mpddb_song *s)
{
	struct scan *sc = ctx;
	struct items *it = sc->out;

	if (sc->keep && !sc->keep(s))
		return;
	if (!sc->newest || it->n < sc->newest) {
		item_from_db(it, items_grow(it), s);
		if (sc->newest)
			heap_up(it->v, it->n - 1);
	} else if (s->added > it->v[0].added) {
		item_free(it, &it->v[0]);
		item_from_db(it, &it->v[0], s);
		heap_down(it->v, it->n, 0);
	}
}

static int scan_db(bool (*keep)(const struct mpddb_song *), int newest, struct items *out)
{
	struct scan sc = { out, keep, newest };
	FILE *f = fopen(disc_data_path("mpd/database"), "r");
	int n = -1;

	if (newest)
		memset(out, 0, sizeof(*out));
	else
		items_pooled(out);
	if (f) {
		n = mpddb_read(f, scan_song, &sc);
		fclose(f);
	}
	if (n < 0) {
		items_free(out);
		return -1;
	}
	return out->n;
}

int mpdc_db_songs(bool (*keep)(const struct mpddb_song *s), struct items *out)
{
	int n = scan_db(keep, 0, out);

	if (n > 1)
		qsort(out->v, n, sizeof(struct item), cmp_album_order);
	return n;
}

static int cmp_added_desc(const void *a, const void *b)
{
	const struct item *x = a, *y = b;

	if (x->added != y->added)
		return x->added > y->added ? -1 : 1;
	return uri_cmp(x, y);
}

int mpdc_recent_songs(int newest, struct items *out)
{
	int n = scan_db(NULL, newest, out);

	if (n < 0)
		n = mpdc_songs("(added-since \"1\")", newest, out);
	if (n > 1)
		qsort(out->v, n, sizeof(struct item), cmp_added_desc);
	return n;
}

int mpdc_all_songs(struct items *out)
{
	int n = scan_db(NULL, 0, out);

	if (n < 0)
		return songs_of((const char *const[]){ "(base \"\")" }, 1, 0, out, cmp_title_order);
	if (n > 1)
		qsort(out->v, n, sizeof(struct item), cmp_title_order);
	return n;
}

int mpdc_queue_len(void)
{
	struct mpd_connection *c = mpdc();
	struct mpd_status *s;
	int n;

	if (!c || !(s = mpd_run_status(c)))
		return mpdc_check("status"), -1;
	n = (int)mpd_status_get_queue_length(s);
	mpd_status_free(s);
	return n;
}

static void add_all(void)
{
	if (mpdc() && !mpd_run_add(cmd, ""))
		mpdc_check("add");
}

int mpdc_append_all(void)
{
	int before = mpdc_queue_len(), after;

	if (before < 0)
		return -1;
	add_all();
	after = mpdc_queue_len();
	return after < 0 ? -1 : after - before;
}

int mpdc_play_all(const char *o)
{
	int n;

	if (!mpdc_queue_clear())
		return -1;
	add_all();
	if ((n = mpdc_queue_len()) <= 0)
		return n;
	mpdc_set_origin(o);
	if (!mpdc() || !mpd_run_play(cmd))
		return mpdc_check("play"), -1;
	return n;
}

bool mpdc_stats(unsigned *songs, unsigned *albums, unsigned *artists, unsigned long *db_update, unsigned long *play_time)
{
	struct mpd_connection *c = mpdc();
	struct mpd_stats *s;

	if (!c || !(s = mpd_run_stats(c)))
		return mpdc_check("stats");
	*songs = mpd_stats_get_number_of_songs(s);
	*albums = mpd_stats_get_number_of_albums(s);
	*artists = mpd_stats_get_number_of_artists(s);
	*db_update = mpd_stats_get_db_update_time(s);
	*play_time = mpd_stats_get_db_play_time(s);
	mpd_stats_free(s);
	return true;
}
