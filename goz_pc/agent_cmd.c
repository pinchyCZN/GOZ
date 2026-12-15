/*
 * OURS. The port agent's verbs; tools/README-agent.txt 8 is the
 * reference. The names, arguments and reply heads follow Gearlynx's
 * agent so one client and one diff drive both.
 *
 * THE PORT'S UNIT IS THE TICK: one goz_host_frame, the guest's LAB_0515
 * pass. There are no video frames to step, so STEP n= and STEP ticks=
 * are the same, and tick counts from the last RESET or LOADRAM. A
 * client that holds the game (any verb that runs it) stops main_loop's
 * own ticks; CONTINUE gives them back.
 *
 * WATCH compares RAM before and after each tick, so it sees a byte that
 * CHANGED across a tick - not each write, not the writer's pc. There is
 * no CPU, so HOOK, BREAK, DISASM, REGS, STEPI and STATE answer ERR.
 */
#ifdef _DEBUG

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "agent.h"
#include "goz_report.h"

#include "goz_types.h"
#include "goz_map.h"
#include "goz_tick.h"

#pragma warning(disable:4996)

extern byte g_ram[0x10000];
extern int  g_audio_mute;
int  goz_pc_agent_load(const char *path);
int  goz_host_resume(const char *phase);
void goz_video_present(void);
void goz_video_vram(byte *out);

#define WATCH_MAX  16
#define COND_MAX   4
#define TRACE_MAX  4096
#define SCRIPT_MAX 4096
#define VRAM_BYTES (32 + 8160)

int g_agent_quit;

static unsigned long s_tick;

/* Key names mean the $FCB0 bits Gearlynx's INPUT sets for them (it applies the cart's rotation). */
static const struct { const char *name; byte joy; byte sw; } k_keys[] = {
	{ "up", 0x40, 0 }, { "down", 0x80, 0 }, { "left", 0x10, 0 }, { "right", 0x20, 0 },
	{ "a", 0x01, 0 }, { "b", 0x02, 0 }, { "opt1", 0x08, 0 }, { "opt2", 0x04, 0 },
	{ "pause", 0, 0x01 },
};
#define KEY_COUNT ((int)(sizeof k_keys / sizeof k_keys[0]))

static unsigned s_held;
static struct { long tick; unsigned keys; } s_script[SCRIPT_MAX];
static int  s_script_n, s_script_at, s_script_on;
static long s_script_tick;

typedef struct Cond {
	int           old;
	char          op[3];
	unsigned long num;
} Cond;

typedef struct Watch {
	int    used;
	ushort lo, hi;
	int    ncond;
	Cond   cond[COND_MAX];
	int    stop, max, hits;
	char   tag[24];
} Watch;

static Watch    s_watch[WATCH_MAX];
static char     s_trace[TRACE_MAX][96];
static unsigned s_seq;
static int      s_trace_count;
static byte     s_before[0x10000];

/* ---- input -------------------------------------------------------- */

/* OURS */
static int parse_keys(const char *text, unsigned *out)
{
	char        word[16];
	const char *p = text;
	int         k, n;

	*out = 0;
	if(!*text || strcmp(text, "-") == 0 || _stricmp(text, "none") == 0)
		return 1;
	while(*p) {
		n = (int)strcspn(p, ",");
		if(n >= (int)sizeof word)
			return 0;
		memcpy(word, p, n);
		word[n] = 0;
		for(k = 0; k < KEY_COUNT && _stricmp(word, k_keys[k].name) != 0; k++)
			;
		if(k == KEY_COUNT)
			return 0;
		*out |= 1u << k;
		p += n;
		if(*p == ',')
			p++;
	}
	return 1;
}

/* OURS */
static void key_names(unsigned keys, char *out)
{
	int k;

	out[0] = 0;
	for(k = 0; k < KEY_COUNT; k++)
		if(keys & (1u << k)) {
			if(out[0])
				strcat(out, ",");
			strcat(out, k_keys[k].name);
		}
	if(!out[0])
		strcpy(out, "-");
}

