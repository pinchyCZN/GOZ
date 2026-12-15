/*
 * OURS. HWATCH: DR0-DR3 watchpoints on the main thread, and a vectored
 * handler that logs each hit; tools/README-agent.txt 8.2. After eryx's
 * src/shim/watch.c. The handler reads the watched bytes only under a
 * write-only watch - under a read watch that read traps again. A thread
 * cannot reliably set its own context, so a helper thread suspends the
 * main thread to load the registers.
 */
#ifdef _DEBUG

#include <windows.h>
#include <stdio.h>
#include <string.h>

#include "agent.h"

#define HW_SLOTS  4
#define SITES_MAX 64
#define LOG_MAX   8192

typedef struct Site {
	DWORD         eip;
	unsigned      count;
	unsigned long first, last;
	DWORD         value;
} Site;

typedef struct HwWatch {
	int      used;
	DWORD    addr;
	int      len;
	int      writes_only;
	unsigned hits;
	int      sites;
	int      dropped;
	Site     site[SITES_MAX];
} HwWatch;

typedef struct Hit {
	unsigned      seq;
	unsigned long tick;
	int           slot;
	DWORD         eip;
	DWORD         value;
} Hit;

static HwWatch          s_hw[HW_SLOTS];
static Hit              s_log[LOG_MAX];
static unsigned         s_hit_seq;
static DWORD            s_main_thread;
static CRITICAL_SECTION s_lock;

volatile long g_agent_quiet;

/* OURS. While on, hits and calls are not recorded: an agent verb is touching memory, not the game. */
void agent_hw_quiet(int on)
{
	g_agent_quiet = on;
}

/* OURS. DR7 for the slots in use: local enable, R/W and LEN fields. */
static DWORD dr7_value(void)
{
	DWORD dr7 = 0;
	int   i;

	for(i = 0; i < HW_SLOTS; i++) {
		DWORD rw, ln;

		if(!s_hw[i].used)
			continue;
		rw = s_hw[i].writes_only ? 1u : 3u;
		ln = s_hw[i].len == 1 ? 0u : s_hw[i].len == 2 ? 1u : 3u;
		dr7 |= 1u << (i * 2);
		dr7 |= ((ln << 2) | rw) << (16 + i * 4);
	}
	return dr7;
}

/* OURS. The helper thread: suspend the main thread, load its debug registers, resume it. */
static DWORD WINAPI apply_thread(void *param)
{
	HANDLE  t;
	CONTEXT c;
	DWORD   ok = 0;

	(void)param;
	t = OpenThread(THREAD_GET_CONTEXT | THREAD_SET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE,
		s_main_thread);
	if(!t)
		return 0;
	if(SuspendThread(t) != (DWORD)-1) {
		memset(&c, 0, sizeof c);
		c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
		if(GetThreadContext(t, &c)) {
			c.Dr0 = s_hw[0].used ? s_hw[0].addr : 0;
			c.Dr1 = s_hw[1].used ? s_hw[1].addr : 0;
			c.Dr2 = s_hw[2].used ? s_hw[2].addr : 0;
			c.Dr3 = s_hw[3].used ? s_hw[3].addr : 0;
			c.Dr6 = 0;
			c.Dr7 = dr7_value();
			ok = SetThreadContext(t, &c) ? 1 : 0;
		}
		ResumeThread(t);
	}
	CloseHandle(t);
	return ok;
}

/* OURS. Loads the slots into the main thread's debug registers; 1 on success. */
static int apply(void)
{
	HANDLE h = CreateThread(NULL, 0, apply_thread, NULL, 0, NULL);
	DWORD  ok = 0;

	if(!h)
		return 0;
	WaitForSingleObject(h, INFINITE);
	GetExitCodeThread(h, &ok);
	CloseHandle(h);
	return ok != 0;
}

/* OURS. Counts one hit of slot i at eip, and logs it. */
static void record(int i, DWORD eip)
{
	HwWatch      *w = &s_hw[i];
	unsigned long tick = agent_cmd_tick();
	DWORD         value = 0;
	Hit          *h;
	int           k;

	if(w->writes_only)
		memcpy(&value, (const void *)(ULONG_PTR)w->addr, w->len);
	h = &s_log[s_hit_seq % LOG_MAX];
	h->seq = s_hit_seq++;
	h->tick = tick;
	h->slot = i;
	h->eip = eip;
	h->value = value;
	w->hits++;
	for(k = 0; k < w->sites; k++)
		if(w->site[k].eip == eip) {
			w->site[k].count++;
			w->site[k].last = tick;
			w->site[k].value = value;
			return;
		}
	if(w->sites == SITES_MAX) {
		w->dropped++;
		return;
	}
	w->site[w->sites].eip = eip;
	w->site[w->sites].count = 1;
	w->site[w->sites].first = tick;
	w->site[w->sites].last = tick;
	w->site[w->sites].value = value;
	w->sites++;
}

/* OURS. The single-step exception a data breakpoint raises: record it and carry on. */
static LONG CALLBACK on_exception(EXCEPTION_POINTERS *e)
{
	DWORD dr6;
	int   i;

	if(e->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP
		|| GetCurrentThreadId() != s_main_thread)
		return EXCEPTION_CONTINUE_SEARCH;
	dr6 = e->ContextRecord->Dr6;
	if((dr6 & 0xf) == 0)
		return EXCEPTION_CONTINUE_SEARCH;
	if(!g_agent_quiet) {
		EnterCriticalSection(&s_lock);
		for(i = 0; i < HW_SLOTS; i++)
			if((dr6 & (1u << i)) && s_hw[i].used)
				record(i, e->ContextRecord->Eip);
		LeaveCriticalSection(&s_lock);
	}
	e->ContextRecord->Dr6 = 0;
	return EXCEPTION_CONTINUE_EXECUTION;
}

