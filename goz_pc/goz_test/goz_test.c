/*
 * OURS. goz_test - the port's game core run headless over a suite of
 * cases: no window, no audio device, no wall clock. Each case records a
 * hash of guest RAM after every tick, and the run compares those with a
 * blessed reference, reporting the first tick each case parts from it.
 *
 *     goz_test [full|golden] [-j N] [--bless] [--poison] [--passes]
 *              [--only TEXT] [--ref DIR] [--out DIR] [--root DIR]
 *     goz_test list [SUITE]
 *     goz_test case SPEC [--hash FILE] [--dump-at T FILE] [--poison]
 *
 * A tick is goz_tick (goz_tick.c), the agent pipe's tick, so a case
 * runs what goz_sync drives. SPEC is KIND:SOURCE:TICKS:
 *
 *   dump:PATH:N      a 64 KiB dump (repo-relative), N ticks of the
 *                    fixed pseudo-random pad below, nodamage on
 *   cold:SEED:N      cold boot, N ticks of that pad from SEED
 *   replay:NAME:N    captures/NAME/start.bin and its input.txt, the
 *                    cheats its start holds (tools/goz_cheats.py);
 *                    N = 0 plays the whole recording
 *   golden:NAME:N    the same start, checked every tick against
 *                    captures/NAME/golden.bin, Gearlynx's RAM after each
 *                    tick of that recording (tools/goz_golden.py)
 *
 * FULL is every stage dump, every recording played whole, every
 * goz_sync run dump and 40 cold seeds, against the port's own blessed
 * reference in captures/_test/ref; results go to %TEMP%/goz_test/SUITE.
 *
 * GOLDEN needs no ref: it runs every capture that has a golden.bin, with
 * the recording's keys, and with the values Gearlynx's $1FAF returned and
 * $1CAD's carry fed to the port, since both follow the sound engine's
 * clock. A case stops at the first tick whose RAM differs outside goz_noise.h
 * and the frame buffers, and names each differing byte; a tick where the
 * port drew a different number of those values than Gearlynx is a
 * difference too. A port tick that runs several guest passes (a fade) is
 * compared with the record after the last of them (run_golden).
 *
 * --poison scrambles every owned byte of g_ram after each tick's hash;
 * the next tick must not read them, so the hashes must not change.
 * A case's line k (from 1) is the hash after k ticks, and --dump-at T
 * writes RAM after T ticks, so a reported tick can be dumped directly.
 *
 * Every case also counts the ticks that are not one guest pass, one
 * $0515 or $0F9D (g_guest_passes). A golden check against a screen loop
 * needs one pass a tick; --passes lists each such tick with the host
 * phase (goz_attract_active) and $2F before and after it.
 */
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../goz_types.h"
#include "../goz_map.h"
#include "../goz_actor.h"
#include "../goz_tick.h"
#include "../goz_noise.h"

#pragma warning(disable:4996)

extern byte g_ram[0x10000];
extern int g_godmode;
extern int g_damage_enable;
extern u8 (*g_feed_1faf)(u8 v);
extern u8 (*g_feed_1cad)(u8 c);
int goz_load_rom(const char *path);
int goz_attract_active(void);
int goz_host_resume(const char *phase);
extern u32 g_guest_passes;
extern u32 g_play_passes;
long inflate_raw(const u8 *src, u32 srclen, u8 *out, u32 cap);

int g_host_paused;

#define MAX_CASES 2048
#define SPEC_MAX  512
#define FORMAT    "goz_test 1"

static int s_quiet;
static char s_root[MAX_PATH];

/* OURS. goz.c's log; a worker under the runner says nothing. */
int glog(const char *fmt, ...)
{
	va_list ap;
	int n;

	if(s_quiet)
		return 0;
	va_start(ap, fmt);
	n = vfprintf(stderr, fmt, ap);
	va_end(ap);
	return n;
}

/* OURS */
static void path_join(char *out, const char *a, const char *b)
{
	snprintf(out, MAX_PATH, "%s\\%s", a, b);
}

