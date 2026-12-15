#include "check.h"
#include <disc/m3u.h>

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *const library[] = {
	"Alpha Band/First Light/01 Dawn.flac",
	"Alpha Band/First Light/02 Morning Road.flac",
	"Beta Duo/Twin Peaks/02 Right.ogg",
	"D\xc3\xa9lta \xc3\x9cnicode/\xd0\x81\xd0\xbb\xd0\xba\xd0\xb0/01 \xd0\xa1\xd0\xbd\xd0\xb5\xd0\xb3.m4a",
	"Rock/A/CD1/01 Intro.flac",
	"Rock/B/CD1/01 Intro.flac",
	"Pop/Solo/Unique Song.mp3",
	"Mix/Track.opus",
	"Cue Artist/Cue Album/album.flac",
	"Cue Artist/Cue Album/album.cue/track0001",
	"Lib/X/Album One/Song A.flac",
	"Lib/Y/Album Two/01.flac",
	"Other/Y/Album Two/01.flac",
	"\xd0\xa0\xd1\x83\xd1\x81\xd1\x81\xd0\xba\xd0\xb0\xd1\x8f \xd0\xbc\xd1\x83\xd0\xb7\xd1\x8b\xd0\xba\xd0\xb0/\xd0\x9f\xd0\xb5\xd1\x81\xd0\xbd\xd1\x8f \xd0\xbf\xd1\x80\xd0\xbe \xd0\xb7\xd0\xb8\xd0\xbc\xd1\x83.mp3",
	"Arena/2023 Tour/CD2/05. Solomon.mp3",
	"Twins/Album/S\xc3\xa5ng.mp3",
};

static char root[256], sdfile[] = "/run/sdfile";

static struct m3u_index *make_index(void)
{
	struct m3u_index *ix = m3u_index_new();

	for (size_t i = 0; i < sizeof(library) / sizeof(*library); i++)
		m3u_index_add(ix, library[i]);
	return ix;
}

static void write_file(const char *path, const void *data, size_t n)
{
	FILE *f = fopen(path, "wb");

	fwrite(data, 1, n, f);
	fclose(f);
}

static int resolve(struct m3u_index *ix, const char *dir, const char *text, struct m3u_result *r)
{
	struct m3u_where w = { root, sdfile, dir };

	return m3u_resolve_text(ix, &w, text, r);
}

static const char *one(struct m3u_index *ix, const char *line)
{
	static char out[512];
	struct m3u_result r;

	resolve(ix, "Playlists", line, &r);
	snprintf(out, sizeof(out), "%s", r.n == 1 ? r.uris[0] : r.missing ? "(missing)" : "(none)");
	m3u_result_free(&r);
	return out;
}

