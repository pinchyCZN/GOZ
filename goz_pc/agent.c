/*
 * OURS. The port agent's pipe, mailbox, arguments and replies; see
 * agent.h. A C transcription of Gearlynx_src/.../goz_agent/goz_agent.cpp,
 * which is C++ and tied to Gearlynx; the wire protocol is the contract
 * between them, not the code.
 */
#ifdef _DEBUG

#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "agent.h"

#pragma warning(disable:4996)

#define AGENT_LINE_MAX (1024 * 1024)
#define AGENT_WAIT_MS  2000

int glog(const char *fmt, ...);

int g_agent_hold;

static CRITICAL_SECTION s_mb_lock;
static CRITICAL_SECTION s_call_lock;
static CRITICAL_SECTION s_status_lock;
static HANDLE           s_mb_done;
static volatile LONG    s_pending;
static volatile LONG    s_cancel;
static const char      *s_mb_line;
static char            *s_mb_reply;
static char             s_status[512];
static char             s_busy[32];

/* ---- replies ------------------------------------------------------ */

/* OURS */
static void vformat(char *out, int size, const char *fmt, va_list ap)
{
	int n = _vsnprintf(out, size - 1, fmt, ap);

	if(n < 0 || n >= size - 1)
		n = size - 1;
	out[n] = 0;
}

/* OURS */
void agent_ok(AgentReply *r, const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vformat(r->head, sizeof r->head, fmt, ap);
	va_end(ap);
}

/* OURS */
void agent_err(AgentReply *r, const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vformat(r->head, sizeof r->head, fmt, ap);
	va_end(ap);
	r->failed = 1;
}

/* OURS */
void agent_line(AgentReply *r, const char *fmt, ...)
{
	char    text[1024];
	va_list ap;

	va_start(ap, fmt);
	vformat(text, sizeof text, fmt, ap);
	va_end(ap);
	agent_text(r, text);
}

/* OURS. One body line of any length. */
void agent_text(AgentReply *r, const char *text)
{
	int n = (int)strlen(text);

	if(r->body_len + n + 2 > r->body_cap) {
		int   cap = (r->body_cap + n + 2) * 2;
		char *p = (char *)realloc(r->body, cap);
		if(!p)
			return;
		r->body = p;
		r->body_cap = cap;
	}
	memcpy(r->body + r->body_len, text, n);
	r->body_len += n;
	r->body[r->body_len++] = '\n';
	r->body[r->body_len] = 0;
	r->lines++;
}

/* OURS. The reply as sent, malloc'd: "OK head lines=N\n" + body, or "ERR head\n". */
static char *reply_text(const AgentReply *r)
{
	int   size = (int)strlen(r->head) + r->body_len + 64;
	char *out = (char *)malloc(size);

	if(!out)
		return NULL;
	if(r->failed)
		sprintf(out, "ERR %s\n", r->head);
	else {
		sprintf(out, "OK %s lines=%d\n", r->head, r->lines);
		if(r->body_len)
			strcat(out, r->body);
	}
	return out;
}

/* ---- arguments ---------------------------------------------------- */

/*
 * OURS. Finds key= in the words after the verb; the value may be
 * "quoted". Returns its length, or -1.
 */
static int find_arg(const char *line, const char *key, const char **val, int *bare)
{
	const char *p = line;
	size_t      klen = strlen(key);

	while(*p && *p != ' ')
		p++;
	while(*p) {
		const char *w, *e;
		while(*p == ' ')
			p++;
		if(!*p)
			break;
		w = p;
		while(*p && *p != ' ' && *p != '=')
			p++;
		e = p;
		if(*p == '=') {
			const char *v = ++p;
			int         len;
			if(*p == '"') {
				v = ++p;
				while(*p && *p != '"')
					p++;
				len = (int)(p - v);
				if(*p == '"')
					p++;
			} else {
				while(*p && *p != ' ')
					p++;
				len = (int)(p - v);
			}
			if(!bare && (size_t)(e - w) == klen && _strnicmp(w, key, klen) == 0) {
				*val = v;
				return len;
			}
		} else if(bare && (size_t)(e - w) == klen && _strnicmp(w, key, klen) == 0) {
			*bare = 1;
			return 0;
		}
	}
	return -1;
}

