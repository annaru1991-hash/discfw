#pragma once
#include <stdbool.h>
#include <stddef.h>

#define M3U_MAX 65536

struct m3u_index;
struct strpool;

struct m3u_index *m3u_index_new(void);
void m3u_index_add(struct m3u_index *ix, const char *uri);
struct m3u_index *m3u_index_load(const char *db_path);
int m3u_index_size(const struct m3u_index *ix);
void m3u_index_free(struct m3u_index *ix);

struct m3u_result {
	char **uris;
	int n, missing, cap;
	struct strpool *pool;
};

struct m3u_where {
	const char *root, *sdfile, *dir;
};

int m3u_resolve_text(struct m3u_index *ix, const struct m3u_where *w, const char *text, struct m3u_result *out);
int m3u_import(struct m3u_index *ix, const char *root, const char *sdfile, const char *path, struct m3u_result *out);
bool m3u_result_add(struct m3u_result *r, const char *s);
void m3u_result_free(struct m3u_result *r);

bool m3u_is_playlist(const char *name);
void m3u_name(char *out, size_t len, const char *file);

enum m3u_mode { M3U_CREATE, M3U_REPLACE, M3U_APPEND };

bool m3u_write(const char *dir, const char *name, char *const *uris, int n, enum m3u_mode mode);
int m3u_read_entries(const char *path, struct m3u_result *out);
int m3u_count(const char *path);
int m3u_merge_new(char *const *have, int n_have, char *const *add, int n_add, const char *sdfile, struct m3u_result *out);
