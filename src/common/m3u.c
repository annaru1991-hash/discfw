#include <disc/charset.h>
#include <disc/m3u.h>
#include <disc/mpddb.h>
#include <disc/strpool.h>
#include <disc/text.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define PATH_LEN 4096
#define FOLD_LEN 512
#define MAX_COMPS 64
#define FILE_MAX (16 << 20)
#define LEGACY_MAX (4 << 20)
#define WRITE_BUF (64 << 10)
#define STRONG 3
#define LEARN_TRIES 200

struct key {
	uint32_t h;
	int i;
};

struct m3u_index {
	struct strpool *pool;
	char **uri;
	int n, cap;
	struct key *by_name, *by_stem;
	bool sorted;
};

static uint32_t fnv(const char *s)
{
	uint32_t h = 2166136261u;

	while (*s)
		h = (h ^ (unsigned char)*s++) * 16777619u;
	return h;
}

static void fold_n(char *out, size_t len, const char *s, size_t n)
{
	char tmp[FOLD_LEN];
	size_t i;

	if (n >= sizeof(tmp))
		n = sizeof(tmp) - 1;
	memcpy(tmp, s, n);
	tmp[n] = 0;
	if (fold_key(out, len, tmp))
		return;
	for (i = 0; i < n && i + 1 < len; i++)
		out[i] = tmp[i] >= 'A' && tmp[i] <= 'Z' ? tmp[i] + 32 : tmp[i];
	out[i] = 0;
}

static size_t stem_len(const char *s, size_t n)
{
	for (size_t i = n; i > 1; i--)
		if (s[i - 1] == '.')
			return n - i >= 1 && n - i <= 5 ? i - 1 : n;
	return n;
}

static const char *base_of(const char *p)
{
	const char *s = strrchr(p, '/');
	return s ? s + 1 : p;
}

static const char *comp_end(const char *s)
{
	while (*s && *s != '/')
		s++;
	return s;
}

struct m3u_index *m3u_index_new(void)
{
	struct m3u_index *ix = calloc(1, sizeof(*ix));

	if (ix && !(ix->pool = strpool_new())) {
		free(ix);
		return NULL;
	}
	return ix;
}

static bool cue_track(const char *uri)
{
	const char *last = strrchr(uri, '/'), *prev;

	if (!last)
		return false;
	for (prev = last; prev > uri && prev[-1] != '/'; prev--)
		;
	return last - prev > 4 && !strncasecmp(last - 4, ".cue", 4);
}

void m3u_index_add(struct m3u_index *ix, const char *uri)
{
	if (cue_track(uri))
		return;
	if (ix->n == ix->cap) {
		int cap = ix->cap ? ix->cap * 2 : 1024;
		char **v = realloc(ix->uri, cap * sizeof(char *));
		if (!v)
			return;
		ix->uri = v;
		ix->cap = cap;
	}
	ix->uri[ix->n++] = strpool_add(ix->pool, uri);
	ix->sorted = false;
}

static void add_song(void *ctx, const struct mpddb_song *s)
{
	m3u_index_add(ctx, s->uri);
}

struct m3u_index *m3u_index_load(const char *db_path)
{
	struct m3u_index *ix = m3u_index_new();
	FILE *f = fopen(db_path, "r");

	if (f) {
		if (ix)
			mpddb_read(f, add_song, ix);
		fclose(f);
	}
	return ix;
}

int m3u_index_size(const struct m3u_index *ix)
{
	return ix->n;
}

void m3u_index_free(struct m3u_index *ix)
{
	if (!ix)
		return;
	strpool_free(ix->pool);
	free(ix->uri);
	free(ix->by_name);
	free(ix->by_stem);
	free(ix);
}

static int cmp_key(const void *a, const void *b)
{
	const struct key *x = a, *y = b;

	if (x->h != y->h)
		return x->h < y->h ? -1 : 1;
	return x->i - y->i;
}

