/*
 * OURS. The port's agent: \\.\pipe\goz_port, Debug builds only (_DEBUG).
 * The same line protocol and verb names as Gearlynx's agent
 * (Gearlynx_src/platforms/shared/desktop/goz_agent/), so one client -
 * tools/gearctl.py --port - drives both. tools/README-agent.txt 8 lists
 * what the port answers differently.
 *
 *   agent.c      the pipe, the mailbox, arguments, replies
 *   agent_cmd.c  the verbs
 *   agent_mem.c  PEEK and POKE: the port's own memory, not g_ram
 *   agent_hw.c   HWATCH: debug-register watchpoints on that memory
 *   agent_calls.c  CALLS: per-function call counts from goz.c's /Gh
 *
 * STATUS and CANCEL answer on the pipe thread; every other verb runs on
 * the main thread from agent_service, between host wakes.
 */
#ifndef GOZ_AGENT_H
#define GOZ_AGENT_H

#ifdef _DEBUG

#define AGENT_PIPE "\\\\.\\pipe\\goz_port"

typedef struct AgentReply {
	int   failed;
	char  head[512];
	char *body;
	int   body_len;
	int   body_cap;
	int   lines;
} AgentReply;

enum { AGENT_DONE = 1, AGENT_LATER = 2 };

/* Main thread: once after video init, then once per host wake. */
void agent_start(void);
void agent_service(void);

/* Non-zero while a client holds the game: main_loop runs no logic. */
extern int g_agent_hold;

void agent_ok(AgentReply *r, const char *fmt, ...);
void agent_err(AgentReply *r, const char *fmt, ...);
void agent_line(AgentReply *r, const char *fmt, ...);
void agent_text(AgentReply *r, const char *text);

int agent_arg(const char *line, const char *key, char *out, int size);
int agent_arg_hex(const char *line, const char *key, unsigned long *out);
int agent_arg_num(const char *line, const char *key, long *out);
int agent_flag(const char *line, const char *word);
int agent_parse_hex(const char *text, unsigned long *out);
int agent_cancelled(void);

/* agent_cmd.c */
int  agent_cmd_execute(const char *line, AgentReply *r);
void agent_cmd_status(char *out, int size);
unsigned long agent_cmd_tick(void);

/* agent_mem.c */
unsigned long agent_mem_base(void);
void agent_mem_peek(const char *line, AgentReply *r);
void agent_mem_poke(const char *line, AgentReply *r);

/* agent_hw.c; g_agent_quiet is set while a verb runs, cleared for its ticks */
extern volatile long g_agent_quiet;
void agent_hw_command(const char *line, AgentReply *r);
void agent_hw_quiet(int on);

/* agent_calls.c */
void agent_calls_command(const char *line, AgentReply *r);

#endif

#endif
