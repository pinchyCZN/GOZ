/*
 * OURS. The state map of goz_map.h: g_game, g_actor_pool, g_hit_list, g_stage,
 * the table, game_unpack / game_pack, and the offline test (goz_pc --maptest,
 * driven by tools/goz_maptest.py).
 */
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "goz_map.h"
#include "goz_actor.h"

extern unsigned char g_ram[0x10000];

Game g_game;
Actor g_actor_pool[ACTOR_MAX];
HitList g_hit_list;
StagePack g_stage;

#define MAP_SIGNED(type) ((type)-1 < 0)

#define GAME_HOST(field) ((u8 *)&g_game + offsetof(Game, MAP_MEMBER_NAME.field))
#define ENTRY_N(field, type, addr) \
	{ MAP_SUB "." #field, addr, sizeof(type), MAP_SIGNED(type), 1, GAME_HOST(field) },
#define ENTRY_A(field, type, addr, count) \
	{ MAP_SUB "." #field, addr, sizeof(type), MAP_SIGNED(type), count, GAME_HOST(field) },
#define ENTRY_O(name, addr, storage, bytes) \
	{ name, addr, 1, 0, bytes, (u8 *)(storage) },
#define ENTRY_R(name, addr, bytes) \
	{ name, addr, 1, 0, bytes, NULL },

const MapEntry g_game_map[] = {
#define MAP_SUB "session"
#define MAP_MEMBER_NAME session
	SESSION_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
#define MAP_SUB "ship"
#define MAP_MEMBER_NAME ship
	SHIP_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
#define MAP_SUB "camera"
#define MAP_MEMBER_NAME camera
	CAMERA_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
#define MAP_SUB "dock"
#define MAP_MEMBER_NAME dock
	DOCK_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
#define MAP_SUB "actor_sys"
#define MAP_MEMBER_NAME actor_sys
	ACTOR_SYS_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
#define MAP_SUB "hud"
#define MAP_MEMBER_NAME hud
	HUD_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
#define MAP_SUB "rng"
#define MAP_MEMBER_NAME rng
	RNG_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
#define MAP_SUB "palette"
#define MAP_MEMBER_NAME palette
	PALETTE_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
#define MAP_SUB "video"
#define MAP_MEMBER_NAME video
	VIDEO_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
#define MAP_SUB "cart"
#define MAP_MEMBER_NAME cart
	CART_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
#define MAP_SUB "irq"
#define MAP_MEMBER_NAME irq
	IRQ_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
#define MAP_SUB "script"
#define MAP_MEMBER_NAME script
	SCRIPT_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
#define MAP_SUB "password"
#define MAP_MEMBER_NAME password
	PASSWORD_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
#define MAP_SUB "path"
#define MAP_MEMBER_NAME path
	PATH_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
#define MAP_SUB "aim"
#define MAP_MEMBER_NAME aim
	AIM_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
#define MAP_SUB "music"
#define MAP_MEMBER_NAME music
	MUSIC_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
#define MAP_SUB "box"
#define MAP_MEMBER_NAME box
	BOX_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
#define MAP_SUB "scratch"
#define MAP_MEMBER_NAME scratch
	SCRATCH_FIELDS(ENTRY_N, ENTRY_A)
#undef MAP_SUB
#undef MAP_MEMBER_NAME
	OWNED_STORAGE(ENTRY_O)
	IMAGE_REGIONS(ENTRY_R)
};
const int g_game_map_count = sizeof(g_game_map) / sizeof(g_game_map[0]);

/* OURS. The +3 and +$17 link words of the slots in a pool image whose
 * bytes both lie in $lo..$hi, swapped between guest address and ActorRef.
 * The swap is its own inverse, so it serves pack and unpack. */
static void pool_swap_links(u8 *pool, u32 lo, u32 hi)
{
	static const u8 off[] = { 3, 0x17 };
	int k, j;

	for(k = 0; k < ACTOR_MAX; k++) {
		for(j = 0; j < 2; j++) {
			u32 a = GOZ_POOL_BASE + k * GOZ_OBJ_SIZE + off[j];
			u8 *w = pool + (a - GOZ_POOL_BASE);
			u16 v;

			if(a < lo || a + 1 > hi)
				continue;
			v = actor_ref((u16)(w[0] | w[1] << 8));
			w[0] = (u8)v;
			w[1] = (u8)(v >> 8);
		}
	}
}

/* OURS. The g_game words that hold an ActorRef, by guest address. */
static const struct {
	u16 addr;
	ActorRef *ref;
} s_game_refs[] = {
	{ 0x003d, &g_game.actor_sys.cur },
	{ 0x003f, &g_game.actor_sys.player },
	{ 0x0056, &g_game.actor_sys.shield_part },
	{ 0x0058, &g_game.actor_sys.exhaust_part },
	{ 0x0052, &g_game.actor_sys.nose_part },
	{ 0x0054, &g_game.actor_sys.tip_part },
	{ 0x00f6, &g_game.actor_sys.work },
};
#define GAME_REF_COUNT (int)(sizeof(s_game_refs) / sizeof(s_game_refs[0]))

/* OURS. The hit list actors in an image: lo at $62C8,X, hi at $62EC,X.
 * An entry joins into g_hit_list.actor only when both bytes lie in
 * $lo..$hi. */
static void hit_unpack(const u8 *image, u32 lo, u32 hi)
{
	int x;

	for(x = 0; x < HIT_MAX; x++) {
		u32 a = HIT_BASE + x, b = a + HIT_MAX;

		if(a >= lo && b <= hi)
			g_hit_list.actor[x] = actor_ref((u16)(image[a] | image[b] << 8));
	}
}

/* OURS. See hit_unpack. */
static void hit_pack(u8 *image)
{
	int x;

	for(x = 0; x < HIT_MAX; x++) {
		u16 v = actor_ref_addr(g_hit_list.actor[x]);

		image[HIT_BASE + x] = (u8)v;
		image[HIT_BASE + HIT_MAX + x] = (u8)(v >> 8);
	}
}

/* OURS. Image -> owned state. Words are copied as bytes: the host is
 * little-endian, as the guest is; slot links, s_game_refs and the hit
 * list actors become ActorRef. */
void game_unpack(const u8 *image)
{
	game_unpack_range(image, 0x0000, 0xffff);
}

/* OURS. Image -> owned state for the bytes in $lo..$hi only: guest code
 * that clears a block of zero page by index writes the image, and this
 * carries those bytes into their fields. */
void game_unpack_range(const u8 *image, u16 lo, u16 hi)
{
	int i;
	u32 a, end;

	for(i = 0; i < g_game_map_count; i++) {
		const MapEntry *e = &g_game_map[i];

		if(!e->host)
			continue;
		end = (u32)e->addr + (u32)e->width * e->count;
		for(a = e->addr; a < end; a++)
			if(a >= lo && a <= hi)
				e->host[a - e->addr] = image[a];
	}
	pool_swap_links((u8 *)g_actor_pool, lo, hi);
	hit_unpack(image, lo, hi);
	for(i = 0; i < GAME_REF_COUNT; i++)
		if(s_game_refs[i].addr >= lo && s_game_refs[i].addr + 1 <= hi)
			*s_game_refs[i].ref = actor_ref(*s_game_refs[i].ref);
}

/* OURS. Owned state -> image, ActorRefs as guest addresses; every other
 * byte of the image is left as it was. */
void game_pack(u8 *image)
{
	int i;

	for(i = 0; i < g_game_map_count; i++) {
		const MapEntry *e = &g_game_map[i];

		if(e->host)
			memcpy(image + e->addr, e->host, (size_t)e->width * e->count);
	}
	pool_swap_links(image + GOZ_POOL_BASE, 0, 0xffff);
	hit_pack(image);
	for(i = 0; i < GAME_REF_COUNT; i++) {
		u16 v = actor_ref_addr(*s_game_refs[i].ref);

		image[s_game_refs[i].addr] = (u8)v;
		image[s_game_refs[i].addr + 1] = (u8)(v >> 8);
	}
}

/* OURS. The guest's byte at addr, from its owner when it has one. For
 * guest code that reads RAM as data by address ($1FAF). */
u8 game_peek(u16 addr)
{
	static u8 *host[0x10000];
	static int ready;
	int i;

	if(!ready) {
		u32 a;

		for(i = 0; i < g_game_map_count; i++) {
			const MapEntry *e = &g_game_map[i];

			if(e->host)
				for(a = 0; a < (u32)e->width * e->count; a++)
					host[e->addr + a] = e->host + a;
		}
		ready = 1;
	}
	for(i = 0; i < GAME_REF_COUNT; i++)
		if(addr == s_game_refs[i].addr || addr == s_game_refs[i].addr + 1)
			return (u8)(actor_ref_addr(*s_game_refs[i].ref) >> (addr - s_game_refs[i].addr) * 8);
	if(addr >= HIT_BASE && addr < HIT_BASE + 2 * HIT_MAX)
		return (u8)(actor_ref_addr(g_hit_list.actor[(addr - HIT_BASE) % HIT_MAX])
			>> (addr >= HIT_BASE + HIT_MAX ? 8 : 0));
	if(addr >= GOZ_POOL_BASE && addr < GOZ_POOL_END) {
		u16 off = (u16)((addr - GOZ_POOL_BASE) % GOZ_OBJ_SIZE);

		if(off == 3 || off == 4)
			return (u8)(actor_next((u16)(addr - off)) >> (off - 3) * 8);
		if(off == 0x17 || off == 0x18)
			return (u8)(actor_prev((u16)(addr - off)) >> (off - 0x17) * 8);
	}
	return host[addr] ? *host[addr] : g_ram[addr];
}

/* OURS. A byte the cart loader streams into the image by address: into
 * g_ram, and into the g_game field that owns it. The ActorRef words are
 * left alone; the pool and the stage pack are the caller's (guest_ptr). */
void game_store(u16 addr, u8 v)
{
	static u8 *host[0x10000];
	static int ready;
	int i;

	if(!ready) {
		u32 a;

		for(i = 0; i < g_game_map_count; i++) {
			const MapEntry *e = &g_game_map[i];

			if(e->host < (u8 *)&g_game || e->host >= (u8 *)(&g_game + 1))
				continue;
			for(a = 0; a < (u32)e->width * e->count; a++)
				host[e->addr + a] = e->host + a;
		}
		for(i = 0; i < GAME_REF_COUNT; i++)
			host[s_game_refs[i].addr] = host[s_game_refs[i].addr + 1] = NULL;
		ready = 1;
	}
	g_ram[addr] = v;
	if(host[addr])
		*host[addr] = v;
}

/* OURS. No guest byte in two entries; returns the failure count. */
static int map_check_overlap(u8 *owner)
{
	int i, bad = 0;
	u32 a, end;

	memset(owner, 0, 0x10000);
	for(i = 0; i < g_game_map_count; i++) {
		const MapEntry *e = &g_game_map[i];

		end = (u32)e->addr + (u32)e->width * e->count;
		if(end > 0x10000) {
			printf("%s runs past $FFFF\n", e->name);
			bad++;
			continue;
		}
		for(a = e->addr; a < end; a++) {
			if(owner[a]) {
				printf("%s overlaps %s at $%04X\n", e->name,
					g_game_map[owner[a] - 1].name, (unsigned)a);
				bad++;
			}
			owner[a] = (u8)(i + 1);
		}
	}
	return bad;
}

/* OURS. Every u16 survives actor_ref and back, null stays ACTOR_NONE,
 * and slot k is k + 1. */
static int map_check_refs(void)
{
	u32 v;
	int k, bad = 0;

	for(v = 0; v < 0x10000; v++) {
		if(actor_ref_addr(actor_ref((u16)v)) != v) {
			if(bad < 4)
				printf("ref: $%04X does not round-trip\n", (unsigned)v);
			bad++;
		}
	}
	if(actor_ref(0) != ACTOR_NONE) {
		printf("ref: null is not ACTOR_NONE\n");
		bad++;
	}
	for(k = 0; k < ACTOR_MAX; k++) {
		if(actor_ref((u16)(GOZ_POOL_BASE + k * GOZ_OBJ_SIZE)) != k + 1) {
			printf("ref: slot %d is not %d\n", k, k + 1);
			bad++;
		}
	}
	return bad;
}

static u32 s_ref_n, s_ref_slot;
static u16 s_ref_other[16];
static int s_ref_other_n;

/* OURS. Census of what the links of live slots and the actor pointers
 * $3D/$3F/$56/$58 hold in a dump: slot starts, or other addresses. */
static void map_ref_census(const u8 *dump)
{
	static const u16 zp[] = { 0x3d, 0x3f, 0x56, 0x58 };
	u16 vals[ACTOR_MAX * 2 + 4];
	int n = 0, k, j;

	for(k = 0; k < ACTOR_MAX; k++) {
		const u8 *a = dump + GOZ_POOL_BASE + k * GOZ_OBJ_SIZE;

		if(a[4] == 0xff)
			continue;
		vals[n++] = (u16)(a[3] | a[4] << 8);
		vals[n++] = (u16)(a[0x17] | a[0x18] << 8);
	}
	for(k = 0; k < 4; k++)
		vals[n++] = (u16)(dump[zp[k]] | dump[zp[k] + 1] << 8);
	for(k = 0; k < n; k++) {
		ActorRef r = actor_ref(vals[k]);

		s_ref_n++;
		if(r >= 1 && r <= ACTOR_MAX) {
			s_ref_slot++;
			continue;
		}
		for(j = 0; j < s_ref_other_n && s_ref_other[j] != vals[k]; j++)
			;
		if(j == s_ref_other_n && j < 16)
			s_ref_other[s_ref_other_n++] = vals[k];
	}
}

/* OURS. unpack then pack must give back exactly the owned bytes: into a
 * zeroed image only they appear, over the dump the dump is unchanged,
 * and game_peek reads every byte of the dump from its owner. */
static int map_check_dump(const char *path, const u8 *owner)
{
	static u8 dump[0x10000], out[0x10000];
	FILE *f = fopen(path, "rb");
	size_t n;
	u32 a;
	int bad = 0;

	if(!f) {
		printf("%s: cannot open\n", path);
		return 1;
	}
	n = fread(dump, 1, sizeof(dump), f);
	fclose(f);
	if(n != sizeof(dump)) {
		printf("%s: %u bytes, not a 64 KiB image\n", path, (unsigned)n);
		return 1;
	}
	map_ref_census(dump);
	memset(&g_game, 0xa5, sizeof(g_game));
	memset(g_actor_pool, 0xa5, sizeof(g_actor_pool));
	memset(&g_hit_list, 0xa5, sizeof(g_hit_list));
	memset(&g_stage, 0xa5, sizeof(g_stage));
	game_unpack(dump);
	memset(out, 0, sizeof(out));
	game_pack(out);
	for(a = 0; a < 0x10000; a++) {
		u8 want = (owner[a] && g_game_map[owner[a] - 1].host) ? dump[a] : 0;

		if(out[a] != want) {
			if(bad < 4)
				printf("%s: $%04X packed %02X, want %02X\n", path,
					(unsigned)a, out[a], want);
			bad++;
		}
	}
	memcpy(out, dump, sizeof(out));
	game_pack(out);
	if(memcmp(out, dump, sizeof(out)) != 0) {
		printf("%s: pack over the dump changed it\n", path);
		bad++;
	}
	memcpy(g_ram, dump, sizeof(dump));
	for(a = 0; a < 0x10000; a++)
		if(owner[a] && g_game_map[owner[a] - 1].host)
			g_ram[a] = (u8)~dump[a];
	for(a = 0; a < 0x10000; a++) {
		if(game_peek((u16)a) != dump[a]) {
			if(bad < 4)
				printf("%s: peek $%04X gave %02X, want %02X\n", path,
					(unsigned)a, game_peek((u16)a), dump[a]);
			bad++;
		}
	}
	return bad ? 1 : 0;
}

/* OURS. goz_pc --map: print the table. goz_pc --maptest DUMP...: run
 * the checks. Exit code 0 = pass. */
int goz_map_main(int argc, char **argv)
{
	static u8 owner[0x10000];
	int i, bad, failed = 0;
	u32 a, mapped = 0, zp = 0, owned = 0;

	if(argc >= 2 && strcmp(argv[1], "--map") == 0) {
		for(i = 0; i < g_game_map_count; i++) {
			const MapEntry *e = &g_game_map[i];

			printf("%-28s $%04X %u %c %u %s\n", e->name, e->addr, e->width,
				e->is_signed ? 's' : 'u', e->count,
				e->host ? "owned" : "image");
		}
		return 0;
	}
	bad = map_check_overlap(owner);
	bad += map_check_refs();
	for(a = 0; a < 0x10000; a++) {
		if(owner[a]) {
			mapped++;
			owned += g_game_map[owner[a] - 1].host != NULL;
			if(a < 0x100)
				zp++;
		}
	}
	printf("map: %d entries, %u bytes (%u owned; zero page %u of 256), %d errors\n",
		g_game_map_count, (unsigned)mapped, (unsigned)owned, (unsigned)zp, bad);
	for(i = 2; i < argc; i++)
		failed += map_check_dump(argv[i], owner);
	printf("round trip: %d dumps, %d failed\n", argc - 2, failed);
	printf("refs: %u links and pointers, %u to slots; others:",
		(unsigned)s_ref_n, (unsigned)s_ref_slot);
	for(i = 0; i < s_ref_other_n; i++)
		printf(" $%04X", s_ref_other[i]);
	printf("\n");
	return (bad || failed) ? 1 : 0;
}