static void index_sort(struct m3u_index *ix)
{
	char f[FOLD_LEN];

	if (ix->sorted)
		return;
	free(ix->by_name);
	free(ix->by_stem);
	ix->by_name = malloc((ix->n + 1) * sizeof(struct key));
	ix->by_stem = malloc((ix->n + 1) * sizeof(struct key));
	if (!ix->by_name || !ix->by_stem) {
		ix->n = 0;
		return;
	}
	for (int i = 0; i < ix->n; i++) {
		const char *b = base_of(ix->uri[i]);
		size_t n = strlen(b);
		fold_n(f, sizeof(f), b, n);
		ix->by_name[i] = (struct key){ fnv(f), i };
		fold_n(f, sizeof(f), b, stem_len(b, n));
		ix->by_stem[i] = (struct key){ fnv(f), i };
	}
	qsort(ix->by_name, ix->n, sizeof(struct key), cmp_key);
	qsort(ix->by_stem, ix->n, sizeof(struct key), cmp_key);
	ix->sorted = true;
}

static int range(const struct key *v, int n, uint32_t h, int *lo)
{
	int a = 0, b = n;

	while (a < b) {
		int m = (a + b) / 2;
		if (v[m].h < h)
			a = m + 1;
		else
			b = m;
	}
	*lo = a;
	while (b < n && v[b].h == h)
		b++;
	return b - a;
}