/* OURS */
int agent_arg(const char *line, const char *key, char *out, int size)
{
	const char *v;
	int         len = find_arg(line, key, &v, NULL);

	if(len < 0 || len >= size)
		return 0;
	memcpy(out, v, len);
	out[len] = 0;
	return 1;
}

/* OURS */
int agent_flag(const char *line, const char *word)
{
	const char *v;
	int         bare = 0;

	return find_arg(line, word, &v, &bare) == 0 && bare;
}

/* OURS */
int agent_parse_hex(const char *text, unsigned long *out)
{
	char *end;

	if(*text == '$')
		text++;
	else if(text[0] == '0' && (text[1] == 'x' || text[1] == 'X'))
		text += 2;
	if(!isxdigit((unsigned char)*text))
		return 0;
	*out = strtoul(text, &end, 16);
	return *end == 0;
}

/* OURS */
int agent_arg_hex(const char *line, const char *key, unsigned long *out)
{
	char v[64];

	return agent_arg(line, key, v, sizeof v) && agent_parse_hex(v, out);
}

/* OURS */
int agent_arg_num(const char *line, const char *key, long *out)
{
	char          v[64];
	char         *end;
	unsigned long h;

	if(!agent_arg(line, key, v, sizeof v) || !v[0])
		return 0;
	if(v[0] == '$' || (v[0] == '0' && (v[1] == 'x' || v[1] == 'X'))) {
		if(!agent_parse_hex(v, &h))
			return 0;
		*out = (long)h;
		return 1;
	}
	*out = strtol(v, &end, 10);
	return *end == 0;
}

/* OURS */
int agent_cancelled(void)
{
	return s_cancel != 0;
}

/* ---- the mailbox -------------------------------------------------- */

/* OURS */
void agent_service(void)
{
	char       status[512];
	AgentReply r;

	agent_cmd_status(status, sizeof status);
	EnterCriticalSection(&s_status_lock);
	strcpy(s_status, status);
	LeaveCriticalSection(&s_status_lock);
	if(!s_pending)
		return;
	EnterCriticalSection(&s_mb_lock);
	if(s_pending) {
		memset(&r, 0, sizeof r);
		agent_cmd_execute(s_mb_line, &r);
		s_mb_reply = reply_text(&r);
		free(r.body);
		s_pending = 0;
		SetEvent(s_mb_done);
	}
	LeaveCriticalSection(&s_mb_lock);
}

/* OURS. Parks line for agent_service and waits; see goz_agent.cpp. */
static char *mailbox_call(const char *line)
{
	char  *reply = NULL;
	size_t n;

	EnterCriticalSection(&s_call_lock);
	s_cancel = 0;
	EnterCriticalSection(&s_mb_lock);
	s_mb_line = line;
	s_mb_reply = NULL;
	ResetEvent(s_mb_done);
	s_pending = 1;
	LeaveCriticalSection(&s_mb_lock);
	EnterCriticalSection(&s_status_lock);
	n = strcspn(line, " ");
	if(n >= sizeof s_busy)
		n = sizeof s_busy - 1;
	memcpy(s_busy, line, n);
	s_busy[n] = 0;
	LeaveCriticalSection(&s_status_lock);
	for(;;) {
		if(WaitForSingleObject(s_mb_done, AGENT_WAIT_MS) == WAIT_OBJECT_0) {
			reply = s_mb_reply;
			break;
		}
		EnterCriticalSection(&s_mb_lock);
		if(s_pending) {
			s_pending = 0;
			LeaveCriticalSection(&s_mb_lock);
			reply = _strdup("ERR the port is not running its loop - nothing ran\n");
			break;
		}
		LeaveCriticalSection(&s_mb_lock);
	}
	EnterCriticalSection(&s_status_lock);
	s_busy[0] = 0;
	LeaveCriticalSection(&s_status_lock);
	LeaveCriticalSection(&s_call_lock);
	return reply;
}