/* OURS */
static int file_exists(const char *p)
{
	DWORD a = GetFileAttributesA(p);

	return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

/* OURS */
static int find_root(const char *given)
{
	char p[MAX_PATH], t[MAX_PATH], *s;

	if(given) {
		snprintf(s_root, sizeof s_root, "%s", given);
		path_join(t, s_root, "goz_pc\\gates.lnx");
		return file_exists(t);
	}
	GetModuleFileNameA(NULL, p, sizeof p);
	while((s = strrchr(p, '\\')) != NULL) {
		*s = 0;
		path_join(t, p, "goz_pc\\gates.lnx");
		if(file_exists(t)) {
			snprintf(s_root, sizeof s_root, "%s", p);
			return 1;
		}
	}
	return 0;
}

typedef struct Case {
	char kind[8];
	char source[SPEC_MAX];
	long ticks;
} Case;

typedef struct Input {
	long tick[65536];
	u8 joy[65536];
	u8 sw[65536];
	int n;
	long length;
} Input;

static Input s_input;

/* OURS */
static int parse_spec(const char *spec, Case *c)
{
	const char *a = strchr(spec, ':'), *b = strrchr(spec, ':');

	if(!a || a == b || a - spec >= (int)sizeof c->kind || b - a - 1 >= SPEC_MAX)
		return 0;
	memcpy(c->kind, spec, a - spec);
	c->kind[a - spec] = 0;
	memcpy(c->source, a + 1, b - a - 1);
	c->source[b - a - 1] = 0;
	c->ticks = atol(b + 1);
	return !strcmp(c->kind, "dump") || !strcmp(c->kind, "cold") || !strcmp(c->kind, "replay")
		|| !strcmp(c->kind, "golden");
}

/* OURS. The names agent INPUT and goz_sync's input.txt use, as $FCB0/$FCB1 bits. */
static const struct { const char *name; u8 joy; u8 sw; } k_keys[] = {
	{ "up", 0x40, 0 }, { "down", 0x80, 0 }, { "left", 0x10, 0 }, { "right", 0x20, 0 },
	{ "a", 0x01, 0 }, { "b", 0x02, 0 }, { "opt1", 0x08, 0 }, { "opt2", 0x04, 0 },
	{ "pause", 0, 0x01 },
};

/* OURS */
static int load_input(const char *path, Input *in)
{
	FILE *f = fopen(path, "r");
	char line[512], *s, *tok;
	const char *m;
	int k;

	if(!f)
		return 0;
	in->n = 0;
	in->length = 0;
	while(fgets(line, sizeof line, f)) {
		if(line[0] == '#') {
			m = strstr(line, " ticks");
			if(m) {
				while(m > line && m[-1] >= '0' && m[-1] <= '9')
					m--;
				in->length = atol(m);
			}
			continue;
		}
		if(in->n >= (int)(sizeof in->tick / sizeof in->tick[0]))
			break;
		s = line;
		in->tick[in->n] = strtol(s, &s, 10);
		in->joy[in->n] = 0;
		in->sw[in->n] = 0;
		for(tok = strtok(s, " ,\r\n"); tok; tok = strtok(NULL, " ,\r\n"))
			for(k = 0; k < (int)(sizeof k_keys / sizeof k_keys[0]); k++)
				if(!strcmp(tok, k_keys[k].name)) {
					in->joy[in->n] |= k_keys[k].joy;
					in->sw[in->n] |= k_keys[k].sw;
				}
		in->n++;
	}
	fclose(f);
	if(!in->length && in->n)
		in->length = in->tick[in->n - 1] + 1;
	return in->n > 0;
}

/* OURS. tools/goz_cheats.py: a cheat is on when its new bytes stand in the start. */
static void cheats_from_ram(void)
{
	g_godmode = g_ram[0x2381] == 0x18;
	g_damage_enable = !(g_ram[0x22cd] == 0xea && g_ram[0x22ce] == 0xea);
}

/* OURS */
static u32 ram_hash(void)
{
	const u32 *w = (const u32 *)g_ram;
	u32 h = 2166136261u;
	int i;

	for(i = 0; i < 0x10000 / 4; i++)
		h = (h ^ w[i]) * 16777619u;
	return h;
}

/* OURS */
static void poison(void)
{
	int e;
	u32 k, n;

	for(e = 0; e < g_game_map_count; e++)
		if(g_game_map[e].host) {
			n = (u32)g_game_map[e].width * g_game_map[e].count;
			for(k = 0; k < n; k++)
				g_ram[(u16)(g_game_map[e].addr + k)] ^= 0xa5;
		}
}

/* OURS */
static int write_ram(const char *path)
{
	FILE *f = fopen(path, "wb");

	if(!f)
		return 0;
	fwrite(g_ram, 1, sizeof g_ram, f);
	fclose(f);
	return 1;
}

#define FB_BYTES  8160
#define GOLD_HEAD 24
#define GOLD_SHOW 16

#define NOISE_RANGE(lo, hi, why) { lo, hi },
static const struct { u16 lo, hi; } k_noise[] = { GOZ_NOISE(NOISE_RANGE) };

typedef struct Golden {
	u8 *data;
	long size, at;
	u32 ticks;
	u8 ram[0x10000];
	u8 x[0x10000];
	u8 mask[0x10000];
	u8 keys, sw;
	int nrng, ncarry;
	u8 *all_rng, *all_carry;
	long total_rng, total_carry;
	long rng_at, carry_at, rng_want, carry_want;
	int rng_extra, carry_extra;
} Golden;

static Golden s_gold;

/* OURS */
static u32 fnv1a(const u8 *p, long n)
{
	u32 h = 2166136261u;

	while(n-- > 0)
		h = (h ^ *p++) * 16777619u;
	return h;
}

/* OURS */
static u16 rd16(const u8 *p)
{
	return (u16)(p[0] | p[1] << 8);
}

/* OURS */
static u32 rd32(const u8 *p)
{
	return p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}

/* OURS. Feeds $1FAF's next logged result, from one stream across the
 * records (a port tick may span several); past the log, the port's own. */
static u8 feed_1faf(u8 v)
{
	if(s_gold.rng_at < s_gold.total_rng)
		return s_gold.all_rng[s_gold.rng_at++];
	s_gold.rng_extra++;
	return v;
}

/* OURS. Feeds $1CAD's next logged carry, as feed_1faf does. */
static u8 feed_1cad(u8 c)
{
	if(s_gold.carry_at < s_gold.total_carry)
		return s_gold.all_carry[s_gold.carry_at++];
	s_gold.carry_extra++;
	return c;
}

/* OURS. Every record's logged values, one stream of each. */
static int golden_streams(void)
{
	const u8 *p = s_gold.data + GOLD_HEAD, *e = s_gold.data + s_gold.size;
	u32 t;
	int i, n, c;

	s_gold.all_rng = (u8 *)malloc(s_gold.size);
	s_gold.all_carry = (u8 *)malloc(s_gold.size * 8);
	if(!s_gold.all_rng || !s_gold.all_carry)
		return 0;
	s_gold.total_rng = s_gold.total_carry = 0;
	for(t = 0; t < s_gold.ticks; t++) {
		if(e - p < 10)
			return 0;
		n = rd16(p + 8);
		memcpy(s_gold.all_rng + s_gold.total_rng, p + 10, n);
		s_gold.total_rng += n;
		p += 10 + n;
		if(e - p < 2)
			return 0;
		c = rd16(p);
		for(i = 0; i < c; i++)
			s_gold.all_carry[s_gold.total_carry++] = (u8)((p[2 + (i >> 3)] >> (i & 7)) & 1);
		p += 2 + (c + 7) / 8;
		if(e - p < 4)
			return 0;
		p += 4 + rd32(p);
	}
	return 1;
}

/* OURS. Open captures/NAME/golden.bin over the start image it was made from. */
static int golden_open(const char *path, const u8 *start)
{
	FILE *f = fopen(path, "rb");
	int i;

	if(!f)
		return 0;
	fseek(f, 0, SEEK_END);
	s_gold.size = ftell(f);
	fseek(f, 0, SEEK_SET);
	s_gold.data = (u8 *)malloc(s_gold.size);
	if(!s_gold.data || fread(s_gold.data, 1, s_gold.size, f) != (size_t)s_gold.size
		|| s_gold.size < GOLD_HEAD || memcmp(s_gold.data, "GOZGOLD1", 8)
		|| rd32(s_gold.data + 8) != 1) {
		fclose(f);
		return 0;
	}
	fclose(f);
	s_gold.ticks = rd32(s_gold.data + 12);
	if(rd32(s_gold.data + 20) != fnv1a(start, 0x10000))
		return -1;
	memcpy(s_gold.ram, start, 0x10000);
	memset(s_gold.mask, 0, sizeof s_gold.mask);
	for(i = 0; i < (int)(sizeof k_noise / sizeof k_noise[0]); i++)
		memset(s_gold.mask + k_noise[i].lo, 1, k_noise[i].hi - k_noise[i].lo + 1);
	s_gold.at = GOLD_HEAD;
	s_gold.rng_at = s_gold.carry_at = s_gold.rng_want = s_gold.carry_want = 0;
	s_gold.rng_extra = s_gold.carry_extra = 0;
	return golden_streams() ? 1 : 0;
}

/* OURS. Mask the frame buffer at base, as the recorder zeroed it. */
static void golden_mask_fb(u16 base)
{
	u32 end = (u32)base + FB_BYTES;

	memset(s_gold.mask + base, 1, (end > 0x10000 ? 0x10000 : end) - base);
}

/* OURS. The next tick's record: its keys and fed values, and its RAM. */
static int golden_next(void)
{
	const u8 *p = s_gold.data + s_gold.at, *e = s_gold.data + s_gold.size;
	u32 zlen;
	int i;

	if(e - p < 10)
		return 0;
	s_gold.keys = p[0];
	s_gold.sw = p[1];
	golden_mask_fb(rd16(p + 4));
	golden_mask_fb(rd16(p + 6));
	s_gold.nrng = rd16(p + 8);
	p += 10 + s_gold.nrng;
	if(e - p < 2)
		return 0;
	s_gold.ncarry = rd16(p);
	p += 2 + (s_gold.ncarry + 7) / 8;
	if(e - p < 4)
		return 0;
	zlen = rd32(p);
	p += 4;
	if((u32)(e - p) < zlen || inflate_raw(p, zlen, s_gold.x, sizeof s_gold.x) != 0x10000)
		return 0;
	for(i = 0; i < 0x10000; i++)
		s_gold.ram[i] ^= s_gold.x[i];
	s_gold.at = (long)(p + zlen - s_gold.data);
	s_gold.rng_want += s_gold.nrng;
	s_gold.carry_want += s_gold.ncarry;
	return 1;
}

/* OURS. A guest address as the map or the actor pool names it. */
static void addr_name(u16 a, char *out, int size)
{
	int e;
	u32 lo, n;

	out[0] = 0;
	if(a >= GOZ_POOL_BASE && a < GOZ_POOL_END) {
		snprintf(out, size, "actor[%d]+$%02X type $%02X", (a - GOZ_POOL_BASE) / GOZ_OBJ_SIZE,
			(a - GOZ_POOL_BASE) % GOZ_OBJ_SIZE,
			g_actor_pool[(a - GOZ_POOL_BASE) / GOZ_OBJ_SIZE].type);
		return;
	}
	for(e = 0; e < g_game_map_count; e++) {
		lo = g_game_map[e].addr;
		n = (u32)g_game_map[e].width * g_game_map[e].count;
		if(a >= lo && a < lo + n) {
			if(n > g_game_map[e].width)
				snprintf(out, size, "%s+%u", g_game_map[e].name, (unsigned)(a - lo));
			else
				snprintf(out, size, "%s", g_game_map[e].name);
			return;
		}
	}
}

/* OURS. Report record t's differences, after port tick pt; returns how many
 * bytes differ. The fed values drawn must reach exactly the records' end. */
static int golden_compare(long t, long pt, FILE *o)
{
	char name[64];
	int a, n = 0;

	for(a = 0; a < 0x10000; a++)
		if(!s_gold.mask[a] && g_ram[a] != s_gold.ram[a])
			n++;
	if(!n && !s_gold.rng_extra && s_gold.rng_at == s_gold.rng_want
		&& !s_gold.carry_extra && s_gold.carry_at == s_gold.carry_want)
		return 0;
	fprintf(o, "golden diff %ld bytes %d\n", t, n);
	if(pt != t)
		fprintf(o, "  port tick %ld (--dump-at counts these)\n", pt);
	if(s_gold.rng_extra || s_gold.rng_at != s_gold.rng_want)
		fprintf(o, "  $1FAF draws to here: port %ld, Gearlynx %ld\n",
			s_gold.rng_at + s_gold.rng_extra, s_gold.rng_want);
	if(s_gold.carry_extra || s_gold.carry_at != s_gold.carry_want)
		fprintf(o, "  $1CAD calls to here: port %ld, Gearlynx %ld\n",
			s_gold.carry_at + s_gold.carry_extra, s_gold.carry_want);
	for(a = 0, n = 0; a < 0x10000; a++)
		if(!s_gold.mask[a] && g_ram[a] != s_gold.ram[a] && n++ < GOLD_SHOW) {
			addr_name((u16)a, name, sizeof name);
			fprintf(o, "  $%04X port $%02X gear $%02X  %s\n", a, g_ram[a], s_gold.ram[a], name);
		}
	if(n > GOLD_SHOW)
		fprintf(o, "  ... %d more\n", n - GOLD_SHOW);
	return n ? n : 1;
}

#define PASS_KEEP 40

static struct { long tick; u32 d; u8 p0, p1, s0, s1; } s_pass[PASS_KEEP];
static long s_npass;
static u32 s_pass_f;
static u8 s_pass_p, s_pass_s;

/* OURS. Note the pass count, the host phase and $2F before a tick. */
static void pass_begin(void)
{
	s_pass_f = g_guest_passes;
	s_pass_p = (u8)goz_attract_active();
	s_pass_s = g_ram[0x2f];
}

/* OURS. Keep the ticks that ran other than one drawn guest pass. $08 is no
 * count of them: load_stage writes it and the walk INCs it at $159C. */
static void pass_check(long tick)
{
	u32 d = g_guest_passes - s_pass_f;

	if(d == 1)
		return;
	if(s_npass < PASS_KEEP) {
		s_pass[s_npass].tick = tick;
		s_pass[s_npass].d = d;
		s_pass[s_npass].p0 = s_pass_p;
		s_pass[s_npass].p1 = (u8)goz_attract_active();
		s_pass[s_npass].s0 = s_pass_s;
		s_pass[s_npass].s1 = g_ram[0x2f];
	}
	s_npass++;
}

/* OURS. "passes N", then a line a kept tick: tick, passes run, phase and
 * $2F before > after. */
static void pass_write(FILE *o)
{
	long i;

	fprintf(o, "passes %ld\n", s_npass);
	for(i = 0; i < s_npass && i < PASS_KEEP; i++)
		fprintf(o, "pass %ld n=%lu phase=%d>%d stage=$%02X>$%02X\n", s_pass[i].tick,
			(unsigned long)s_pass[i].d, s_pass[i].p0, s_pass[i].p1, s_pass[i].s0, s_pass[i].s1);
}

/* OURS. The rest of capture NAME's start.txt line that opens with key, no
 * newline; 0 when there is none. */
static int start_line(const char *name, const char *key, char *out, int size)
{
	char p[MAX_PATH], q[MAX_PATH], line[128];
	FILE *f;
	int found = 0;

	snprintf(q, sizeof q, "captures\\%s\\start.txt", name);
	path_join(p, s_root, q);
	f = fopen(p, "r");
	if(!f)
		return 0;
	while(!found && fgets(line, sizeof line, f))
		if(!strncmp(line, key, strlen(key))) {
			snprintf(out, size, "%s", line + strlen(key));
			out[strcspn(out, "\r\n")] = 0;
			found = 1;
		}
	fclose(f);
	return found;
}

/* OURS. Was NAME recorded with the screens' tick pcs ("tick pcs" with
 * 0F9D in start.txt, goz_sync.py --screens)? */
static int golden_screens(const char *name)
{
	char v[64];

	return start_line(name, "tick pcs ", v, sizeof v) && strstr(v, "0F9D") != NULL;
}

/* OURS. The screen loop a capture starts in ("host menu" in start.txt):
 * goz_load_dump leaves gameplay. 0 for one the port does not know. */
static int start_host(const char *name)
{
	char v[64];

	if(!start_line(name, "host ", v, sizeof v))
		return 1;
	if(goz_host_resume(v))
		return 1;
	fprintf(stderr, "goz_test: %s starts in host %s, which the port does not know\n", name, v);
	return 0;
}

/* OURS. A golden case: the recording's start, keys and fed values; stops at
 * the first record that differs. A record is one pass at a tick pc: a port
 * tick that runs n passes (a fade) is compared with the n-th record on,
 * none with none - g_play_passes counts them, or g_guest_passes for a
 * --screens capture. */
static int run_golden(const Case *c, FILE *o, long dump_at, const char *dump_path)
{
	static u8 start[0x10000];
	char p[MAX_PATH], q[MAX_PATH];
	FILE *f;
	long ticks, rec = 0, pt = 0, n, k;
	int r, screens, pending = 0;
	u32 f0;

	snprintf(q, sizeof q, "captures\\%s\\start.bin", c->source);
	path_join(p, s_root, q);
	f = fopen(p, "rb");
	if(!f || fread(start, 1, sizeof start, f) != sizeof start) {
		if(f)
			fclose(f);
		fprintf(stderr, "goz_test: cannot read %s\n", p);
		return 2;
	}
	fclose(f);
	if(!goz_tick_load(p)) {
		fprintf(stderr, "goz_test: cannot load %s\n", p);
		return 2;
	}
	if(!start_host(c->source))
		return 2;
	cheats_from_ram();
	snprintf(q, sizeof q, "captures\\%s\\golden.bin", c->source);
	path_join(p, s_root, q);
	r = golden_open(p, start);
	if(r <= 0) {
		fprintf(stderr, "goz_test: %s %s\n", p, r < 0 ? "was not made from start.bin"
			: "is missing or not a version 1 golden file");
		return 2;
	}
	ticks = c->ticks && c->ticks < (long)s_gold.ticks ? c->ticks : (long)s_gold.ticks;
	fprintf(o, "%s golden:%s:%ld\ncheats%s%s\n", FORMAT, c->source, c->ticks,
		g_godmode ? " godmode" : "", g_damage_enable ? "" : " nodamage");
	g_feed_1faf = feed_1faf;
	g_feed_1cad = feed_1cad;
	screens = golden_screens(c->source);
	while(rec < ticks) {
		if(!pending) {
			if(!golden_next()) {
				fprintf(o, "golden error %ld bad record\n", rec + 1);
				return 0;
			}
			pending = 1;
		}
		if(++pt > 2 * ticks + 1000) {
			fprintf(o, "golden diff %ld bytes 0\n  port ticks run no pass\n", rec + 1);
			pass_write(o);
			return 0;
		}
		f0 = screens ? g_guest_passes : g_play_passes;
		pass_begin();
		goz_tick(s_gold.keys, s_gold.sw);
		goz_tick_sync_ram();
		pass_check(pt);
		n = (long)((screens ? g_guest_passes : g_play_passes) - f0);
		if(dump_path && pt == dump_at)
			write_ram(dump_path);
		if(n == 0)
			continue;
		pending = 0;
		for(rec++, k = 1; k < n; k++, rec++)
			if(rec >= (long)s_gold.ticks || !golden_next())
				break;
		if(k < n) {
			fprintf(o, "golden pass %ld of %lu, the last port tick ran past it\n", rec,
				(unsigned long)s_gold.ticks);
			pass_write(o);
			return 0;
		}
		if(golden_compare(rec, pt, o)) {
			pass_write(o);
			return 0;
		}
	}
	fprintf(o, "golden pass %ld of %lu\n", rec, (unsigned long)s_gold.ticks);
	pass_write(o);
	return 0;
}

/* OURS */
static int run_case(const char *spec, const char *hash_path, long dump_at,
	const char *dump_path, int poisoned)
{
	Case c;
	char p[MAX_PATH], q[MAX_PATH];
	FILE *o = NULL;
	static u8 seen[256];
	unsigned seed = 12345, joy = 0, sw = 0;
	long i, ticks;
	int at = 0, k;

	if(!parse_spec(spec, &c)) {
		fprintf(stderr, "goz_test: bad case %s\n", spec);
		return 2;
	}
	path_join(p, s_root, "goz_pc\\gates.lnx");
	if(!goz_load_rom(p)) {
		fprintf(stderr, "goz_test: no rom at %s\n", p);
		return 2;
	}
	ticks = c.ticks;
	if(!strcmp(c.kind, "golden")) {
		o = hash_path ? fopen(hash_path, "w") : stdout;
		if(!o) {
			fprintf(stderr, "goz_test: cannot write %s\n", hash_path);
			return 2;
		}
		k = run_golden(&c, o, dump_at, dump_path);
		if(o != stdout)
			fclose(o);
		return k;
	}
	if(!strcmp(c.kind, "cold")) {
		seed = (unsigned)atoi(c.source);
		if(!goz_tick_load(NULL)) {
			fprintf(stderr, "goz_test: cold boot failed\n");
			return 2;
		}
		g_godmode = 0;
		g_damage_enable = 0;
	} else {
		if(!strcmp(c.kind, "replay")) {
			snprintf(q, sizeof q, "captures\\%s\\input.txt", c.source);
			path_join(p, s_root, q);
			if(!load_input(p, &s_input)) {
				fprintf(stderr, "goz_test: no input at %s\n", p);
				return 2;
			}
			if(!ticks || ticks > s_input.length)
				ticks = s_input.length;
			snprintf(q, sizeof q, "captures\\%s\\start.bin", c.source);
		} else
			snprintf(q, sizeof q, "%s", c.source);
		path_join(p, s_root, q);
		if(!goz_tick_load(p)) {
			fprintf(stderr, "goz_test: cannot load %s\n", p);
			return 2;
		}
		if(!strcmp(c.kind, "replay")) {
			if(!start_host(c.source))
				return 2;
			cheats_from_ram();
		} else {
			g_godmode = 0;
			g_damage_enable = 0;
		}
	}
	if(hash_path) {
		o = fopen(hash_path, "w");
		if(!o) {
			fprintf(stderr, "goz_test: cannot write %s\n", hash_path);
			return 2;
		}
		fprintf(o, "%s %s\ncheats%s%s\n", FORMAT, spec,
			g_godmode ? " godmode" : "", g_damage_enable ? "" : " nodamage");
	}
	if(dump_at == 0 && dump_path) {
		goz_tick_sync_ram();
		write_ram(dump_path);
	}
	for(i = 0; i < ticks; i++) {
		if(!strcmp(c.kind, "replay")) {
			while(at < s_input.n && s_input.tick[at] <= i)
				at++;
			joy = at ? s_input.joy[at - 1] : 0;
			sw = at ? s_input.sw[at - 1] : 0;
		} else if((i & 7) == 0) {
			seed = seed * 1103515245u + 12345u;
			joy = (seed >> 16) & 0xf3;
		}
		pass_begin();
		goz_tick((u8)joy, (u8)sw);
		goz_tick_sync_ram();
		pass_check(i + 1);
		if(o)
			fprintf(o, "%08x\n", ram_hash());
		if(dump_path && i + 1 == dump_at)
			write_ram(dump_path);
		for(k = 0; k < ACTOR_MAX; k++)
			if(!actor_is_free((u16)(GOZ_POOL_BASE + k * GOZ_OBJ_SIZE)))
				seen[g_actor_pool[k].type] = 1;
		if(poisoned)
			poison();
	}
	if(o) {
		fprintf(o, "types");
		for(k = 0; k < 256; k++)
			if(seen[k])
				fprintf(o, " %02X", k);
		fprintf(o, "\n");
		pass_write(o);
		fclose(o);
	} else
		pass_write(stdout);
	return 0;
}

static char *s_specs[MAX_CASES];
static int s_nspecs;

/* OURS */
static void add_spec(const char *fmt, const char *a, long n)
{
	char buf[SPEC_MAX + 32];

	if(s_nspecs >= MAX_CASES)
		return;
	snprintf(buf, sizeof buf, fmt, a, n);
	s_specs[s_nspecs++] = _strdup(buf);
}

/* OURS */
static void add_dumps(const char *dir, long ticks)
{
	WIN32_FIND_DATAA fd;
	HANDLE h;
	char p[MAX_PATH], r[MAX_PATH];

	snprintf(r, sizeof r, "%s\\*.bin", dir);
	path_join(p, s_root, r);
	h = FindFirstFileA(p, &fd);
	if(h == INVALID_HANDLE_VALUE)
		return;
	do {
		snprintf(r, sizeof r, "%s\\%s", dir, fd.cFileName);
		add_spec("dump:%s:%ld", r, ticks);
	} while(FindNextFileA(h, &fd));
	FindClose(h);
}

/* OURS. Each capture: a replay of its recording, and its goz_sync run dumps. */
static void add_captures(long run_ticks)
{
	WIN32_FIND_DATAA fd;
	HANDLE h;
	char p[MAX_PATH], r[MAX_PATH];

	path_join(p, s_root, "captures\\*");
	h = FindFirstFileA(p, &fd);
	if(h == INVALID_HANDLE_VALUE)
		return;
	do {
		if(!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.'
			|| fd.cFileName[0] == '_')
			continue;
		snprintf(r, sizeof r, "captures\\%s\\input.txt", fd.cFileName);
		path_join(p, s_root, r);
		if(file_exists(p))
			add_spec("replay:%s:%ld", fd.cFileName, 0L);
		snprintf(r, sizeof r, "captures\\%s\\run", fd.cFileName);
		add_dumps(r, run_ticks);
	} while(FindNextFileA(h, &fd));
	FindClose(h);
}

/* OURS. Every capture with a golden trace. */
static void add_golden(void)
{
	WIN32_FIND_DATAA fd;
	HANDLE h;
	char p[MAX_PATH], r[MAX_PATH];

	path_join(p, s_root, "captures\\*");
	h = FindFirstFileA(p, &fd);
	if(h == INVALID_HANDLE_VALUE)
		return;
	do {
		if(!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.'
			|| fd.cFileName[0] == '_')
			continue;
		snprintf(r, sizeof r, "captures\\%s\\golden.bin", fd.cFileName);
		path_join(p, s_root, r);
		if(file_exists(p))
			add_spec("golden:%s:%ld", fd.cFileName, 0);
	} while(FindNextFileA(h, &fd));
	FindClose(h);
}

/* OURS. The start library: captures/_starts/LOADOUT/STAGE/start.bin (tools/goz_start.py). */
static void add_starts(long ticks)
{
	WIN32_FIND_DATAA fa, fb;
	HANDLE ha, hb;
	char p[MAX_PATH], r[MAX_PATH];

	path_join(p, s_root, "captures\\_starts\\*");
	ha = FindFirstFileA(p, &fa);
	if(ha == INVALID_HANDLE_VALUE)
		return;
	do {
		if(!(fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fa.cFileName[0] == '.')
			continue;
		snprintf(r, sizeof r, "captures\\_starts\\%s\\*", fa.cFileName);
		path_join(p, s_root, r);
		hb = FindFirstFileA(p, &fb);
		if(hb == INVALID_HANDLE_VALUE)
			continue;
		do {
			snprintf(r, sizeof r, "captures\\_starts\\%s\\%s\\start.bin", fa.cFileName,
				fb.cFileName);
			path_join(p, s_root, r);
			if(fb.cFileName[0] != '.' && file_exists(p))
				add_spec("dump:%s:%ld", r, ticks);
		} while(FindNextFileA(hb, &fb));
		FindClose(hb);
	} while(FindNextFileA(ha, &fa));
	FindClose(ha);
}

/* OURS */
static int build_suite(const char *suite)
{
	int i;
	char n[16];

	if(!strcmp(suite, "golden")) {
		s_nspecs = 0;
		add_golden();
		return 1;
	}
	if(strcmp(suite, "full"))
		return 0;
	s_nspecs = 0;
	add_dumps("captures\\_stages", 3000);
	add_starts(3000);
	add_captures(3000);
	for(i = 1; i <= 40; i++) {
		snprintf(n, sizeof n, "%d", i);
		add_spec("cold:%s:%ld", n, 20000L);
	}
	return 1;
}

/* OURS */
static void case_name(const char *spec, char *out, int size)
{
	Case c;
	char *s;
	int i;

	parse_spec(spec, &c);
	s = c.source;
	if(!strncmp(s, "captures\\", 9))
		s += 9;
	snprintf(out, size, "%s.%s", c.kind, s);
	if((s = strstr(out, ".bin")) != NULL && !s[4])
		*s = 0;
	for(i = 0; out[i]; i++)
		if(out[i] == '\\' || out[i] == '/' || out[i] == ':')
			out[i] = '.';
}

typedef struct Result {
	int status;
	long ticks;
	long ref_ticks;
	long first_diff;
	char types[256];
} Result;

enum { R_PASS, R_DIFF, R_NEW, R_SHORT, R_HUNG, R_ERROR };
static const char *k_status[] = { "pass", "DIFF", "NEW", "REF SHORT", "HUNG", "ERROR" };

/* OURS */
static long read_hashes(const char *path, u32 **out, char *types)
{
	FILE *f = fopen(path, "r");
	char line[1100];
	long n = 0, cap = 4096;
	u32 *h;

	if(!f)
		return -1;
	h = (u32 *)malloc(cap * sizeof *h);
	while(fgets(line, sizeof line, f)) {
		if(!strncmp(line, "types", 5)) {
			if(types)
				for(char *s = line + 5; *s == ' '; s += 3)
					types[strtoul(s + 1, NULL, 16) & 0xff] = 1;
			continue;
		}
		if(!strncmp(line, "goz_test", 8) || !strncmp(line, "cheats", 6)
			|| !strncmp(line, "pass", 4))
			continue;
		if(n == cap)
			h = (u32 *)realloc(h, (cap *= 2) * sizeof *h);
		h[n++] = (u32)strtoul(line, NULL, 16);
	}
	fclose(f);
	*out = h;
	return n;
}

/* OURS */
static void compare(const char *out_path, const char *ref_path, Result *r)
{
	u32 *a = NULL, *b = NULL;
	long na, nb, i;

	memset(r->types, 0, sizeof r->types);
	na = read_hashes(out_path, &a, r->types);
	r->ticks = na;
	r->first_diff = -1;
	if(na < 0) {
		r->status = R_ERROR;
		return;
	}
	nb = read_hashes(ref_path, &b, NULL);
	r->ref_ticks = nb;
	if(nb < 0)
		r->status = R_NEW;
	else {
		for(i = 0; i < na && i < nb; i++)
			if(a[i] != b[i]) {
				r->first_diff = i + 1;
				break;
			}
		r->status = r->first_diff > 0 ? R_DIFF : na > nb ? R_SHORT : R_PASS;
	}
	free(a);
	free(b);
}

/* OURS. A golden case's result: its first differing tick, or a pass. */
static void golden_result(const char *path, Result *r)
{
	FILE *f = fopen(path, "r");
	char line[256];
	long t;

	memset(r->types, 0, sizeof r->types);
	r->status = R_ERROR;
	r->first_diff = -1;
	if(!f)
		return;
	while(fgets(line, sizeof line, f)) {
		if(sscanf(line, "golden pass %ld", &t) == 1) {
			r->status = R_PASS;
			r->ticks = t;
		} else if(sscanf(line, "golden diff %ld", &t) == 1) {
			r->status = R_DIFF;
			r->first_diff = t;
		}
	}
	fclose(f);
}

/* OURS. Print a golden case's detail lines. */
static void golden_details(const char *path, int max)
{
	FILE *f = fopen(path, "r");
	char line[256];

	if(!f)
		return;
	while(max > 0 && fgets(line, sizeof line, f))
		if(line[0] == ' ') {
			printf("      %s", line);
			max--;
		}
	fclose(f);
}

/* OURS. A case's "passes N", -1 when its file has none; with show, its
 * kept ticks. */
static long case_passes(const char *path, const char *name, int show)
{
	FILE *f = fopen(path, "r");
	char line[256];
	long n = -1;

	if(!f)
		return -1;
	while(fgets(line, sizeof line, f)) {
		if(sscanf(line, "passes %ld", &n) == 1) {
			if(show && n)
				printf("  %-40s %ld tick%s not one pass\n", name, n, n == 1 ? "" : "s");
		} else if(show && !strncmp(line, "pass ", 5))
			printf("      %s", line + 5);
	}
	fclose(f);
	return n;
}

/* OURS */
static void make_dirs(const char *path)
{
	char p[MAX_PATH], *s;

	snprintf(p, sizeof p, "%s", path);
	for(s = p + 3; *s; s++)
		if(*s == '\\') {
			*s = 0;
			CreateDirectoryA(p, NULL);
			*s = '\\';
		}
	CreateDirectoryA(p, NULL);
}

/* OURS */
static long case_ticks(const char *spec)
{
	Case c;

	parse_spec(spec, &c);
	return c.ticks ? c.ticks : 100000;
}

/* OURS */
static int run_suite(const char *suite, int jobs, int bless, int poisoned, int show_passes,
	const char *only, const char *ref_dir, const char *out_dir)
{
	long multi = 0;
	HANDLE procs[MAXIMUM_WAIT_OBJECTS];
	int slot_case[MAXIMUM_WAIT_OBJECTS];
	DWORD slot_start[MAXIMUM_WAIT_OBJECTS];
	static Result res[MAX_CASES];
	static char seen[256];
	char exe[MAX_PATH], cmd[2 * MAX_PATH + SPEC_MAX], name[MAX_PATH];
	char out_path[MAX_PATH], ref_path[MAX_PATH];
	int next = 0, active = 0, i, k, count[6] = { 0 }, ntypes = 0, blessed = 0, shown = 0, golden;
	DWORD t0 = GetTickCount();

	GetModuleFileNameA(NULL, exe, sizeof exe);
	make_dirs(out_dir);
	if(only) {
		for(i = k = 0; i < s_nspecs; i++)
			if(strstr(s_specs[i], only))
				s_specs[k++] = s_specs[i];
		s_nspecs = k;
	}
	printf("goz_test %s: %d cases, %d at a time%s\n", suite, s_nspecs, jobs,
		poisoned ? ", poisoned" : "");
	for(i = 0; i < s_nspecs; i++)
		res[i].status = -1;
	while(next < s_nspecs || active) {
		while(active < jobs && next < s_nspecs) {
			STARTUPINFOA si;
			PROCESS_INFORMATION pi;

			case_name(s_specs[next], name, sizeof name);
			snprintf(out_path, sizeof out_path, "%s\\%s.hash", out_dir, name);
			DeleteFileA(out_path);
			snprintf(cmd, sizeof cmd, "\"%s\" case %s --hash \"%s\" --root \"%s\" --quiet%s",
				exe, s_specs[next], out_path, s_root, poisoned ? " --poison" : "");
			memset(&si, 0, sizeof si);
			si.cb = sizeof si;
			if(!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
				res[next++].status = R_ERROR;
				continue;
			}
			CloseHandle(pi.hThread);
			procs[active] = pi.hProcess;
			slot_case[active] = next++;
			slot_start[active] = GetTickCount();
			active++;
		}
		if(!active)
			break;
		k = (int)WaitForMultipleObjects(active, procs, FALSE, 1000) - (int)WAIT_OBJECT_0;
		for(i = 0; i < active; i++) {
			DWORD code = 0, limit;
			int c = slot_case[i];

			limit = 10000 + (DWORD)case_ticks(s_specs[c]) * 20;
			if(i != k && WaitForSingleObject(procs[i], 0) != WAIT_OBJECT_0) {
				if(GetTickCount() - slot_start[i] < limit)
					continue;
				TerminateProcess(procs[i], 99);
				WaitForSingleObject(procs[i], INFINITE);
				res[c].status = R_HUNG;
			} else {
				GetExitCodeProcess(procs[i], &code);
				res[c].status = code ? R_ERROR : 0;
			}
			CloseHandle(procs[i]);
			procs[i] = procs[active - 1];
			slot_case[i] = slot_case[active - 1];
			slot_start[i] = slot_start[active - 1];
			active--;
			i--;
			k = -1;
		}
	}
	for(i = 0; i < s_nspecs; i++) {
		Result *r = &res[i];

		case_name(s_specs[i], name, sizeof name);
		snprintf(out_path, sizeof out_path, "%s\\%s.hash", out_dir, name);
		snprintf(ref_path, sizeof ref_path, "%s\\%s.hash", ref_dir, name);
		golden = !strncmp(s_specs[i], "golden:", 7);
		if(r->status == 0 && golden)
			golden_result(out_path, r);
		else if(r->status == 0)
			compare(out_path, ref_path, r);
		for(k = 0; k < 256; k++)
			seen[k] |= r->types[k];
		count[r->status]++;
		if(bless && !golden && r->status != R_HUNG && r->status != R_ERROR) {
			make_dirs(ref_dir);
			blessed += CopyFileA(out_path, ref_path, FALSE) != 0;
			continue;
		}
		if(r->status != R_PASS && ++shown == 21)
			printf("  ...\n");
		if(r->status == R_PASS || shown > 20)
			continue;
		if(r->status == R_DIFF) {
			printf("  DIFF  %-36s from tick %ld\n", name, r->first_diff);
			if(golden && shown <= 5)
				golden_details(out_path, 12);
			if(shown == 1)
				printf("        goz_test case %s --dump-at %ld FILE\n", s_specs[i], r->first_diff);
		} else if(r->status == R_SHORT)
			printf("  SHORT %-36s ref has %ld of %ld ticks\n", name, r->ref_ticks, r->ticks);
		else
			printf("  %-5s %-36s %s\n", k_status[r->status], name, s_specs[i]);
	}
	for(k = 0; k < 256; k++)
		ntypes += seen[k];
	if(show_passes)
		printf("ticks that are not one guest pass:\n");
	for(i = 0; i < s_nspecs; i++) {
		case_name(s_specs[i], name, sizeof name);
		snprintf(out_path, sizeof out_path, "%s\\%s.hash", out_dir, name);
		multi += case_passes(out_path, name, show_passes) > 0;
	}
	printf("%ld case%s with ticks that are not one guest pass%s\n", multi,
		multi == 1 ? "" : "s", multi && !show_passes ? " (--passes lists them)" : "");
	if(bless)
		printf("blessed %d of %d into %s\n", blessed, s_nspecs, ref_dir);
	else
		printf("%d pass, %d differ, %d new, %d ref short, %d hung, %d error\n",
			count[R_PASS], count[R_DIFF], count[R_NEW], count[R_SHORT],
			count[R_HUNG], count[R_ERROR]);
	printf("%.1fs, %d actor types seen, results in %s\n",
		(GetTickCount() - t0) / 1000.0, ntypes, out_dir);
	if(count[R_HUNG] || count[R_ERROR])
		return 2;
	return bless || count[R_PASS] == s_nspecs ? 0 : 1;
}

/* OURS */
static int usage(void)
{
	fprintf(stderr,
		"goz_test [full|golden] [-j N] [--bless] [--poison] [--passes] [--only TEXT]\n"
		"         [--ref DIR] [--out DIR] [--root DIR]\n"
		"goz_test list [SUITE]\n"
		"goz_test case SPEC [--hash FILE] [--dump-at T FILE] [--poison]\n");
	return 2;
}

/* OURS */
int main(int argc, char **argv)
{
	const char *suite = "full", *only = NULL, *root = NULL;
	const char *hash = NULL, *dump = NULL, *spec = NULL;
	char ref_dir[MAX_PATH] = "", out_dir[MAX_PATH] = "", tmp[MAX_PATH];
	int jobs, bless = 0, poisoned = 0, list = 0, show_passes = 0, i;
	long dump_at = -1;
	SYSTEM_INFO si;

	GetSystemInfo(&si);
	jobs = (int)si.dwNumberOfProcessors;
	for(i = 1; i < argc; i++) {
		const char *a = argv[i];

		if(!strcmp(a, "case") && i + 1 < argc)
			spec = argv[++i];
		else if(!strcmp(a, "list"))
			list = 1;
		else if(!strcmp(a, "full") || !strcmp(a, "golden"))
			suite = a;
		else if(!strcmp(a, "-j") && i + 1 < argc)
			jobs = atoi(argv[++i]);
		else if(!strcmp(a, "--bless"))
			bless = 1;
		else if(!strcmp(a, "--poison"))
			poisoned = 1;
		else if(!strcmp(a, "--passes"))
			show_passes = 1;
		else if(!strcmp(a, "--quiet"))
			s_quiet = 1;
		else if(!strcmp(a, "--only") && i + 1 < argc)
			only = argv[++i];
		else if(!strcmp(a, "--root") && i + 1 < argc)
			root = argv[++i];
		else if(!strcmp(a, "--ref") && i + 1 < argc)
			snprintf(ref_dir, sizeof ref_dir, "%s", argv[++i]);
		else if(!strcmp(a, "--out") && i + 1 < argc)
			snprintf(out_dir, sizeof out_dir, "%s", argv[++i]);
		else if(!strcmp(a, "--hash") && i + 1 < argc)
			hash = argv[++i];
		else if(!strcmp(a, "--dump-at") && i + 2 < argc) {
			dump_at = atol(argv[++i]);
			dump = argv[++i];
		} else
			return usage();
	}
	if(!find_root(root)) {
		fprintf(stderr, "goz_test: no goz_pc\\gates.lnx above the exe; pass --root\n");
		return 2;
	}
	if(spec)
		return run_case(spec, hash, dump_at, dump, poisoned);
	if(!build_suite(suite))
		return usage();
	if(list) {
		for(i = 0; i < s_nspecs; i++)
			printf("%s\n", s_specs[i]);
		return 0;
	}
	if(jobs < 1)
		jobs = 1;
	if(jobs > MAXIMUM_WAIT_OBJECTS)
		jobs = MAXIMUM_WAIT_OBJECTS;
	if(!ref_dir[0])
		path_join(ref_dir, s_root, "captures\\_test\\ref");
	if(!out_dir[0]) {
		GetTempPathA(sizeof tmp, tmp);
		snprintf(out_dir, sizeof out_dir, "%sgoz_test\\%s", tmp, suite);
	}
	return run_suite(suite, jobs, bless, poisoned, show_passes, only, ref_dir, out_dir);
}
