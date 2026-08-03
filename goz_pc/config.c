/*
 * config.c - host config / INI path helpers (skeleton).
 *
 * No config.h -- callers declare externs as needed.
 */
#include <Windows.h>
#include <stdlib.h>
#include <string.h>

#define WINDOW_SECTION_NAME "WINDOW"
#define CONSOLE_SECTION_NAME "CONSOLE"
#define GOZ_SECTION_NAME "GOZ"

typedef enum {
	INI_TYPE_INT = 0,
	INI_TYPE_STRING
} INI_TYPE;

typedef struct {
	const char *section;
	const char *key;
	INI_TYPE type;
	void *ptr; /* int* or char* (caller buffer for STRING) */
	int str_max; /* STRING only: bytes at ptr including NUL */
} INI_ENTRY;

/*
 * get_ini_file - path of "<exe_dir>\<exe_stem>.ini" for this process.
 * Built once from GetModuleFileName(NULL); later calls return the same
 * static MAX_PATH buffer. Returns "" on failure.
 */
const char *get_ini_file(void)
{
	static char s_ini[MAX_PATH];
	static int s_ready = 0;
	char *dot;
	char *slash;
	DWORD n;

	if(s_ready)
		return s_ini;

	s_ini[0] = 0;
	n = GetModuleFileNameA(NULL, s_ini, MAX_PATH);
	if(n == 0 || n >= MAX_PATH) {
		s_ini[0] = 0;
		s_ready = 1;
		return s_ini;
	}

	/* Prefer last '.' after the final path separator (strip ".exe"). */
	slash = strrchr(s_ini, '\\');
	if(!slash)
		slash = strrchr(s_ini, '/');
	dot = strrchr(s_ini, '.');
	if(dot && (!slash || dot > slash))
		*dot = 0;

	/* Append ".ini" if it fits. */
	if(strlen(s_ini) + 4 < MAX_PATH)
		strcat(s_ini, ".ini");
	else
		s_ini[0] = 0;

	s_ready = 1;
	return s_ini;
}
/* 1 if get_ini_file() path exists as a normal file. */
static int does_ini_exist(void)
{
	const char *fname;
	DWORD attr;

	fname = get_ini_file();
	if(!fname || !fname[0])
		return 0;
	attr = GetFileAttributesA(fname);
	if(attr == INVALID_FILE_ATTRIBUTES)
		return 0;
	if((attr & FILE_ATTRIBUTE_DIRECTORY) != 0)
		return 0;
	return 1;
}

/*
 * read_ini_entries - load keys from fname into entry ptrs.
 * Returns 1 if any key was present and written; skips NULL ptr entries.
 */
static int read_ini_entries(const char *fname, INI_ENTRY *ents, int nent)
{
	char buf[256];
	int i;
	int got = 0;

	if(!fname || !fname[0] || !ents || nent <= 0)
		return 0;

	for(i = 0; i < nent; i++) {
		INI_ENTRY *e = &ents[i];
		DWORD n;

		if(!e->ptr || !e->section || !e->key)
			continue;
		n = GetPrivateProfileStringA(e->section, e->key, "",
			buf, (DWORD)sizeof(buf), fname);
		if(n == 0)
			continue;
		if(e->type == INI_TYPE_INT) {
			*(int *)e->ptr = atoi(buf);
			got = 1;
		} else if(e->type == INI_TYPE_STRING) {
			if(e->str_max > 0) {
				strncpy((char *)e->ptr, buf, (size_t)(e->str_max - 1));
				((char *)e->ptr)[e->str_max - 1] = 0;
				got = 1;
			}
		}
	}
	return got;
}

/*
 * write_ini_entries - store entry ptrs into fname section/keys.
 * Creates/updates the ini via WritePrivateProfileStringA.
 * Returns 1 if any key was written successfully; skips NULL ptrs.
 */