/* OURS. STATUS and CANCEL answer here, at once, even mid-STEP. */
static char *agent_dispatch(char *line)
{
	char   buf[640];
	size_t n = strlen(line), i;

	while(n > 0 && (line[n - 1] == '\r' || line[n - 1] == ' '))
		line[--n] = 0;
	for(i = 0; i < n && line[i] != ' '; i++)
		line[i] = (char)toupper((unsigned char)line[i]);
	if(n == 0)
		return _strdup("ERR empty line\n");
	if(strcmp(line, "STATUS") == 0) {
		EnterCriticalSection(&s_status_lock);
		_snprintf(buf, sizeof buf - 1, "OK STATUS %s%s%s lines=0\n", s_status,
			s_busy[0] ? " busy=" : "", s_busy);
		LeaveCriticalSection(&s_status_lock);
		buf[sizeof buf - 1] = 0;
		return _strdup(buf);
	}
	if(strcmp(line, "CANCEL") == 0) {
		s_cancel = 1;
		return _strdup(s_pending ? "OK CANCEL running=1 lines=0\n" : "OK CANCEL running=0 lines=0\n");
	}
	return mailbox_call(line);
}

/* ---- the pipe ----------------------------------------------------- */

/* OURS */
static int pipe_write(HANDLE pipe, const char *text)
{
	DWORD left = (DWORD)strlen(text);
	DWORD done;

	while(left > 0) {
		if(!WriteFile(pipe, text, left, &done, NULL) || done == 0)
			return 0;
		text += done;
		left -= done;
	}
	return 1;
}

/* OURS. One client on its own thread: lines in until it hangs up. */
static DWORD WINAPI pipe_session(void *param)
{
	HANDLE pipe = (HANDLE)param;
	char   buf[4096];
	DWORD  got, i;
	char  *line = (char *)malloc(AGENT_LINE_MAX + 1);
	int    used = 0;
	int    alive = line != NULL;

	while(alive && ReadFile(pipe, buf, sizeof buf, &got, NULL) && got > 0) {
		for(i = 0; i < got && alive; i++) {
			char *reply;
			if(buf[i] != '\n') {
				if(used < AGENT_LINE_MAX)
					line[used++] = buf[i];
				continue;
			}
			line[used] = 0;
			used = 0;
			reply = agent_dispatch(line);
			alive = reply != NULL && pipe_write(pipe, reply);
			free(reply);
		}
	}
	free(line);
	FlushFileBuffers(pipe);
	DisconnectNamedPipe(pipe);
	CloseHandle(pipe);
	return 0;
}

/* OURS. Accepts clients; a second port finds the name taken and serves nothing. */
static DWORD WINAPI agent_thread(void *param)
{
	DWORD first = FILE_FLAG_FIRST_PIPE_INSTANCE;

	(void)param;
	for(;;) {
		HANDLE pipe = CreateNamedPipeA(AGENT_PIPE, PIPE_ACCESS_DUPLEX | first,
			PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
			PIPE_UNLIMITED_INSTANCES, 65536, 65536, 0, NULL);
		HANDLE session;

		if(pipe == INVALID_HANDLE_VALUE) {
			glog("agent: cannot create %s (error %lu) - another port has it?\n",
				AGENT_PIPE, GetLastError());
			return 1;
		}
		first = 0;
		if(!ConnectNamedPipe(pipe, NULL) && GetLastError() != ERROR_PIPE_CONNECTED) {
			CloseHandle(pipe);
			continue;
		}
		session = CreateThread(NULL, 0, pipe_session, pipe, 0, NULL);
		if(session == NULL) {
			DisconnectNamedPipe(pipe);
			CloseHandle(pipe);
			continue;
		}
		CloseHandle(session);
	}
}

/* OURS */
void agent_start(void)
{
	HANDLE thread;

	InitializeCriticalSection(&s_mb_lock);
	InitializeCriticalSection(&s_call_lock);
	InitializeCriticalSection(&s_status_lock);
	s_mb_done = CreateEventA(NULL, TRUE, FALSE, NULL);
	thread = CreateThread(NULL, 0, agent_thread, NULL, 0, NULL);
	if(thread == NULL) {
		glog("agent: cannot start its thread\n");
		return;
	}
	CloseHandle(thread);
	glog("agent: listening on %s\n", AGENT_PIPE);
}

#endif
