/*
 * config.c - host config / INI path helpers (skeleton).
 *
 * No config.h -- callers declare externs as needed.
 */
#include <Windows.h>
#include <string.h>

#define WINDOW_SECTION_NAME "WINDOW"
#define CONSOLE_SECTION_NAME "CONSOLE"
#define GOZ_SECTION_NAME "GOZ"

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
static int does_ini_exist(const char *fname)
{
	int result=0;
	const char *fname=get_ini_file();
	if(fname && fname[0]){

	}
	return result;
}

int get_console_pos_ini(int *x, int *y, int *w, int *h)
{

}
int save_console_pos_ini(int x, int y, int w, int h)
{

}
int get_win_pos_ini(int *x, int *y, int *w, int *h)
{

}
int save_win_pos_ini(int x, int y, int w, int h)
{

}