/* OURS */
static void cmd_input(const char *line, AgentReply *r)
{
	char     v[260], names[64];
	unsigned keys;

	if(agent_arg(line, "hold", v, sizeof v)) {
		if(!parse_keys(v, &keys)) {
			agent_err(r, "bad hold=%s - keys are up down left right a b opt1 opt2 pause", v);
			return;
		}
		s_held = keys;
	} else if(agent_arg(line, "script", v, sizeof v)) {
		FILE *f = fopen(v, "r");
		char  text[256], word[128];
		int   n = 0;
		long  t;
		if(!f) {
			agent_err(r, "cannot read %s", v);
			return;
		}
		s_script_n = 0;
		while(fgets(text, sizeof text, f) && s_script_n < SCRIPT_MAX) {
			char *hash = strchr(text, '#');
			n++;
			if(hash)
				*hash = 0;
			if(sscanf(text, "%ld %127s", &t, word) != 2)
				continue;
			if(!parse_keys(word, &keys)) {
				fclose(f);
				s_script_n = 0;
				agent_err(r, "%s:%d bad keys %s", v, n, word);
				return;
			}
			s_script[s_script_n].tick = t;
			s_script[s_script_n].keys = keys;
			s_script_n++;
		}
		fclose(f);
		s_script_at = 0;
		s_script_tick = 0;
		s_script_on = s_script_n > 0;
	} else if(agent_flag(line, "stop")) {
		s_script_on = 0;
		s_held = 0;
	}
	key_names(s_held, names);
	agent_ok(r, "INPUT held=%s script=%s step=%d/%d", names, s_script_on ? "on" : "off",
		s_script_at, s_script_n);
}

/* ---- watches and the trace --------------------------------------- */

/* OURS */
static void trace_add(const char *text)
{
	s_seq++;
	_snprintf(s_trace[s_seq % TRACE_MAX], sizeof s_trace[0] - 1, "#%u t=%lu %s", s_seq, s_tick, text);
	s_trace[s_seq % TRACE_MAX][sizeof s_trace[0] - 1] = 0;
	if(s_trace_count < TRACE_MAX)
		s_trace_count++;
}

/* OURS. when= as Gearlynx's, with only v and old as operands. */
static int parse_when(const char *text, Watch *w)
{
	static const char *ops[] = { "==", "!=", "<=", ">=", "<", ">", "&" };
	char        t[64];
	const char *p = text;
	int         k;

	w->ncond = 0;
	while(*p) {
		const char *amp = strstr(p, "&&");
		int         n = amp ? (int)(amp - p) : (int)strlen(p);
		Cond       *c;
		char       *at = NULL;
		if(n >= (int)sizeof t || w->ncond == COND_MAX)
			return 0;
		memcpy(t, p, n);
		t[n] = 0;
		c = &w->cond[w->ncond];
		if(_stricmp(t, "changed") == 0) {
			c->old = 0;
			strcpy(c->op, "c");
			c->num = 0;
		} else {
			for(k = 0; k < 7 && !(at = strstr(t, ops[k])); k++)
				;
			if(!at)
				return 0;
			*at = 0;
			if(_stricmp(t, "v") == 0)
				c->old = 0;
			else if(_stricmp(t, "old") == 0)
				c->old = 1;
			else
				return 0;
			strcpy(c->op, ops[k]);
			if(!agent_parse_hex(at + strlen(ops[k]), &c->num))
				return 0;
		}
		w->ncond++;
		p += n;
		if(*p)
			p += 2;
	}
	return 1;
}

/* OURS */
static int test(const Watch *w, byte v, byte old)
{
	int i;

	for(i = 0; i < w->ncond; i++) {
		const Cond   *c = &w->cond[i];
		unsigned long x = c->old ? old : v;
		int           ok;
		if(c->op[0] == 'c')                ok = v != old;
		else if(!strcmp(c->op, "=="))      ok = x == c->num;
		else if(!strcmp(c->op, "!="))      ok = x != c->num;
		else if(!strcmp(c->op, "<="))      ok = x <= c->num;
		else if(!strcmp(c->op, ">="))      ok = x >= c->num;
		else if(!strcmp(c->op, "<"))       ok = x < c->num;
		else if(!strcmp(c->op, ">"))       ok = x > c->num;
		else                               ok = (x & c->num) != 0;
		if(!ok)
			return 0;
	}
	return 1;
}