static void test_paths(struct m3u_index *ix)
{
	char line[512];

	CHECK(!strcmp(one(ix, "../Alpha Band/First Light/01 Dawn.flac\r"), library[0]));
	CHECK(!strcmp(one(ix, "  ../Alpha Band/./First Light//01 Dawn.flac  "), library[0]));
	CHECK(!strcmp(one(ix, "C:\\Users\\me\\Music\\Beta Duo\\Twin Peaks\\02 Right.ogg"), library[2]));
	CHECK(!strcmp(one(ix, "file:///C:/Users/me/Music/Beta%20Duo/Twin%20Peaks/02%20Right.ogg"), library[2]));
	CHECK(!strcmp(one(ix, "file://localhost/Users/me/Music/De%CC%81lta%20%C3%9Cnicode/%D0%81%D0%BB%D0%BA%D0%B0/"
			      "01%20%D0%A1%D0%BD%D0%B5%D0%B3.m4a"),
		      library[3]));
	CHECK(!strcmp(one(ix, "/pc/\xd0\x81\xd0\x9b\xd0\x9a\xd0\x90/01 \xd0\xa1\xd0\x9d\xd0\x95\xd0\x93.M4A"), library[3]));
	CHECK(!strcmp(one(ix, "/pc/Pop/Solo/Uni\xcc\x81que Song.mp3"), library[6]));
	CHECK(!strcmp(one(ix, "/home/me/Music/Rock/B/CD1/01 Intro.flac"), library[5]));
	CHECK(!strcmp(one(ix, "/home/me/Music/Rock/A/CD1/01 Intro.flac"), library[4]));
	CHECK(!strcmp(one(ix, "/other/x/CD1/01 Intro.flac"), "(missing)"));
	CHECK(!strcmp(one(ix, "/x/01 Intro.flac"), "(missing)"));
	CHECK(!strcmp(one(ix, "http://example.com/stream.mp3"), "(missing)"));
	CHECK(!strcmp(one(ix, "/storage/emulated/0/Music/Pop/Solo/Unique Song.mp3"), library[6]));
	CHECK(!strcmp(one(ix, "Unique Song.mp3"), library[6]));
	CHECK(!strcmp(one(ix, "UNIQUE SONG.MP3"), library[6]));
	CHECK(!strcmp(one(ix, "D:\\Music\\Mix\\Track.flac"), library[7]));
	CHECK(!strcmp(one(ix, "/Volumes/SD/Cue Artist/Cue Album/album.flac"), library[8]));
	CHECK(!strcmp(one(ix, "\\\\nas\\music\\Alpha Band\\First Light\\02 Morning Road.flac"), library[1]));
	CHECK(!strcmp(one(ix, "../../../Pop/Solo/Unique Song.mp3"), library[6]));
	CHECK(!strcmp(one(ix, "alpha band/first light/01 DAWN.FLAC"), library[0]));
	CHECK(!strcmp(one(ix, "/nowhere/Missing Song.flac"), "(missing)"));
	CHECK(!strcmp(one(ix, "/run/sdfile/Beta Duo/Twin Peaks/02 Right.ogg"), library[2]));
	snprintf(line, sizeof(line), "%s/Alpha Band/First Light/02 Morning Road.flac", root);
	CHECK(!strcmp(one(ix, line), library[1]));
	CHECK(!strcmp(one(ix, "../Unscanned/new.flac"), "/run/sdfile/Unscanned/new.flac"));
	CHECK(!strcmp(one(ix, "../unscanned/missing.flac"), "(missing)"));
	CHECK(!strcmp(one(ix, "#EXTM3U"), "(none)"));
	CHECK(!strcmp(one(ix, "   "), "(none)"));
}

static void test_learning(struct m3u_index *ix)
{
	struct m3u_result r;

	resolve(ix, "Playlists", "/pc/Music/Y/Album Two/01.flac\n", &r);
	CHECK(r.n == 0 && r.missing == 1);
	m3u_result_free(&r);
	resolve(ix, "Playlists",
		"#EXTM3U\r\n#EXTINF:120,A - Song A\r\n/pc/Music/X/Album One/Song A.flac\r\n"
		"#EXTINF:120,B - 01\r\n/pc/Music/Y/Album Two/01.flac\r\n\r\n",
		&r);
	CHECK(r.n == 2 && r.missing == 0);
	CHECK(r.n == 2 && !strcmp(r.uris[0], "Lib/X/Album One/Song A.flac"));
	CHECK(r.n == 2 && !strcmp(r.uris[1], "Lib/Y/Album Two/01.flac"));
	m3u_result_free(&r);
}

static void test_mapped(struct m3u_index *ix)
{
	struct m3u_result r;

	resolve(ix, "Playlists",
		"/pc/Music/Arena/2019 Live/CD2/05. Solomon.mp3\n"
		"/pc/Music/Pop/Solo/Unique Song.mp3\n"
		"/pc/Music/Twins/Album/Sang.mp3\n"
		"/pc/Music/Pop/Other Album/Unique Song.mp3\n"
		"/pc/Music/Mix/Track.flac\n",
		&r);
	CHECK(r.n == 3 && r.missing == 2);
	CHECK(r.n == 3 && !strcmp(r.uris[0], library[6]));
	CHECK(r.n == 3 && !strcmp(r.uris[1], "/run/sdfile/Twins/Album/Sang.mp3"));
	CHECK(r.n == 3 && !strcmp(r.uris[2], library[7]));
	m3u_result_free(&r);
	CHECK(!strcmp(one(ix, "../Twins/Album/Sang.mp3"), "/run/sdfile/Twins/Album/Sang.mp3"));
	CHECK(!strcmp(one(ix, "/x/Track.flac"), "(missing)"));
}