static int hex(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

static void pct_decode(char *s)
{
	char *o = s;

	for (; *s; s++) {
		if (*s == '%' && hex(s[1]) >= 0 && hex(s[2]) >= 0) {
			*o++ = (char)(hex(s[1]) << 4 | hex(s[2]));
			s += 2;
		} else {
			*o++ = *s;
		}
	}
	*o = 0;
}

static bool is_alpha(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static bool is_url(const char *s)
{
	const char *p = s;

	if (!is_alpha(*p))
		return false;
	while (is_alpha(*p) || (*p >= '0' && *p <= '9') || *p == '+' || *p == '-' || *p == '.')
		p++;
	return p - s >= 2 && !strncmp(p, "://", 3);
}

static bool collapse(const char *base, const char *p, char *out, size_t len)
{
	char buf[PATH_LEN * 2], *save = NULL, *tok;
	const char *stack[256];
	int depth = 0;
	bool above = false;
	size_t o = 0;

	snprintf(buf, sizeof(buf), "%s/%s", base ? base : "", p);
	for (tok = strtok_r(buf, "/", &save); tok; tok = strtok_r(NULL, "/", &save)) {
		if (!strcmp(tok, "."))
			continue;
		if (!strcmp(tok, "..")) {
			if (depth)
				depth--;
			else
				above = true;
		} else if (depth < 256) {
			stack[depth++] = tok;
		}
	}
	out[0] = 0;
	for (int i = 0; i < depth && o < len; i++)
		o += snprintf(out + o, len - o, "%s%s", i ? "/" : "", stack[i]);
	return !above;
}

static const char *under(const char *path, const char *prefix)
{
	size_t n;

	if (!prefix || !prefix[0])
		return NULL;
	while (*prefix == '/')
		prefix++;
	n = strlen(prefix);
	while (n && prefix[n - 1] == '/')
		n--;
	if (n && !strncmp(path, prefix, n) && path[n] == '/')
		return path + n + 1;
	return NULL;
}

struct ent {
	char path[PATH_LEN];
	bool card;
};

static bool normalize(const struct m3u_where *w, const char *line, struct ent *e)
{
	char buf[PATH_LEN], abs_path[PATH_LEN], *p = buf;
	const char *rel;
	bool abs;

	snprintf(buf, sizeof(buf), "%s", line);
	if (!strncasecmp(p, "file:", 5)) {
		p += 5;
		if (p[0] == '/' && p[1] == '/') {
			p = strchr(p + 2, '/');
			if (!p)
				return false;
		}
		pct_decode(p);
		if (p[0] == '/' && is_alpha(p[1]) && p[2] == ':')
			p++;
	} else if (is_url(p)) {
		return false;
	}
	for (char *q = p; *q; q++)
		if (*q == '\\')
			*q = '/';
	abs = p[0] == '/';
	if (is_alpha(p[0]) && p[1] == ':') {
		p += 2;
		abs = true;
	}
	if (!abs && w->dir) {
		e->card = collapse(w->dir, p, e->path, sizeof(e->path));
		return e->path[0] != 0;
	}
	collapse(NULL, p, abs_path, sizeof(abs_path));
	if ((rel = under(abs_path, w->root)) || (rel = under(abs_path, w->sdfile))) {
		snprintf(e->path, sizeof(e->path), "%s", rel);
		e->card = true;
	} else {
		snprintf(e->path, sizeof(e->path), "%s", abs_path);
		e->card = false;
	}
	return e->path[0] != 0;
}

struct ctx {
	struct m3u_index *ix;
	const struct m3u_where *w;
	struct ent e;
	char fold[MAX_COMPS][FOLD_LEN], stem[FOLD_LEN];
	int ncomp;
	char fprefix[PATH_LEN], cprefix[PATH_LEN];
	bool learned;
};

static void split_entry(struct ctx *c)
{
	const char *s = c->e.path, *starts[MAX_COMPS];
	size_t lens[MAX_COMPS];
	int n = 0;

	for (;;) {
		const char *end = comp_end(s);
		if (n == MAX_COMPS) {
			memmove(starts, starts + 1, (MAX_COMPS - 1) * sizeof(*starts));
			memmove(lens, lens + 1, (MAX_COMPS - 1) * sizeof(*lens));
			n--;
		}
		starts[n] = s;
		lens[n++] = end - s;
		if (!*end)
			break;
		s = end + 1;
	}
	for (int i = 0; i < n; i++)
		fold_n(c->fold[i], FOLD_LEN, starts[i], lens[i]);
	fold_n(c->stem, FOLD_LEN, starts[n - 1], stem_len(starts[n - 1], lens[n - 1]));
	c->ncomp = n;
}

static int score(const struct ctx *c, const char *uri, bool stem)
{
	const char *end = uri + strlen(uri);
	char f[FOLD_LEN];
	int k = 0;

	while (k < c->ncomp) {
		const char *start = end;
		size_t n;
		while (start > uri && start[-1] != '/')
			start--;
		n = end - start;
		if (!k && stem)
			n = stem_len(start, n);
		fold_n(f, sizeof(f), start, n);
		if (strcmp(f, !k && stem ? c->stem : c->fold[c->ncomp - 1 - k]))
			break;
		k++;
		if (start == uri)
			break;
		end = start - 1;
	}
	return k;
}

static bool path_eq_fold(const char *a, const char *b, bool stem)
{
	char fa[FOLD_LEN], fb[FOLD_LEN];

	for (;;) {
		const char *ea = comp_end(a), *eb = comp_end(b);
		size_t na = ea - a, nb = eb - b;
		if (stem && !*ea && !*eb) {
			na = stem_len(a, na);
			nb = stem_len(b, nb);
		}
		fold_n(fa, sizeof(fa), a, na);
		fold_n(fb, sizeof(fb), b, nb);
		if (strcmp(fa, fb))
			return false;
		if (!*ea || !*eb)
			return !*ea && !*eb;
		a = ea + 1;
		b = eb + 1;
	}
}

static void prefix_of(const char *path, int keep_from_end, char *out, size_t len)
{
	const char *p = path + strlen(path);
	int k = 0;

	while (p > path) {
		if (p[-1] == '/' && ++k == keep_from_end)
			break;
		p--;
	}
	if (p == path) {
		out[0] = 0;
		return;
	}
	snprintf(out, len, "%.*s", (int)(p - path), path);
}

static void learn(struct ctx *c, const char *uri, int k)
{
	prefix_of(c->e.path, k, c->fprefix, sizeof(c->fprefix));
	prefix_of(uri, k, c->cprefix, sizeof(c->cprefix));
	c->learned = true;
}

enum match { EXACT, NOCASE, FOLD };

static const char *in_index(const struct ctx *c, const char *path, enum match how, bool stem)
{
	const struct key *keys = stem ? c->ix->by_stem : c->ix->by_name;
	int lo, n = range(keys, c->ix->n, fnv(stem ? c->stem : c->fold[c->ncomp - 1]), &lo);

	for (int i = lo; i < lo + n; i++) {
		const char *uri = c->ix->uri[keys[i].i];
		if (how == EXACT ? !strcmp(uri, path) : how == NOCASE ? !strcasecmp(uri, path) : path_eq_fold(uri, path, stem))
			return uri;
	}
	return NULL;
}

static char *at_card(const struct ctx *c, const char *rel)
{
	char full[PATH_LEN * 2];
	const char *hit;
	struct stat st;

	if ((hit = in_index(c, rel, EXACT, false)))
		return strdup(hit);
	snprintf(full, sizeof(full), "%s/%s", c->w->root, rel);
	if (c->w->sdfile && !stat(full, &st) && S_ISREG(st.st_mode)) {
		if ((hit = in_index(c, rel, NOCASE, false)))
			return strdup(hit);
		snprintf(full, sizeof(full), "%s/%s", c->w->sdfile, rel);
		return strdup(full);
	}
	if ((hit = in_index(c, rel, FOLD, false)) || (hit = in_index(c, rel, FOLD, true)))
		return strdup(hit);
	return NULL;
}

static const char *suffix_match(struct ctx *c, bool stem, int min, bool may_learn)
{
	const struct key *keys = stem ? c->ix->by_stem : c->ix->by_name;
	int lo, n, best = 0, nbest = 0, nseen = 0;
	const char *pick = NULL;

	n = range(keys, c->ix->n, fnv(stem ? c->stem : c->fold[c->ncomp - 1]), &lo);
	for (int i = lo; i < lo + n; i++) {
		const char *uri = c->ix->uri[keys[i].i];
		int s = score(c, uri, stem);
		if (!s)
			continue;
		nseen++;
		if (s > best) {
			best = s;
			nbest = 1;
			pick = uri;
		} else if (s == best) {
			nbest++;
		}
	}
	if (nbest != 1 || best < min || (best < 2 && (stem || nseen != 1)))
		return NULL;
	if (may_learn && best >= STRONG)
		learn(c, pick, best);
	return pick;
}

static char *resolve(struct ctx *c)
{
	char guess[PATH_LEN * 2], *r;
	const char *hit;
	bool mapped = !c->e.card && c->learned && !strncmp(c->e.path, c->fprefix, strlen(c->fprefix));
	int min = mapped ? STRONG : 0;

	split_entry(c);
	if (c->e.card && (r = at_card(c, c->e.path)))
		return r;
	if (mapped) {
		snprintf(guess, sizeof(guess), "%s%s", c->cprefix, c->e.path + strlen(c->fprefix));
		if ((r = at_card(c, guess)))
			return r;
	}
	if ((hit = suffix_match(c, false, min, !c->e.card && !mapped)) || (hit = suffix_match(c, true, min, false)))
		return strdup(hit);
	return NULL;
}

static const char *next_line(const char *p, char *line, size_t len)
{
	while (*p) {
		const char *nl = strchr(p, '\n'), *s = p;
		size_t n = nl ? (size_t)(nl - p) : strlen(p);

		p = s + n + (nl ? 1 : 0);
		while (n && (*s == ' ' || *s == '\t')) {
			s++;
			n--;
		}
		while (n && (s[n - 1] == '\r' || s[n - 1] == ' ' || s[n - 1] == '\t'))
			n--;
		if (n && s[0] != '#') {
			snprintf(line, len, "%.*s", (int)(n < len ? n : len - 1), s);
			return p;
		}
	}
	return NULL;
}

static void learn_first(struct ctx *c, const char *text)
{
	char line[PATH_LEN];
	int tries = 0;

	for (const char *p = text; !c->learned && tries < LEARN_TRIES && (p = next_line(p, line, sizeof(line)));) {
		if (!normalize(c->w, line, &c->e) || c->e.card)
			continue;
		tries++;
		split_entry(c);
		suffix_match(c, false, STRONG, true);
	}
}

bool m3u_result_add(struct m3u_result *r, const char *s)
{
	char *p;

	if (r->n == r->cap) {
		int nc = r->cap ? r->cap * 2 : 64;
		char **v = realloc(r->uris, nc * sizeof(char *));
		if (!v)
			return false;
		r->uris = v;
		r->cap = nc;
	}
	if ((!r->pool && !(r->pool = strpool_new())) || !(p = strpool_add(r->pool, s)))
		return false;
	r->uris[r->n++] = p;
	return true;
}

int m3u_resolve_text(struct m3u_index *ix, const struct m3u_where *w, const char *text, struct m3u_result *out)
{
	struct ctx *c = calloc(1, sizeof(*c));
	char line[PATH_LEN], *s;

	memset(out, 0, sizeof(*out));
	if (!c)
		return -1;
	index_sort(ix);
	c->ix = ix;
	c->w = w;
	learn_first(c, text);
	for (const char *p = text; out->n < M3U_MAX && (p = next_line(p, line, sizeof(line)));) {
		s = normalize(w, line, &c->e) ? resolve(c) : NULL;
		if (!s || !m3u_result_add(out, s))
			out->missing++;
		free(s);
	}
	free(c);
	return out->n;
}

static char *read_file(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	char *buf = NULL;
	long n;

	if (!f)
		return NULL;
	if (!fseek(f, 0, SEEK_END) && (n = ftell(f)) >= 0 && n <= FILE_MAX && !fseek(f, 0, SEEK_SET) &&
	    (buf = malloc(n + 1))) {
		if (fread(buf, 1, n, f) != (size_t)n) {
			free(buf);
			buf = NULL;
		} else {
			buf[n] = 0;
			*len = n;
		}
	}
	fclose(f);
	return buf;
}

static char *decode(char *buf, size_t n, bool utf8)
{
	size_t skip = 0;
	int cs = cs_bom(buf, n, &skip);
	char *out;

	if ((cs == CS_UTF8 || cs == CS_NONE) && utf8_valid(buf + skip, n - skip, false)) {
		memmove(buf, buf + skip, n - skip + 1);
		return buf;
	}
	if (n > LEGACY_MAX) {
		free(buf);
		return NULL;
	}
	out = cs_decode(buf, n, utf8 ? CS_UTF8 : CS_NONE, FAM_NONE, NULL);
	free(buf);
	return out;
}

int m3u_import(struct m3u_index *ix, const char *root, const char *sdfile, const char *path, struct m3u_result *out)
{
	char dir[PATH_LEN];
	const char *rel = NULL, *slash;
	struct m3u_where w = { root, sdfile, NULL };
	size_t n = 0, rn = strlen(root);
	char *text = read_file(path, &n);
	int r;

	memset(out, 0, sizeof(*out));
	if (!text || !(text = decode(text, n, has_suffix_ci(path, ".m3u8"))))
		return -1;
	if (!strncmp(path, root, rn) && path[rn] == '/')
		rel = path + rn + 1;
	if (rel) {
		slash = strrchr(rel, '/');
		snprintf(dir, sizeof(dir), "%.*s", slash ? (int)(slash - rel) : 0, rel);
		w.dir = dir;
	}
	r = m3u_resolve_text(ix, &w, text, out);
	free(text);
	return r;
}

void m3u_result_free(struct m3u_result *r)
{
	if (r->pool)
		strpool_free(r->pool);
	free(r->uris);
	memset(r, 0, sizeof(*r));
}

bool m3u_is_playlist(const char *name)
{
	return has_suffix_ci(name, ".m3u") || has_suffix_ci(name, ".m3u8");
}

void m3u_name(char *out, size_t len, const char *file)
{
	const char *b = base_of(file), *dot = strrchr(b, '.');

	snprintf(out, len, "%.*s", dot && dot > b ? (int)(dot - b) : (int)strlen(b), b);
}

static bool write_all(FILE *f, char *const *uris, int n)
{
	bool ok = true;

	for (int i = 0; i < n && ok; i++)
		ok = fprintf(f, "%s\n", strncmp(uris[i], "file://", 7) ? uris[i] : uris[i] + 7) >= 0;
	return ok;
}

bool m3u_write(const char *dir, const char *name, char *const *uris, int n, enum m3u_mode mode)
{
	char path[PATH_LEN], tmp[PATH_LEN + 8], *buf;
	bool append = mode == M3U_APPEND, ok;
	FILE *f;

	if (!name[0] || strpbrk(name, "/\r\n"))
		return false;
	snprintf(path, sizeof(path), "%s/%s.m3u", dir, name);
	snprintf(tmp, sizeof(tmp), "%s.new", path);
	if (!(f = fopen(append ? path : tmp, append ? "a" : "w")))
		return false;
	if ((buf = malloc(WRITE_BUF)))
		setvbuf(f, buf, _IOFBF, WRITE_BUF);
	ok = write_all(f, uris, n);
	if (fflush(f) || fsync(fileno(f)))
		ok = false;
	if (fclose(f))
		ok = false;
	free(buf);
	if (append)
		return ok;
	if (ok && mode == M3U_CREATE)
		ok = !link(tmp, path);
	else if (ok)
		ok = !rename(tmp, path);
	if (mode == M3U_CREATE || !ok)
		unlink(tmp);
	return ok;
}

int m3u_read_entries(const char *path, struct m3u_result *out)
{
	FILE *f = fopen(path, "r");
	char line[PATH_LEN];

	memset(out, 0, sizeof(*out));
	if (!f)
		return -1;
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\r\n")] = 0;
		if (line[0] && line[0] != '#' && !m3u_result_add(out, line))
			out->missing++;
	}
	fclose(f);
	return out->n;
}

int m3u_count(const char *path)
{
	FILE *f = fopen(path, "r");
	char line[PATH_LEN];
	bool start = true;
	int n = 0;

	if (!f)
		return -1;
	while (n < M3U_MAX && fgets(line, sizeof(line), f)) {
		size_t len = strlen(line);
		n += start && line[0] != '\n' && line[0] != '\r' && line[0] != '#';
		start = len && line[len - 1] == '\n';
	}
	fclose(f);
	return n;
}

static const char *entry_key(const char *s, const char *sdfile)
{
	const char *rel;

	if (!strncmp(s, "file://", 7))
		s += 7;
	if (sdfile && (rel = under(s[0] == '/' ? s + 1 : s, sdfile)) && s[0] == '/')
		return rel;
	return s;
}

static int cmp_str(const void *a, const void *b)
{
	return strcmp(*(const char *const *)a, *(const char *const *)b);
}

struct pos_key {
	const char *k;
	int i;
};

static int cmp_pos_key(const void *a, const void *b)
{
	const struct pos_key *x = a, *y = b;
	int r = strcmp(x->k, y->k);

	return r ? r : x->i - y->i;
}

int m3u_merge_new(char *const *have, int n_have, char *const *add, int n_add, const char *sdfile, struct m3u_result *out)
{
	const char **keys = malloc((n_have + 1) * sizeof(char *));
	struct pos_key *pk = malloc((n_add + 1) * sizeof(*pk));
	bool *keep = calloc(n_add + 1, sizeof(bool));

	memset(out, 0, sizeof(*out));
	if (!keys || !pk || !keep) {
		free(keys);
		free(pk);
		free(keep);
		return -1;
	}
	for (int i = 0; i < n_have; i++)
		keys[i] = entry_key(have[i], sdfile);
	qsort(keys, n_have, sizeof(char *), cmp_str);
	for (int i = 0; i < n_add; i++)
		pk[i] = (struct pos_key){ entry_key(add[i], sdfile), i };
	qsort(pk, n_add, sizeof(*pk), cmp_pos_key);
	for (int i = 0; i < n_add; i++)
		if ((!i || strcmp(pk[i].k, pk[i - 1].k)) && !bsearch(&pk[i].k, keys, n_have, sizeof(char *), cmp_str))
			keep[pk[i].i] = true;
	for (int i = 0; i < n_add; i++)
		if (keep[i] && !m3u_result_add(out, add[i]))
			out->missing++;
	free(keys);
	free(pk);
	free(keep);
	return out->n;
}