/* OURS. After a tick: every watched byte that changed. Returns non-zero to stop. */
static int check_watches(void)
{
	char text[80];
	int  i, stop = 0;
	long a;

	for(i = 0; i < WATCH_MAX; i++) {
		Watch *w = &s_watch[i];
		if(!w->used || w->hits >= w->max)
			continue;
		for(a = w->lo; a <= w->hi && w->hits < w->max; a++) {
			byte v = g_ram[a], old = s_before[a];
			if(v == old || !test(w, v, old))
				continue;
			_snprintf(text, sizeof text - 1, "W $%04lx=$%02x old=$%02x%s%s", a, v, old,
				w->tag[0] ? " tag=" : "", w->tag);
			text[sizeof text - 1] = 0;
			trace_add(text);
			w->hits++;
			stop |= w->stop;
		}
	}
	return stop;
}

/* OURS */
static int any_watch(void)
{
	int i;

	for(i = 0; i < WATCH_MAX; i++)
		if(s_watch[i].used && s_watch[i].hits < s_watch[i].max)
			return 1;
	return 0;
}

/* OURS */
static int parse_range(const char *line, const char *key, ushort *lo, ushort *hi)
{
	char          v[64], *dash;
	unsigned long a, b;

	if(!agent_arg(line, key, v, sizeof v))
		return 0;
	dash = strchr(v, '-');
	if(dash)
		*dash = 0;
	if(!agent_parse_hex(v, &a) || a > 0xffff)
		return 0;
	b = a;
	if(dash && (!agent_parse_hex(dash + 1, &b) || b > 0xffff || b < a))
		return 0;
	*lo = (ushort)a;
	*hi = (ushort)b;
	return 1;
}

/* OURS */
static void cmd_watch(const char *line, AgentReply *r)
{
	Watch w;
	char  v[128];
	long  id;
	int   i, n = 0;

	if(agent_flag(line, "clear")) {
		memset(s_watch, 0, sizeof s_watch);
		agent_ok(r, "WATCH cleared");
		return;
	}
	if(agent_flag(line, "del")) {
		if(!agent_arg_num(line, "id", &id) || id < 0 || id >= WATCH_MAX || !s_watch[id].used) {
			agent_err(r, "WATCH del needs id= of an armed WATCH - see WATCH list");
			return;
		}
		s_watch[id].used = 0;
		agent_ok(r, "WATCH del id=%ld", id);
		return;
	}
	if(!agent_flag(line, "add")) {
		for(i = 0; i < WATCH_MAX; i++) {
			if(!s_watch[i].used)
				continue;
			agent_line(r, "id=%d addr=%04x-%04x hits=%d max=%d%s%s tag=%s", i, s_watch[i].lo,
				s_watch[i].hi, s_watch[i].hits, s_watch[i].max, s_watch[i].stop ? " stop" : "",
				s_watch[i].hits >= s_watch[i].max ? " spent" : "", s_watch[i].tag);
			n++;
		}
		agent_ok(r, "WATCH count=%d", n);
		return;
	}
	memset(&w, 0, sizeof w);
	w.max = 1000;
	if(!parse_range(line, "addr", &w.lo, &w.hi)) {
		agent_err(r, "WATCH add needs addr=HEX or addr=LO-HI");
		return;
	}
	if(agent_arg(line, "pc", v, sizeof v) || agent_arg(line, "log", v, sizeof v)) {
		agent_err(r, "the port has no CPU: WATCH takes no pc= or log=");
		return;
	}
	if(agent_arg(line, "when", v, sizeof v) && !parse_when(v, &w)) {
		agent_err(r, "bad when=%s - v|old OP HEX [&& ...], OP == != < > <= >= &, or changed", v);
		return;
	}
	if(agent_arg_num(line, "max", &id) && id > 0)
		w.max = (int)id;
	if(agent_arg(line, "tag", v, sizeof v))
		strncpy(w.tag, v, sizeof w.tag - 1);
	w.stop = agent_flag(line, "stop");
	w.used = 1;
	for(i = 0; i < WATCH_MAX; i++)
		if(!s_watch[i].used) {
			s_watch[i] = w;
			agent_ok(r, "WATCH add id=%d addr=%04x-%04x max=%d%s", i, w.lo, w.hi, w.max,
				w.stop ? " stop" : "");
			return;
		}
	agent_err(r, "all %d watch slots are in use", WATCH_MAX);
}

