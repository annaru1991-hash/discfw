#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct dentry {
	char *name, *label;
	bool dir, cue;
	uint32_t letter;
};

struct dirlist {
	char *path;
	struct dentry *v, *lists;
	int n, ndirs, nlists;
	bool ok;
	unsigned age;
};

const struct dirlist *fsdir_get(const char *path);
void fsdir_invalidate(void);
bool fsdir_is_audio(const char *name);
int fsdir_collect(const char *dir, bool recursive, char ***uris_out, int *missing);
void fsdir_free_strv(char **v, int n);
bool fsdir_next_music(const char *dir, bool wrap, char *out, size_t len);
const char *fsdir_split(const char *path, char *dir, size_t len);