/* OURS. Once, on the main thread - the first HWATCH runs there. */
static void hw_init(void)
{
	static int done;

	if(done)
		return;
	done = 1;
	s_main_thread = GetCurrentThreadId();
	InitializeCriticalSection(&s_lock);
	AddVectoredExceptionHandler(1, on_exception);
}

/* OURS. HWATCH add addr=HEX [len=1|2|4] [w]. */
static void cmd_add(const char *line, AgentReply *r)
{
	unsigned long addr, len = 1;
	long          n;
	int           i;

	if(!agent_arg_hex(line, "addr", &addr)) {
		agent_err(r, "HWATCH add addr=HEX [len=1|2|4] [w] - a host address (portsym.py)");
		return;
	}
	if(agent_arg_num(line, "len", &n))
		len = (unsigned long)n;
	if((len != 1 && len != 2 && len != 4) || (addr & (len - 1))) {
		agent_err(r, "len=1, 2 or 4, and addr aligned to it");
		return;
	}
	for(i = 0; i < HW_SLOTS && s_hw[i].used; i++)
		;
	if(i == HW_SLOTS) {
		agent_err(r, "all %d HWATCH slots are in use", HW_SLOTS);
		return;
	}
	EnterCriticalSection(&s_lock);
	memset(&s_hw[i], 0, sizeof s_hw[i]);
	s_hw[i].used = 1;
	s_hw[i].addr = addr;
	s_hw[i].len = (int)len;
	s_hw[i].writes_only = agent_flag(line, "w");
	LeaveCriticalSection(&s_lock);
	if(!apply()) {
		s_hw[i].used = 0;
		agent_err(r, "could not set the debug registers");
		return;
	}
	agent_ok(r, "HWATCH slot=%d addr=%08lx len=%lu %s seq=%u", i, addr, len,
		s_hw[i].writes_only ? "w" : "rw", s_hit_seq);
}

/* OURS. HWATCH list, or HWATCH hits [slot=N]. */
static void cmd_report(const char *line, AgentReply *r, int sites)
{
	long only = -1;
	int  i, k;

	agent_arg_num(line, "slot", &only);
	EnterCriticalSection(&s_lock);
	for(i = 0; i < HW_SLOTS; i++) {
		HwWatch *w = &s_hw[i];

		if(!w->used || (only >= 0 && only != i))
			continue;
		agent_line(r, "slot=%d addr=%08lx len=%d %s hits=%u sites=%d dropped=%d", i,
			w->addr, w->len, w->writes_only ? "w" : "rw", w->hits, w->sites, w->dropped);
		for(k = 0; sites && k < w->sites; k++)
			agent_line(r, "  ra=%08lx n=%u ticks=%lu-%lu v=%0*lx", w->site[k].eip,
				w->site[k].count, w->site[k].first, w->site[k].last, w->len * 2,
				w->site[k].value);
	}
	LeaveCriticalSection(&s_lock);
	agent_ok(r, "HWATCH seq=%u", s_hit_seq);
}

/* OURS. HWATCH log [since=SEQ] [n=200] - hits in order, oldest first. */
static void cmd_log(const char *line, AgentReply *r)
{
	long     since = -1, n = 200;
	unsigned from, seq;

	agent_arg_num(line, "since", &since);
	agent_arg_num(line, "n", &n);
	EnterCriticalSection(&s_lock);
	from = s_hit_seq > LOG_MAX ? s_hit_seq - LOG_MAX : 0;
	if(since >= 0 && (unsigned)since > from)
		from = (unsigned)since;
	else if(since < 0 && n > 0 && s_hit_seq - from > (unsigned)n)
		from = s_hit_seq - (unsigned)n;
	for(seq = from; seq < s_hit_seq; seq++) {
		const Hit *h = &s_log[seq % LOG_MAX];

		agent_line(r, "seq=%u tick=%lu slot=%d ra=%08lx v=%0*lx", h->seq, h->tick, h->slot,
			h->eip, s_hw[h->slot].len * 2, h->value);
	}
	LeaveCriticalSection(&s_lock);
	agent_ok(r, "HWATCH seq=%u", s_hit_seq);
}

/* OURS. HWATCH add|del slot=N|clear|list|hits [slot=N]|log [since=SEQ] [n=N]. */
void agent_hw_command(const char *line, AgentReply *r)
{
	unsigned long slot;
	int           i;

	hw_init();
	if(agent_flag(line, "add")) {
		cmd_add(line, r);
	} else if(agent_flag(line, "list")) {
		cmd_report(line, r, 0);
	} else if(agent_flag(line, "hits")) {
		cmd_report(line, r, 1);
	} else if(agent_flag(line, "log")) {
		cmd_log(line, r);
	} else if(agent_flag(line, "del") || agent_flag(line, "clear")) {
		int all = agent_flag(line, "clear");

		if(!all && (!agent_arg_hex(line, "slot", &slot) || slot >= HW_SLOTS)) {
			agent_err(r, "HWATCH del slot=0..%d", HW_SLOTS - 1);
			return;
		}
		EnterCriticalSection(&s_lock);
		for(i = 0; i < HW_SLOTS; i++)
			if(all || (unsigned long)i == slot)
				s_hw[i].used = 0;
		LeaveCriticalSection(&s_lock);
		if(!apply())
			agent_err(r, "could not clear the debug registers");
		else
			agent_ok(r, "HWATCH %s", all ? "clear" : "del");
	} else {
		agent_err(r, "HWATCH add addr=HEX [len=1|2|4] [w] | del slot=N | clear | list | hits"
			" [slot=N] | log [since=SEQ] [n=200]");
	}
}

#endif