/* OURS */
static void cmd_trace(const char *line, AgentReply *r)
{
	long n = 200, since = 0, i;

	if(agent_flag(line, "clear")) {
		s_trace_count = 0;
		agent_ok(r, "TRACE cleared seq=%u", s_seq);
		return;
	}
	agent_arg_num(line, "n", &n);
	agent_arg_num(line, "since", &since);
	if(n > s_trace_count)
		n = s_trace_count;
	if(since > 0 && (long)s_seq - since < n)
		n = (long)s_seq - since;
	if(n < 0)
		n = 0;
	for(i = n - 1; i >= 0; i--)
		agent_line(r, "%s", s_trace[(s_seq - i) % TRACE_MAX]);
	agent_ok(r, "TRACE seq=%u", s_seq);
}

/* ---- running ------------------------------------------------------ */

/* OURS */
static unsigned script_keys(void)
{
	if(s_script_on) {
		while(s_script_at < s_script_n && s_script[s_script_at].tick <= s_script_tick)
			s_held = s_script[s_script_at++].keys;
		if(s_script_at == s_script_n)
			s_script_on = 0;
		s_script_tick++;
	}
	return s_held;
}

/* OURS. n ticks, inside the verb; stops early on CANCEL or a stopping WATCH. */
static void run_ticks(const char *verb, long n, AgentReply *r)
{
	long done = 0;
	int  stop = 0, watching = any_watch();

	g_agent_hold = 1;
	while(done < n && !stop && !agent_cancelled()) {
		unsigned keys = script_keys();
		byte     joy = 0, sw = 0;
		int      k;
		for(k = 0; k < KEY_COUNT; k++)
			if(keys & (1u << k)) {
				joy |= k_keys[k].joy;
				sw |= k_keys[k].sw;
			}
		if(watching)
			memcpy(s_before, g_ram, sizeof s_before);
		agent_hw_quiet(0);
		goz_tick(joy, sw);
		agent_hw_quiet(1);
		s_tick++;
		done++;
		if(watching)
			stop = check_watches();
	}
	agent_ok(r, "%s ticks=%ld tick=%lu stop=%s", verb, done, s_tick,
		done == n ? "done" : stop ? "break" : "cancel");
}

/* ---- state -------------------------------------------------------- */

/* OURS */
static int write_file(const char *path, const void *data, size_t size)
{
	FILE *f = fopen(path, "wb");
	int   ok;

	if(!f)
		return 0;
	ok = fwrite(data, 1, size, f) == size;
	return fclose(f) == 0 && ok;
}

/* OURS */
static void report_line(void *ctx, const char *text)
{
	agent_line((AgentReply *)ctx, "%s", text);
}

/* OURS */
static void cmd_goz(const char *line, AgentReply *r)
{
	char          head[256];
	unsigned long v;
	int           type = -1;

	goz_tick_sync_ram();
	if(agent_arg_hex(line, "obj", &v) && v <= 0xffff) {
		goz_report_obj(g_ram, (unsigned short)v, head, sizeof head);
		agent_line(r, "%s", head);
		agent_ok(r, "GOZ obj=$%04lx", v);
		return;
	}
	if(agent_arg_hex(line, "type", &v))
		type = (int)(v & 0xff);
	goz_report(g_ram, type, head, sizeof head, report_line, r);
	agent_ok(r, "GOZ tick=%lu %s", s_tick, head);
}

/* OURS */
static void cmd_read(const char *line, AgentReply *r)
{
	unsigned long addr;
	long          len = 1, i;
	char         *hex;

	if(!agent_arg_hex(line, "addr", &addr) || addr > 0xffff) {
		agent_err(r, "READ addr=HEX [len=N]");
		return;
	}
	agent_arg_num(line, "len", &len);
	if(len < 1 || addr + len > 0x10000) {
		agent_err(r, "READ len=1..%lu from $%04lx", 0x10000 - addr, addr);
		return;
	}
	goz_tick_sync_ram();
	hex = (char *)malloc(len * 2 + 1);
	if(!hex) {
		agent_err(r, "out of memory");
		return;
	}
	for(i = 0; i < len; i++)
		sprintf(hex + i * 2, "%02x", g_ram[(ushort)(addr + i)]);
	agent_text(r, hex);
	free(hex);
	agent_ok(r, "READ addr=$%04lx len=%ld", addr, len);
}