static int write_ini_entries(const char *fname, INI_ENTRY *ents, int nent)
{
	char buf[256];
	int i;
	int got = 0;

	if(!fname || !fname[0] || !ents || nent <= 0)
		return 0;

	for(i = 0; i < nent; i++) {
		INI_ENTRY *e = &ents[i];
		const char *val;

		if(!e->ptr || !e->section || !e->key)
			continue;
		if(e->type == INI_TYPE_INT) {
			wsprintfA(buf, "%d", *(int *)e->ptr);
			val = buf;
		} else if(e->type == INI_TYPE_STRING) {
			val = (const char *)e->ptr;
		} else {
			continue;
		}
		if(WritePrivateProfileStringA(e->section, e->key, val, fname))
			got = 1;
	}
	return got;
}

/*
 * get_console_pos_ini - read CONSOLE x/y/w/h from the exe .ini.
 * Returns 1 if at least one key was present and written through its
 * pointer; 0 if no ini, or none of the keys exist. NULL pointers skipped.
 */
int get_console_pos_ini(int *x, int *y, int *w, int *h)
{
	INI_ENTRY ents[4] = {
		{ CONSOLE_SECTION_NAME, "x", INI_TYPE_INT, x, 0 },
		{ CONSOLE_SECTION_NAME, "y", INI_TYPE_INT, y, 0 },
		{ CONSOLE_SECTION_NAME, "w", INI_TYPE_INT, w, 0 },
		{ CONSOLE_SECTION_NAME, "h", INI_TYPE_INT, h, 0 }
	};

	if(!does_ini_exist())
		return 0;
	return read_ini_entries(get_ini_file(), ents, 4);
}

/*
 * save_console_pos_ini - write CONSOLE x/y/w/h to the exe .ini.
 * Creates the file if needed. Returns 1 if any key write succeeded.
 */
int save_console_pos_ini(int x, int y, int w, int h)
{
	const char *fname;
	INI_ENTRY ents[4] = {
		{ CONSOLE_SECTION_NAME, "x", INI_TYPE_INT, &x, 0 },
		{ CONSOLE_SECTION_NAME, "y", INI_TYPE_INT, &y, 0 },
		{ CONSOLE_SECTION_NAME, "w", INI_TYPE_INT, &w, 0 },
		{ CONSOLE_SECTION_NAME, "h", INI_TYPE_INT, &h, 0 }
	};

	fname = get_ini_file();
	if(!fname || !fname[0])
		return 0;
	return write_ini_entries(fname, ents, 4);
}
/*
 * get_win_pos_ini - read WINDOW x/y/w/h from the exe .ini.
 * Same return rules as get_console_pos_ini.
 */
int get_win_pos_ini(int *x, int *y, int *w, int *h)
{
	INI_ENTRY ents[4] = {
		{ WINDOW_SECTION_NAME, "x", INI_TYPE_INT, x, 0 },
		{ WINDOW_SECTION_NAME, "y", INI_TYPE_INT, y, 0 },
		{ WINDOW_SECTION_NAME, "w", INI_TYPE_INT, w, 0 },
		{ WINDOW_SECTION_NAME, "h", INI_TYPE_INT, h, 0 }
	};

	if(!does_ini_exist())
		return 0;
	return read_ini_entries(get_ini_file(), ents, 4);
}

/*
 * save_win_pos_ini - write WINDOW x/y/w/h to the exe .ini.
 * Creates the file if needed. Returns 1 if any key write succeeded.
 */
int save_win_pos_ini(int x, int y, int w, int h)
{
	const char *fname;
	INI_ENTRY ents[4] = {
		{ WINDOW_SECTION_NAME, "x", INI_TYPE_INT, &x, 0 },
		{ WINDOW_SECTION_NAME, "y", INI_TYPE_INT, &y, 0 },
		{ WINDOW_SECTION_NAME, "w", INI_TYPE_INT, &w, 0 },
		{ WINDOW_SECTION_NAME, "h", INI_TYPE_INT, &h, 0 }
	};

	fname = get_ini_file();
	if(!fname || !fname[0])
		return 0;
	return write_ini_entries(fname, ents, 4);
}