static size_t to_cp1251(const char *s, char *out)
{
	const unsigned char *p = (const unsigned char *)s;
	size_t o = 0;

	while (*p) {
		if (*p < 0x80) {
			out[o++] = *p++;
			continue;
		}
		unsigned cp = (p[0] & 0x1f) << 6 | (p[1] & 0x3f);
		p += 2;
		out[o++] = (char)(cp - 0x410 + 0xc0);
	}
	return o;
}

static void test_files(struct m3u_index *ix)
{
	char path[512], buf[1024], dir[300];
	struct m3u_result r;
	size_t n;

	n = to_cp1251("\xd0\xa0\xd1\x83\xd1\x81\xd1\x81\xd0\xba\xd0\xb0\xd1\x8f \xd0\xbc\xd1\x83\xd0\xb7\xd1\x8b\xd0\xba\xd0\xb0\\"
		      "\xd0\x9f\xd0\xb5\xd1\x81\xd0\xbd\xd1\x8f \xd0\xbf\xd1\x80\xd0\xbe \xd0\xb7\xd0\xb8\xd0\xbc\xd1\x83.mp3\r\n",
		      buf);
	snprintf(path, sizeof(path), "%s/winter.m3u", root);
	write_file(path, buf, n);
	CHECK(m3u_import(ix, root, sdfile, path, &r) == 1);
	CHECK(r.n == 1 && !strcmp(r.uris[0], library[13]));
	m3u_result_free(&r);

	static const char utf16[] = "\xff\xfe.\0.\0/\0P\0o\0p\0/\0S\0o\0l\0o\0/\0U\0n\0i\0q\0u\0e\0 \0S\0o\0n\0g\0.\0m\0p\0003\0\r\0\n\0";
	snprintf(path, sizeof(path), "%s/Playlists/u16.m3u", root);
	write_file(path, utf16, sizeof(utf16) - 1);
	CHECK(m3u_import(ix, root, sdfile, path, &r) == 1);
	CHECK(r.n == 1 && !strcmp(r.uris[0], library[6]));
	m3u_result_free(&r);

	static const char bom8[] = "\xef\xbb\xbf../Alpha Band/First Light/01 Dawn.flac\n../Unscanned/new.flac";
	snprintf(path, sizeof(path), "%s/Playlists/bom.m3u8", root);
	write_file(path, bom8, sizeof(bom8) - 1);
	CHECK(m3u_import(ix, root, sdfile, path, &r) == 2);
	CHECK(r.n == 2 && !strcmp(r.uris[0], library[0]) && !strcmp(r.uris[1], "/run/sdfile/Unscanned/new.flac"));
	m3u_result_free(&r);

	snprintf(dir, sizeof(dir), "%s/elsewhere.m3u", "/tmp/not-on-card");
	CHECK(m3u_import(ix, root, sdfile, dir, &r) == -1);
}