/* OURS */
static void cmd_write(const char *line, AgentReply *r)
{
	unsigned long addr, byte_v;
	static char   hex[0x20001];
	char          two[3] = { 0, 0, 0 };
	size_t        n, i;

	if(!agent_arg_hex(line, "addr", &addr) || addr > 0xffff || !agent_arg(line, "hex", hex, sizeof hex)
		|| !(n = strlen(hex)) || n % 2 || addr + n / 2 > 0x10000) {
		agent_err(r, "WRITE addr=HEX hex=BYTES");
		return;
	}
	goz_tick_sync_ram();
	for(i = 0; i < n; i += 2) {
		two[0] = hex[i];
		two[1] = hex[i + 1];
		if(!agent_parse_hex(two, &byte_v)) {
			agent_err(r, "hex= is not hex at %u", (unsigned)i);
			return;
		}
		g_ram[(ushort)(addr + i / 2)] = (byte)byte_v;
	}
	game_unpack(g_ram);
	agent_ok(r, "WRITE addr=$%04lx len=%u", addr, (unsigned)(n / 2));
}

/* OURS */
static void cmd_audio(AgentReply *r)
{
	int ch;

	goz_tick_sync_ram();
	for(ch = 0; ch < 4; ch++) {
		const byte *v = g_ram + 0xfd20 + ch * 8;
		agent_line(r, "ch%d vol=%02x fb=%02x out=%02x shift=%02x backup=%02x ctl=%02x count=%02x other=%02x",
			ch, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
	}
	agent_line(r, "atten=%02x%02x%02x%02x mpan=%02x mstereo=%02x", g_ram[0xfd40], g_ram[0xfd41],
		g_ram[0xfd42], g_ram[0xfd43], g_ram[0xfd44], g_ram[0xfd50]);
	agent_ok(r, "AUDIO tick=%lu", s_tick);
}

/* OURS */
static void after_load(void)
{
	s_tick = 0;
}

/* ---- dispatch ----------------------------------------------------- */

/* OURS. The agent's tick count, for HWATCH's hit log. */
unsigned long agent_cmd_tick(void)
{
	return s_tick;
}

/* OURS */
void agent_cmd_status(char *out, int size)
{
	char names[64];
	int  i, w = 0;

	key_names(s_held, names);
	for(i = 0; i < WATCH_MAX; i++)
		w += s_watch[i].used && s_watch[i].hits < s_watch[i].max;
	_snprintf(out, size - 1, "tick=%lu state=%s held=%s watches=%d hooks=0 seq=%u port=1 base=%08lx", s_tick,
		g_agent_hold ? "stopped" : "running", names, w, s_seq, agent_mem_base());
	out[size - 1] = 0;
}

static const char *k_help =
	"PAUSE CONTINUE STEP RUN_TO RESET LOADRAM DUMPRAM READ WRITE PEEK POKE WATCH HWATCH CALLS TRACE SCREEN "
	"INPUT AUDIO GOZ TICK MUTE QUIT HELP STATUS CANCEL";

/* OURS */
int agent_cmd_execute(const char *line, AgentReply *r)
{
	char verb[32];
	char path[260];
	char host[32];
	long n;
	int  len = (int)strcspn(line, " ");

	if(len >= (int)sizeof verb)
		len = (int)sizeof verb - 1;
	memcpy(verb, line, len);
	verb[len] = 0;
	agent_hw_quiet(1);
	if(!strcmp(verb, "PAUSE")) {
		g_agent_hold = 1;
		agent_ok(r, "PAUSE stopped tick=%lu", s_tick);
	} else if(!strcmp(verb, "CONTINUE")) {
		g_agent_hold = 0;
		agent_ok(r, "CONTINUE tick=%lu", s_tick);
	} else if(!strcmp(verb, "STEP")) {
		n = 1;
		if(!agent_arg_num(line, "ticks", &n))
			agent_arg_num(line, "n", &n);
		if(n < 1 || n > 1000000)
			agent_err(r, "STEP ticks=1..1000000 (n= is the same here: a port frame is a tick)");
		else
			run_ticks("STEP", n, r);
	} else if(!strcmp(verb, "RUN_TO")) {
		if(!agent_arg_num(line, "tick", &n))
			agent_err(r, "RUN_TO tick=N - the port has no frames or pc");
		else if((unsigned long)n <= s_tick)
			agent_err(r, "already at tick %lu, past %ld - RESET or LOADRAM to go back", s_tick, n);
		else
			run_ticks("RUN_TO", n - (long)s_tick, r);
	} else if(!strcmp(verb, "RESET")) {
		g_agent_hold = 1;
		if(!goz_pc_agent_load(NULL))
			agent_err(r, "cold boot failed");
		else {
			after_load();
			agent_ok(r, "RESET tick=0");
		}
	} else if(!strcmp(verb, "LOADRAM")) {
		g_agent_hold = 1;
		if(!agent_arg(line, "path", path, sizeof path) || !goz_pc_agent_load(path))
			agent_err(r, "LOADRAM path=FILE [host=menu] - a 64 KiB dump (Gearlynx DUMPRAM)");
		else if(agent_arg(line, "host", host, sizeof host) && !goz_host_resume(host))
			agent_err(r, "LOADRAM host=%s - known: menu", host);
		else {
			after_load();
			agent_ok(r, "LOADRAM tick=0");
		}
	} else if(!strcmp(verb, "DUMPRAM")) {
		goz_tick_sync_ram();
		if(!agent_arg(line, "path", path, sizeof path) || !write_file(path, g_ram, 0x10000))
			agent_err(r, "DUMPRAM path=FILE - cannot write it");
		else
			agent_ok(r, "DUMPRAM tick=%lu bytes=65536", s_tick);
	} else if(!strcmp(verb, "SCREEN")) {
		static byte vram[VRAM_BYTES];
		if(agent_arg(line, "path", path, sizeof path))
			agent_err(r, "the port writes vram= only - tools/goz_vram.py png makes the PNG");
		else if(!agent_arg(line, "vram", path, sizeof path))
			agent_err(r, "SCREEN vram=FILE");
		else {
			goz_tick_sync_ram();
			goz_video_present();
			goz_video_vram(vram);
			if(!write_file(path, vram, sizeof vram))
				agent_err(r, "cannot write %s", path);
			else
				agent_ok(r, "SCREEN tick=%lu", s_tick);
		}
	} else if(!strcmp(verb, "READ")) {
		cmd_read(line, r);
	} else if(!strcmp(verb, "WRITE")) {
		cmd_write(line, r);
	} else if(!strcmp(verb, "PEEK")) {
		agent_mem_peek(line, r);
	} else if(!strcmp(verb, "POKE")) {
		agent_mem_poke(line, r);
	} else if(!strcmp(verb, "WATCH")) {
		cmd_watch(line, r);
	} else if(!strcmp(verb, "HWATCH")) {
		agent_hw_command(line, r);
	} else if(!strcmp(verb, "CALLS")) {
		agent_calls_command(line, r);
	} else if(!strcmp(verb, "TRACE")) {
		cmd_trace(line, r);
	} else if(!strcmp(verb, "INPUT")) {
		cmd_input(line, r);
	} else if(!strcmp(verb, "AUDIO")) {
		cmd_audio(r);
	} else if(!strcmp(verb, "GOZ")) {
		cmd_goz(line, r);
	} else if(!strcmp(verb, "TICK")) {
		if(agent_flag(line, "zero"))
			s_tick = 0;
		agent_ok(r, "TICK tick=%lu", s_tick);
	} else if(!strcmp(verb, "MUTE")) {
		g_audio_mute = !agent_flag(line, "off");
		agent_ok(r, "MUTE %s", g_audio_mute ? "on" : "off");
	} else if(!strcmp(verb, "QUIT")) {
		g_agent_quit = 1;
		agent_ok(r, "QUIT");
	} else if(!strcmp(verb, "HELP")) {
		agent_ok(r, "HELP %s", k_help);
	} else if(!strcmp(verb, "HOOK") || !strcmp(verb, "BREAK") || !strcmp(verb, "DISASM")
		|| !strcmp(verb, "REGS") || !strcmp(verb, "SETREG") || !strcmp(verb, "STEPI")
		|| !strcmp(verb, "STATE") || !strcmp(verb, "WAIT") || !strcmp(verb, "LOAD")) {
		agent_err(r, "%s is emulator only - the port has no CPU", verb);
	} else {
		agent_err(r, "unknown verb %s - %s", verb, k_help);
	}
	agent_hw_quiet(0);
	return AGENT_DONE;
}

#endif
