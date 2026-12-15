/*
 * OURS. CALLS: how many times each goz.c function ran. goz.c alone is
 * compiled with /Gh (Debug Win32), so every function in it calls _penter
 * first; _penter counts its return address, an address inside that
 * function, and tools/calls.py names it - portsym.py --at - and so the
 * guest routine. tools/README-agent.txt 8.3.
 *
 * Counts only on the main thread, only while CALLS on, and not while an
 * agent verb runs (g_agent_quiet), except for the ticks STEP runs.
 */
#if defined(_DEBUG) && defined(_M_IX86)

#include <windows.h>
#include <string.h>

#include "agent.h"

#define CALLS_MAX 4096

typedef struct Count {
	DWORD    ra;
	unsigned n;
} Count;

static Count    s_count[CALLS_MAX];
static int      s_used;
static unsigned s_dropped;
static int      s_on;
static DWORD    s_main_thread;

/* OURS. One call: ra is _penter's return address, in the called function. */
static void __cdecl calls_count(DWORD ra)
{
	unsigned i;

	if(!s_on || g_agent_quiet || GetCurrentThreadId() != s_main_thread)
		return;
	for(i = (ra * 2654435761u) >> 20 & (CALLS_MAX - 1);; i = (i + 1) & (CALLS_MAX - 1)) {
		if(s_count[i].ra == ra) {
			s_count[i].n++;
			return;
		}
		if(!s_count[i].ra)
			break;
	}
	if(s_used >= CALLS_MAX / 2) {
		s_dropped++;
		return;
	}
	s_count[i].ra = ra;
	s_count[i].n = 1;
	s_used++;
}

/*
 * OURS. The /Gh hook. It runs before the function's own prologue, so it
 * keeps every register a caller may have live and passes its return
 * address on.
 */
void __declspec(naked) __cdecl _penter(void)
{
	__asm {
		push eax
		push ecx
		push edx
		push dword ptr [esp + 12]
		call calls_count
		add  esp, 4
		pop  edx
		pop  ecx
		pop  eax
		ret
	}
}

/* OURS. CALLS on | off | clear | list - the counts since the last clear. */
void agent_calls_command(const char *line, AgentReply *r)
{
	unsigned total = 0;
	int      i;

	s_main_thread = GetCurrentThreadId();
	if(agent_flag(line, "on"))
		s_on = 1;
	else if(agent_flag(line, "off"))
		s_on = 0;
	if(agent_flag(line, "clear")) {
		memset(s_count, 0, sizeof s_count);
		s_used = 0;
		s_dropped = 0;
	}
	for(i = 0; i < CALLS_MAX; i++)
		if(s_count[i].ra) {
			total += s_count[i].n;
			if(agent_flag(line, "list"))
				agent_line(r, "ra=%08lx n=%u", s_count[i].ra, s_count[i].n);
		}
	agent_ok(r, "CALLS on=%d tick=%lu sites=%d calls=%u dropped=%u", s_on, agent_cmd_tick(),
		s_used, total, s_dropped);
}

#elif defined(_DEBUG)

#include "agent.h"

/* OURS. Only the Win32 Debug build compiles goz.c with /Gh. */
void agent_calls_command(const char *line, AgentReply *r)
{
	(void)line;
	agent_err(r, "CALLS needs the Win32 Debug build (goz.c /Gh)");
}

#endif