static void test_write(void)
{
	char dir[300], path[400];
	char *a[] = { "A/1.flac", "file:///run/sdfile/U/2.flac" }, *b[] = { "B/3.flac" };
	struct m3u_result v;
	int n;

	snprintf(dir, sizeof(dir), "%s/pl", root);
	mkdir(dir, 0755);
	snprintf(path, sizeof(path), "%s/Road Trip.m3u", dir);
	CHECK(m3u_write(dir, "Road Trip", a, 2, M3U_CREATE));
	CHECK(!m3u_write(dir, "Road Trip", b, 1, M3U_CREATE));
	n = m3u_read_entries(path, &v);
	CHECK(n == 2 && !strcmp(v.uris[0], "A/1.flac") && !strcmp(v.uris[1], "/run/sdfile/U/2.flac"));
	m3u_result_free(&v);
	CHECK(m3u_write(dir, "Road Trip", b, 1, M3U_APPEND));
	n = m3u_read_entries(path, &v);
	CHECK(n == 3 && !strcmp(v.uris[2], "B/3.flac"));
	m3u_result_free(&v);
	CHECK(m3u_write(dir, "Road Trip", b, 1, M3U_REPLACE));
	n = m3u_read_entries(path, &v);
	CHECK(n == 1 && !strcmp(v.uris[0], "B/3.flac"));
	m3u_result_free(&v);
	CHECK(m3u_read_entries("/nonexistent/x.m3u", &v) == -1 && !v.n && !v.uris);
	snprintf(path, sizeof(path), "%s/count.m3u", dir);
	write_file(path, "#EXTM3U\nA/1.flac\n\n\r\nB/2.flac\r\n#x\nC/3.flac", 41);
	CHECK(m3u_count(path) == 3);
	CHECK(m3u_count("/nonexistent/x.m3u") == -1);
	snprintf(path, sizeof(path), "%s/Road Trip.m3u.new", dir);
	CHECK(access(path, F_OK));
	CHECK(!m3u_write(dir, "a/b", b, 1, M3U_CREATE));
	CHECK(!m3u_write(dir, "", b, 1, M3U_CREATE));
}

static void test_merge(void)
{
	char *have[] = { "A/1.flac", "/run/sdfile/U/2.flac" };
	char *add[] = { "U/2.flac", "B/3.flac", "B/3.flac", "A/1.flac", "C/4.flac", "file:///run/sdfile/C/4.flac" };
	struct m3u_result v;
	int n = m3u_merge_new(have, 2, add, 6, sdfile, &v);

	CHECK(n == 2 && !strcmp(v.uris[0], "B/3.flac") && !strcmp(v.uris[1], "C/4.flac"));
	m3u_result_free(&v);
	CHECK(m3u_merge_new(have, 2, have, 2, sdfile, &v) == 0);
	m3u_result_free(&v);
}

static void test_names(void)
{
	char out[64];

	CHECK(m3u_is_playlist("x.M3U") && m3u_is_playlist("x.m3u8") && !m3u_is_playlist("x.m3u.txt"));
	m3u_name(out, sizeof(out), "/media/sd/Playlists/Road Trip.m3u8");
	CHECK(!strcmp(out, "Road Trip"));
	m3u_name(out, sizeof(out), "Mix.2024.m3u");
	CHECK(!strcmp(out, "Mix.2024"));
}

int main(void)
{
	char path[400];
	struct m3u_index *ix;

	snprintf(root, sizeof(root), "/tmp/test_m3u.XXXXXX");
	if (!mkdtemp(root))
		return 1;
	snprintf(path, sizeof(path), "%s/Unscanned", root);
	mkdir(path, 0755);
	snprintf(path, sizeof(path), "%s/Playlists", root);
	mkdir(path, 0755);
	snprintf(path, sizeof(path), "%s/Unscanned/new.flac", root);
	write_file(path, "x", 1);
	snprintf(path, sizeof(path), "%s/Twins", root);
	mkdir(path, 0755);
	snprintf(path, sizeof(path), "%s/Twins/Album", root);
	mkdir(path, 0755);
	snprintf(path, sizeof(path), "%s/Twins/Album/Sang.mp3", root);
	write_file(path, "x", 1);

	ix = make_index();
	CHECK(m3u_index_size(ix) == (int)(sizeof(library) / sizeof(*library)) - 1);
	test_paths(ix);
	test_learning(ix);
	test_mapped(ix);
	test_files(ix);
	m3u_index_free(ix);
	test_write();
	test_merge();
	test_names();

	snprintf(path, sizeof(path), "rm -rf '%s'", root);
	if (system(path))
		return 1;
	CHECK_DONE();
}
