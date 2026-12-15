#include "goz_types.h"
typedef unsigned short *pointer16;
typedef unsigned char bool;
#define true 1
#pragma warning(error: 4013)

#include <stdio.h>
#include <string.h>
int glog(const char *fmt, ...);

/* Ghidra: function type for indirect calls / jump tables */
typedef void code(void);
/* Ghidra: pack high,low bytes into a 16-bit word */
#define CONCAT11(hi, lo) ((ushort)((((ushort)(byte)(hi)) << 8) | (byte)(lo)))
/* Ghidra: carry out of unsigned 8-bit addition */
#define CARRY1(x, y) ((byte)(((ushort)(byte)(x) + (byte)(y)) >> 8))
/* The guest address space; owned state is packed into it (goz_map.h). */
byte g_ram[0x10000];
#include "goz_aud.h"
#include "goz_ram.h"
#include "goz_map.h"
#include "goz_actor.h"
#define GUEST_PTR(addr) guest_ptr((u16)(addr))
#define GUEST_ADDR(p) guest_addr(p)
/* The guest byte at a computed address that can reach the pool. */
#define RAM(addr) (*guest_ptr((u16)(addr)))
#define GUEST_LO(p) ((byte)GUEST_ADDR(p))
#define GUEST_HI(p) ((byte)(GUEST_ADDR(p) >> 8))

/*
 * Cart ROM image (host). Distinct from g_ram (64K guest workspace).
 * LNX: 64-byte Handy header + raw cart bytes. We keep cart bytes only.
 * gates.lnx = 128KB, page size 512 (header LE @+4).
 */
#define GOZ_LNX_HDR     64
#define GOZ_ROM_MAX     0x80000 /* 512KB enough for stock + homebrew */
byte g_rom[GOZ_ROM_MAX];
unsigned g_rom_size;       /* bytes in g_rom[] */
unsigned g_rom_pagesz;     /* bytes/page from LNX (gates: 512) */
byte g_cart_page;          /* current cart page (FUN_428d) */
unsigned g_cart_off;       /* byte offset within page (FCB2 stream) */

/*
 * Host oneshot PCM (audio.c). rate_hz/gain <= 0 -> GOZ_PCM_RATE_HZ /
 * GOZ_PCM_GAIN (default rate 3000 Hz; override /DGOZ_PCM_RATE_HZ=N).
 */
void goz_pcm_play(const signed char *src, int nsamp, int rate_hz, int gain);
void goz_pcm_stop(void);
int goz_pcm_playing(void);
int goz_pcm_pos(void);
/*
 * Digi wrote $FDA7/$FDB7 this object pass. Soft Suzy / blit may keep pen 7
 * lit (brain eyes). Cleared at update_objects entry -- not all $20 fades.
 */
byte g_digi_eye_lit;
#include "goz_base.c"

byte DAT_fc92;
#define DAT_40cd (g_ram[0x40cd])
#define DAT_fda8 (g_ram[0xfda8]) /* GREEN8 */
#define DAT_fdac (g_ram[0xfdac]) /* GREEN12 */
#define DAT_fdb8 (g_ram[0xfdb8]) /* BLUERED8 */
#define DAT_fdbc (g_ram[0xfdbc]) /* BLUERED12 */
byte DAT_fcb1;
byte DAT_fcb0;
#define DAT_0371 (g_ram[0x0371])
#define DAT_35f6 (g_ram[0x35f6]) /* $35F6: RNG $1FAF reads it as table data */
/*
 * Audio / Mikey soft state -- MUST be g_ram aliases, not 1-byte C globals.
 * Guest indexes these as arrays / columns (e.g. STA $39BE,X with X=slot+$38
 * clears a voice column). Lone BSS symbols made (&DAT_39be)[slot+0x38] walk
 * into neighboring globals and zeroed DAT_0036 (killed shots after bomb SFX).
 * SFX id tables live in resident cart image (@$1CCA..); voice workspace
 * @$39B4..$3A57; AUD VOL mute @$FD25+chan*8; music voice tags @$3F34.. .
 * (&DAT_xxxx)[i] -> &g_ram[addr] + i == g_ram[addr+i].
 */
#define DAT_1cca (g_ram[0x1cca]) /* SFX priority table (id $00..$0E) */
#define DAT_1cd9 (g_ram[0x1cd9]) /* SFX stream ptr lo */
#define DAT_1ce8 (g_ram[0x1ce8]) /* SFX stream ptr hi */
#define DAT_35c9 (g_ram[0x35c9])
#define DAT_3a56 (g_ram[0x3a56])
#define DAT_3a57 (g_ram[0x3a57])
#define DAT_fd19 (g_ram[0xfd19]) /* timer 6 -- not AUD channel */
#define DAT_fd18 (g_ram[0xfd18])
/* AUD $FD20..$FD3F: use goz_aud_read/write (no DAT_fd2x/3x macros). */
#define DAT_39b4 (g_ram[0x39b4])
#define DAT_39b9 (g_ram[0x39b9]) /* voice priority[4] */
#define DAT_3a52 (g_ram[0x3a52])
#define DAT_39be (g_ram[0x39be]) /* voice column base (stride 4 / +8 fields) */
#define DAT_3a4a (g_ram[0x3a4a]) /* stream ptr lo[4] */
#define DAT_3a4e (g_ram[0x3a4e]) /* stream ptr hi[4] */
#define DAT_39b5 (g_ram[0x39b5]) /* Mikey AUD base off 00/08/10/18 */
#define DAT_3a35 (g_ram[0x3a35])
#define DAT_3a33 (g_ram[0x3a33])
#define DAT_3a34 (g_ram[0x3a34])
#define DAT_3a32 (g_ram[0x3a32])
#define DAT_39c2 (g_ram[0x39c2])
#define DAT_39fe (g_ram[0x39fe])
#define DAT_3a02 (g_ram[0x3a02])
#define DAT_3a06 (g_ram[0x3a06])
#define DAT_3a0a (g_ram[0x3a0a])
#define DAT_3a0e (g_ram[0x3a0e])
#define DAT_3a12 (g_ram[0x3a12])
#define DAT_3a16 (g_ram[0x3a16])
#define DAT_3a1a (g_ram[0x3a1a])
#define DAT_3a1e (g_ram[0x3a1e])
#define DAT_3a22 (g_ram[0x3a22])
#define DAT_3a26 (g_ram[0x3a26])
#define DAT_3a2a (g_ram[0x3a2a])
#define DAT_3a2e (g_ram[0x3a2e])
#define DAT_3a46 (g_ram[0x3a46])
#define DAT_39ca (g_ram[0x39ca])
#define DAT_39ce (g_ram[0x39ce])
#define DAT_39d2 (g_ram[0x39d2])
#define DAT_39c6 (g_ram[0x39c6]) /* soft L8SHFT[4] -> Mikey +3 */
#define DAT_39d6 (g_ram[0x39d6]) /* soft backup/period mirror[4] */
#define DAT_39da (g_ram[0x39da]) /* soft VOL[4] -> Mikey +0 */
#define DAT_39de (g_ram[0x39de]) /* pitch-slide add lo column */
#define DAT_39e2 (g_ram[0x39e2]) /* pitch-slide add hi column */
#define DAT_3a36 (g_ram[0x3a36]) /* soft CTL[4] -> Mikey */
#define DAT_3a3a (g_ram[0x3a3a]) /* soft BACKUP/period[4] */
#define DAT_3a3e (g_ram[0x3a3e]) /* soft FEEDBACK[4] */
#define DAT_3a42 (g_ram[0x3a42]) /* soft MISC[4] */
#define DAT_3f34 (g_ram[0x3f34]) /* music voice busy[4] */
#define DAT_3f38 (g_ram[0x3f38]) /* music claimed voice slot[4] */
#define DAT_3f41 (g_ram[0x3f41])
#define DAT_3f45 (g_ram[0x3f45])
#define DAT_3f49 (g_ram[0x3f49])
#define DAT_3f4d (g_ram[0x3f4d])
#define DAT_3f51 (g_ram[0x3f51])
#define DAT_3f55 (g_ram[0x3f55])
#define DAT_3f59 (g_ram[0x3f59])
#define DAT_3f5d (g_ram[0x3f5d])
#define DAT_3f61 (g_ram[0x3f61])
#define DAT_3f65 (g_ram[0x3f65])
#define DAT_3f69 (g_ram[0x3f69])
#define DAT_3f6d (g_ram[0x3f6d]) /* pattern ptr lo[4] */
#define DAT_3f71 (g_ram[0x3f71]) /* pattern ptr hi[4] */
#define DAT_3f75 (g_ram[0x3f75]) /* note timer lo[4] */
#define DAT_3f79 (g_ram[0x3f79]) /* note timer hi[4] */
#define DAT_3f7d (g_ram[0x3f7d]) /* note duration lo[4] */
#define DAT_3f81 (g_ram[0x3f81]) /* note duration hi[4] */
#define DAT_3f85 (g_ram[0x3f85]) /* meta opcode byte */
#define DAT_3f86 (g_ram[0x3f86]) /* meta arg / flags */
#define DAT_3f87 (g_ram[0x3f87])
#define DAT_3f8b (g_ram[0x3f8b]) /* pending voice-claim flag[4] */
#define DAT_3f8f (g_ram[0x3f8f])
#define DAT_3f93 (g_ram[0x3f93])
#define DAT_3f94 (g_ram[0x3f94])
#define DAT_3f95 (g_ram[0x3f95])
#define DAT_3f96 (g_ram[0x3f96])
#define DAT_3f9a (g_ram[0x3f9a])
#define DAT_3f9e (g_ram[0x3f9e])
#define DAT_3fa2 (g_ram[0x3fa2])
#define DAT_3fa6 (g_ram[0x3fa6])
#define DAT_3faa (g_ram[0x3faa])
#define DAT_3fae (g_ram[0x3fae])
#define DAT_3fb2 (g_ram[0x3fb2])
#define DAT_3fb6 (g_ram[0x3fb6])
#define DAT_3fba (g_ram[0x3fba])
#define DAT_3fbe (g_ram[0x3fbe])
#define DAT_3fc2 (g_ram[0x3fc2])
#define DAT_3fc6 (g_ram[0x3fc6]) /* song base lo */
#define DAT_3fc7 (g_ram[0x3fc7]) /* song base hi */
#define DAT_3fc8 (g_ram[0x3fc8])
#define DAT_3fd3 (g_ram[0x3fd3])
#define DAT_3fd4 (g_ram[0x3fd4])
#define DAT_3fd9 (g_ram[0x3fd9])
#define DAT_3fda (g_ram[0x3fda])
#define DAT_3fe7 (g_ram[0x3fe7])
#define DAT_3fe8 (g_ram[0x3fe8])
#define DAT_3ff1 (g_ram[0x3ff1])
#define DAT_3ff2 (g_ram[0x3ff2])
#define DAT_3ffb (g_ram[0x3ffb])
#define DAT_3ffc (g_ram[0x3ffc])
#define DAT_4003 (g_ram[0x4003])
#define DAT_4004 (g_ram[0x4004])
#define DAT_4005 (g_ram[0x4005])
#define DAT_4006 (g_ram[0x4006])
#define DAT_40ab (g_ram[0x40ab]) /* music stream base index[4] */
int g_godmode = 0;
int g_damage_enable=1;

/*
 * The one call cycle: the game and screen loops (main_loop_tick, FUN_0dc2,
 * FUN_0c4b, FUN_1064, FUN_0f9d ...) call one another. Every other function
 * comes after the functions it calls; these three are called first.
 */
void main_loop_frame(void);
byte FUN_0699(void);
void FUN_1064(void);
/* Host unrolled dock-exit fade (guest $0954 nested under $0F3C).
 * 0=off, 1=lerp to black ($9B), 2=black hold (guest $0F94 #$10). */
static byte s_dock_exit_fade = 0;
static byte s_dock_exit_settle = 0;
/* Host unroll of guest FUN_0de7 land cutscene (LAB_0e8f / LAB_0e97). */
static byte s_dock_land_phase = 0;
static byte s_dock_land_settle = 0;
static byte s_dock_land_skip_score = 0; /* 1 = entered via $88 (skip FUN_225e) */
/* Set only by t$4A arrive / $88 zap -- NOT by FUN_0f53 death $15. */
static byte s_dock_land_arm = 0;
/*
 * How the dock was entered, which says what follows the fly-out's load:
 * the portal's $053F JSR $0DE7 returns into the rest of the main loop
 * pass ($0545..); the death's $0568 JSR $0F53 into STZ $13 and $0515.
 * 0 for a dock loaded from a dump.
 */
#define DOCK_VIA_PORTAL 1
#define DOCK_VIA_DEATH  2
static byte s_dock_via = 0;
/* 1 while the $10 coda's FUN_0954 fade runs, a pass a tick ($055B). */
static byte s_coda_fade = 0;
/* Host dock level-select memory for R reload. -1 = never used +/-;
 * else last idx from goz_dock_set_stage. Not taken from dump $87. */
static int s_dock_stage_override = -1;
/*
 * Host attract FSM -- guest title/menu/intro nest FUN_0f9d/FUN_0fae and
 * soft-lock under SDL (no Present / apply_sdl_joystick). Unroll across
 * goz_host_frame ticks. OFF = normal main_loop_frame gameplay.
 */
#define GOZ_ATTRACT_OFF         0
#define GOZ_ATTRACT_TITLE       1 /* FUN_0dc2 $2F=2 */
#define GOZ_ATTRACT_MENU        2 /* FUN_0c4b menu wait $2F=4 */
#define GOZ_ATTRACT_PW_DELAY    3 /* Option held: guest 5x FUN_0fae */
#define GOZ_ATTRACT_PASSWORD    4 /* FUN_1064 frame step */
#define GOZ_ATTRACT_JOY_REL     5 /* wait fcb0 clear after A/B */
#define GOZ_ATTRACT_PORTAL      6 /* $2F=1 wait (~78) / any button */
#define GOZ_ATTRACT_BRAIN       7 /* $2F=38 wait (~150) / any button */
#define GOZ_ATTRACT_BRAIN_FADE  8 /* guest FUN_0954 after brain (timer end) */
#define GOZ_ATTRACT_DOCK_SETUP  9 /* LAB_0cde..elev arm */
#define GOZ_ATTRACT_DOCK_ELEV   10 /* wait $17 then pilot arm */
#define GOZ_ATTRACT_DOCK_PILOT  11 /* wait $1A */
#define GOZ_ATTRACT_DOCK_BOARD  12 /* guest FUN_0f92 (5 frames) then board */
#define GOZ_ATTRACT_DOCK_FLY    13 /* $1C auto-fly; wait $85 */
#define GOZ_ATTRACT_DOCK_FADE   14 /* SFX $0B + fade via goz_dock_exit */
#define GOZ_ATTRACT_PW_FAIL_REL 15 /* wait A/B up after SFX $05; then menu */
static byte s_attract_phase = GOZ_ATTRACT_OFF;
static byte s_attract_timer = 0;
static byte s_attract_saved_2f = 4;
static byte s_attract_ab = 0; /* fcb0&3 at menu leave (B=>$63=1) */
static byte s_ai_carry; /* the carry update_objects dispatches an AI with */
static byte s_walk_abort; /* a tail JMP $1FC9/$1FC1 killed: update_objects ends */
u32 g_guest_passes; /* OURS. goz_test: $0515/$0F9D passes, JOY_REL's $0C9D waits */
u32 g_play_passes; /* OURS. The $0515 ones alone */
static byte s_jmp_0501; /* t$26 took JMP $0501: FUN_0f9d ends, the host restarts */
static u16 s_gameover_passes; /* FUN_0f9d passes left in game over ($0DC2) */
static byte s_menu_key_up_wait; /* the menu ignores keys until $FCB0 reads 0 */
static byte s_36e4_carry; /* audio_voice's guest carry out: 1 = no voice claimed */
static byte s_1cad_carry; /* FUN_1cad's carry out; $FF muted (the caller's) */
/* OURS. goz_test's golden replay feeds what Gearlynx's $1FAF returned and
 * $1CAD's carry out: both follow the sound engine's clock (README-agent
 * 7.1). NULL in the game. */
u8 (*g_feed_1faf)(u8 v);
u8 (*g_feed_1cad)(u8 c);
//#pragma warning(disable:4101)
#pragma warning(disable:4996)

/*
 * Cart-resident bank after the title blob: cart @$0B67 == RAM @$0400.
 * Holds FUN_0968 color table @$0981 + templates, score SCBs, pool seeds
 * @$33D0, SCB template @$35CA, and other tables load_stage needs. Stops
 * before object pool @$4450. Not a RAM dump -- bytes from gates.lnx.
 */
#define GOZ_CART_RESIDENT_OFF  0x0b67u
#define GOZ_CART_RESIDENT_RAM  0x0400u
#define GOZ_CART_RESIDENT_LEN  0x4050u /* $0400 .. $444F */

/*
 * Brain digi PCM bake: guest @$8DA3 streams @$7A90 len $12D6 x3 passes
 * with ROR attenuation ($5D = pass). Host expands once into s_digi_pcm.
 */
#define GOZ_DIGI_SAMP_LEN 0x12d6
#define GOZ_DIGI_PASSES 3
#define GOZ_DIGI_PCM_LEN (GOZ_DIGI_SAMP_LEN * GOZ_DIGI_PASSES)
static signed char s_digi_pcm[GOZ_DIGI_PCM_LEN];

/* Guest $21CE / $21CC knock deltas (octet index from $24A8). */
static const byte s_knock_x[16] = {
	0x00, 0x02, 0x04, 0x02, 0x00, 0xfe, 0xfc, 0xfe,
	0x03, 0x03, 0x00, 0xfd, 0xfd, 0xfd, 0x00, 0x03
};
static const byte s_knock_y[16] = {
	0xfc, 0xfe, 0x00, 0x02, 0x04, 0x02, 0x00, 0xfe,
	0xfc, 0xfe, 0x03, 0x03, 0x00, 0xfd, 0xfd, 0xfd
};

static byte goz_rd16_lo(ushort a) { return RAM(a); }
static byte goz_rd16_hi(ushort a) { return RAM(a + 1); }

/*
 * goz_attract_active - OURS. The host attract phase (GOZ_ATTRACT_*), 0 in
 * gameplay: the attract and cold boot, unrolled to be SDL-safe.
 *
 * Guest $0400: hw init -> FUN_0765 -> FUN_0c4b (menu) -> load_stage -> play.
 * Guest game-over: FUN_0dc2 title ($2F=2, timed) -> FUN_0765 -> FUN_0c4b.
 * Nested FUN_0fae/FUN_0f9d/FUN_1064 soft-lock under SDL -- phases below.
 * Dump load leaves attract OFF (jump into mid-run state).
 */
int goz_attract_active(void)
{
	return s_attract_phase;
}

/*
 * suzy_wait_blit - Suzy blit / display handoff (NOT vblank).
 * Original: FUN_0576 ($0576).
 *
 * DAT_fc92 is Suzy SPRSYS ($FC92). Bit 0 (SPRITEWORKING) is set while the
 * sprite engine is painting; this routine busy-waits until that bit clears.
 *
 * Real 65C02 at $0576 (goz_asm.txt / Gear):
 *   - VOFF $FC06/7 <- camera $C8/$C9 (also mirrored @$4459)
 *   - SCBNEXT $FC10/11 <- $4450 (display-list head / pool base)
 *   - VIDBAS $FC08/9 <- $36AC/$36AD (active render buffer)
 *   - STZ $FD90 (SDONEACK), kick SPRGO ($FC91)=1, STZ $FD91 (CPUSLEEP)
 *   - Poll SPRSYS ($FC92) bit0 until sprites finish
 *   - Flip ($05B2): $36B4 ^= $80 picks $36B0/$36B2[bit 7] as the next
 *     render buffer $36AC/$36AD, the old one moves to $36AE/$36AF; then
 *     TRB #$20 and wait for the VBL IRQ to set bit 5 again. Objects read
 *     $36AD as scratch-page base (t$5A board), so the flip is kept.
 *   - If $9C!=0: copy 32B $0320 -> $FDA0 (LDA ($00),Y / STA $FDA0,Y @$0608),
 *     then STZ $9C. Ghidra dropped this as "unreachable" -- it is live.
 * Soft Suzy / ship colors depend on that push; FUN_0b7f sets $9C after lerp.
 */
void suzy_wait_blit(void)

{
	byte y;

	g_actor_pool[0].y = g_game.camera.y;
	/* Phase 0: no Suzy hardware - do not spin on DAT_fc92. */
	DAT_fc92 = (byte)(DAT_fc92 & (byte)~1);

	g_game.video.flip = (byte)(g_game.video.flip ^ 0x80);
	y = (byte)(g_game.video.flip >> 7);
	g_game.video.shown_base = g_game.video.draw_base;
	g_game.video.draw_base = (u16)(g_game.video.buf_lo[y] | g_game.video.buf_hi[y] << 8);
	g_game.video.flip = (byte)(g_game.video.flip | 0x20);

	/* Guest $05FA..$0610 -- push working palette bank to Mikey. */
	if(g_game.palette.dirty != 0) {
		byte eye_g = g_ram[0xfda7];
		byte eye_br = g_ram[0xfdb7];

		g_game.cart.dst = 0x0320;
		y = 0x1f;
		do {
			g_ram[(ushort)(0xfda0 + y)] = g_ram[(ushort)(0x320 + y)];
			y--;
		} while((char)y >= 0);
		/*
		 * Digi STA $FDB7 after 0b7f; push would wipe pen 7. Restore only
		 * when digi wrote eyes this pass (not dock / other $20 fades).
		 */
		if(g_digi_eye_lit) {
			g_ram[0xfda7] = eye_g;
			g_ram[0xfdb7] = eye_br;
		}
		g_game.palette.dirty = 0;
	}
}

byte FUN_06ff(void)

{
	byte bVar1;

	bVar1 = DAT_fcb0 ^ g_game.session.pause_pad;
	g_game.session.pause_pad = DAT_fcb0;
	return bVar1 & DAT_fcb0;
}

byte FUN_0715(void)

{
	byte bVar1;

	bVar1 = DAT_fcb1 ^ g_game.session.opt_pad;
	g_game.session.opt_pad = DAT_fcb1;
	return bVar1 & DAT_fcb1;
}

void FUN_07bb(void)

{
	char cVar1;

	cVar1 = 3;
	do {
		g_game.ship.weapons[cVar1] = 0;
		cVar1 = cVar1 + -1;
	} while(-1 < cVar1);
	return;
}

/*
 * FUN_0926 - clear HUD color banks and push palette to Mikey.
 * Guest $0926. Zeros $300..$31F and $320..$33F, TRB #$20 @$36B4, then spins
 * until ($36B4 & $20) is set again (display/Suzy handoff). Ghidra turned that
 * wait into `while(true)` and dropped the $0320->$FDA0 copy. PC: skip the
 * hardware wait (same pattern as suzy_wait_blit), keep the copy + $9C=1.
 */
void FUN_0926(void)

{
	byte bVar1;

	bVar1 = 0x1f;
	do {
		g_ram[(ushort)(bVar1 + 0x300)] = 0;
		g_ram[(ushort)(bVar1 + 0x320)] = 0;
		bVar1 = bVar1 - 1;
	} while(-1 < (char)bVar1);

	g_game.video.flip = (byte)(g_game.video.flip & (byte)~0x20);
	/* Guest: do { LDA $36B4; AND #$20; BEQ } while bit5 clear. No flip IRQ. */

	g_game.cart.dst = 0x0320;
	bVar1 = 0x1f;
	do {
		g_ram[(ushort)(0xfda0 + bVar1)] = g_ram[(ushort)(0x320 + bVar1)];
		bVar1 = bVar1 - 1;
	} while(-1 < (char)bVar1);
	g_game.palette.dirty = 1;
}

/*
 * FUN_0968 - guest $0968. Load 32-byte color target bank into $0300..$033F
 * from template table @$0981 (word ptrs). Index 0 = black fade ($099F);
 * stage stream / $0DBA pick the rest. Sets $9B so $0B7F lerps $320 toward
 * targets and flags $9C for the $0576 Mikey push.
 *
 * Ghidra left DAT_0981/DAT_0982 as fake C bytes -- those were always 0, so
 * this copied g_ram[0..] and never applied real templates (ship went black
 * after dock exit). Read the table from g_ram.
 */
void FUN_0968(char param_1)

{
	byte bVar1;
	byte idx;
	ushort ptr;

	idx = (byte)(param_1 << 1);
	ptr = (ushort)(g_ram[(ushort)(0x0981 + idx)] |
		(g_ram[(ushort)(0x0982 + idx)] << 8));
	g_game.scratch.tmp[0] = (byte)ptr;
	g_game.scratch.tmp[1] = (byte)(ptr >> 8);
	bVar1 = 0x1f;
	g_game.hud.anim_busy = 0x1f;
	do {
		g_ram[(ushort)(0x300 + bVar1)] = RAM(ptr + bVar1);
		bVar1 = bVar1 - 1;
	} while(-1 < (char)bVar1);
	return;
}

byte FUN_0bdb(byte param_1, u8 param_2)

{
	param_1 = param_1 & 0xf;
	if(param_1 != g_game.scratch.tmp[0]) {
		if(param_1 < g_game.scratch.tmp[0]) {
			g_game.hud.anim_busy = param_2;
			return param_1 + 1 & 0xf;
		}
		param_1 = param_1 - 1;
		g_game.hud.anim_busy = param_2;
	}
	return param_1;
}

/*
 * FUN_0b7f - guest $0B7F. Nibble-lerp $0320/$0330 toward $0300/$0310.
 * If $07 < 0, only run when ($08 & 7) == 0 (throttle). When $9B busy:
 * one step via FUN_0BDB, set $9C so suzy_wait_blit pushes to $FDA0.
 */
void FUN_0b7f(void)

{
	u8 uVar1;
	char cVar2;
	byte bVar3;

	/* Guest: BPL skip; BMI path: AND $08/#$07 / BEQ continue / RTS. */
	if((char)g_game.palette.fade < 0 && (g_game.camera.frame & 7) != 0) {
		return;
	}
	if(g_game.hud.anim_busy != 0) {
		g_game.hud.anim_busy = 0;
		bVar3 = 0xf;
		do {
			g_game.scratch.tmp[0] = g_ram[(ushort)(0x300 + bVar3)] & 0xf;
			/* A = $320,X; Y = 1 (reload $9B if stepped) */
			uVar1 = FUN_0bdb(g_ram[(ushort)(0x320 + bVar3)], 1);
			g_ram[(ushort)(0x320 + bVar3)] = uVar1;
			g_game.scratch.tmp[0] = g_ram[(ushort)(0x310 + bVar3)] & 0xf;
			g_game.scratch.tmp[1] = FUN_0bdb(g_ram[(ushort)(0x330 + bVar3)], 1);
			g_game.scratch.tmp[0] = g_ram[(ushort)(0x310 + bVar3)] >> 4;
			cVar2 = FUN_0bdb(g_ram[(ushort)(0x330 + bVar3)] >> 4, 1);
			g_ram[(ushort)(0x330 + bVar3)] =
				(byte)((cVar2 << 4) | g_game.scratch.tmp[1]);
			bVar3 = bVar3 - 1;
		} while(-1 < (char)bVar3);
		g_game.palette.dirty = 1;
	}
	return;
}

/* FUN_0d6c - set dock tube clamps: Ymax=$89=$E6, Ymin=$8A=$D4, Xmin=$8B=$39 */
void FUN_0d6c(void)

{
	g_game.dock.y_max = 0xe6;
	g_game.dock.y_min = 0xd4;
	g_game.dock.x_min = 0x39;
	return;
}

/*
 * FUN_1044 - unpack one password table byte into $78+Y / $78+Y-1.
 * Guest: LDA $0FC6,X / LSR*4 -> ($78),Y / AND #$0F -> ($78),Y-1.
 */
void FUN_1044(byte param_1, byte param_2)

{
	byte bVar1;

	bVar1 = g_ram[(ushort)(0x0fc6 + param_1)];
	g_game.password.trial[param_2] = bVar1 >> 4;
	g_game.password.trial[(byte)(param_2 - 1)] = bVar1 & 0xf;
	return;
}

/*
 * FUN_103c - unpack stage password from g_ram@$0FC6 into $78..$7B.
 * Guest: X=idx<<1, Y=3; unpack table,X to $78,Y / $78,Y-1; DEY#2; INX;
 * unpack second byte to $79/$78. Table stores screen order as nibbles
 * (RAZE=$50A2 -> $7B..$78 = R,A,Z,E) but writes land reversed in mem
 * ($78..$7B = E,Z,A,R). Match / HUD use that mem order; screen L->R is
 * $77..$74. Alphabet 0..10 = A B E N O R S T X Y Z.
 *
 * Host bugs that scrambled death re-dock (RAZE->AAZE, BOTZ garble):
 * 1) (&DAT_0fc6) is orphan .bss -- must read g_ram[$0FC6+X] (same class
 *    as DAT_14dc). Savestate load leaves $74 correct; FUN_0d79 re-unpack
 *    on death then poisons $78..$7B from host zeros / garbage.
 * 2) Ghidra kept Y=3 for the second byte, overwriting $7B/$7A instead of
 *    DEY#2 -> $79/$78. Even with g_ram, only two slots were written.
 */
void FUN_103c(char param_1)

{
	byte x;

	x = (byte)(param_1 << 1);
	/* Y=3: first table byte -> $7B/$7A */
	FUN_1044(x, 3);
	/* Guest DEY DEY / INX: second byte -> $79/$78 */
	FUN_1044((byte)(x + 1), 1);
	return;
}

byte FUN_1156(void)

{
	byte bVar1;

	g_game.scratch.tmp[0] = DAT_fcb0 ^ 0xff;
	bVar1 = g_game.scratch.tmp[0] ^ g_game.password.pad_last;
	g_game.password.pad_last = g_game.scratch.tmp[0];
	return bVar1 ^ 0xff | g_game.scratch.tmp[0];
}

/*
 * FUN_11a3 - load actor's extents into box ($E8..$EB) and clip to screen
 * space (box.off if off-screen). Guest $11A3; box.actor is its $41/$42.
 * Y' = Y - $9D (16-bit); X absolute. Flip extents via SPRCTL0 $10/$20.
 * The extents go into $E8..$EB first and each is overwritten with its
 * bound before it is tested, so an early off-screen exit leaves the
 * bounds it did not reach holding this object's extents.
 */
void FUN_11a3(u16 actor)
{
	byte *obj;
	byte ext_t, ext_r, ext_b, ext_l;
	byte tmp;
	ushort y;
	ushort x;
	ushort t;
	char thi;

	g_game.box.actor = actor;
	obj = GUEST_PTR(actor);
	g_game.box.off = 0;
	ext_t = obj[0x1b];
	ext_r = obj[0x1c];
	ext_b = obj[0x1d];
	ext_l = obj[0x1e];
	if((obj[0] & 0x20) != 0) {
		tmp = ext_r;
		ext_r = ext_l;
		ext_l = tmp;
	}
	if((obj[0] & 0x10) != 0) {
		tmp = ext_t;
		ext_t = ext_b;
		ext_b = tmp;
	}
	g_game.box.top = ext_t;
	g_game.box.right = ext_r;
	g_game.box.bottom = ext_b;
	g_game.box.left = ext_l;

	/* Y' = Y - $9D */
	y = (ushort)(obj[9] | ((ushort)obj[10] << 8));
	y = (ushort)(y - 0x9d);
	g_game.scratch.tmp[0] = (byte)y;
	g_game.scratch.tmp[1] = (byte)(y >> 8);

	/* top: Y' - ext_t -> $E8; hi==0 && >=$C8 or hi>0 -> EC; hi<0 -> 0 */
	t = (ushort)(y - ext_t);
	thi = (char)(t >> 8);
	g_game.box.top = (byte)t;
	if(thi == 0) {
		if(g_game.box.top >= 0xc8) {
			g_game.box.off = 1;
			return;
		}
	} else if(thi > 0) {
		g_game.box.off = 1;
		return;
	} else {
		g_game.box.top = 0;
	}

	/* bot: Y' + ext_b -> $EA; clamp $C7; hi<0 -> EC */
	t = (ushort)(y + ext_b);
	thi = (char)(t >> 8);
	g_game.box.bottom = (byte)t;
	if(thi == 0) {
		if(g_game.box.bottom >= 0xc8)
			g_game.box.bottom = 0xc7;
	} else if(thi < 0) {
		g_game.box.off = 1;
		return;
	} else {
		g_game.box.bottom = 0xc7;
	}

	/* X left: X - ext_l -> $EB; hi==0 && >=$A0 or hi>0 -> EC; hi<0 -> 0 */
	x = (ushort)(obj[7] | ((ushort)obj[8] << 8));
	g_game.scratch.tmp[0] = (byte)x;
	g_game.scratch.tmp[1] = (byte)(x >> 8);
	t = (ushort)(x - ext_l);
	thi = (char)(t >> 8);
	g_game.box.left = (byte)t;
	if(thi == 0) {
		if(g_game.box.left >= 0xa0) {
			g_game.box.off = 1;
			return;
		}
	} else if(thi > 0) {
		g_game.box.off = 1;
		return;
	} else {
		g_game.box.left = 0;
	}

	/* X right: X + ext_r -> $E9; clamp $9F; hi<0 -> EC */
	t = (ushort)(x + ext_r);
	thi = (char)(t >> 8);
	g_game.box.right = (byte)t;
	if(thi == 0) {
		if(g_game.box.right >= 0xa0)
			g_game.box.right = 0x9f;
	} else if(thi < 0) {
		g_game.box.off = 1;
		return;
	} else {
		g_game.box.right = 0x9f;
	}
}

void FUN_12a7(void)

{
	/* Blank glyph = digit table index 10 @$14E6/$14F1 (in g_ram, not .bss). */
	RAM(g_game.scratch.ptr + 5) = g_ram[0x14e6];
	RAM(g_game.scratch.ptr + 6) = g_ram[0x14f1];
	g_game.scratch.ptr = actor_next(g_game.scratch.ptr);
	return;
}

void FUN_129d(byte param_1)

{
	if((g_game.hud.digits_on == 0) && (param_1 == 0)) {
		FUN_12a7();
		return;
	}
	g_game.hud.digits_on = 1;
	RAM(g_game.scratch.ptr + 5) = g_ram[(ushort)(0x14dc + param_1)];
	RAM(g_game.scratch.ptr + 6) = g_ram[(ushort)(0x14e7 + param_1)];
	g_game.scratch.ptr = actor_next(g_game.scratch.ptr);
	return;
}

void FUN_128c(byte param_1)

{
	/* Guest PHX only preserves X for caller; not a real 2nd arg */
	FUN_129d(param_1 >> 4);
	FUN_129d(param_1 & 0xf);
	return;
}

void FUN_1281(void)

{
	char cVar1;

	cVar1 = 3;
	do {
		FUN_128c(g_game.session.score[cVar1]);
		cVar1 = cVar1 + -1;
	} while(-1 < cVar1);
	return;
}

/*
 * FUN_1265 - bind score BCD $32..$35 -> digit glyphs @$14F2.
 * Display order: $35,$34,$33,$32 (MSB->LSB), each byte two BCD digits via
 * FUN_128c -> FUN_129d -> tables $14DC/$14E7 (same as dock lives).
 * $63==0: two leading blank glyphs (FUN_12a7x2) then 8 digits.
 * $63!=0: FUN_1281 (no blanks) + trailing 0.
 */
void FUN_1265(void)

{
	g_game.hud.digits_on = 0;
	g_game.scratch.ptr = 0x14f2;
	if(g_game.session.difficulty != 0) {
		FUN_1281();
		FUN_128c(0);
		return;
	}
	FUN_12a7();
	FUN_12a7();
	FUN_1281();
}

/*
 * FUN_1662 - on-screen test (guest $1662). Returns 6502 C: 1=SEC cull,
 * 0=CLC keep. Call site $1617 BCC keep / BCS -> FUN_362a.
 *
 * Bounds (16-bit, after optional flip of extents via SPRCTL0 $10/$20):
 *   cull if (Y - e8) >= $016C
 *   cull if (Y + ea) <  $0098
 *   X' = X + $03E8
 *   cull if (X' + e9) <  $03E3
 *   cull if (X' - eb) >= $04C4
 * else keep.
 *
 * Prior host body was Ghidra flag soup and returned leftover SBC bytes
 * instead of C — high-X shots ($0Bxx+) stayed live forever (pool starve).
 */
u8 FUN_1662(void)

{
	Actor *a;
	u8 e8;
	u8 e9;
	u8 ea;
	u8 eb;
	u8 tmp;
	u16 y;
	u16 x;
	u16 t;

	a = cur_actor();
	e8 = a->ext[0];
	e9 = a->ext[1];
	ea = a->ext[2];
	eb = a->ext[3];
	if((a->sprctl0 & 0x20) != 0) {
		tmp = e9;
		e9 = eb;
		eb = tmp;
	}
	if((a->sprctl0 & 0x10) != 0) {
		tmp = e8;
		e8 = ea;
		ea = tmp;
	}
	g_game.box.top = e8;
	g_game.box.right = e9;
	g_game.box.bottom = ea;
	g_game.box.left = eb;

	y = a->y;
	t = (u16)(y - e8);
	g_game.scratch.tmp[0] = (u8)y;
	g_game.scratch.tmp[1] = (u8)(y >> 8);
	g_game.box.edge = t;
	if(t >= 0x016c)
		return 1; /* SEC - LAB_16ce */

	t = (u16)(y + ea);
	g_game.box.edge = t;
	if(t < 0x0098)
		return 1; /* SEC */

	/* CLC ADC #$E8 / ADC #$03 == X + $03E8 */
	x = a->x;
	x = (u16)(x + 0x03e8);
	g_game.scratch.tmp[0] = (u8)x;
	g_game.scratch.tmp[1] = (u8)(x >> 8);

	t = (u16)(x + e9);
	g_game.box.edge = t;
	if(t < 0x03e3)
		return 1; /* SEC - BCC LAB_16ce */

	t = (u16)(x - eb);
	g_game.box.edge = t;
	if(t >= 0x04c4)
		return 1; /* SEC - BCS LAB_16ce */

	return 0; /* CLC - on screen */
}

void FUN_1729(void)

{
	Actor *a = cur_actor();

	if(a->image == 0x14d8) {
		a->sprctl1 |= 0x44;
		return;
	}
	if((a->sprctl1 & 0x40) != 0)
		a->sprctl1 &= 0xbb;
}

/*
 * FUN_19a5 - guest $19A5: the script VM's next byte. Lane 4 reads the
 * stage script at ($30); lanes 0-3 read page $0200 at their index.
 */
u8 FUN_19a5(void)
{
	byte bVar1;
	u8 uVar2;

	if(g_game.script.lane == 4) {
		uVar2 = *GUEST_PTR(g_game.camera.script_ptr);
		g_game.camera.script_ptr = g_game.camera.script_ptr + 1;
		return uVar2;
	}
	bVar1 = g_game.script.read[g_game.script.lane];
	g_game.script.read[g_game.script.lane] = g_game.script.read[g_game.script.lane] + 1;
	return g_ram[(ushort)(bVar1 + 0x200)];
}

/*
 * FUN_19c2 - script opcode $F1 p: palette FUN_0968(p & $7F), $07 := p.
 * Guest $19C2; returns to cart_script_vm's LAB_1794.
 */
void FUN_19c2(void)
{
	u8 p = FUN_19a5();

	FUN_0968(p & 0x7f);
	g_game.palette.fade = p;
}

/*
 * FUN_19d1 - script opcodes $F4-$F7 i: start lane op - $F4 at index i.
 * Guest $19D1; returns to cart_script_vm's LAB_1794.
 */
void FUN_19d1(u8 op)
{
	u8 lane = (u8)(op + 12);

	g_game.script.read[lane] = FUN_19a5();
	g_game.script.active[lane] = 1;
	g_game.script.wait[lane] = 1;
}

/*
 * FUN_19e5 - script opcode $F3 n ...: copy n bytes to page $0200 and stop
 * lanes 0-3. Guest $19E5; returns to cart_script_vm's LAB_1794.
 */
void FUN_19e5(void)
{
	u8 i = 0;

	g_game.script.copy_left = FUN_19a5();
	do {
		g_ram[(u16)(0x200 + i)] = FUN_19a5();
		i++;
		g_game.script.copy_left = g_game.script.copy_left + -1;
	} while(g_game.script.copy_left != 0);
	memset(g_game.script.active, 0, sizeof g_game.script.active);
}

/*
 * FUN_1a04 - script opcode $F2 i: this lane's index := i.
 * Guest $1A04; returns to cart_script_vm's LAB_1794.
 */
void FUN_1a04(void)
{
	g_game.script.read[g_game.script.lane] = FUN_19a5();
}

/*
 * FUN_1aba - guest $1ABA. Add 16-bit vel at +$22/+23 into frac at
 * Y/Y+1 (usually +$20), then add (delta_hi - old_hi_nibble)/16 into
 * position word at X (9=Y, 7=X). Used by bomb gravity $2878. Its first ADC
 * has no CLC: c_in is the carry the caller's vel += $0200 left.
 */
void FUN_1aba(byte pos_off, byte frac_off, byte c_in)
{
	byte *obj = GUEST_PTR(cur_addr());
	byte a5 = 0;
	byte a8;
	byte a6 = frac_off;
	byte a7 = (byte)(frac_off + 2); /* +$22 when frac=$20 */
	byte lo;
	byte hi;
	byte old_hi;
	byte carry;
	int i;

	a8 = (byte)(obj[frac_off + 1] & 0xF0);

	lo = obj[a7];
	carry = (byte)((lo + obj[a6] + c_in) >> 8);
	obj[a6] = (byte)(lo + obj[a6] + c_in);

	hi = obj[a7 + 1];
	old_hi = obj[a6 + 1];
	obj[a6 + 1] = (byte)(hi + old_hi + carry);

	/* SEC SBC $A8; then 4x (CMP #$80 / ROR) = signed /16 */
	hi = (byte)(obj[a6 + 1] - a8);
	for(i = 0; i < 4; i++) {
		byte c = (hi >= 0x80) ? 1 : 0;
		hi = (byte)((c << 7) | (hi >> 1));
	}
	if((char)hi < 0)
		a5 = (byte)(a5 - 1); /* DEC $A5 */

	lo = obj[pos_off];
	carry = CARRY1(hi, lo);
	obj[pos_off] = (byte)(hi + lo);
	obj[pos_off + 1] = (byte)(obj[pos_off + 1] + a5 + carry);
	g_game.scratch.add_sign = a5;
	g_game.scratch.add_frac = a6;
	g_game.scratch.add_vel = a7;
	g_game.scratch.sign = (s8)a8;
}

void FUN_1c6f(byte param_1, byte param_2)

{
	u8 *pen = &cur_actor()->pal[param_2 >> 1];

	if((param_2 & 1) == 0) {
		g_game.scratch.pen = param_1 << 4;
		pen[0] = pen[0] & 0xf | g_game.scratch.pen;
	}
	else {
		g_game.scratch.pen = param_1;
		pen[0] = pen[0] & 0xf0 | param_1;
	}
}

byte FUN_1c98(byte param_1)

{
	byte bVar1;

	bVar1 = cur_actor()->pal[param_1 >> 1];
	if(!(bool)(param_1 & 1)) {
		bVar1 = bVar1 >> 4;
	}
	return bVar1 & 0xf;
}

/*
 * FUN_1c37 - guest $1C37. Same pen range as $1C55 but shifts ascending
 * (Y from X toward AB). Tank t$4F uses this when +$20>=0 (driving right).
 */
void FUN_1c37(byte param_1, byte param_2)
{
	byte bVar1;
	byte y;

	g_game.scratch.pen_first = param_1;
	g_game.scratch.pen_last = param_2;
	g_game.scratch.pen_saved = FUN_1c98(g_game.scratch.pen_first);
	y = g_game.scratch.pen_first;
	do {
		y = (byte)(y + 1);
		bVar1 = FUN_1c98(y);
		FUN_1c6f(bVar1, (byte)(y - 1));
	} while(y != g_game.scratch.pen_last);
	FUN_1c6f(g_game.scratch.pen_saved, y);
}

/*
 * FUN_1c55 - guest $1C55. Rotates the current actor's pens [X..Y]
 * (nibbles in +$0F..+$16) one step descending; FUN_1c98 reads a pen,
 * FUN_1c6f writes one. Player idle @$50D8: FUN_1c55($0D,$0F) when
 * ($08&1)==0 (pen shimmer).
 */
void FUN_1c55(byte param_1, byte param_2)

{
	byte bVar1;
	char cVar2;
	byte bVar3;

	g_game.scratch.pen_first = param_1;
	g_game.scratch.pen_last = param_2;
	g_game.scratch.pen_saved = FUN_1c98(g_game.scratch.pen_last);
	bVar3 = g_game.scratch.pen_last;
	do {
		cVar2 = bVar3 - 1; /* DEY */
		bVar1 = FUN_1c98(cVar2);
		cVar2 = cVar2 + 1; /* INY */
		/* A = nibble, Y = index */
		FUN_1c6f(bVar1, cVar2);
		bVar3 = cVar2 - 1;
	} while(bVar3 != g_game.scratch.pen_first);
	FUN_1c6f(g_game.scratch.pen_saved, bVar3);
}

#include "goz_sound.c"

/*
 * FUN_1f93 - arm hostile death FX (exhaust AI JMP / laser JSR @$1FE0).
 * Guest $1F93: STA #3 to +$1F, STA #$0B to type.
 */
void FUN_1f93(void)

{
	Actor *a = cur_actor();

	a->u.t0b_death.countdown = 3;
	a->type = 0x0b;
}

/*
 * Guest $1FEF — lock player pen/hitbox words (ending / +$1F freeze).
 * Keeps blank SPRIMAGE $14D8 from being replaced by tilt mode words.
 */
static void player_lock_sprite_1fef(void)
{
	Actor *a = cur_actor();

	a->pal[6] = 0xc0;
	a->pal[7] = 0;
	a->pal[1] = 0;
}

/*
 * FUN_21aa - fire ROF arm (guest $21AA). After STZ $11 in clamp:
 * if $11 already set -> SEC; else DEC $12; when $12 hits 0 and
 * ($B4&2)==0 and !$13 and !$62 -> $12:=8, $11:=1, SEC. Else CLC.
 * Spawn of t$05/t$07 still open (guest @$2EF2+).
 * Returns 1 if C set (armed / already armed).
 */
byte FUN_21aa(void)
{
	if(g_game.ship.fire_armed != 0)
		return 1;
	if(g_game.ship.fire_cooldown != 0) {
		g_game.ship.fire_cooldown = (byte)(g_game.ship.fire_cooldown - 1);
		if(g_game.ship.fire_cooldown != 0)
			return 0;
	}
	if((((byte)g_game.ship.pad_new & 2) != 0) || (g_game.session.xfer_timer != 0) || (g_game.camera.docked != 0))
		return 0;
	g_game.ship.fire_cooldown = 8;
	g_game.ship.fire_armed = 1;
	return 1;
}

/*
 * FUN_2203 - guest $2203. Place laser impact tip (t$06 @ $54) from hit X
 * $6B and glue its Y to the nose part (t$02 @ $52).
 *
 * While B-hold laser ($68&3==1) and not dying: keep $6B from FUN_1fff.
 * Else force $6B=$C8 (park tip far right / off).
 * Then: tip.X=$6B; if tip.X < nose.X → retry with $6B=$C8; else
 * nose+$0C=(tip-nose)/2, clear tip SKIP, tip.Y=nose.Y, tip.Xhi=0, $6B=$C8.
 *
 * Prior PC port inverted the SBC carry test (Ghidra), so a tip ahead of
 * the nose never reached the Y copy — tip stuck at first contact Y while
 * the ship moved (ZETA eye hold-laser, etc.).
 */
void FUN_2203(void)
{
	byte tip_x;
	byte nose_x;
	byte diff;
	int guard;

	g_game.ship.laser_target = g_game.ship.laser_next;

	if(!(((g_game.ship.buttons & 3) == 1) && (g_game.session.exit_armed == 0) && (g_game.session.damage != 2))) {
		g_game.ship.laser_x = 200;
	}

	if(nose_part_addr() < GOZ_POOL_BASE || tip_part_addr() < GOZ_POOL_BASE)
		return;

	for(guard = 0; guard < 16; guard++) {
		if(g_game.ship.laser_x >= 0xc9) {
			g_game.ship.laser_x = 200;
		}

		tip_x = g_game.ship.laser_x;
		RAM(tip_part_addr() + 7) = tip_x;

		nose_x = RAM(nose_part_addr() + 7);
		/* Guest: SEC SBC tip-nose / BCC → repark $6B=$C8 */
		if(tip_x < nose_x) {
			g_game.ship.laser_x = 200;
			continue;
		}

		diff = (byte)((tip_x - nose_x) >> 1);
		RAM(nose_part_addr() + 0x0c) = diff;

		RAM(tip_part_addr() + 1) =
			(byte)(RAM(tip_part_addr() + 1) & 0xfb);
		RAM(tip_part_addr() + 9) =
			RAM(nose_part_addr() + 9);
		RAM(tip_part_addr() + 10) =
			RAM(nose_part_addr() + 10);
		g_game.ship.laser_x = 200;
		RAM(tip_part_addr() + 8) = 0;
		return;
	}
}

/*
 * FUN_2326 - guest $2326. Lock player: $1B=1, player +$1F=1, SKIP on
 * player and parts ($54 tip / $56 shield / $52 nose). Uses ZP $3F, not $F6.
 */
void FUN_2326(void)

{
	ushort pl = player_addr();
	byte *player;

	g_game.session.exit_armed = 1;

	if(pl >= GOZ_POOL_BASE && pl < GOZ_POOL_END) {
		player = GUEST_PTR(pl);
		player[0x1f] = 1;
		player[1] = (byte)(player[1] | 4);
	}

	if(tip_part_addr() >= GOZ_POOL_BASE && tip_part_addr() < GOZ_POOL_END)
		RAM(tip_part_addr() + 1) =
			(byte)(RAM(tip_part_addr() + 1) | 4);
	if(shield_part_addr() >= GOZ_POOL_BASE && shield_part_addr() < GOZ_POOL_END)
		RAM(shield_part_addr() + 1) =
			(byte)(RAM(shield_part_addr() + 1) | 4);
	if(nose_part_addr() >= GOZ_POOL_BASE && nose_part_addr() < GOZ_POOL_END)
		RAM(nose_part_addr() + 1) =
			(byte)(RAM(nose_part_addr() + 1) | 4);
}

/*
 * FUN_2349 - AABB hit test vs box at $0368..$036B.
 * Guest $2349. Copies $3D/$3E -> $41/$42, FUN_11a3 fills $E8..$EB,
 * then compares. Returns 6502 carry: SEC=1 hit, CLC=0 miss.
 * (Ghidra lost the SEC/CLC; restored from asm at $2381/$2383.)
 * Godmode is Gearlynx's patch of the hit exit's SEC at $2381 to CLC:
 * the test still runs (FUN_11a3 and its scratch) and only the hit is
 * reported as a miss - FUN_2289 damage, the portal sign touch and
 * every other $2349 caller.
 */
byte FUN_2349(void)

{
	if(g_game.session.scripted == '\0' && g_game.session.score_lock == '\0') {
		FUN_11a3(cur_addr());
		if((((g_game.box.off == '\0' && g_game.ship.hit_box_off == '\0') && (g_game.ship.hit_box[0] < g_game.box.bottom)) &&
			(g_game.box.top < g_game.ship.hit_box[2])) &&
			(((g_game.ship.hit_box[3] < g_game.box.right && (g_game.box.left < g_game.ship.hit_box[1])) && (g_game.session.coda_timer == '\0')))) {
			return g_godmode ? 0 : 1;
		}
	}
	return 0; /* CLC - miss / gated off */
}

void FUN_2385(void)

{
	u16 next = actor_next(cur_addr());

	set_f6_addr(next);
}

/*
 * FUN_23a1 - follow next-object link ($F6)+3/+4 -> $F6/$F7.
 * Guest: ORA next; BEQ SEC / else CLC. Return 1=SEC (null), 0=CLC.
 */
byte FUN_23a1(void)
{
	ushort cur = f6_addr();
	ushort next = actor_next(cur);

	set_f6_addr(next);
	return (byte)(next == 0); /* SEC if null */
}

/*
 * FUN_23b6 - walk $F6 list until type==A (or end).
 * Guest: CMP type / BEQ RTS; JSR $23A1 / BCS RTS; loop.
 * Prior host used `while(!(A<=type))` which exited on the first type>A
 * (dock: $A9) — never reached t$01, then FUN_0f53 freed the player.
 */
void FUN_23b6(byte param_1)

{
	ushort cur;

	g_game.scratch.find_type = param_1;
	for(;;) {
		cur = f6_addr();
		if(cur == 0)
			return;
		if(RAM(cur + 2) == g_game.scratch.find_type)
			return;
		if(FUN_23a1() != 0)
			return;
	}
}

/*
 * Guest after pilot wait: board ship / INC $1C / tube clamps, then
 * FUN_0f9d until $85 (fly-out). Do NOT force $85 -- that skipped the
 * bay exit (old goz_host_finish_dock_exit_wait soft-lock workaround).
 */
static void goz_host_0c4b_dock_arm_flyout(void)
{
	if(g_game.session.difficulty == 0) {
		g_game.session.scripted = 0;
		set_f6_addr(player_addr());
		FUN_23a1();
		FUN_23b6(1);
		set_player_addr(f6_addr());
		g_game.dock.auto_fly = (char)(g_game.dock.auto_fly + 1);
		FUN_0d6c();
	} else {
		g_game.dock.auto_fly = (char)(g_game.dock.auto_fly + 1);
	}
	player_ptr()[9] =
		(byte)(player_ptr()[9] - 3);
	g_game.session.damage = 0;
	player_ptr()[0x1f] = 0;
	g_game.session.exit_armed = 0;
	g_game.dock.gate_passed = 0;
	g_game.session.scripted = 0;
	/* Keep dock mode so goz_dock_exit_to_stage sees X>=$8C. */
	g_game.camera.docked = 1;
	s_dock_exit_fade = 0;
	s_dock_exit_settle = 0;
}

/*
 * Path bytecode VM (guest $261F / $262F / $2656).
 * Script in ($5B); index +$1A -> $6C; phase +$19.
 * Op hi-nibble selects handler; move ops apply dx/dy via FUN_1b02/1afe.
 * $2732: repeat count in op; exits VM most frames (sine step).
 */
static int path_vm_advance(u8 count, u8 stream_y)
{
	Actor *a = cur_actor();

	g_game.scratch.tmp[0] = stream_y;
	if(count == 0) {
		a->priv_19[0] = 0;
		g_game.path.pc = stream_y;
		return 0; /* continue same frame */
	}
	if((u8)(count - 1) == a->priv_19[0]) {
		a->priv_19[0] = 0;
		a->priv_19[1] = stream_y;
		g_game.path.pc = stream_y;
		return 1; /* exit VM */
	}
	a->priv_19[0] = (u8)(a->priv_19[0] + 1);
	a->priv_19[1] = g_game.path.pc;
	return 1; /* exit VM */
}

/*
 * FUN_2784 - guest $2784. Like $276E but SPRIMAGE lands on child ($F6).
 * t$69: LDX#1 LDY#$C0 after spawn → type_rec+$01C0-$100 on tentacles.
 */
void FUN_2784(byte y_lo, byte x_hi)
{
	byte *child = f6_ptr();
	ushort base = (ushort)g_game.actor_sys.type_rec;
	ushort add = (ushort)(y_lo | ((ushort)x_hi << 8));
	ushort r = (ushort)(base + add - 0x100);

	g_game.scratch.image[0] = y_lo;
	g_game.scratch.image[1] = x_hi;
	child[5] = (byte)r;
	child[6] = (byte)(r >> 8);
}

/*
 * FUN_2878 - guest $2878. Bomb gravity for t$05 AI:
 *   word +$22/+23 += $0200; then FUN_1aba(pos=Y+9, frac=+$20).
 */
void FUN_2878(void)
{
	Actor *a = cur_actor();
	u16 vel = a->u.t05_shot.vel_y;

	vel = (u16)(vel + 0x0200);
	a->u.t05_shot.vel_y = vel;
	FUN_1aba(9, 0x20, (u8)(vel < 0x0200));
}

/*
 * goz_place_rel_f6 - Phase 0 stand-in for guest $28F5/$2913+$1B02/$1AFE.
 * Set current object XY to ($F6) XY + signed (dx,dy).
 */
static void goz_place_rel_f6(u8 dx, u8 dy)
{
	u16 base = (u16)f6_addr();
	Actor *a;
	u16 bx, by, nx, ny;

	if(base < GOZ_POOL_BASE || base >= GOZ_POOL_END || f6_hi() == 0)
		return;
	a = cur_actor();
	bx = (u16)(RAM(base + 7) | ((u16)RAM(base + 8) << 8));
	by = (u16)(RAM(base + 9) | ((u16)RAM(base + 10) << 8));
	nx = (u16)(bx + (s8)dx);
	ny = (u16)(by + (s8)dy);
	a->x = nx;
	a->y = ny;
}

/*
 * player_level_clamp_x_2e3f - guest $2E3F..$2E68.
 * STZ $11; if Xhi!=0 force X=0 then min; if $62==0 clamp Xlo<=$8C;
 * always clamp Xlo>=$06.
 */
static void player_level_clamp_x_2e3f(void)
{
	Actor *a = cur_actor();
	u8 xlo;

	g_game.ship.fire_armed = 0; /* STZ $11 - clear prior fire-arm */
	g_game.ship.fire_armed = 0;

	if((u8)(a->x >> 8) != 0) {
		/* X outside low page - clear word, then min-clamp to $06 */
		a->x = 0;
	}
	else if(g_game.camera.docked == 0) {
		/* Level only: max X lo = $8C (Left = +X wall) */
		if((u8)a->x >= 0x8C)
			a->x = (u16)((a->x & 0xff00) | 0x8C);
	}
	xlo = (u8)a->x;
	if(xlo < 0x06)
		a->x = (u16)((a->x & 0xff00) | 0x06);
}

/*
 * player_apply_tilt_mode_word - guest $2F1C: SPRIMAGE +5/+6 = $2D6C/$2D75[$B1].
 * Rows 0..2 idle/L/R, up, down; 3..5 and 6..8 the same at damage $67=1, 2.
 */
static void player_apply_tilt_mode_word(void)
{
	static const u8 k_2d6c[9] = { 0x4d, 0x3a, 0xbe, 0x11, 0xea, 0x6d, 0xc7, 0x95, 0x1f };
	static const u8 k_2d75[9] = { 0x29, 0x2a, 0x29, 0x2c, 0x2c, 0x2c, 0x2a, 0x2b, 0x2b };
	Actor *a = cur_actor();
	u8  row = g_game.ship.tilt_row < 9 ? g_game.ship.tilt_row : 0;

	a->image = (u16)(k_2d6c[row] | (k_2d75[row] << 8));
}

/*
 * player_refresh_hitbox_2f20 - guest tail of $2DC1 ($2F2B-$2F40, after
 * the tilt word $2F1C). FUN_11a3 on player ($3F), then LDX#4 copy $E8,X
 * -> $0368,X (includes $036C <- $EC). load_stage sets $036C=1; without
 * this copy FUN_2349 always misses. Runs only when $2DC1 does: the
 * player AI skips both while $13 or $9A is set.
 */
static void player_refresh_hitbox_2f20(void)
{
	ushort pl = player_addr();

	if(pl < GOZ_POOL_BASE || pl >= GOZ_POOL_END)
		pl = goz_find_player();
	if(pl == 0)
		return;
	FUN_11a3(pl);
	g_game.ship.hit_box[0] = g_game.box.top;
	g_game.ship.hit_box[1] = g_game.box.right;
	g_game.ship.hit_box[2] = g_game.box.bottom;
	g_game.ship.hit_box[3] = g_game.box.left;
	g_game.ship.hit_box_off = g_game.box.off;
}

/*
 * goz_hitlist_register - shared body of guest $2F84 / $2F88.
 * INC $61; $62C8/$62EC,X = $3D; FUN_11a3; $63A0,X=$EC;
 * if $EC==0: store clipped extents $6310/$6358/$6334/$637C,X.
 * X is pre-INC $61 (slot index). Exhaust/laser kill: hostiles FUN_1fff
 * walk these AABBs (not player $0368 / FUN_2349 - godmode-safe).
 */
static byte goz_hitlist_register(byte x)
{
	g_game.actor_sys.hit_count = (char)(x + 1);

	hit_set_actor(x, cur_addr());
	FUN_11a3(cur_addr());
	g_hit_list.offscreen[x] = g_game.box.off;
	if(g_game.box.off != 0)
		return 0;
	g_hit_list.top[x] = g_game.box.top;
	g_hit_list.bottom[x] = g_game.box.bottom;
	g_hit_list.right[x] = g_game.box.right;
	g_hit_list.left[x] = g_game.box.left;
	return 0;
}

/*
 * FUN_2f84 - guest $2F84. Same register as $2F88 but skips $61>=$1F
 * free/abort (BRA into INC). Used by t$03 exhaust and active t$04 shield.
 */
byte FUN_2f84(void)
{
	return goz_hitlist_register((byte)g_game.actor_sys.hit_count);
}

void FUN_2ff4(void)

{
	set_cur_addr(0x4450);
	return;
}

/*
 * goz_3128 - guest $3128. A -> HSIZ/VSIZ words as (A<<4) at +$0B/+0D.
 */
static void goz_3128(byte a)
{
	Actor *act = cur_actor();
	u16 w = (u16)((u16)a << 4);

	act->hsize = w;
	act->vsize = w;
}

/*
 * goz_31fc - guest $31FC. INC +Y & $0F; HSIZ/VSIZ lo from $3213/$321B.
 */
static void goz_31fc(byte y_off)
{
	static const u8 tab_hsiz[16] = {
		0x00, 0x0a, 0x0f, 0x1e, 0x32, 0x46, 0x5a, 0x64,
		0x64, 0x5a, 0x46, 0x32, 0x1e, 0x0f, 0x0a, 0x00
	};
	static const u8 tab_vsiz[16] = {
		0x64, 0x5a, 0x46, 0x32, 0x1e, 0x0f, 0x0a, 0x00,
		0x00, 0x0a, 0x0f, 0x1e, 0x32, 0x46, 0x5a, 0x64
	};
	Actor *a = cur_actor();
	u8 n = (u8)((((u8 *)a)[y_off] + 1) & 0x0f);

	((u8 *)a)[y_off] = n;
	a->hsize = (u16)((a->hsize & 0xff00) | tab_hsiz[n]);
	a->vsize = (u16)((a->vsize & 0xff00) | tab_vsiz[n]);
}

void FUN_40ca(byte param_1)

{
	ushort target;

	// WARNING: Could not recover jumptable at 0x40ca. Too many branches
	/* Guest: JMP (DAT_0372,X) - word vector table at $0372 */
	target = (ushort)(game_peek((u16)(0x0372 + param_1)) |
		game_peek((u16)(0x0373 + param_1)) << 8);
	switch(target) {
	default:
		/* TODO: case 0x0612: ...; case 0x40e8: ...; case 0x3b36: ...; */
		break;
	}
	return;
}

void FUN_40ce(void)

{
	g_game.irq.chain = g_game.irq.vector[2];
	g_game.irq.vector[2] = 0x40e8;
	return;
}

/*
 * boot_hw_init - guest FUN_0400 ($0400) up to its JSR $0765: clear pages
 * $00/$200/$300, program Suzy/Mikey, set the IRQ vectors, clear the
 * saved password. [open] The guest's 32-byte $0320 -> $FDA0 palette copy
 * is not done here. Divergence: Suzy/Mikey writes that nothing in the
 * port reads are dropped; a comment records each one's value.
 */
static void boot_hw_init(void)
{
	byte bVar1;
	char cVar2;

	bVar1 = 0;
	do {
		g_ram[(ushort)(bVar1)] = 0;
		g_ram[(ushort)(bVar1 + 0x200)] = 0;
		g_ram[(ushort)(bVar1 + 0x300)] = 0;
		bVar1 = (byte)(bVar1 - 1);
	} while(bVar1 != 0);
	game_unpack_range(g_ram, 0x00, 0xff);
	g_game.video.sprsys = 8;
	DAT_fc92 = 8;
	g_game.cart.iodat = 10;
	/* IODAT=$0A */
	g_game.cart.iodir = 10;
	/* IODIR=$0A */
	/* SERCTL=$04 */
	g_game.session.music_off = 0;
	/* MAPCTL|=$08  IRQ vector $FFFE=$40AF */
	for(bVar1 = 0; bVar1 < 8; bVar1++)
		g_game.irq.vector[bVar1] = 0x0612;
	DAT_40cd = 0;
	FUN_3a58();
	/* COLLBAS=$E018  COLLOFF=$0002 */
	/* TIM0BKUP=$9E  TIM0CTLA=$18  TIM2BKUP=$68  TIM2CTLA=$9F  PBKUP=$29 */
	g_game.video.dispctl = 0xc;
	FUN_40ce();
	/* SPRINIT=$F3  HSIZOFF=$007F  VSIZOFF=$007F  SUZYBUSEN=$01  SDONEACK=$00 */
	g_game.video.buf_lo[0] = 0x18;
	g_game.video.buf_hi[0] = 0xe0;
	g_game.video.buf_lo[1] = 0x34;
	g_game.video.buf_hi[1] = 0xc0;
	g_game.video.draw_base = 0xe018;
	g_game.video.shown_base = 0xc034;
	g_game.video.flip = 0;
	/* HOFF=$0000  VOFF=$0000 */
	g_game.video.dispctl = (byte)(g_game.video.dispctl | 1);
	/* DISPCTL=$0D */
	do {
		cVar2 = 3;
		do {
			g_game.password.saved[cVar2] = 0;
			cVar2 = (char)(cVar2 - 1);
		} while(cVar2 >= 0);
	} while(g_game.password.saved[0] == 11);
}

/*
 * FUN_40e8 - guest $40E8, the VBL idle auto-off timer: any of $FCB0 or
 * $FCB1 bit 0 clears $2A..$2C, then $2A counts up, carrying into $2B at
 * $80. The guest runs it every video frame; the port once a tick, so an
 * idle count runs slower, but a held key gives the guest's $2A=1. The
 * RNG ($1FAF) reads zero page as its table, $2A..$2C included.
 * Divergence: $2B's carry into $2C and the $FD87 power-off are left out.
 */
void FUN_40e8(void)
{
	if(((DAT_fcb1 & 1) | DAT_fcb0) != 0) {
		g_game.session.idle_timer[0] = 0;
		g_game.session.idle_timer[1] = 0;
		g_game.session.idle_timer[2] = 0;
	}
	g_game.session.idle_timer[0] = (byte)(g_game.session.idle_timer[0] + 1);
	if((g_game.session.idle_timer[0] & 0x80) == 0)
		return;
	g_game.session.idle_timer[0] = 0;
	g_game.session.idle_timer[1] = (byte)(g_game.session.idle_timer[1] + 1);
	if((g_game.session.idle_timer[1] & 0x80) != 0)
		g_game.session.idle_timer[1] = 0;
}

#include "goz_cart.c"

/*
 * ai_part_6f3d - guest t$06 @$6F3D (hold-laser impact tip).
 * INC $65 anti-cull; FUN_1c55(8,$0F) animates tip pens. Position / SKIP
 * come from FUN_2203 ($6B hit X from FUN_1fff).
 */
void ai_part_6f3d(void)
{
	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);
	FUN_1c55(8, 0x0f);
}

/*
 * part_shield_skip_71a4 - guest $71A4: $93=$10, STZ $BE, CTL1 |= SKIP.
 * Entered from $719A after AE+2, or from active path when $67!=0.
 */
static void part_shield_skip_71a4(void)
{
	Actor *a = cur_actor();

	g_game.ship.shield_pulse = 0x10;
	g_game.ship.shield_on = 0;
	a->sprctl1 = (u8)(a->sprctl1 | 4);
}

/*
 * part_shield_recharge_719a - guest $719A on current part ($3D):
 * +2 $AE toward $F0, then $71A4.
 */
static void part_shield_recharge_719a(void)
{
	if(g_game.ship.shield_energy < 0xF0)
		g_game.ship.shield_energy = (byte)(g_game.ship.shield_energy + 2);
	part_shield_skip_71a4();
}

/*
 * ai_shield_71b3 - guest t$04 part AI @$71B3.
 * Single sprite IMG $724C; "grow/envelope" is HSIZ/VSIZ lo pulse from
 * $21EA[$93] while recharge timer $93 counts $10->0, then $FF steady.
 * FUN_1c37(1,5) pen churn every active tick. A-only ($68==2) drains $AE;
 * edge ($B4==2) also -$14. Abort -> $719A. $67!=0 after size -> $71A4.
 */
void ai_shield_71b3(void)
{
	Actor *a = cur_actor();
	u8 *via_3f;
	u8 size;
	u8 diff;
	u8 mask;

	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);
	via_3f = player_ptr();
	if((g_game.camera.docked != 0) || (g_game.session.xfer_timer != 0) || (via_3f[0x1F] != 0) ||
		(g_game.session.damage != 0)) {
		part_shield_recharge_719a();
		return;
	}
	/* Guest runs pen churn before the A-only gate. */
	FUN_1c37(1, 5);
	if((g_game.ship.buttons & 3) != 2) {
		part_shield_recharge_719a();
		return;
	}
	/* A-only @$71D0 - $B4==2 is A-edge (extra -$14). */
	if(((u8)g_game.ship.pad_new & 3) == 2) {
		if(g_game.ship.shield_energy < 0x14) {
			g_game.ship.shield_energy = 0;
			part_shield_recharge_719a();
			return;
		}
		g_game.ship.shield_energy = (u8)(g_game.ship.shield_energy - 0x14);
	}
	if(g_game.ship.shield_energy < 0x1E) {
		part_shield_recharge_719a();
		return;
	}
	g_game.ship.shield_energy = (u8)(g_game.ship.shield_energy - 1);
	if((u8)g_game.ship.shield_pulse != 0) {
		if((u8)g_game.ship.shield_pulse >= 2)
			g_game.ship.shield_pulse = (u8)((u8)g_game.ship.shield_pulse - 2);
		else
			g_game.ship.shield_pulse = 0;
	}

	/*
	 * Size @$71F9: if AE>$2C -> grow via $21EA[$93] while $93!=0, else
	 * $FF + optional SFX #$08; if AE<=$2C index $21EA[$2C-AE] (or $93).
	 */
	if(g_game.ship.shield_energy > 0x2c) {
		if((u8)g_game.ship.shield_pulse != 0) {
			g_game.ship.shield_energy = (u8)(g_game.ship.shield_energy + 1);
			size = g_ram[(u16)(0x21ea + (u8)g_game.ship.shield_pulse)];
		} else {
			mask = (g_game.session.difficulty != 0) ? (u8)7 : (u8)3;
			if(g_game.ship.shield_energy < 0x64)
				mask = (u8)((mask << 1) | 1);
			if(((u8)g_game.camera.frame & mask) == 0)
				FUN_1cad(8);
			size = 0xff;
		}
	} else {
		diff = (u8)(0x2c - g_game.ship.shield_energy);
		if(diff < (u8)g_game.ship.shield_pulse) {
			g_game.ship.shield_energy = (u8)(g_game.ship.shield_energy + 1);
			size = g_ram[(u16)(0x21ea + (u8)g_game.ship.shield_pulse)];
		} else {
			size = g_ram[(u16)(0x21ea + diff)];
		}
	}
	a->hsize = (u16)((a->hsize & 0xff00) | size);
	a->vsize = (u16)((a->vsize & 0xff00) | size);

	if(g_game.session.damage != 0) {
		part_shield_skip_71a4();
		return;
	}
	a->sprctl1 = (u8)(a->sprctl1 & 0xFB);
	g_game.ship.shield_on = 1;
	(void)FUN_2f84();
}

/*
 * ai_part_7376 - guest t$03 @$7376 (invisible rear kill volume).
 * Not a pickup weapon: load_stage always spawns it; $2D7E keeps it glued
 * to the player at X-4. CTL1 SKIP — not drawn; flame is in t$01 art.
 * INC $65; if $1B==0 JSR $2F84 -> hit list for FUN_1fff.
 */
void ai_part_7376(void)
{
	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);
	if(g_game.session.exit_armed == 0)
		(void)FUN_2f84();
}

/*
 * player_dock_clamps_747c - guest $747C..$74AB when $62!=0.
 * Y in [$8A,$89]; Xlo >= $8B; if Xlo>=$8C set exit flags $85/$1C.
 */
static void player_dock_clamps_747c(void)
{
	Actor *a = cur_actor();
	u8 ylo;
	u8 xlo;

	if(g_game.camera.docked == 0)
		return;

	ylo = (u8)a->y;
	if(ylo >= (u8)g_game.dock.y_max)
		a->y = (u16)((a->y & 0xff00) | (u8)g_game.dock.y_max);
	ylo = (u8)a->y;
	if(ylo < (u8)g_game.dock.y_min)
		a->y = (u16)((a->y & 0xff00) | (u8)g_game.dock.y_min);

	xlo = (u8)a->x;
	if(xlo < (u8)g_game.dock.x_min) {
		a->x = (u16)((a->x & 0xff00) | (u8)g_game.dock.x_min);
		xlo = (u8)a->x;
	}
	if(xlo >= 0x8C) {
		g_game.dock.gate_passed = 1;
		g_game.dock.auto_fly = 1;
	}
}

/*
 * ai_menu_pin_74fd - guest menu t$4C @$74FD.
 * Each frame STA Xlo=$1C / Ylo=$AB (title / menu art pin after listwalk).
 */
void ai_menu_pin_74fd(void)
{
	Actor *a = cur_actor();

	a->x = (u16)((a->x & 0xff00) | 0x1c);
	a->y = (u16)((a->y & 0xff00) | 0xab);
}

/*
 * ai_the_end_7cca - guest t$26 @$7CCA, game over's THE END. Grows $10 a
 * pass to size $300, then pulses ($31FC on +$1F); from then any key is
 * JMP $0501, the restart, which abandons the walk and FUN_0f9d.
 */
void ai_the_end_7cca(void)
{
	Actor *a = cur_actor();
	u16 s;

	g_game.camera.scroll_gate = 7;
	g_game.session.damage = 2;
	a->x = (u16)((a->x & 0xff00) | 0x50);
	a->y = (u16)((a->y & 0xff00) | 0xd0);
	if((a->hsize >> 8) < 3) {
		s = (u16)(a->hsize + 0x10);
		s = (u16)((s & 0xff00) | (s & 0xfe));
		a->hsize = s;
		a->vsize = s;
		return;
	}
	if(DAT_fcb0 != 0) {
		s_jmp_0501 = 1;
		s_walk_abort = 1;
		return;
	}
	goz_31fc(0x1f);
}

/*
 * ai_park_753c - guest t$4A @$753C (dock land surrogate).
 * Template $752F: SPRIMAGE $75B1, AI $753C. dump_electric_dock_raze @$47D1.
 *
 * Always FUN_1c55(4,6); every 4th frame also FUN_1c55($0D,$0F).
 * If $AD bit6: RTS. If $15 already set: RTS (cutscene owns dock).
 * If $14==0: FUN_2349 touch -> STA $14=1 (begin auto-park).
 * If $14!=0: snap ($3F) ship toward X=$41 Y=$C0 (1px/frame).
 *   X outside [$37,$4B): STA $88 (zap). On exact park: $15=$1B=1,
 *   player +$1F=1 (locks ship; electric gates off via $15).
 */
void ai_park_753c(void)
{
	byte *player;
	ushort pl;
	byte x, y;
	byte ad = g_game.session.dock_flags;

	FUN_1c55(4, 6);
	if((g_game.camera.frame & 3) == 0)
		FUN_1c55(0x0d, 0x0f);

	if((ad & DOCK_NO_PAD) != 0)
		return;
	if(g_game.dock.land_arm != 0)
		return;

	pl = player_addr();
	if(pl < GOZ_POOL_BASE || pl >= GOZ_POOL_END)
		return;
	player = GUEST_PTR(pl);

	if(g_game.dock.auto_park == 0) {
		if(FUN_2349() != 0) {
			g_game.dock.auto_park = 1;
		}
		return;
	}

	/* Auto-park: STZ $14 then re-arm while adjusting (guest $755F). */
	g_game.dock.auto_park = 0;

	x = player[7];
	if(x >= 0x4b || x < 0x37) {
		g_game.session.dock_crashed = 1;
		return;
	}
	if(x < 0x41) {
		player[7] = (byte)(x + 1);
		g_game.dock.auto_park = 1;
	} else if(x > 0x41) {
		player[7] = (byte)(x - 1);
		g_game.dock.auto_park = 1;
	}

	y = player[9];
	if(y < 0xc0) {
		player[9] = (byte)(y + 1);
		g_game.dock.auto_park = 1;
	} else if(y > 0xc0) {
		player[9] = (byte)(y - 1);
		g_game.dock.auto_park = 1;
	}

	if(g_game.dock.auto_park != 0)
		return;

	/* Arrived: arm land cutscene. */
	g_game.dock.land_arm = 1;
	g_game.session.exit_armed = 1;
	player[0x1f] = 1;
	s_dock_land_arm = 1;
}

/*
 * ai_gate_7a77 - guest t$7C @$7A77 (portal gate visual).
 * Palette shimmer only; entry trigger is t$09 sign AI, not this.
 */
void ai_gate_7a77(void)
{
	FUN_1c55(1, 3);
}

/*
 * ai_elevator_8100 - guest t$46 @$8100 (dock elevator).
 * Template $80F5: SPRIMAGE $8135, AI $8100. Driven by ZP $16/$17.
 *
 * Pen blink: store 5 or 8 at +$0F from frame bit3.
 * While $17!=0: DEC $17 and Y += $16 (up to twice/frame). When the
 * second DEC hits 0: FUN_371f($F7) (audio voice clear).
 */
void ai_elevator_8100(void)
{
	Actor *a = cur_actor();
	u8 pen;

	pen = ((g_game.camera.frame & 8) != 0) ? (u8)5 : (u8)8;
	a->pal[0] = pen;

	if(g_game.dock.elev_timer != 0) {
		g_game.dock.elev_timer = (char)(g_game.dock.elev_timer - 1);
		a->y = (u16)((a->y & 0xff00) | (u8)((u8)a->y + (u8)g_game.dock.elev_dy));
		/* Guest only cleared on 2nd DEC; also clear on 1st if odd $17. */
		if(g_game.dock.elev_timer == 0)
			FUN_371f(0xf7);
	}
	if(g_game.dock.elev_timer != 0) {
		g_game.dock.elev_timer = (char)(g_game.dock.elev_timer - 1);
		if(g_game.dock.elev_timer == 0)
			FUN_371f(0xf7);
		a->y = (u16)((a->y & 0xff00) | (u8)((u8)a->y + (u8)g_game.dock.elev_dy));
	}
}

/*
 * ai_pilot_8171 - guest t$48 @$8171 (dock tiny pilot).
 * Template $8168: SPRIMAGE $819F, AI $8171. Driven by ZP $19/$1A from
 * FUN_0de7 land cutscene (host goz_host_dock_land_tick).
 *
 * While $1A!=0: DEC $1A, X += $19, CTL0 = (($19>>2)&$20)^$20 | $45.
 * CTL1: $1A==0 -> SKIP; else clear SKIP.
 */
void ai_pilot_8171(void)
{
	Actor *a = cur_actor();
	u8 ctl1;

	if(g_game.dock.pilot_timer != 0) {
		g_game.dock.pilot_timer = (char)(g_game.dock.pilot_timer - 1);
		a->x = (u16)((a->x & 0xff00) | (u8)((u8)a->x + (u8)g_game.dock.pilot_dx));
		a->sprctl0 = (u8)(((((u8)g_game.dock.pilot_dx >> 2) & 0x20) ^ 0x20) | 0x45);
	}

	ctl1 = a->sprctl1;
	if(g_game.dock.pilot_timer == 0)
		ctl1 = (u8)(ctl1 | 4);
	else
		ctl1 = (u8)(ctl1 & 0xfb);
	a->sprctl1 = ctl1;
}

/*
 * ai_electric_81d1 - guest t$47 @$81D1 (electrified dock landing pad).
 * Template $81C1: SPRIMAGE $8216, AI $81D1. Dump: dump_electric_dock_raze.
 *
 * Gates (force SKIP / off): $AD bit7, or $14|$15 nonzero (auto-park / land).
 * Else INC +$1F each tick; bit4 of +$1F selects phase (~16 frames):
 *   clear -> CTL1 |= $04 (SKIP, invisible / no hit)
 *   set   -> CTL1 &= ~$04; FUN_1c55(1,6) pen churn; FUN_2349 vs player;
 *            on hit STA $88 (dock electrocute  -  host land tick).
 * Rising edge of low nibble==0: FUN_1cad(5) zap SFX.
 */
void ai_electric_81d1(void)
{
	Actor *a = cur_actor();
	u8 st;
	u8 ad = g_game.session.dock_flags;

	if((ad & DOCK_NO_ZAP) != 0 || g_game.dock.auto_park != 0 || g_game.dock.land_arm != 0) {
		a->sprctl1 = (u8)(a->sprctl1 | 4);
		return;
	}

	st = (u8)(a->u.t47_electric.clock + 1);
	a->u.t47_electric.clock = st;
	if((st & 0x10) == 0) {
		a->sprctl1 = (u8)(a->sprctl1 | 4);
		return;
	}

	if((st & 0x0f) == 0)
		(void)FUN_1cad(5);

	a->sprctl1 = (u8)(a->sprctl1 & 0xfb);
	FUN_1c55(1, 6);
	if(FUN_2349() != 0) {
		g_game.session.dock_crashed = 1;
	}
}

/*
 * goz_host_clear_dock_fsms - host-only dock fade/land state (not in dumps).
 * Call after goz_load_dump mid-run so a stale exit/land phase cannot fire.
 */
void goz_host_clear_dock_fsms(void)
{
	s_dock_exit_fade = 0;
	s_dock_exit_settle = 0;
	s_dock_land_phase = 0;
	s_dock_land_settle = 0;
	s_dock_land_skip_score = 0;
	s_dock_land_arm = 0;
	s_dock_via = 0;
	s_coda_fade = 0;
	/* Dump reload / cold re-entry: leave attract unless caller re-enters. */
	s_attract_phase = GOZ_ATTRACT_OFF;
	s_attract_timer = 0;
}

/*
 * Guest: STZ $85/$9A; spin FUN_0f9d until dock clamps set $85 (Xlo>=$8C).
 * That is player input in dock ($62!=0), NOT an IRQ/Mikey flag.
 * Nested under SDL main_loop_frame this soft-locks: poll_input runs but
 * apply_sdl_joystick / Present do not. Same class of hang as parked
 * dump_dock — force the exit latch and continue.
 */
static void goz_host_finish_dock_exit_wait(void)
{
	g_game.session.scripted = 0;
	g_game.dock.gate_passed = 1;
	g_game.dock.auto_fly = 1;
}

static void goz_host_password_enter(void)
{
	char cVar1;

	g_game.password.opened = (byte)(g_game.password.opened + 1);
	g_game.password.repeat = 0;
	cVar1 = 3;
	do {
		g_game.password.shown[cVar1] =
			g_game.password.saved[cVar1];
		cVar1 = (char)(cVar1 - 1);
	} while(cVar1 >= 0);
	cVar1 = (char)FUN_1cad(3);
	g_game.password.pad_last = (byte)(cVar1 - 1);
	g_game.password.cursor = 3;
	s_attract_phase = GOZ_ATTRACT_PASSWORD;
}

/*
 * Fallback if cart image is short: FUN_33d8 stream @$33D0 ($FF end) +
 * default SCB template @$35CA (same bytes as cart @$3B37 / @$3D31).
 */
static void goz_install_pool_seeds(void)
{
	static const byte seed_33d0[7] = {
		0xd8, 0x14, 0xd7, 0x33, 0x01, 0x04, 0xff
	};
	static const byte tmpl_35ca[0x27] = {
		0xc5, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x32,
		0x00, 0xa2, 0x00, 0x00, 0x01, 0x00, 0x01, 0x01,
		0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef, 0x00,
		0x00, 0x00, 0x00, 0x00, 0x28, 0x64, 0x00, 0x00,
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
	};

	memcpy(g_ram + 0x33d0, seed_33d0, sizeof seed_33d0);
	memcpy(g_ram + 0x35ca, tmpl_35ca, sizeof tmpl_35ca);
}

static int goz_load_cart_resident(void)
{
	if(g_rom_size < GOZ_CART_RESIDENT_OFF + GOZ_CART_RESIDENT_LEN) {
		glog(
			"goz: cart resident short (need @$%04X+%u)\r\n",
			(unsigned)GOZ_CART_RESIDENT_OFF,
			(unsigned)GOZ_CART_RESIDENT_LEN);
		return -1;
	}
	memcpy(g_ram + GOZ_CART_RESIDENT_RAM,
		g_rom + GOZ_CART_RESIDENT_OFF,
		GOZ_CART_RESIDENT_LEN);
	game_unpack_range(g_ram, GOZ_CART_RESIDENT_RAM,
		GOZ_CART_RESIDENT_RAM + GOZ_CART_RESIDENT_LEN - 1);
	glog(
		"goz: cart resident @$%04X -> RAM @$%04X (%u bytes)\r\n",
		(unsigned)GOZ_CART_RESIDENT_OFF,
		(unsigned)GOZ_CART_RESIDENT_RAM,
		(unsigned)GOZ_CART_RESIDENT_LEN);
	return 0;
}

/*
 * Load Handy .LNX into g_rom (cart bytes only). gates.lnx: 512B pages, 128KB.
 * Returns 1 on success, 0 on failure.
 */
int goz_load_rom(const char *path)

{
	FILE *f;
	byte hdr[GOZ_LNX_HDR];
	size_t n;
	unsigned pagesz;

	f = fopen(path, "rb");
	if(!f) {
		glog("goz_load_rom: cannot open %s\r\n", path);
		return 0;
	}
	n = fread(hdr, 1, GOZ_LNX_HDR, f);
	if(n != GOZ_LNX_HDR ||
		hdr[0] != 'L' || hdr[1] != 'Y' || hdr[2] != 'N' || hdr[3] != 'X') {
		fclose(f);
		glog("goz_load_rom: bad LNX header in %s\r\n", path);
		return 0;
	}
	pagesz = (unsigned)hdr[4] | ((unsigned)hdr[5] << 8);
	if(pagesz == 0 || pagesz > 0x1000) {
		fclose(f);
		glog("goz_load_rom: bad page size %u\r\n", pagesz);
		return 0;
	}
	memset(g_rom, 0, sizeof g_rom);
	n = fread(g_rom, 1, GOZ_ROM_MAX, f);
	fclose(f);
	if(n < pagesz) {
		glog("goz_load_rom: short cart %u from %s\r\n",
			(unsigned)n, path);
		return 0;
	}
	g_rom_size = (unsigned)n;
	g_rom_pagesz = pagesz;
	g_cart_page = 0;
	g_cart_off = 0;
	return 1;
}

/*
 * Next password-table stage after `cur` (skip $BBBB unset slots).
 * Host heuristic until guest next-stage write is found; BASE $04 -> ZORT $06.
 * Does not wrap; used by death/portal host paths.
 */
static int goz_stage_slot_set(byte idx)
{
	ushort p;

	if(idx > 58)
		return 0;
	p = (ushort)(0x0fc6 + ((ushort)idx << 1));
	return !(RAM(p) == 0xbb && RAM(p + 1) == 0xbb);
}

/* Dock +/- browse: normal playable rows, plus TRYX secret idx 55 (BBBB). */
static int goz_dock_stage_ok(byte idx)
{
	if(idx == 55)
		return 1;
	return goz_stage_slot_set(idx);
}

/*
 * goz_dock_set_stage - Gear "GOZ level select" poke while docked ($62!=0).
 * Sets pending exit stage $87/$84/$80 (leave $2F=0 = dock). Unpacks
 * password table @$0FC6 via FUN_103c into $78..$7B, copies to HUD $74..$77
 * so t$4D CODE glyphs update. Optional dock tint like FUN_0d79.
 * Returns 1 on success, 0 if not docked / unset slot / bad idx.
 */
int goz_dock_set_stage(byte idx)
{
	char c;
	static const char alpha[] = "ABENORSTXYZ";
	ushort p;
	byte b0, b1;
	char name[5];

	if(g_game.camera.docked == 0)
		return 0;
	if(idx < 4 || idx > 58)
		return 0;
	if(!goz_dock_stage_ok(idx))
		return 0;

	g_game.session.next_stage = idx;
	g_game.session.saved_stage = (char)idx;
	g_game.password.stage = (char)idx;

	FUN_103c((char)idx);
	c = 3;
	do {
		g_game.password.shown[c] = g_game.password.trial[c];
		c = (char)(c - 1);
	} while(c >= 0);

	FUN_0968(g_ram[(ushort)((idx & 7) + 0xdba)]);

	p = (ushort)(0x0fc6 + ((ushort)idx << 1));
	b0 = RAM(p);
	b1 = RAM(p + 1);
	/* Screen order = hi0 lo0 hi1 lo1 (manual CODE). $0B nibble -> '?'. */
	name[0] = ((b0 >> 4) <= 10) ? alpha[b0 >> 4] : '?';
	name[1] = ((b0 & 0x0f) <= 10) ? alpha[b0 & 0x0f] : '?';
	name[2] = ((b1 >> 4) <= 10) ? alpha[b1 >> 4] : '?';
	name[3] = ((b1 & 0x0f) <= 10) ? alpha[b1 & 0x0f] : '?';
	name[4] = 0;
	glog("stage %u %s\n", (unsigned)idx, name);
	s_dock_stage_override = (int)idx;
	return 1;
}

/*
 * goz_dock_reapply_stage_override - after R reload, restore last +/- stage.
 * No-op if user never used dock level-select (override still -1). Needs
 * dock ($62!=0); mid-level dumps leave override for a later docked R.
 */
void goz_dock_reapply_stage_override(void)
{
	if(s_dock_stage_override < 0)
		return;
	(void)goz_dock_set_stage((byte)s_dock_stage_override);
}

static byte goz_next_playable_stage(byte cur)
{
	byte i;

	for(i = (byte)(cur + 1); i <= 58; i++) {
		if(goz_stage_slot_set(i))
			return i;
	}
	return cur;
}

/* Wrap through dock-selectable slots in 4..58 (includes secret 55). */
static byte goz_playable_stage_step(byte cur, int dir)
{
	byte i = cur;
	int n;

	if(dir == 0)
		return cur;
	for(n = 0; n < 55; n++) {
		if(dir > 0)
			i = (i >= 58) ? 4 : (byte)(i + 1);
		else
			i = (i <= 4) ? 58 : (byte)(i - 1);
		if(goz_dock_stage_ok(i))
			return i;
	}
	return cur;
}

/*
 * OURS. The stage the letters (mem order, as $74..$77) lead to: the
 * first of 58..1 whose password they spell, as FUN_1064's A/B check
 * finds it; 0 for none. Leaves the last trial in $78..$7B.
 */
static byte goz_password_stage(const byte *letters)
{
	char trial, c;

	for(trial = 58; trial != 0; trial--) {
		FUN_103c(trial);
		for(c = 3; c >= 0 && letters[c] == g_game.password.trial[c]; c--)
			;
		if(c < 0)
			return (byte)trial;
	}
	return 0;
}

/*
 * OURS. Stage idx's password into letters, when it can be typed (no
 * blank $0B) and the A/B check leads it back to idx - a password two
 * stages share goes to the higher one.
 */
static int goz_password_stage_ok(byte idx, byte *letters)
{
	char c;

	if(idx < 4 || idx > 58 || !goz_stage_slot_set(idx))
		return 0;
	FUN_103c((char)idx);
	for(c = 3; c >= 0; c--) {
		letters[c] = g_game.password.trial[c];
		if(letters[c] > 10)
			return 0;
	}
	return goz_password_stage(letters) == idx;
}

/*
 * OURS. +/- on the password screen: the next or previous stage's
 * password into the letters $74..$77, with the letter sound (SFX $04);
 * the cursor stays. A/B checks them as it checks typed letters, so no
 * stage is set here. Returns the stage, or -1 when none can be offered.
 */
static int goz_password_stage_step(int dir)
{
	static const char alpha[] = "ABENORSTXYZ";
	byte letters[4];
	byte i;
	char c;
	int n;

	i = goz_password_stage(g_game.password.shown);
	if(i < 4 || i > 58)
		i = (dir > 0) ? (byte)3 : (byte)59;
	for(n = 0; n < 56; n++) {
		if(dir > 0)
			i = (i >= 58) ? (byte)4 : (byte)(i + 1);
		else
			i = (i <= 4) ? (byte)58 : (byte)(i - 1);
		if(!goz_password_stage_ok(i, letters))
			continue;
		for(c = 3; c >= 0; c--)
			g_game.password.shown[c] = letters[c];
		(void)FUN_1cad(4);
		glog("password %u %c%c%c%c\n", (unsigned)i, alpha[letters[3]],
			alpha[letters[2]], alpha[letters[1]], alpha[letters[0]]);
		return (int)i;
	}
	return -1;
}

/*
 * goz_stage_select_step - +/- stage select, dir>0 next, dir<0 prev.
 * OURS. In the dock: the next stage the bay
 * flies out to (goz_dock_set_stage). On the password screen: that
 * stage's password typed in (goz_password_stage_step). Returns the new
 * index, or -1 elsewhere / when no change is possible.
 */
int goz_stage_select_step(int dir)
{
	byte cur;
	byte next;

	if(s_attract_phase == GOZ_ATTRACT_PASSWORD)
		return goz_password_stage_step(dir);
	if(g_game.camera.docked == 0)
		return -1;
	cur = g_game.session.next_stage;
	if(goz_dock_stage_ok(cur) && cur >= 4 && cur <= 58)
		next = goz_playable_stage_step(cur, dir);
	else
		/* No valid pending: land on first selectable toward dir from edge. */
		next = goz_playable_stage_step(dir > 0 ? (byte)3 : (byte)5, dir);
	if(!goz_dock_set_stage(next))
		return -1;
	return (int)next;
}

/*
 * OURS. Keys 5-8: toggle weapon i (0 twin eye, 1 sonic beam, 2 vertical
 * laser, 3 hunter), its flag $70+i, on the password screen, the menu or
 * in the dock. The next stage load ($07C3) spawns an attached pod for
 * each set flag, as at any stage start; a wrong password's FUN_0765 and
 * a death's FUN_07bb clear them as they clear weapons won in play.
 * Returns the flags as bits 0-3, or -1 elsewhere.
 */
int goz_weapon_toggle(int i)
{
	static const char *const names[4] = { "twin", "sonic", "vlaser", "hunter" };
	char text[32];
	int n, mask = 0;

	if(i < 0 || i > 3)
		return -1;
	if(s_attract_phase != GOZ_ATTRACT_MENU && s_attract_phase != GOZ_ATTRACT_PASSWORD &&
		g_game.camera.docked == 0) {
		glog("goz: weapons are set on the password screen, the menu or in the dock\n");
		return -1;
	}
	g_game.ship.weapons[i] = (byte)(g_game.ship.weapons[i] == 0);
	text[0] = 0;
	for(n = 0; n < 4; n++) {
		if(g_game.ship.weapons[n] == 0)
			continue;
		mask |= 1 << n;
		if(text[0] != 0)
			strcat(text, "+");
		strcat(text, names[n]);
	}
	glog("goz: weapons %s (from the next stage start)\n", text[0] != 0 ? text : "none");
	return mask;
}

/*
 * OURS. goz_sync_from_ram / goz_sync_to_ram - the hardware registers the
 * port keeps as C variables, to and from g_ram, and the host pointers
 * cached from guest words; to_ram also packs g_game, so g_ram is a whole
 * guest image after every tick. g_game is never unpacked here: only what
 * writes the image from outside (a dump load, the agent) does that.
 */
void goz_sync_from_ram(void)
{
	DAT_fc92 = g_ram[0xfc92];
	DAT_fcb0 = g_ram[0xfcb0];
	DAT_fcb1 = g_ram[0xfcb1];
}

/*
 * goz_load_dump - load 64KB RAM image. Returns 1 on success, 0 on failure.
 */
int goz_load_dump(const char *path)
{
	FILE *f;
	size_t n;

	f = fopen(path, "rb");
	if(!f) {
		glog("goz_load_dump: cannot open %s\r\n", path);
		return 0;
	}
	memset(g_ram, 0, sizeof g_ram);
	n = fread(g_ram, 1, sizeof g_ram, f);
	fclose(f);
	if(n < 0x1000) {
		glog("goz_load_dump: short read %u from %s\r\n",
			(unsigned)n, path);
		return 0;
	}
	game_unpack(g_ram);
	goz_sync_from_ram();
	/* Seed host MikeyCh from dump $FD20..$FD3F (g_ram already filled). */
	goz_aud_load_channels_from_ram();
	/* Mid-run dump: gameplay frames, not title/menu attract. */
	s_attract_phase = GOZ_ATTRACT_OFF;
	s_attract_timer = 0;
	s_menu_key_up_wait = 0;
	s_jmp_0501 = 0;
	return 1;
}

/* goz_host_resume - OURS. After a dump load, the screen loop the dump was
 * taken in, which RAM does not hold: "menu" is $0C4B's wait, the dump at
 * its $0FAE pass. 0 for a name it does not know. */
int goz_host_resume(const char *phase)
{
	if(strcmp(phase, "menu") != 0)
		return 0;
	s_attract_phase = GOZ_ATTRACT_MENU;
	s_attract_timer = 0;
	return 1;
}

/* OURS */
void goz_sync_to_ram(void)
{
	g_ram[0xfc92] = DAT_fc92;
	g_ram[0xfcb0] = DAT_fcb0;
	g_ram[0xfcb1] = DAT_fcb1;
	game_pack(g_ram);
}

/*
 * goz_verify_load_stage_fill - D/E check after load_stage cart half.
 *
 * BASE ($2F=$04) golden from cart+dump_level1:
 *   script @$74AF len $0163 end $7612 head 01 64 00 5F...
 *   $1A4C types $5F@$7612 $66@$76CB $2D@$78EE $7C@$7A6C; $4E=$7BBC
 * Other stages: log $4E + table slots for stream ids only (no hard fail).
 */
int goz_verify_load_stage_fill(void)

{
	ushort heap_end;
	ushort slot;
	int fail = 0;
	static const byte base_script_head[16] = {
		0x01, 0x64, 0x00, 0x5f, 0x66, 0x2d, 0x7c, 0xff,
		0xfd, 0x81, 0x41, 0xc1, 0x81, 0x01, 0xff, 0xfe
	};
	static const struct {
		byte type;
		ushort addr;
	} base_types[] = {
		{ 0x5f, 0x7612 },
		{ 0x66, 0x76cb },
		{ 0x2d, 0x78ee },
		{ 0x7c, 0x7a6c },
	};
	unsigned i;

	heap_end = g_game.cart.fill;

	if(g_game.session.stage != 0x04)
		return 0;

	for(i = 0; i < sizeof base_script_head; i++) {
		if(RAM(0x74af + i) != base_script_head[i]) {
			fail = 1;
			break;
		}
	}
	if(heap_end != 0x7bbc)
		fail = 1;
	for(i = 0; i < sizeof base_types / sizeof base_types[0]; i++) {
		slot = (ushort)(0x4314 + ((ushort)base_types[i].type << 1));
		{
			ushort got = (ushort)(RAM(slot) | ((ushort)RAM(slot + 1) << 8));
			if(got != base_types[i].addr)
				fail = 1;
		}
	}
	return fail;
}

static byte knock_tab(ushort base, byte idx, const byte *fb)
{
	byte v = RAM(base + idx);

	if(g_ram[0x21cc] == 0 && g_ram[0x21ce] == 0)
		return fb[idx & 15];
	return v;
}

/*
 * score_add - the body $225E and $2269 share: unless $6F bit 7, BCD-add a
 * into score byte `from` ($32 + from), carry up through $35, FUN_1265.
 */
static void score_add(int from, byte a)
{
	byte c = 0;
	int i;

	if((g_game.session.score_lock & 0x80) != 0)
		return;
	for(i = from; i < 4; i++) {
		g_game.session.score[i] = goz_bcd8_adc(g_game.session.score[i], a, &c);
		a = 0;
	}
	FUN_1265();
}

#include "goz_actors.c"

u8 FUN_0765(void)

{
	char cVar1;
	byte bVar2;
	char cStack0000;

	g_game.cart.fill = 0x63c4;
	cVar1 = 15;
	do {
		cStack0000 = cVar1;
		/* A holds loop counter (PHA'd but A unchanged) - arg to FUN_1a45 */
		FUN_1a45(cVar1);
		cVar1 = cStack0000 + -1;
	} while(cVar1 != 0);
	g_game.cart.heap = g_game.cart.fill;
	g_game.password.stage = 4;
	g_game.session.stage = 4;
	g_game.session.saved_stage = 4;
	g_game.palette.fade = 0;
	g_game.session.paused = 0;
	bVar2 = 3;
	do {
		g_ram[(ushort)(bVar2 - 0x3e4)] = 0;
		g_game.session.score[bVar2] = 0;
		bVar2 = bVar2 - 1;
	} while(-1 < (char)bVar2);
	g_ram[PAUSE_LINK] = g_ram[PAUSE_LINK + 1] = 0;
	g_game.session.difficulty = 0;
	g_game.camera.docked = 0;
	g_game.session.damage = 0;
	g_game.session.bombs_off = 0;
	g_game.session.score_lock = 0;
	g_game.dock.bonus_countup = 0;
	g_game.session.warn_pending = 1;
	g_game.session.warn_arm = 0;
	g_game.session.dock_flags = 2;
	FUN_07bb();
	g_game.session.lives = 4;
	return 0xff;
}

/*
 * goz_0c18 - guest $0C18. $46 = mask or 0 by a random bit; for three
 * bytes from $0300+y: keep the bits outside mask, OR in $46, then shift
 * $46 right within the mask.
 */
static void goz_0c18(byte y, byte mask)
{
	byte x;

	g_game.scratch.tmp[1] = (byte)~mask;
	g_game.scratch.tmp[0] = (byte)(((FUN_1fa0() & 1) ? 0xff : 0) & mask);
	for(x = 3; x != 0; x--) {
		g_ram[(ushort)(0x300 + y)] = (byte)((g_ram[(ushort)(0x300 + y)] & g_game.scratch.tmp[1]) | g_game.scratch.tmp[0]);
		g_game.scratch.tmp[0] = (byte)((g_game.scratch.tmp[0] >> 1) & (byte)~g_game.scratch.tmp[1]);
		y++;
	}
}

/*
 * goz_0bed - guest $0BED, a palette flash: unless the fader is busy ($9B)
 * or $20/$18 is set, start it ($9B=1) toward random targets - pen nibbles
 * at $030D (lo, mask $0F) and $031D (lo $0F, hi $F0), three bytes each.
 * Its BEQ back to $0BED re-tests $9B, now set, so it runs once.
 */
static void goz_0bed(void)
{
	if((g_game.hud.anim_busy | g_game.palette.blackout | g_game.palette.no_flash) != 0)
		return;
	g_game.hud.anim_busy = 1;
	goz_0c18(0x0d, 0x0f);
	goz_0c18(0x1d, 0x0f);
	goz_0c18(0x1d, 0xf0);
}

/*
 * FUN_12cb - stamp camera $C8/$C9 onto score digit SCBs @$14F2..$1573.
 * Guest: $3D=$14F2; X=10; each: (+9/+10)=$C8/$C9; JSR $366B; DEX.
 * Chain is outside the $4450 pool (type $FF glyphs); $366B must follow it.
 */
void FUN_12cb(void)

{
	char cStack0000;

	set_cur_addr(0x14f2);
	cStack0000 = 10;
	do {
		cur_actor()->y = g_game.camera.y;
		FUN_366b();
		cStack0000 = cStack0000 + -1;
	} while(cStack0000 != 0);
	return;
}

/*
 * ai_queue_1750 - guest @$1750 (scroll-cancel BG / queue trampolines) for
 * t$11-$16 and t$19.
 *   if $62!=0 or ($0A&4) or ($0382&1): RTS
 *   else LDA #1 / JMP $1B02  -- cancel half of the listwalk X-1 scroll
 *   so queue/BG strips crawl at ~1px/2 frames (notes: dx=-1 idle crawl).
 */
void ai_queue_1750(void)
{
	if(g_game.camera.docked != 0)
		return;
	if((g_game.camera.scroll_gate & 4) != 0)
		return;
	if((g_game.camera.crawl_phase & 1) != 0)
		return;
	FUN_1b02(1);
}

/*
 * Opcode $FE pre-cull (guest $18CE..$18E3): walk the whole list from the
 * head, FUN_35f7 each type $10..$1D, until $366B finds no next.
 * Landmine: FUN_35f7 leaves $3D at the freed object's next and the guest
 * still calls $366B, so the object after each freed one is skipped and
 * survives the cull.
 */
static void goz_script_fe_cull_10_1d(void)
{
	byte typ;

	FUN_2ff4();
	do {
		typ = cur_actor()->type;
		if(typ < 0x1e && typ >= 0x10)
			FUN_35f7();
		FUN_366b();
	} while((u8)(g_game.actor_sys.link >> 8) != 0);
}

/*
 * FUN_1935 - dequeue one $0340 entry and FUN_347d (guest $1935).
 *   Y=$28; LDA $0340,Y; if $FF, Y=0 retry (guest BRA; we bound wraps)
 *   INY / STY $28; type=(A&$3F)+$10; $35F6=2; JSR $347D
 *   on CC: merge (A>>2)&$30 into (+0); place X/Y from $1985/$198D/$1995/$199D
 *   index = ((A>>2)&$30)>>4 | $A3
 * Divergence: on BCS the guest RTSes with its PHA still on the stack; the
 * port just returns.
 */
void FUN_1935(void)
{
	byte q;
	byte idx;
	byte bits;
	int guard;

	guard = 0;
	for(;;) {
		q = g_ram[(ushort)(0x0340 + g_game.script.queue_at)];
		if(q != 0xff)
			break;
		g_game.script.queue_at = 0;
		if(++guard > 16)
			return;
	}
	g_game.script.queue_at = (byte)(g_game.script.queue_at + 1);

	DAT_35f6 = 2;
	FUN_347d((byte)((q & 0x3f) + 0x10));
	if(f6_hi() == 0)
		return;

	bits = (byte)((q >> 2) & 0x30);
	f6_ptr()[0] = (byte)(f6_ptr()[0] | bits);
	idx = (byte)((bits >> 4) | g_game.script.queue_side);
	f6_ptr()[7] = g_ram[(ushort)(0x1985 + idx)];
	f6_ptr()[8] = g_ram[(ushort)(0x198d + idx)];
	f6_ptr()[9] = g_ram[(ushort)(0x1995 + idx)];
	f6_ptr()[10] = g_ram[(ushort)(0x199d + idx)];
}

/*
 * FUN_191c - guest $191C, described under FUN_190e.
 * Divergence: the guest always spawns here. If $366B left $3D on the list
 * head, $347D would insert before the head, orphan the new object and can
 * scramble zero page via back==0, so the port skips the beat.
 */
void FUN_191c(void)
{
	ushort head = GOZ_POOL_BASE;

	g_game.camera.tile_wait = 0x50;
	FUN_2ff4(); /* $3D = $4450 */
	FUN_366b();
	if(cur_addr() == head)
		return;
	g_game.script.queue_side = 0;
	FUN_1935();
	g_game.script.queue_side = 4;
	FUN_1935();
}

/*
 * cart_script_vm - run script lane $64 until it waits, stops or ends.
 * Guest: FUN_1784 ($1784); the fetch loop is LAB_1794 and bytes come from
 * FUN_19a5. Opcodes $F1-$F7 run a guest prologue (FUN_19c2, FUN_19d1,
 * FUN_19e5, FUN_1a04) that jumps back to LAB_1794.
 *
 * Spawn place (guest $1812..$1855): after FUN_3420, BCC writes X=$C8 and
 * script Y (+$9D). Types $0C..$0F only get an extra FUN_368a first.
 * Landmine: Ghidra reused "type > $0F" as the BCC and skipped the X/Y
 * placement for $66/$2D/$5F/$7C.
 * Opcode $FC sets $0B then refetches; $0B path walks $10..$1D then back.
 * Opcode $FE (guest $17A5->$18CE): cull $10..$1D, then $8D=5 / 5x FUN_191c;
 * the BCS at $18F6 is $366B's next-hi==0, not the cull loop's type flag.
 * vm_ops is OURS: a bound on a runaway script, reset at each prologue.
 */
void cart_script_vm(void)
{
	int vm_ops = 0;
	u8 sp_a;
	u8 op;
	u8 i;
	u8 c;

	if(g_game.script.ended != 0)
		return;
	if(--g_game.script.wait[g_game.script.lane] != 0)
		return;
	DAT_35f6 = 1;
LAB_1794:
	do {
		if(++vm_ops > 4096)
			return;

		while(true) {
			while(true) {
				op = FUN_19a5();
				if(op != 0xfb) break;
				op = FUN_19a5();
				if((s8)op < 0) {
					sp_a = op & 0x7f;
					op = FUN_19a5();
					if((g_game.script.poke_target >> 8) != 0)
						RAM(g_game.script.poke_target + sp_a) =
							op ^ RAM(g_game.script.poke_target + sp_a);
				}
				else {
					sp_a = op;
					op = FUN_19a5();
					if((g_game.script.poke_target >> 8) != 0)
						RAM(g_game.script.poke_target + sp_a) = op;
				}
			}
			if(op != 0xfd) break;
			i = 0;
			do {
				c = FUN_19a5();
				g_ram[(u16)(0x0340 + i)] = c;
				i++;
			} while(c != 0xff);
			g_game.script.queue_at = 0;
		}
		if(op != 0xfe) {
			if(op == 0xff) {
				if(g_game.script.lane != 4) {
					g_game.script.active[g_game.script.lane] = 0;
					return;
				}
				g_game.script.ended = 1;
				g_game.session.coda_timer = 0x13;
				return;
			}
			if(op == 0xf1) {
				FUN_19c2();
				vm_ops = 0;
				goto LAB_1794;
			}
			if((op < 0xf8) && (0xf3 < op)) {
				FUN_19d1(op);
				vm_ops = 0;
				goto LAB_1794;
			}
			if(op == 0xfc) {
				g_game.script.in_list = 1;
			}
			else {
				if(op == 0xf3) {
					FUN_19e5();
					vm_ops = 0;
					goto LAB_1794;
				}
				if(op == 0xf2) {
					FUN_1a04();
					vm_ops = 0;
					goto LAB_1794;
				}
				if(op > 0xf7) {
					DAT_35f6 = op + 8;
				}
				else {
					sp_a = op;
					if(g_game.script.in_list == 0) {
						set_cur_addr(player_addr());
					}
					else {
						g_game.script.in_list = 0;
						FUN_2ff4();
						do {
							FUN_366b();
							if((u8)(g_game.actor_sys.link >> 8) == 0)
								goto LAB_1821;
						} while((cur_actor()->type < 0x1e) &&
							(0xf < cur_actor()->type));
						FUN_368a();
					}
					op = sp_a;
					if(op == 0xb) {
LAB_1821:
						FUN_19a5();
						op = FUN_19a5();
					}
					else {
						if(op < 0x10 && op >= 0x0c) {
							sp_a = op;
							FUN_368a();
							op = sp_a;
						}
						FUN_3420(op);
						if(f6_hi() == 0)
							goto LAB_1821;
						f6_ptr()[7] = 200;
						f6_ptr()[8] = 0;
						f6_ptr()[9] = FUN_19a5();
						op = FUN_19a5();
						sp_a = op;
						f6_ptr()[10] = (u8)((op & 0x80) != 0);
						op = f6_ptr()[9];
						f6_ptr()[9] = op + 0x9d;
						f6_ptr()[10] = f6_ptr()[10] + (0x62 < op);
						g_game.script.poke_target = f6_addr();
						op = sp_a;
					}
					g_game.script.wait[g_game.script.lane] = op & 0x7f;
					if((op & 0x7f) != 0) {
						return;
					}
				}
			}
			goto LAB_1794;
		}
		goz_script_fe_cull_10_1d();
		g_game.script.cull_left = 5;
		while(true) {
			FUN_191c();
			g_game.script.cull_left = g_game.script.cull_left + -1;
			if(g_game.script.cull_left == 0) break;
			FUN_2ff4();
			while(true) {
				FUN_366b();
				if((u8)(g_game.actor_sys.link >> 8) == 0)
					goto LAB_1794;
				if(cur_actor()->type > 0x1d || cur_actor()->type <= 0xf)
					break;
				FUN_1b02(0xd8);
			}
		}
	} while(true);
}

void FUN_1766(void)

{
	if((g_game.camera.scroll_gate & 1) != 0) {
		return;
	}
	g_game.script.lane = 4;
	cart_script_vm();
	g_game.script.lane = g_game.script.lane + -1;
	do {
		if(g_game.script.active[g_game.script.lane] != 0) {
			cart_script_vm();
		}
		g_game.script.lane = g_game.script.lane + -1;
	} while(-1 < g_game.script.lane);
	return;
}

/*
 * FUN_190e - periodic queue spawn (guest $190E).
 *   if ($0A&4) RTS
 *   INC $0382; DEC $43; BNE RTS
 *   else fall into FUN_191c ($191C):
 *     $43=$50; $3D=$4450; FUN_366b; FUN_1935 with $A3=0 then $A3=4
 *
 * Spawns insert BEFORE $3D via $347D — must not leave $3D on the list head
 * ($4450) or the new node is linked only via back and drops out of the walk.
 */
void FUN_190e(void)

{
	if((g_game.camera.scroll_gate & 4) != 0)
		return;
	g_game.camera.crawl_phase++;
	g_game.camera.tile_wait = (u8)(g_game.camera.tile_wait - 1);
	if(g_game.camera.tile_wait != 0)
		return;
	FUN_191c();
}

/*
 * FUN_1a0e - guest $1A0E. Gate used by pickup weapons ($653F t$0E, kin).
 *   X = type(+2) - $0C; zp $70,X (byte wrap: t$07 -> $6B).
 *   $70,X==0 -> return 0 (Z set / main path).
 *   else if +$1F!=0 -> return 1 (alt path).
 *   else FUN_35f7 + return 2 (freed; guest also PLA PLA to skip AI RTS).
 */
u8 FUN_1a0e(void)
{
	Actor *a = cur_actor();
	u8 slot = (u8)(a->type - 0x0C);

	if(g_game.ship.weapons[slot] == 0)
		return 0;
	if(a->u.pickup.claimed != 0)
		return 1;
	FUN_35f7();
	return 2;
}

/*
 * FUN_1a28 - guest $1A28 (pickup claim: t$0E/$0C/$0D/$0F).
 * Guest: LDA +$08 (X hi); BMI -> FUN_35f7 (off-list / negative X page).
 * Else set $70,X=1 and +$1F=1 for type-12 slot (X = type-$0C).
 * t$0E -> $72 (also freezes SEBB t$1F emitters once claimed).
 */
void FUN_1a28(void)
{
	Actor *a = cur_actor();
	u8 slot;

	if((a->x & 0x8000) != 0) {
		FUN_35f7();
		return;
	}
	slot = (u8)(a->type - 0x0C);
	if(g_game.ship.weapons[slot] != 0)
		return;
	g_game.ship.weapons[slot] = 1;
	a->u.pickup.claimed = 1;
}

/*
 * Guest $2143: shove hitlist obj ($F6) away from solid ($3D).
 * Temporarily aim $3F at the addon for $24A8, then FUN_1b1d/1b19 ×2.
 */
static void goz_1fff_bounce_addon(void)
{
	ushort saved_pl = player_addr();
	ushort weap = f6_addr();
	byte idx;
	byte dx, dy;

	set_player_addr(weap);
	(void)goz_24a8();
	idx = g_game.aim.dir & 15;

	set_f6_addr(weap);

	dx = knock_tab(0x21ce, idx, s_knock_x);
	dy = knock_tab(0x21cc, idx, s_knock_y);
	FUN_1b1d(dx);
	FUN_1b1d(dx);
	FUN_1b19(dy);
	FUN_1b19(dy);

	set_player_addr(saved_pl);
}

/*
 * FUN_217c - guest $217C, the knock-back push. Octant from the hostile in
 * $3D toward the player (goz_24a8), then $1E += $21CE[oct] and
 * $1F += $21CC[oct]; FUN_2dc1 applies it. Tables baked from guest RAM.
 */
static void FUN_217c(void)
{
	static const byte k_21ce[8] = { 0x00, 0x02, 0x04, 0x02, 0x00, 0xfe, 0xfc, 0xfe };
	static const byte k_21cc[8] = { 0xfc, 0xfe, 0x00, 0x02, 0x04, 0x02, 0x00, 0xfe };
	byte oct;

	if(goz_24a8() != 0)
		return;
	oct = (byte)(g_game.aim.dir & 7);
	g_game.ship.knock_x = (char)(g_game.ship.knock_x + k_21ce[oct]);
	g_game.ship.knock_y = (char)(g_game.ship.knock_y + k_21cc[oct]);
}

/*
 * FUN_2193 - guest $2193, the sucker's tractor pull. Octant from the
 * sucker toward the player (goz_24a8), then $1E += $21D8[oct] and
 * $1F += $21D6[oct]. Tables baked from guest RAM.
 */
static void FUN_2193(void)
{
	static const byte k_21d8[8] = { 0x00, 0xfd, 0xfd, 0xfd, 0x00, 0x03, 0x03, 0x03 };
	static const byte k_21d6[8] = { 0x03, 0x03, 0x00, 0xfd, 0xfd, 0xfd, 0x00, 0x03 };
	byte oct;

	if(goz_24a8() != 0)
		return;
	oct = (byte)(g_game.aim.dir & 7);
	g_game.ship.knock_x = (char)(g_game.ship.knock_x + k_21d8[oct]);
	g_game.ship.knock_y = (char)(g_game.ship.knock_y + k_21d6[oct]);
}

/*
 * FUN_225e - stage/bonus BCD add (guest $225E): A hundreds into $33..$35,
 * then FUN_1265. Gated by $6F bit 7. Callers @$0DF9 (A=5, +500 for a
 * stage past $04) and @$0E91 (A=1, +100 on landing in the dock).
 */
void FUN_225e(byte param_1)
{
	score_add(1, param_1);
}

/*
 * goz_host_dock_land_tick - host stand-in for guest FUN_0de7 land path.
 *
 * Guest (dock nested LAB_0E3F): $15!=0 -> FUN_225e(1)/FUN_0f92 then
 * LAB_0E97 pilot/elevator timers; $88 -> DEC lives, pause, then LAB_0E97.
 * Timers $1A/$17 are DECed by t$48/t$46 AI during update_objects.
 * Host advances phases across main_loop frames (no nested FUN_0f9d).
 *
 * Phases: 0 idle; 1 zap pause (19 passes, $88 stays set); 11 the pass
 * after it; 2 score settle; 3 wait pilot1; 4 elev settle;
 * 5 wait elev down; 6 pilot to lower deck; 7 elev-up arm; 8 wait pilot2;
 * 9 board lower t$01 + arm $1C auto-fly; 10 wait $85 then dock exit.
 */
static void goz_host_dock_land_tick(void)
{
	ushort pl;

	if(g_game.camera.docked == 0) {
		s_dock_land_phase = 0;
		s_dock_land_settle = 0;
		s_dock_land_skip_score = 0;
		return;
	}

	/* $88 electrocute preamble (guest LAB_0E3F).
	 * Guest: DEC $82, STA $10,#$13, wait $13 x FUN_0f9d with ship live
	 * (player AI freezes tilt while $10!=0; blast at $10==$12; blank
	 * SPRIMAGE at $10==$0D), THEN +$1F=1 / CTL1 SKIP and land.
	 * Blast is spawned from ai_player_7402 when $10 hits $12 -- not here. */
	if(g_game.session.dock_crashed != 0 && s_dock_land_phase == 0) {
		g_game.session.lives = (char)(g_game.session.lives - 1);
		g_game.dock.blink = 1;
		s_dock_land_skip_score = 1;
		s_dock_land_arm = 1;
		s_dock_land_settle = 0;
		g_game.session.coda_timer = 0x13;
		s_dock_land_phase = 1;
		return;
	}
	/* Guest $0E50..$0E55: a pass, then DEC $10, until it reaches 0. */
	if(s_dock_land_phase == 1) {
		g_game.session.coda_timer = (char)(g_game.session.coda_timer - 1);
		if(g_game.session.coda_timer != 0)
			return;
	}

	/* Land cutscene: only when t$4A / zap armed s_dock_land_arm.
	 * FUN_0f53 death also sets $15 (gates t$47) but must NOT run pilot
	 * anim -- guest JMP $0F16 for manual tube fly-out only. */
	if(s_dock_land_phase == 0 && s_dock_land_arm != 0 &&
		s_dock_exit_fade == 0 && g_game.palette.blackout == 0) {
		s_dock_land_arm = 0;
		if(s_dock_land_skip_score == 0)
			FUN_225e(1);
		s_dock_land_skip_score = 0;
		s_dock_land_settle = 5;
		s_dock_land_phase = 2;
		return;
	}

	if(s_dock_land_phase == 0)
		return;

	if(s_dock_land_settle != 0) {
		s_dock_land_settle = (byte)(s_dock_land_settle - 1);
		if(s_dock_land_settle != 0)
			return;
	}

	switch(s_dock_land_phase) {
	case 1: /* zap pause done ($0E57): out of lives ends the game here */
		g_game.session.pickups_off = 1;
		g_game.session.damage = 0;
		if(g_game.session.lives < 0) {
			g_game.camera.docked = 0;
			g_game.dock.land_arm = 0;
			s_dock_land_phase = 0;
			return;
		}
		g_game.session.coda_timer = 1;
		s_dock_land_phase = 11;
		break;
	case 11: /* one more pass ($0E68), then blank ship and LAB_0e97 */
		g_game.session.coda_timer = 0;
		g_game.session.dock_crashed = 0;
		FUN_07bb();
		g_game.dock.land_arm = 1;
		pl = player_addr();
		if(pl < GOZ_POOL_BASE || pl >= GOZ_POOL_END ||
			RAM(pl + 2) != 0x01)
			pl = goz_find_player();
		if(pl != 0) {
			RAM(pl + 0x1f) = 1;
			RAM(pl + 1) =
				(byte)(RAM(pl + 1) | 4);
		}
		/* fall through into land timers */
	case 2: /* score settle done -> LAB_0e97 */
		g_game.dock.pilot_dx = 0xff;
		g_game.dock.pilot_timer = 30;
		s_dock_land_phase = 3;
		break;
	case 3:
		if(g_game.dock.pilot_timer != 0)
			break;
		s_dock_land_settle = 5;
		s_dock_land_phase = 4;
		break;
	case 4:
		g_game.dock.elev_dy = 1;
		g_game.dock.elev_timer = 40;
		FUN_1cad(9);
		s_dock_land_phase = 5;
		break;
	case 5:
		if(g_game.dock.elev_timer != 0)
			break;
		s_dock_land_settle = 5;
		s_dock_land_phase = 6;
		break;
	case 6:
		/* Snap pilot onto lower deck (guest LAB_0e97 after elev down). */
		set_f6_addr(player_addr());
		FUN_23b6(0x48);
		f6_ptr()[9] = 0xe8;
		f6_ptr()[7] = (byte)(f6_ptr()[7] + 1);
		g_game.dock.pilot_dx = 1;
		g_game.dock.pilot_timer = 45;
		s_dock_land_settle = 5;
		s_dock_land_phase = 7;
		break;
	case 7:
		g_game.dock.elev_dy = 0xff;
		g_game.dock.elev_timer = 0x28;
		FUN_1cad(9);
		s_dock_land_phase = 8;
		break;
	case 8:
		if(g_game.dock.pilot_timer != 0)
			break;
		s_dock_land_settle = 5;
		s_dock_land_phase = 9;
		break;
	case 9:
		/*
		 * Board lower t$01 (guest $0EFC..$0F2E): $F6=$3F, FUN_23a1,
		 * FUN_23b6(1) -> replacement ship. Tube clamps, Y-3, unlock +$1F.
		 * INC $1C forces tilt Left (+X) in FUN_2dc1 so the ship auto-flies
		 * to X>=$8C; STZ $85 then wait (guest $0F30) -- do NOT exit on $1C
		 * alone and do NOT force $85 (that skipped the fly-out).
		 */
		set_f6_addr(player_addr());
		FUN_23a1();
		FUN_23b6(1);
		set_player_addr(f6_addr());
		g_game.dock.auto_fly = (char)(g_game.dock.auto_fly + 1);
		FUN_0d6c();
		player_ptr()[9] = (byte)(player_ptr()[9] - 3);
		g_game.session.damage = 0;
		player_ptr()[0x1f] = 0;
		g_game.session.exit_armed = 0;
		g_game.dock.gate_passed = 0;
		g_game.session.scripted = 0;
		s_dock_land_phase = 10;
		break;
	case 10:
		/* Guest $0F30: FUN_0f9d until $85 (auto-fly via $1C).
		 * Leave $15 set — gates t$47 through fade; load_stage clears ZP. */
		if(g_game.dock.gate_passed == 0)
			break;
		s_dock_land_phase = 0;
		break;
	default:
		s_dock_land_phase = 0;
		break;
	}
}

/*
 * path_vm_op - one opcode of the path VM (guest op loop FUN_262b).
 * Conditional goto, guest $26FD: with $B7==0 it takes the goto when
 * (rng & cond)==0. With $B7!=0 and $B7!=2 (the dragon's path pick,
 * $B7=1) it neither takes the goto nor exits the VM - a single RTS back
 * into the op loop, $6C already past the goto. Exiting the VM there
 * parks BARE's dragon head at its cart X=$C8, off screen, when +$1A==0.
 */
static int path_vm_op(void)
{
	Actor *a = cur_actor();
	u8 op = g_game.path.op;
	u8 x = (u8)((op >> 4) & 0x0E);
	u8 y;
	u8 dx, dy;

	switch(x) {
	case 0x00:
	case 0x02: {
		/* $266B: load mode word addend -> +5/+6 via $2772 */
		g_game.scratch.image[1] = (u8)(op & 0x3F);
		g_game.path.pc = (u8)(g_game.path.pc + 1);
		y = g_game.path.pc;
		g_game.scratch.image[0] = RAM(g_game.path.base + y);
		g_game.path.pc = (u8)(g_game.path.pc + 1);
		FUN_2772();
		return 0;
	}
	case 0x04:
	case 0x06:
		/* $267C: optional dx / dy then advance */
		y = g_game.path.pc;
		y = (u8)(y + 1);
		dx = RAM(g_game.path.base + y);
		if(dx != 0)
			FUN_1b02(dx);
		y = (u8)(y + 1);
		dy = RAM(g_game.path.base + y);
		if(dy != 0)
			FUN_1afe(dy);
		y = (u8)(y + 1);
		return path_vm_advance((u8)(op & 0x3F), y);
	case 0x08: {
		/*
		 * Guest $269A: merge op bits into CTL1 bit2 and CTL0 bits 5-4;
		 * if op&3: pull a word from stream and maybe write HSIZ (+$0B)
		 * and/or VSIZ (+$0D). Stub that only INC $6C desynced spawners
		 * whose scripts use this op (length 1 vs 1+2).
		 */
		u8 merge;
		u8 ctl;
		u8 need;

		merge = (u8)(op & 0x04);
		ctl = (u8)(a->sprctl1 & 0xfb);
		a->sprctl1 = (u8)(ctl | merge);
		merge = (u8)((op << 1) & 0x30);
		ctl = (u8)(a->sprctl0 & 0xcf);
		a->sprctl0 = (u8)(ctl | merge);
		need = (u8)(op & 0x03);
		if(need != 0) {
			u8 lo, hi;
			g_game.path.pc = (u8)(g_game.path.pc + 1);
			y = g_game.path.pc;
			lo = RAM(g_game.path.base + y);
			g_game.path.pc = (u8)(g_game.path.pc + 1);
			y = g_game.path.pc;
			hi = RAM(g_game.path.base + y);
			g_game.scratch.tmp[0] = lo;
			g_game.scratch.tmp[1] = hi;
			if((need & 1) != 0) {
				a->vsize = (u16)(lo | (hi << 8));
			}
			if((need & 2) != 0) {
				a->hsize = (u16)(lo | (hi << 8));
			}
		}
		g_game.path.pc = (u8)(g_game.path.pc + 1);
		return 0;
	}
	case 0x0A:
		/* $26F0: JSR $2458 step toward the player, then wait */
		goz_2458();
	case 0x0C:
		/* $26F3: wait / count only */
		y = (u8)(g_game.path.pc + 1);
		return path_vm_advance((u8)(op & 0x1F), y);
	case 0x0E: {
		/* $26FD: goto / conditional branch */
		u8 dest, cond, b7;
		g_game.path.pc = (u8)(g_game.path.pc + 1);
		y = g_game.path.pc;
		g_game.path.pc = (u8)(g_game.path.pc + 1);
		dest = RAM(g_game.path.base + y);
		g_game.scratch.tmp[0] = dest;
		cond = (u8)(op & 0x1F);
		if(cond == 0) {
			g_game.path.pc = dest;
			return 0;
		}
		if(cond == 0x1E) {
			g_game.path.event = dest;
			return 0;
		}
		b7 = g_game.path.pick;
		if(b7 == 2) {
			g_game.path.pc = dest;
			return 0;
		}
		if(b7 != 0)
			return 0;
		if((FUN_1fa0() & cond) == 0)
			g_game.path.pc = dest;
		return 0;
	}
	default:
		return 1;
	}
}

/*
 * FUN_276e - guest $276E. STY $48 / STX $49; (+5/+6) = ($4A)+$48:$49 - $100
 * (ADC lo/hi then DEC A on hi). X=1,Y=$E3 => type_rec+$E3 SPRIMAGE.
 * Sister $2784 writes ($F6) instead (t$69 tentacle pen).
 */
void FUN_276e(byte y_lo, byte x_hi)
{
	g_game.scratch.image[0] = y_lo;
	g_game.scratch.image[1] = x_hi;
	FUN_2772();
}

/*
 * FUN_288f - guest $288F. thresh = A+$9D; +$22 += $0200; integrate Y;
 * if Y>=thresh: clamp, negate vel, return $D4!=0.
 *
 * Guest below-thresh path is JMP $1B02 A=$F6 (X-10). Relative to a scrolled
 * parent that is wrong for t$45: +$1F is only +3/+6 on the L→R octants, so
 * X-10 forces every pattern left and collapses the retail fan (left turret
 * L→R 45°, below straight up, front R→L 45°) into “all R→L”. Same omit as
 * t$2D chain (scroll already applied in update_objects). Re-check on Gear
 * if a case needs the literal X-10.
 *
 * Dump chain stores per-enemy +$22 phases ($3E00..$0200) — that IS the
 * sine offset. Do not wipe vel or the rainbow freezes into a rigid slide.
 */
byte FUN_288f(byte a_base)
{
	Actor *a = cur_actor();
	u16 thresh = (u16)(a_base + 0x9D);
	u16 vel;
	u16 y;

	g_game.scratch.bounced = 0;
	g_game.scratch.floor = thresh;

	vel = a->u.bounce.vel_y;
	vel = (u16)(vel + 0x0200);
	a->u.bounce.vel_y = vel;
	FUN_1aba(9, 0x20, (u8)(vel < 0x0200));

	y = a->y;
	if(y < thresh) {
		/* Guest: FUN_1b02($F6) - omitted (see comment above) */
		return 0;
	}

	/* Clamp to thresh-1, negate velocity */
	g_game.scratch.floor = (u16)(g_game.scratch.floor - 1);
	a->y = g_game.scratch.floor;

	vel = a->u.bounce.vel_y;
	vel = (u16)(0 - vel);
	a->u.bounce.vel_y = vel;

	g_game.scratch.bounced = (u8)(g_game.scratch.bounced - 1);
	return g_game.scratch.bounced;
}

/*
 * player_attach_parts_2d7e - guest $2D7E (JMP'd from player AI tails).
 * Guest asm (dump): does not touch $3D/$3F — assumes $3D is already the
 * player. Copies ($3D) xy → ($F6) via $1BAD, then signed deltas:
 *   $58/$59 t$03: X-4 ($FC)
 *   $52/$53 t$02: X+$17 (or +$16 if $0A&4)
 *   $56/$57 t$04: X-1 ($FF), Y-5 ($FB) or Y-4 ($FC) if $B2!=0
 *   last delta is JMP $1B19 (tail-call)
 */
static void player_attach_parts_2d7e(void)
{
	ushort saved = cur_addr();
	byte nose;

	/* Guest: no $3F retarget — $3D is the ship when player AI JMP's here. */
	if(saved < GOZ_POOL_BASE || saved >= GOZ_POOL_END)
		return;
	if(RAM(saved + 2) != 0x01) {
		/* Safety if ever called off player AI: resolve ship, don't use
		 * a clobbered $3F aimer. */
		ushort pl = goz_find_player();
		if(pl == 0)
			return;
		set_cur_addr(pl);
	}

	if(exhaust_part_addr() >= GOZ_POOL_BASE && exhaust_part_addr() < GOZ_POOL_END) {
		set_f6_addr(exhaust_part_addr());
		FUN_1bad();
		FUN_1b1d(0xFC); /* X-4 */
	}
	if(nose_part_addr() >= GOZ_POOL_BASE && nose_part_addr() < GOZ_POOL_END) {
		set_f6_addr(nose_part_addr());
		FUN_1bad();
		nose = 0x17;
		if((g_game.camera.scroll_gate & 4) != 0)
			nose = 0x16;
		FUN_1b1d(nose);
	}
	if(shield_part_addr() >= GOZ_POOL_BASE && shield_part_addr() < GOZ_POOL_END) {
		set_f6_addr(shield_part_addr());
		FUN_1bad();
		FUN_1b1d(0xFF); /* X-1 */
		/* Guest: LDA #$FB / LDX $B2 / BEQ / LDA #$FC / JMP $1B19 */
		FUN_1b19(g_game.ship.tilt_row_prev != 0 ? (byte)0xFC : (byte)0xFB);
	}

	set_cur_addr(saved);
	set_f6_addr(saved);
}

/*
 * FUN_2f48 - spawn typed child near parent. Guest $2F48.
 * B-fire path: A=0 X=$0E Y=$06/$08 -> alloc t$05, place, +$24=A (0).
 * Returns 1 if SEC (fail), 0 if CLC (ok).
 */
byte FUN_2f48(byte a_flag, byte x_off, byte y_off)
{
	g_game.scratch.shot_kind = a_flag;
	if(g_game.session.exit_armed != 0) {
		return 1;
	}
	if(a_flag != 0) {
		if((byte)g_game.actor_sys.hit_count >= 0x19) {
			return 1;
		}
	}
	else if((byte)g_game.actor_sys.hit_count >= 0x24) {
		return 1;
	}

	DAT_35f6 = 1;
	FUN_347d(5);
	if(f6_hi() == 0) {
		DAT_35f6 = 0;
		return 1;
	}
	FUN_1bad();
	FUN_1b19(y_off);
	FUN_1b1d(x_off);
	f6_ptr()[0x24] = g_game.scratch.shot_kind;
	DAT_35f6 = 0;
	return 0;
}

/*
 * player_camera_follow_2e69 - guest $2E69..$2EEC (continues $2DC1).
 * Snapshot $C8->$CA; Y caps; relative follow deadzone [$2A,$3D);
 * floor cam $9D / ceiling $FF; dock forces $C8=$9D. Then JSR $21AA;
 * armed and A not held, $2EF2 spawns via $2F48 then SFX $1CAD(3) only -
 * no $3058.
 */
static void player_camera_follow_2e69(void)
{
	Actor *a = cur_actor();
	u8 ylo;
	u8 yhi;
	u8 yrel;

	g_game.camera.y_prev = g_game.camera.y;

	yhi = (u8)(a->y >> 8);
	if(yhi != 0) {
		ylo = (u8)a->y;
		if(ylo >= 0x5D) {
			ylo = 0x5D;
			a->y = (u16)((a->y & 0xff00) | 0x5D);
		}
		if(ylo >= 0x3D) {
			/* High page / near top: snap camera ceiling */
			if((u8)g_game.camera.y != 0xFF) {
				g_game.camera.y = 0xFF;
			}
			goto cam_dock;
		}
	}
	else {
		ylo = (u8)a->y;
		if(ylo < 0xA2) {
			ylo = 0xA2;
			a->y = (u16)((a->y & 0xff00) | 0xA2);
		}
		ylo = (u8)a->y;
		if(ylo < 0xC7) {
			/* Low page below $C7: snap camera floor */
			if((u8)g_game.camera.y != 0x9D) {
				g_game.camera.y = 0x9D;
			}
			goto cam_dock;
		}
	}

	/* Relative follow: CLC; SBC $C8 => (Ylo - C8 - 1) */
	ylo = (u8)a->y;
	yhi = (u8)(a->y >> 8);
	g_game.scratch.tmp[0] = ylo;
	g_game.scratch.tmp[1] = yhi;
	yrel = (u8)(ylo - (u8)g_game.camera.y - 1);
	if(yrel < 0x2A) {
		/* Follow "down" (keep ship from top of view): C8 = Y - $2A */
		{
			u16 cam = (u16)(((u16)yhi << 8) | ylo) - 0x2A;
			g_game.camera.y = cam;
		}
	}
	else if(yrel >= 0x3D) {
		/* Follow "up": C8 = Y - $3D */
		{
			u16 cam = (u16)(((u16)yhi << 8) | ylo) - 0x3D;
			g_game.camera.y = cam;
		}
	}

cam_dock:
	if(g_game.camera.docked != 0) {
		g_game.camera.y = 0x9D;
	}

	/* Guest $2EED */
	if(FUN_21aa() != 0) {
		/* Armed: spawn unless A held (shield mutex). */
		if((DAT_fcb0 & 1) == 0) {
			u8 yoff = (g_game.ship.tilt_row_prev != 0) ? 8 : 6;
			if(FUN_2f48(0, 0x0E, yoff) == 0)
				FUN_1cad(3);
		}
	}
}

/*
 * FUN_2f88 - guest $2F88. Register current obj in per-frame hit list.
 *   if $61>=$1F: FUN_35f7 + strip AI return (host: return 1, caller RTS)
 *   else shared register body.
 */
byte FUN_2f88(void)
{
	byte x = (byte)g_game.actor_sys.hit_count;

	if(x >= 0x1f) {
		FUN_35f7();
		return 1;
	}
	return goz_hitlist_register(x);
}

/*
 * FUN_2fc5 / apply_joy_step - apply one joy-index step to current obj ($3D).
 *
 * Guest $2FC5 (Gear): PHA TAX; LDA $2FD4,X; JSR $1B02; PLX;
 * LDA $2FDC,X; JMP $1AFE. Index from tilt FSM $CD (via $2FE4[joy>>4]).
 * Tables (idx 0..7): $2FD4 dx = 0,1,1,1,0,-1,-1,-1;
 * $2FDC dy = -1,-1,0,1,1,1,0,-1 (also tilt INC signs).
 * D=0 U=4 L=2 R=6.
 */
void FUN_2fc5(byte index)

{
	static const char dx_tab[8] = {0, 1, 1, 1, 0, -1, -1, -1};
	static const char dy_tab[8] = {-1, -1, 0, 1, 1, 1, 0, -1};

	index = index & 7;
	FUN_1b02((byte)dx_tab[index]);
	FUN_1afe((byte)dy_tab[index]);
	return;
}

/*
 * FUN_2dc1 - player tilt / joy apply (guest $2DC1..~$2E68 X clamps).
 * Reads $FCB0 (unless $14!=0), indexes $2FE4->$CD, sets tilt row $B1,
 * calls apply_joy_step ($2FC5) ($CC+1) times, ramps $23 (saturate;
 * clear only on idle/skip), applies knock $1E/$1F, $68=(FCB0^$FF)&3,
 * edge bits into $B3/$B4, level X clamp @$2E3F, camera @$2E69, fire @$2EED;
 * then $B1 += 3 * $67 (@$2F0F), the damaged ship's rows 3..8.
 */
void FUN_2dc1(void)
{
	static const byte tab_2fe4[16] = {
		0xFF, 0x06, 0x02, 0xFF, 0x00, 0x07, 0x01, 0xFF,
		0x04, 0x05, 0x03, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF
	};
	static const char tab_2fdc[8] = {
		-1, -1, 0, 1, 1, 1, 0, -1
	};
	byte y;
	byte cd;
	char step;
	byte joy;
	byte inv;

	g_game.ship.tilt_row = 0;
	g_game.ship.tilt_row_prev = 0;
	g_game.ship.step_count = (byte)(g_game.ship.tilt_phase >> 2);

	if(g_game.dock.auto_park == 0) {
		joy = DAT_fcb0;
		y = (byte)((joy >> 4) & 0x0F);
		if(g_game.dock.auto_fly != 0)
			y = 2;
		cd = tab_2fe4[y & 0x0F];
		if(cd != 0xFF) {
			g_game.ship.joy_dir = cd;
			step = tab_2fdc[cd & 7];
			if(step != 0) {
				if(step < 0)
					g_game.ship.tilt_row = (byte)(g_game.ship.tilt_row + 1);
				g_game.ship.tilt_row = (byte)(g_game.ship.tilt_row + 1);
			}
			g_game.ship.tilt_row_prev = g_game.ship.tilt_row;
			/* ($CC+1) steps; CC=0 -> one call */
			for(;;) {
				FUN_2fc5(g_game.ship.joy_dir);
				g_game.ship.step_count = (byte)(g_game.ship.step_count - 1);
				if((char)g_game.ship.step_count < 0)
					break;
			}
			/* Guest: INA INA; CMP #$1E; BCS skip store - saturate, no wrap */
			{
				byte n23 = (byte)(g_game.ship.tilt_phase + 2);
				if(n23 < 0x1E)
					g_game.ship.tilt_phase = n23;
			}
		}
		else {
			g_game.ship.tilt_phase = 0; /* idle / invalid nibble -> $2E0D */
		}
	}
	else {
		g_game.ship.tilt_phase = 0; /* $14!=0 -> $2E0D */
	}

	/* Knock impulses once */
	if(g_game.ship.knock_x != 0)
		FUN_1b02((byte)g_game.ship.knock_x);
	if(g_game.ship.knock_y != 0)
		FUN_1afe((byte)g_game.ship.knock_y);
	g_game.ship.knock_x = 0;
	g_game.ship.knock_y = 0;

	g_game.ship.buttons = 0xFF;
	joy = DAT_fcb0;
	inv = (byte)(joy ^ 0xFF);
	g_game.ship.buttons = (byte)(inv & 3);
	g_game.scratch.tmp[0] = (u8)inv;
	/* $B3/$B4 edge detect from inverted joy (guest $2E34..) */
	{
		byte prev = (byte)g_game.ship.pad_prev;
		g_game.ship.pad_prev = (u8)inv;
		g_game.ship.pad_new = (u8)(((inv ^ prev) ^ 0xFF) | inv);
	}

	/* Guest $2E3F..$2E68 X clamps; $2E69..$2EEC camera; $2EED fire arm. */
	player_level_clamp_x_2e3f();
	player_camera_follow_2e69();
	g_game.ship.tilt_row = (byte)(g_game.ship.tilt_row + 3 * g_game.session.damage);
}

/*
 * FUN_3018 - guest $3018. XOR child ($F6) SPRCTL0 with (rng<<2)&$30 —
 * random HFLIP/VFLIP bits on new explosion sparks.
 */
void FUN_3018(void)
{
	byte *child = f6_ptr();
	byte bits = (byte)((FUN_1fa0() << 2) & 0x30);

	child[0] = (byte)(child[0] ^ bits);
}

/*
 * FUN_3058 - spawn t$07 explosion FX (guest $3058).
 * Alloc via FUN_3420(Y=7), +$1F=9, FUN_3018 (CTL0 flicker), FUN_1B59
 * (AABB-center place). Phase 0 used FUN_1bad + (10,-6) -- wrong for large
 * bodies (t$36 frog: guest center is ~+28X/+23Y vs that stub; blasts sat
 * high/left of the body).
 */
byte FUN_3058(void)
{
	byte saved = DAT_35f6;

	DAT_35f6 = 3;
	FUN_1cad(1);
	/* Guest $3058: JSR $3420 / BCS fail (carry). Host: $F7==0 = fail. */
	FUN_3420(7);
	if(f6_hi() == 0) {
		DAT_35f6 = saved;
		return 1;
	}
	f6_ptr()[0x1f] = 9;
	FUN_3018();
	FUN_1b59();
	DAT_35f6 = saved;
	return 0;
}

/*
 * FUN_3080 - guest $3080. Tiny bomb-death FX for FUN_1FFF typ==$05:
 * SFX #0, FUN_3420(7), copy bomb X/Y into child, child +$20=1 +$1F=3.
 * Leaves $F6 on the bomb so caller FUN_362a frees the bomb (not the FX).
 * Was wrongly approximated by FUN_3031 (left $F6 on FX; bomb survived).
 */
byte FUN_3080(void)
{
	byte saved = DAT_35f6;
	byte blo = f6_lo();
	byte bhi = f6_hi();
	byte *bomb;
	byte *fx;

	DAT_35f6 = 3;
	FUN_1cad(0);
	FUN_3420(7);
	if(f6_hi() == 0) {
		set_f6_addr(CONCAT11(bhi, blo));
		DAT_35f6 = saved;
		return 1;
	}
	fx = f6_ptr();
	bomb = GUEST_PTR(CONCAT11(bhi, blo));
	fx[7] = bomb[7];
	fx[8] = bomb[8];
	fx[9] = bomb[9];
	fx[10] = bomb[10];
	fx[0x20] = 1;
	fx[0x1f] = 3;
	/* restore $F6 = bomb for caller FUN_362a */
	set_f6_addr(CONCAT11(bhi, blo));
	DAT_35f6 = saved;
	return 0;
}

/*
 * goz_3182 - guest $3182. Walk from player to t$49 lake, spawn t$7B after
 * it; copy xy, set child +$1F=A and +$0F=Y; place Y between lake and $CF.
 * Returns the Y it leaves ($0F, or 9 if no sparkle): $83FA passes it on.
 */
static byte goz_3182(byte a_e3, byte y_e4)
{
	Actor *a;
	u8 *child;
	u16 saved;
	u16 y;
	u16 mid;
	int i;

	g_game.scratch.child_1f = a_e3;
	g_game.scratch.child_0f = y_e4;
	saved = cur_addr();
	set_cur_addr(player_addr());

	for(i = 0; i < ACTOR_MAX; i++) {
		a = cur_actor();
		if(a->type == 0x49)
			break;
		FUN_366b();
	}
	if(cur_actor()->type != 0x49) {
		set_cur_addr(saved);
		return y_e4;
	}

	FUN_3420(0x7b);
	if(f6_hi() == 0 || a_e3 == 0) {
		/* $31EF: $F7 via $F6 - the new sparkle if A=0, else zero page */
		u16 at = (u16)(f6_addr() + 9);

		actor_poke(at, 0xf7);
		if(f6_hi() == 0)
			game_unpack_range(g_ram, at, at);
		set_cur_addr(saved);
		return 9;
	}

	set_cur_addr(saved);
	FUN_1bad();
	child = f6_ptr();
	child[0x1f] = a_e3;

	a = cur_actor();
	y = a->y;
	/* guest: $CF - Y, ASR, + $CF -> child Y (floor dy to 5 if neg) */
	{
		int dy = (int)0xcf - (int)y;

		if(dy < 0)
			dy = 5;
		mid = (u16)(0xcf + (dy >> 1));
		child[9] = (u8)mid;
		child[10] = (u8)(mid >> 8);
	}
	child[0x0f] = y_e4;
	return 0x0f;
}

/*
 * blast_kind2 - the $3031 body after its SFX, which $3026 BRAs into:
 * FUN_3420(7), child +$20 = 2, FUN_1B59, FUN_3018; then $35F6 := saved.
 * 1 = SEC fail.
 */
static byte blast_kind2(byte saved)
{
	byte fail = 1;

	FUN_3420(7);
	if(f6_hi() != 0) {
		f6_ptr()[0x20] = 2;
		FUN_1b59();
		FUN_3018();
		fail = 0;
	}
	DAT_35f6 = saved;
	return fail;
}

/*
 * FUN_3026 - guest $3026. Player-damage blast (from $2294 while $3D=player):
 * $35F6=4, BRA into $3031 body after SFX -- FUN_3420(7), +$20=2, $1B59,
 * $3018. No SFX here ($2294 plays #$0E x3 after $36C6). Kind +$20=2 drives
 * ai_scale_6cc8 LUT pulse (IMG $6D1D on stages where t$07 tmpl AI=$6CC8).
 */
byte FUN_3026(void)
{
	byte saved = DAT_35f6;

	DAT_35f6 = 4;
	return blast_kind2(saved);
}

/*
 * goz_player_bump_2294 - guest $2294 body (shared by $2289 / $1FE9).
 * No RNG gate -- caller decides. Returns 1 if damage applied.
 * While $3D=player: FUN_3026 (t$07 scale blast) + FUN_36c6 (voice hush),
 * then SFX #$0E x3. Stage-up: INC $67 + $217C x3; at $67==2: death arm
 * ($10=$13, +$1F=1, f1|=4, $1B=1) via ($3F) on guest -- same fields here.
 */
static byte goz_player_bump_2294(void)
{
	ushort saved;
	ushort pl;

	if(FUN_2349() == 0)
		return 0;
	pl = player_addr();
	if(pl < GOZ_POOL_BASE || pl >= GOZ_POOL_END)
		pl = goz_find_player();
	if(pl == 0 || RAM(pl + 0x1f) != 0 || g_game.session.xfer_timer != 0)
		return 0;

	saved = cur_addr();
	set_cur_addr(pl);
	(void)FUN_3026();
	FUN_36c6();
	FUN_1cad(0x0E);
	FUN_1cad(0x0E);
	FUN_1cad(0x0E);
	set_cur_addr(saved);
	if(g_game.session.damage == 2) {
		g_game.session.coda_timer = 0x13;
		RAM(pl + 0x1f) = 1;
		RAM(pl + 1) =
			(byte)(RAM(pl + 1) | 4);
		g_game.session.exit_armed = 1;
	} else {
		if(g_damage_enable){
			g_game.session.damage = (char)(g_game.session.damage + 1);
		}
		/* knock tables use hostile still in $3D */
		FUN_217c();
		FUN_217c();
		FUN_217c();
	}
	return 1;
}

/*
 * FUN_3031 - guest $3031. Sister of $3058 for FUN_1FC1 ($BC!=0):
 * SFX $02, FUN_3420(7), child +$20=2, FUN_1B59 then FUN_3018.
 */
byte FUN_3031(void)
{
	byte saved = DAT_35f6;

	DAT_35f6 = 3;
	FUN_1cad(2);
	return blast_kind2(saved);
}

/*
 * Guest $211A: explode+free addon at $F6; clear pickup ZP $70+(type-$0C).
 */
static void goz_1fff_kill_addon(byte hit_x)
{
	ushort saved = cur_addr();
	byte typ = g_game.box.hit_type;

	hit_drop(hit_x);
	set_cur_addr(f6_addr());
	(void)FUN_3031();
	FUN_35f7();
	if(typ >= 0x0c && typ <= 0x0e) {
		g_game.ship.weapons[(byte)(typ - 0x0c)] = 0;
	}
	set_cur_addr(saved);
}

/*
 * FUN_1fff - guest $1FFF. Hit-test current ($3D) for laser / registered shots.
 * Returns 1=SEC hit, 0=CLC miss.
 *   FUN_11a3; $EC!=0 -> miss
 *   Laser: $67!=2 && ($68&3)==1; Y band vs ($3F); X via ($52)+7 / $6B / $E6
 *     (candidate update; $6A=2 when $3D==$E6/$E7 from FUN_2203)
 *   Then walk $61 shot AABBs; on overlap apply type side-effects @$20C0:
 *     $04 shield -> knock $217C
 *     $0C..$0E addons -> bounce ($2143) or explode+clear $70+ (rand <4)
 *     $05 bomb -> free (except +$24==2 sonic-beam child)
 *   Godmode ($2349 CLC) does NOT skip these - retail solids still bat addons.
 *   Final C from $6A!=0 if no shot SEC
 */
byte FUN_1fff(void)
{
	ushort player;
	ushort beam;
	ushort e6;
	byte *pl;
	byte *hos;
	byte py;
	byte beam_x;
	byte a46;
	byte x;
	u16 shot;
	byte typ;

	g_game.box.hit_type = 0;
	FUN_11a3(cur_addr());
	if(g_game.box.off != 0)
		return 0;

	hos = GUEST_PTR(cur_addr());

	/* Laser path (hold-B): guest $2012..$2083 then falls into shot walk */
	if(g_game.session.damage != 2 && (g_game.ship.buttons & 3) == 1) {
		player = player_addr();
		if(player < GOZ_POOL_BASE || player >= GOZ_POOL_END)
			player = goz_find_player();
		beam = nose_part_addr();
		if(beam < GOZ_POOL_BASE || beam >= GOZ_POOL_END)
			beam = player;
		if(player != 0 && beam != 0) {
			pl = GUEST_PTR(player);
			py = (byte)(pl[9] - 0x9d);
			if(py <= g_game.box.bottom && py >= g_game.box.top && hos[8] == 0) {
				beam_x = RAM(beam + 7);
				/* hostile right edge must reach beam X */
				if(g_game.box.right >= beam_x) {
					e6 = g_game.ship.laser_target;
					if(cur_addr() == e6) {
						/* $46 = EB if EB>=beam_X else beam_X+2 */
						if(g_game.box.left >= beam_x)
							a46 = g_game.box.left;
						else
							a46 = (byte)(beam_x + 2);
						if(a46 <= g_game.ship.laser_x) {
							g_game.ship.laser_next = cur_addr();
							g_game.ship.laser_x = a46;
						}
						g_game.box.hit_type = 2;
					} else if(g_game.box.left <= g_game.ship.laser_x) {
						/* nearer-left candidate for FUN_2203 -> $E6 next frame */
						g_game.ship.laser_next = cur_addr();
						g_game.ship.laser_x = g_game.box.left;
					}
				}
			}
		}
	}

	/* Registered projectiles / bombs / addons ($2F84/$2F88 tables) */
	x = (byte)g_game.actor_sys.hit_count;
	while(x != 0) {
		x = (byte)(x - 1);
		if(g_hit_list.offscreen[x] != 0)
			continue;
		if(!hit_live(x))
			continue;
		if(g_hit_list.top[x] >= g_game.box.bottom)
			continue;
		if(g_game.box.top >= g_hit_list.bottom[x])
			continue;
		if(g_hit_list.left[x] >= g_game.box.right)
			continue;
		if(g_game.box.left >= g_hit_list.right[x])
			continue;
		shot = hit_actor(x);
		set_f6_addr(shot);
		typ = f6_ptr()[2];
		g_game.box.hit_type = typ;

		/* @$20C0 type side-effects (solids rely on these; C often ignored) */
		if(typ == 0x04) {
			FUN_217c();
			return 1;
		}
		if(typ >= 0x0c && typ <= 0x0e) {
			/* dock/fade: detect only */
			if(((byte)g_game.session.xfer_timer | (byte)g_game.camera.docked) != 0)
				return 1;
			if(FUN_1fa0() < 4)
				goz_1fff_kill_addon(x);
			else
				goz_1fff_bounce_addon();
			return 1;
		}
		if(typ == 0x05) {
			byte mode24 = f6_ptr()[0x24];

			g_game.box.hit_kind = mode24;
			if(mode24 != 2) {
				hit_drop(x);
				if(mode24 != 3)
					(void)FUN_3080(); /* guest $3080; keep $F6=bomb */
				FUN_362a();
			}
			return 1;
		}
		return 1;
	}
	/* Guest $2112: SEC if laser (or other) left $6A nonzero */
	if(g_game.box.hit_type != 0)
		return 1;
	return 0;
}

/*
 * goz_hit_kill_1fcd - shared body of guest $1FC1/$1FC9 after $BB/$BC set.
 * JSR $1FFF; on hit: $3058 (BC==0) or $3031 (BC!=0), then $1F93/$2269.
 */
static byte goz_hit_kill_1fcd(void)
{
	if(FUN_1fff() == 0)
		return 0;
	if(g_game.box.kill_alt == 0)
		(void)FUN_3058();
	else
		(void)FUN_3031();
	FUN_1f93();
	FUN_2269(g_game.session.kill_points);
	return 1;
}

/*
 * FUN_1fc1 - guest $1FC1. A = score. $BC=1 -> FUN_3031 on hit.
 * t$31 blobs JSR with #$99.
 */
byte FUN_1fc1(byte score)
{
	g_game.session.kill_points = score;
	g_game.box.kill_alt = 1;
	return goz_hit_kill_1fcd();
}

/*
 * FUN_1fc9 - guest $1FC9. A = score. $BC=0 -> FUN_3058 on hit. Returns 1
 * on a kill. On a kill its PLA PLA ($1FDE) drops the caller's return
 * address: a JSR caller ends there, and an AI that tail-JMPs here ends
 * the whole object walk for the tick - the site sets s_walk_abort.
 */
byte FUN_1fc9(byte score)
{
	g_game.session.kill_points = score;
	g_game.box.kill_alt = 0;
	return goz_hit_kill_1fcd();
}

/*
 * FUN_1fe9 - guest $1FE9. JSR $1FFF (laser/shot/addon vs this solid; side
 * effects bounce/kill t$0C..$0E even under godmode) then JMP $2294 player bump.
 * Used by ZORT ground/pipes/wrecks and BROT t$58 crystal barriers.
 */
void FUN_1fe9(void)
{
	(void)FUN_1fff();
	(void)goz_player_bump_2294();
}

/*
 * ai_shot_7053 - guest t$05 @$7053 (multi-stage shot; NOT a type collision).
 * Same type-table slot / AI for all t$05. Instance +$24 selects art+motion:
 *   0: X+3, $2878 gravity, $276E($E3,1) — starter B-bomb (FUN_2f48 A=0)
 *   1: $276E($B8,1), X+7 straight — STAR eye-weapon bolt (FUN_2f48 A=1)
 *   2: VSIZ grow (cap $50) + X+7 — TREY t$0D sonic beam (FUN_2f48 A=2)
 *   3+: $276E($31,2), flicker, Y-3 — t$0E vertical laser bolt (FUN_2f48 A=3)
 * Laser beam is separate (t$02 hold cue), not this object.
 */
void ai_shot_7053(void)
{
	Actor *a = cur_actor();
	u8 st;
	u8 v;

	if(g_game.session.bombs_off != 0) {
		FUN_35f7();
		return;
	}
	st = a->u.t05_shot.stage;
	if(st == 0) {
		FUN_1b02(3);
		FUN_2878();
		FUN_276e(0xE3, 1);
		FUN_2f88();
		return;
	}
	st = (u8)(st - 1);
	if(st == 0) {
		FUN_276e(0xB8, 1);
		FUN_1b02(7);
		FUN_2f88();
		return;
	}
	st = (u8)(st - 1);
	if(st == 0) {
		FUN_276e(0x29, 2);
		v = (u8)(a->u.t05_shot.beam_len + 2);
		if(v < 0x50)
			a->u.t05_shot.beam_len = v;
		a->vsize = (u16)((a->vsize & 0x00ff) | (v << 8));
		a->ext[0] = v;
		a->ext[2] = v;
		a->vsize = (u16)(a->vsize & 0xff00);
		a->ext[1] = 4;
		a->ext[3] = 4;
		a->sprctl0 = 0x45;
		a->pal[0] = 7;
		a->pal[1] = 0xc0;
		FUN_1b02(7);
		FUN_2f88();
		return;
	}
	/* +$24 >= 3 */
	FUN_276e(0x31, 2);
	a->ext[2] = 0;
	if((g_game.camera.frame & 1) == 0)
		a->vsize = (u16)(a->vsize + 0x0100);
	a->ext[0] = (u8)((a->vsize >> 8) << 2);
	FUN_1afe(0xFD);
	FUN_2f88();
}

/*
 * ai_weapon_738a - guest t$02 part AI @$738A (B-hold laser cue).
 * Off (dock/$13/$1B / not B-only / $67==2): CTL1 |= SKIP.
 * On: clear SKIP, SFX #$07 every 4 frames, color-cycle pen1 via
 * FUN_1fa0: (+$0F & $F0) | ((rand&3)+4) -- guest @$73B3..$73C5.
 * Beam length is HSIZ hi (+$0C) from FUN_2203; tip is t$06.
 */
void ai_weapon_738a(void)
{
	Actor *a = cur_actor();
	u8 pen;

	if((g_game.camera.docked != 0) || (g_game.session.xfer_timer != 0) || (g_game.session.exit_armed != 0) ||
		((g_game.ship.buttons & 3) != 1) || (g_game.session.damage == 2)) {
		a->sprctl1 = (u8)(a->sprctl1 | 4);
		return;
	}
	if((g_game.camera.frame & 3) == 0)
		FUN_1cad(7);
	a->sprctl1 = (u8)(a->sprctl1 & 0xFB);
	/* Guest: LDY #$0F / JSR $1FA0 / AND #3 / CLC ADC #4 / ORA into +$0F */
	pen = (u8)((FUN_1fa0() & 3) + 4);
	a->pal[0] = (u8)((a->pal[0] & 0xf0) | pen);
}

/*
 * ai_player_7402 - guest $7402: keep-alive $65; $7410..$7436 seed the
 * exhaust pens if +$16==0, then even-frame FUN_1c55($0D,$0F)+($02,$03)
 * shimmer; then the $10 coda (dock $88 wait / death arm), which skips
 * the rest:
 *   $10==$12: $1B=1, $35F6=2, JSR $3031 (the blast), JMP $2D7E
 *   $10==$0D: SPRIMAGE=$14D8, JMP $2D7E
 *   else: JMP $2D7E only (frozen).
 * With $10 clear ($7462): undo the update_objects -1 scroll, tilt FSM
 * when $13/$9A clear, dock clamps @$747C. Level X clamps run inside
 * FUN_2dc1 ($2E3F); mode word +5/+6 from $B1; camera+$21AA there too.
 * Guest tails JMP $2D7E to glue t$02/$03/$04 to the ship (exhaust box).
 * Shield/laser logic: part AIs $71B3 / $738A.
 *
 * Ending dump: player +$1F=1 and SPRIMAGE=$14D8 (blank). Guest branches
 * @$740E → $73E8 (no FUN_2dc1 / no tilt art) — ship stays invisible and
 * uncontrollable. PC stub previously ignored +$1F and restored ship art.
 */
void ai_player_7402(void)
{
	Actor *a = cur_actor();
	u8 t10;

	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1); /* INC $65 - skip cull when set */

	/* Guest $7404: +$20 != 0 -> X-1 only */
	if(a->u.t01_player.drift_left != 0) {
		FUN_1b02(0xff);
		return;
	}
	/* Guest $740A: +$1F != 0 -> $73E8 ending/death lock */
	if(a->u.t01_player.locked != 0) {
		if((g_game.camera.docked == 0) && ((g_game.camera.scroll_gate & 4) == 0))
			FUN_1b02(1);
		player_lock_sprite_1fef();
		player_attach_parts_2d7e();
		return;
	}

	if(a->pal[7] == 0) {
		a->pal[7] = 0x56;
		a->pal[6] = 0xc4;
		a->pal[1] = 0x45;
	}
	if((g_game.camera.frame & 1) == 0) {
		FUN_1c55(0x0d, 0x0f);
		FUN_1c55(2, 3);
	}

	t10 = (u8)g_game.session.coda_timer;
	if(t10 != 0) {
		if(t10 == 0x12) {
			g_game.session.exit_armed = 1;
			DAT_35f6 = 2;
			g_ram[0x35f6] = 2;
			(void)FUN_3031();
		} else if(t10 == 0x0d) {
			a->image = 0x14d8;
		}
		player_attach_parts_2d7e();
		return;
	}

	/* Same gate as update_objects' -1 scroll: net 0 for player */
	if((g_game.camera.docked == 0) && ((g_game.camera.scroll_gate & 4) == 0))
		FUN_1b02(1);

	/*
	 * Guest $7471: skip tilt when $13|$9A. During FUN_0954 fade $13 is
	 * still 0 so $1C keeps forcing +X off-screen. Host black-hold phase
	 * (s_dock_exit_fade==2) stands in for guest $13=1 after fade.
	 */
	if(g_game.session.xfer_timer == 0 && g_game.session.scripted == 0 && s_dock_exit_fade != 2) {
		FUN_2dc1();
		player_apply_tilt_mode_word();
		player_refresh_hitbox_2f20();
	}
	player_dock_clamps_747c();
	/* Guest JMP $2D7E - without this, rear t$03 never follows the ship. */
	player_attach_parts_2d7e();
}

/*
 * ai_ending_80 - guest t$80 @$7DF5 / portal tmpl @$7543 (color panel).
 * +$20 countdown: pal_up, free at 0; below $28 mask pen. Else grow +$1F
 * scale via $3128 and dual pal shimmer. First grow: $1D + $0A=7 park.
 */
void ai_ending_80(void)
{
	Actor *a = cur_actor();
	u8 n;

	n = a->u.t80_panel.fade_timer;
	if(n != 0) {
		n = (u8)(n - 1);
		a->u.t80_panel.fade_timer = n;
		if(n == 0) {
			FUN_35f7();
			return;
		}
		if(n < 0x28 && (g_game.camera.frame & 7) == 0)
			a->pal[2] = (u8)(a->pal[2] & 0x0f);
		FUN_1c37(4, 7);
		return;
	}

	if(g_game.session.pickups_off == 0) {
		g_game.session.pickups_off = 1;
		FUN_2326();
		g_game.camera.scroll_gate = 7;
		(void)FUN_1cad(0x0c);
	}
	FUN_1c55(4, 7);
	FUN_1c37(0x0d, 0x0f);
	n = (u8)(a->u.t80_panel.scale + 2);
	a->u.t80_panel.scale = n;
	goz_3128(n);
}

/*
 * ai_ending_79 - guest t$79 @$82A7 (planet rising in sky).
 * Every 8 frames Y-1; X+12 then X-12 (net 0) with pen pulse.
 */
void ai_ending_79(void)
{
	if((g_game.camera.frame & 7) == 0)
		FUN_1afe(0xff);
	FUN_1b02(0x0c);
	goz_3182(0x11, 0x0f);
	FUN_1b02(0xf4);
}

/*
 * ai_ending_81 - guest t$81 @$83AF (giant sun quadrant).
 * +$1F ramp to $3C, then rise; +$20 coda sprays sparkles / sets $9B.
 */
void ai_ending_81(void)
{
	Actor *a = cur_actor();
	u8 n;
	u8 i;
	u8 y = 6;

	n = a->u.t81_sun.ramp;
	if(n != 0x3c) {
		if((g_game.camera.frame & 7) == 0)
			a->u.t81_sun.ramp = (u8)(n + 1);
		return;
	}
	n = a->u.t81_sun.coda;
	if(n == 0) {
		if((g_game.camera.frame & 7) == 0)
			FUN_1afe(0xff);
		return;
	}
	if(n != 2) {
		a->u.t81_sun.coda = 2;
		FUN_0968(9);
		g_game.hud.anim_busy = 0;
		return;
	}
	for(i = 0; i < 10; i++)
		y = goz_3182(0x14, 6);
	if((g_game.camera.frame & 7) != 0) {
		g_game.hud.anim_busy = 0;
		return;
	}
	goz_3182(0, y);
	FUN_1afe(0xff);
	if((g_game.camera.frame & 0x1f) == 0) {
		g_game.hud.anim_busy = 1;
		return;
	}
	g_game.hud.anim_busy = 0;
}

/*
 * ai_warn_863b - guest t$7D @$863B ("Land here for repairs" sign).
 * Template $8630 AI $863B. If +$1F==0 and $B0==0: FUN_35f7 (remove).
 * Else if +$1F==0 and $B0!=0: +$1F=$B0 (arm). Then STZ $AF/$B0,
 * FUN_1c55(1,3). Boot sets $AF=1; first dock enter copies to $B0 so the
 * sign shows once; later deaths with $B0=0 free it immediately.
 */
void ai_warn_863b(void)
{
	Actor *a = cur_actor();

	if(a->u.t7d_warn.armed == 0) {
		if(g_game.session.warn_arm == 0) {
			FUN_35f7();
			return;
		}
		a->u.t7d_warn.armed = g_game.session.warn_arm;
	}
	g_game.session.warn_pending = 0;
	g_game.session.warn_arm = 0;
	FUN_1c55(1, 3);
}

/*
 * ai_hold_89d2 - guest t$22 @$89D2 (end-of-stage scroll hold).
 * Invisible helper (SPRIMAGE often $14D8). While +$1F counts down:
 *   ORA $0A,#$02 (hold scroll bit). At 0: STZ $0A, FUN_35f7 free.
 * Not a barrier  -  PC debug draw shows a rect; Gear paints nothing.
 * Cart @$9352; STAX end dump: xy~$004C,$009D under portal.
 */
void ai_hold_89d2(void)
{
	Actor *a = cur_actor();
	u8 n;

	n = (u8)(a->u.t22_hold.countdown - 1);
	if(n == 0) {
		g_game.camera.scroll_gate = 0;
		FUN_35f7();
		return;
	}
	a->u.t22_hold.countdown = n;
	g_game.camera.scroll_gate = (u8)(g_game.camera.scroll_gate | 0x02);
}

/*
 * ai_ending_28 - guest t$28 (welcome-home text; cart-loaded).
 * Pen cycle +$1F breathe; even frames spawn sparkles and rise Y-1.
 */
void ai_ending_28(void)
{
	FUN_1c55(1, 3);
	goz_31fc(0x1f);
	if((g_game.camera.frame & 1) != 0)
		return;
	goz_3182(0x0a, 6);
	FUN_1afe(0xff);
}

/* goz_host_0c4b_dock_arm_pilot - elevator done: SFX $09's voice off (t$46). */
static void goz_host_0c4b_dock_arm_pilot(void)
{
	FUN_371f(0xf7);
	FUN_2ff4();
	FUN_23ba(0x48);
	f6_ptr()[7] = 0x27;
	f6_ptr()[9] =
		g_ram[(ushort)(g_game.session.difficulty + 0xd68)];
	g_game.dock.pilot_timer = (char)g_ram[(ushort)(g_game.session.difficulty + 0xd6a)];
	g_game.dock.pilot_dx = 1;
}

/*
 * goz_portal_enter_from_sign - guest t$09 hit path @$686C..$68CA.
 *
 * First touch ($13==0): FUN_2349 vs player; on hit SFX #$0B, $2F<-+$20,
 * $AD<-+$22, $1B=1, $13=$12 (fade). Miss -> pens only.
 *
 * Every armed/fade frame (@$689E): temporary FUN_1b02(+5) on the sign,
 * $24A8 octant from sign->player, pull player ($3F) via $21E2/$21E0
 * through $F6 (FUN_1b1d/1b19), then FUN_1b02(-5) to undo the sign nudge.
 * That is what slides the ship into the portal during fade; without the
 * undo, the child t$09 walks +5/frame to the right edge (PC bug).
 *
 * Main loop $13->0 -> dock stay / load. Needs godmode OFF for first touch.
 */
static void goz_portal_enter_from_sign(byte *sign)
{
	byte saved_6f;
	byte idx;
	byte dx;
	byte dy;

	if(sign[0x20] == 0xff) {
		g_game.session.portal_seen = 1;
		FUN_1c55(4, 7);
		return;
	}
	if(g_game.session.xfer_timer == 0) {
		saved_6f = g_game.session.score_lock;
		g_game.session.score_lock = 0; /* guest STZ $6F around FUN_2349 */
		if(FUN_2349() == 0) {
			g_game.session.score_lock = saved_6f;
			g_game.session.portal_seen = 1;
			FUN_1c55(4, 7);
			return;
		}
		g_game.session.score_lock = saved_6f;

		FUN_1cad(0x0b);
		g_game.session.stage = sign[0x20];
		g_game.session.dock_flags = sign[0x22];
		g_game.session.exit_armed = 1;
		g_game.session.xfer_timer = 0x12;
		g_game.script.ended = 0;
		g_game.session.coda_timer = 0;
	}

	/* Guest @$689E..$68C1  -  sign nudge, pull ship, undo nudge */
	FUN_1b02(5);
	(void)goz_24a8();
	idx = (byte)(g_game.aim.dir & 7);
	set_f6_addr(player_addr());
	dx = g_ram[(ushort)(0x21e2 + idx)];
	dy = g_ram[(ushort)(0x21e0 + idx)];
	FUN_1b1d(dx);
	FUN_1b19(dy);
	FUN_1b02(0xfb);

	g_game.session.portal_seen = 1;
	FUN_1c55(4, 7);
}

/*
 * Guest @$6802: walk list from $4450 (skip types $10..$1D), FUN_3420(9),
 * place child at parent xy (X-1), child +$1F=1 + copy +$20/+22.
 * That child is what FUN_2349-touches; parent stays at +$1F=2.
 */
static void goz_sign_spawn_touch_child(byte *parent)
{
	ushort saved = cur_addr();
	ushort child;
	byte parent_1f = parent[0x1f];
	byte t;
	int guard;

	set_cur_addr(0x4450);
	FUN_366b();
	for(guard = 0; guard < 256; guard++) {
		if(cur_addr() < GOZ_POOL_BASE || cur_addr() >= GOZ_POOL_END)
			break;
		t = cur_actor()->type;
		if(t >= 0x1e || t < 0x10)
			break;
		FUN_366b();
	}
	DAT_35f6 = 2;
	g_ram[0x35f6] = 2;
	FUN_3420(9);
	child = f6_addr();
	set_cur_addr(saved);
	if(f6_hi() == 0 || child < GOZ_POOL_BASE || child >= GOZ_POOL_END)
		return;

	set_f6_addr(child);
	FUN_1bad();
	FUN_1b1d(0xff);
	f6_ptr()[0x1f] = 1;
	f6_ptr()[0x22] = parent[0x22];
	f6_ptr()[0x20] = parent[0x20];
	if(parent_1f == 4) {
		f6_ptr()[0x1f] = 3;
		f6_ptr()[0] = (byte)(f6_ptr()[0] | 0x20);
		/* Guest $6864 JMP $35F7: the mode-4 parent frees itself. */
		FUN_35f7();
	}
}

static void path_vm_run(void)
{
	int guard = 0;

	g_game.path.pc = cur_actor()->priv_19[1];
	do {
		byte y = g_game.path.pc;
		ushort base = g_game.path.base;
		g_game.path.op = RAM(base + y);
		if(path_vm_op() != 0)
			return;
		if(++guard > 32)
			return;
	} while(1);
}

/*
 * FUN_261f - guest $261F. Path VM with script base $25FF (spawner).
 *
 * $25FF hold loop is `41 01 00 / E0 00` (X+1 cancel scroll, Y+0). Bob
 * block at +8 is `59 01 04` (Y+4 x25) etc. Flat floor emitters
 * (child +$1F==$29, script `fb 1a 00`) must never apply bob dy -- PC
 * dumps (pc_spawn/pc_spawn2) showed +$1A mid-bob and t$29 stairs at
 * $F9/$101/$119 (= hold Y + n*4). Freeze VPOS across the path run so
 * FUN_1b34(t$29) strips stay flat; still allow X-hold.
 */
void FUN_261f(void)
{
	Actor *a = cur_actor();
	u8 ylo;
	u8 yhi;
	int flat_floor;

	g_game.path.base = 0x25ff;
	g_game.path.pick = 0;

	flat_floor = (a->u.t08_spawner.child_type == 0x29);
	ylo = (u8)a->y;
	yhi = (u8)(a->y >> 8);
	/*
	 * If cursor already drifted into the bob block, snap back to the
	 * hold loop and the spawn Y ($5C + #$9D = $00F9 for `08 5c 00`).
	 */
	if(flat_floor && a->priv_19[1] >= 8) {
		a->priv_19[1] = 0;
		a->priv_19[0] = 0;
		ylo = 0xf9;
		yhi = 0;
	}
	path_vm_run();
	if(flat_floor) {
		a->y = (u16)(ylo | (yhi << 8));
		if(a->priv_19[1] >= 8) {
			a->priv_19[1] = 0;
			a->priv_19[0] = 0;
		}
	}
}

static void path_vm_2631(byte a_off)
{
	ushort base = (ushort)((ushort)g_game.actor_sys.type_rec + a_off);

	g_game.path.event = 0;
	g_game.path.base = base;
	path_vm_run();
}

/*
 * FUN_262b - guest $262B. Like $262F but STX $B7 first (dragon path pick).
 */
void FUN_262b(byte a_off, byte b7)
{
	g_game.path.pick = b7;
	path_vm_2631(a_off);
}

/*
 * FUN_262f - guest $262F. Path VM at (type_record $4A) + A.
 * t$2D: LDA #$10 / JSR $262F -> script at tmpl+$10.
 */
void FUN_262f(byte a_off)
{
	g_game.path.pick = 0;
	path_vm_2631(a_off);
}

#include "goz_enemies.c"

/*
 * goz_242a - guest $242A. Temporarily ($3F)=($F6), JSR $2442 (chase
 * toward F6 as if it were the player), restore $3F.
 */
static void goz_242a(void)
{
	u16 saved = player_addr();

	set_player_addr(f6_addr());
	goz_2442();
	set_player_addr(saved);
}

/*
 * goz_music_arm - guest $3286, an object AI's tail: pins the object's X
 * to $28 ($328A), then one-shot FUN_2762(song_off) + $3A71, $FD18 = fd18.
 * If $DE!=0: optional FUN_3b16 stop when $0D was set.
 */
void goz_music_arm(byte song_off, byte fd18)
{
	g_game.session.song_fd18 = fd18;
	g_game.session.song_off = song_off;
	cur_actor()->x = (cur_actor()->x & 0xff00) | 0x28;
	if(g_game.session.music_off != 0) {
		if(g_game.session.object_song != 0) {
			g_game.session.object_song = 0;
			FUN_3b16();
		}
		return;
	}
	if(g_game.session.object_song != 0)
		return;
	g_game.session.object_song = 1;
	FUN_2762(song_off);
	goz_music_song_load(f6_lo(), f6_hi());
	g_ram[0xfd18] = fd18;
	DAT_fd18 = fd18;
}

/*
 * ai_hunter_63d5 - guest t$0F @$63D5 (hunter/chaser addon).
 * Unclaimed: follow t$1E container with jitter ($28F5); if no case,
 * FUN_1a28 claim ($73). The jitter's SBC #3 has no SEC: the first value
 * (Y) borrows from $23BA's clear carry, the second (X) from the first.
 * Claimed: idle hover at player+(-10,-10) via $28ED
 * (upper-left of ship); while hunting, $242A chase filtered enemies and
 * $2F84 contact kill. Hover between bursts (+$22); B-fire ROF ($21AA)
 * restarts hunt. +$23 hunt timer -> $2D then hover.
 * A freed target (+4=$FF, FUN_362a) keeps its type, and the guest keeps
 * chasing it until the $08&$1F re-scan moves the lock on. Dock or fade
 * ($62|$13 != 0) forces the hover path.
 */
void ai_hunter_63d5(void)
{
	Actor *a = cur_actor();
	u8 gate;
	u8 dx, dy;
	u8 t;
	u8 abs_dy;
	u16 tgt;
	u16 pl;
	u8 *player;
	u8 *target;

	g_game.scratch.retarget = 0;
	FUN_1c55(1, 3);
	gate = FUN_1a0e();
	if(gate == 0) {
		if(FUN_23ba(0x1e) != 0) {
			FUN_1a28();
			goto claimed;
		}
		t = (u8)(FUN_1fa0() & 7);
		dy = (u8)(t - 4);
		dx = (u8)((FUN_1fa0() & 7) - 3 - (t < 4));
		goz_28f5(dx, dy);
		return;
	}
	if(gate == 2)
		return;

claimed:
	if((u8)g_game.session.pickups_off != 0) {
		FUN_35f7();
		return;
	}

	if(((u8)g_game.camera.docked | (u8)g_game.session.xfer_timer) != 0)
		goto hover;

	if(FUN_21aa() == 0 && a->u.t0f_hunter.hovering != 0)
		goto hover;

	a->u.t0f_hunter.hovering = 0;
	set_f6_addr(a->u.t0f_hunter.target);

	if((g_game.camera.frame & 0x1f) == 0)
		goto advance;

	tgt = (u16)f6_addr();
	if(tgt != 0 && f6_hi() != 0 &&
		RAM(tgt + 2) != 0xff)
		goto have_target;

retarget:
	if(g_game.scratch.retarget != 0)
		goto hover;
	g_game.scratch.retarget = 1;
	set_f6_addr(player_addr());

advance:
	if(FUN_23a1() != 0)
		goto retarget;
have_target:
	if(f6_hi() == 0 || f6_hi() == 0xff)
		goto retarget;
	a->u.t0f_hunter.target = f6_addr();
	tgt = (u16)f6_addr();
	t = RAM(tgt + 2);
	if(t == 0xff)
		goto retarget;
	if(t < 0x0c)
		goto advance;
	if(t == 0x08)
		goto advance;
	if(t < 0x10)
		goto advance;
	if(t == 0x25 || t == 0x63)
		goto advance;
	if(RAM(tgt + 8) != 0)
		goto advance;
	if(RAM(tgt + 7) >= 0xa0)
		goto advance;

	pl = player_addr();
	if(pl < GOZ_POOL_BASE || pl >= GOZ_POOL_END)
		pl = goz_find_player();
	if(pl == 0)
		goto advance;
	player = GUEST_PTR(pl);
	target = GUEST_PTR(tgt);
	{
		s16 dy16 = (s16)((player[9] | ((u16)player[10] << 8)) -
			(target[9] | ((u16)target[10] << 8)));
		abs_dy = (u8)((dy16 < 0) ? -dy16 : dy16);
		if(abs_dy >= 0x46)
			goto advance;
	}

	set_f6_addr(tgt);
	goz_242a();
	(void)FUN_2f84();
	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);
	{
		u8 timer = (u8)(a->u.t0f_hunter.hunt_timer - 1);
		a->u.t0f_hunter.hunt_timer = timer;
		if((s8)timer < 0) {
			a->u.t0f_hunter.hunt_timer = 0x2d;
			a->u.t0f_hunter.hovering = 1;
		}
	}
	return;

hover:
	dx = 0xf6;
	dy = 0xf6;
	if(g_game.session.xfer_timer != 0) {
		dx = 0;
		dy = 0;
	}
	if((u8)g_game.session.coda_timer != 0) {
		FUN_1b02(2);
		return;
	}
	goz_28ed(dx, dy);
	if((a->x >> 8) != 0)
		goz_28ed(1, 0xf6);
	(void)FUN_2f84();
	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);
	a->u.t0f_hunter.hovering = 1;
	a->u.t0f_hunter.hunt_timer = 0x2d;
}

/*
 * ai_vlaser_653f - guest t$0E @$653F (SEBB vertical laser pickup).
 * Unclaimed ($72==0): touch $2349 -> SFX+$1A28 claim; else $1FFF and
 * Y+1 every 4 frames (slow drift down). Claimed: anti-cull; spring hover
 * at player+(9,-7) via $28ED x2; FUN_21aa ROF -> FUN_2f48(A=3) t$05 with
 * +$24=3 (upward VSIZ beam in ai_shot_7053); JMP $2F84 hitlist.
 * t$07 is the $6CC8 scale pulse, not this.
 */
void ai_vlaser_653f(void)
{
	byte gate;
	byte dx, dy;

	gate = FUN_1a0e();
	if(gate == 2)
		return;
	if(gate == 0) {
		if(FUN_2349() == 0) {
			(void)FUN_1fff();
			if((g_game.camera.frame & 3) == 0)
				FUN_1afe(1);
			return;
		}
		FUN_1cad(4);
		FUN_1a28();
	}

	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);
	if((byte)g_game.session.pickups_off != 0) {
		FUN_35f7();
		return;
	}
	if((byte)g_game.session.coda_timer != 0) {
		FUN_1afe(0xFE);
		return;
	}

	dx = 9;
	dy = 0xf9; /* -7: hover above ship */
	if(g_game.session.xfer_timer != 0) {
		dx = 0;
		dy = 0;
	}
	goz_28ed(dx, dy);
	goz_28ed(dx, dy);

	if(FUN_21aa() != 0)
		(void)FUN_2f48(3, 0x00, 0xF6);

	(void)FUN_2f84();
}

/*
 * ai_sonic_65ec - guest t$0D @$65EC (TREY sonic beam pickup).
 * Unclaimed ($71==0): FUN_2349 touch -> claim FUN_1a28 ($71); else $1FFF.
 * Attached: spring float (+$11,-6) via $28EDx2; fire when not dock, B not
 * held, ($08&7)==0 -> FUN_2f48(A=2) t$05 +$24=2 (VSIZ grow beam).
 */
void ai_sonic_65ec(void)
{
	Actor *a = cur_actor();
	u8 gate;
	u8 dx, dy;

	gate = FUN_1a0e();
	if(gate == 2)
		return;
	if(gate == 0) {
		if(FUN_2349() == 0) {
			(void)FUN_1fff();
			return;
		}
		FUN_1cad(4);
		FUN_1a28();
	}

	if((u8)g_game.session.pickups_off != 0) {
		FUN_35f7();
		return;
	}
	if((u8)g_game.session.coda_timer != 0) {
		FUN_1b02(2);
		return;
	}

	dx = 0x11;
	dy = 0xfa; /* -6 */
	if(g_game.session.xfer_timer != 0) {
		dx = 0;
		dy = 0;
	}
	goz_28ed(dx, dy);
	goz_28ed(dx, dy);

	if(((u8)g_game.camera.docked | (u8)g_game.session.xfer_timer) == 0 &&
		(g_game.ship.buttons & 2) == 0 &&
		(g_game.camera.frame & 7) == 0) {
		FUN_1cad(4);
		(void)FUN_2f48(2, 0x0f, 0);
	}

	a->sprctl0 = (u8)(a->sprctl0 & 0xdf);
	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);
	(void)FUN_2f84();
}

/*
 * ai_twin_6681 - guest t$0C @$6681 (STAR/STAB small eye weapon).
 * $70==0: follow t$21 via $28F5(0,$EC); on miss FUN_1a28 claim.
 * Claimed: $28ED(0,Y) spring home once/frame (Y=$14 / 0 / $EC) -- not
 * instant place; that was the STAB "teleport attach" bug. Fire on $21AA
 * ROF -> FUN_2f48(1,...) t$05 +$24=1 straight shot; JMP $2F84.
 */
void ai_twin_6681(void)
{
	Actor *a = cur_actor();
	u8 gate;
	u8 yoff;

	gate = FUN_1a0e();
	if(gate == 2)
		return;
	if(gate == 0) {
		if(FUN_23ba(0x21) != 0) {
			/* Eyeball gone -- claim as weapon */
			FUN_1a28();
		} else {
			goz_28f5(0, 0xEC); /* guest $6691 */
			if((g_game.camera.frame & 7) == 0)
				(void)FUN_1b42(0x35, 0xE7, 1);
			(void)FUN_1fff();
			FUN_2289();
			return;
		}
	}

	/* Claimed / home path (guest $66AD+): spring, do not teleport */
	if((u8)g_game.session.pickups_off != 0) {
		FUN_35f7();
		return;
	}
	if((u8)g_game.session.coda_timer != 0) {
		FUN_1b02(2);
		return;
	}
	if(FUN_21aa() != 0)
		(void)FUN_2f48(1, 0x0F, 1);
	a->sprctl0 = (u8)(a->sprctl0 | 0x20);
	yoff = 0x14;
	if(g_game.session.xfer_timer != 0)
		yoff = 0;
	if(g_game.camera.docked != 0)
		yoff = 0xEC;
	goz_28ed(0, yoff); /* guest $66E1 JSR $28ED once */
	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);
	(void)FUN_2f84();
}

/*
 * ai_sign_67a3 - guest t$09 @$67A3 ("ENTER PORTAL" sign).
 *
 * Park: +$21!=0 -> $0A=2; Xlo==$50 -> $0A=7 (not >= -- offscreen $FF
 * must not park). Arming: +$1F 0->2 + spawn child with +$1F=1; only
 * that child (or +$22 bit4 shortcut) runs FUN_2349 touch.
 *
 * Visual split (not palette limits): template SPRIMAGE $6913 is the thin
 * color-cycling edge (data sits right after this AI). Guest @$67F5
 * FUN_276e($D2,$03) switches the parent to type_rec+$02D2 ($6A5E) -- the
 * wide portal body. Child keeps $6913 at X-1. Skipping $276E left both
 * SCBs on $6913 so soft-Suzy only showed the edge sliver.
 *
 * Hold-laser stop: guest @$68E9 st==2 path ends in $2311 (FUN_1fff) so
 * $6B parks tip t$06 on the portal; without it the beam ghosts through.
 */
void ai_sign_67a3(void)
{
	Actor *a = cur_actor();
	u8 st;

	if(a->u.t09_sign.park != 0) {
		g_game.camera.scroll_gate = 2;
		if((u8)a->x == 0x50)
			g_game.camera.scroll_gate = 7;
	}

	/* +$22 bit4: SKIP self and enter touch without +$1F==1 */
	if((a->u.t09_sign.dock_flags & 0x10) != 0) {
		a->sprctl1 = (u8)(a->sprctl1 | 4);
		a->ext[2] = 0xe6;
		goz_portal_enter_from_sign((u8 *)a);
		return;
	}

	st = a->u.t09_sign.state;
	if(st == 4) {
		goz_sign_spawn_touch_child((u8 *)a);
		return;
	}
	if(st == 0) {
		a->u.t09_sign.state = 2;
		/* Guest @$67E1: hitbox + pen seed + wide SPRIMAGE, then child */
		goz_284c(0x0f);
		a->pal[3] = 0x88;
		a->pal[7] = 0x88;
		a->pal[6] = 0xcc;
		FUN_276e(0xd2, 0x03);
		goz_sign_spawn_touch_child((u8 *)a);
		return;
	}
	if(st == 1) {
		goz_portal_enter_from_sign((u8 *)a);
		return;
	}
	if(st == 2) {
		/* Heal dumps / prior PC runs that armed without $276E */
		if(a->image == 0x6913) {
			goz_284c(0x0f);
			a->pal[3] = 0x88;
			a->pal[7] = 0x88;
			a->pal[6] = 0xcc;
			FUN_276e(0xd2, 0x03);
		}
		/* Guest @$68CD: even shimmer $1C55; always $1C37 on D..F */
		if((g_game.camera.frame & 3) == 0)
			FUN_1c55(5, 7);
		FUN_1c37(0x0d, 0x0f);
		if(g_game.session.xfer_timer != 0)
			return;
		/*
		 * Guest @$68E9: expand box, Y-nudge + $2314 (player bump) x2,
		 * restore box, then $2311 = FUN_1fff (stops hold-laser / parks
		 * tip t$06 via $6B) falling into $2314.
		 */
		goz_284c(0x13);
		FUN_1afe(0x0f);
		FUN_2314();
		FUN_1afe(0xe2);
		FUN_2314();
		FUN_1afe(0x0f);
		goz_284c(0x0f);
		ai_seafloor_2311();
		return;
	}
	FUN_1c37(4, 7);
}

/*
 * ai_ending_27 - guest t$27 @$760A (ending ship rear half).
 * First frame: $1D, FUN_2326, $0A=$07. Shrink H/VSIZ + path @$0C until
 * +$20 arms coda: welcome t$28 at +$21=$1E, fireworks t$7E while >=$3C.
 */
void ai_ending_27(void)
{
	Actor *a = cur_actor();
	u8 n;

	if(g_game.session.pickups_off == 0) {
		g_game.session.pickups_off = 1;
		FUN_2326();
		g_game.camera.scroll_gate = 7;
	}
	FUN_1c55(4, 6);

	if(a->u.t27_ship_half.coda != 0) {
		/* guest $75B4 */
		if(g_game.hud.anim_busy != 0) {
			FUN_35f7();
			return;
		}
		n = (u8)(a->u.t27_ship_half.coda_timer + 1);
		a->u.t27_ship_half.coda_timer = n;
		if(n == 0x1e) {
			(void)goz_32b6(0x28);
			return;
		}
		if(n < 0x3c)
			return;
		if(FUN_1fa0() >= 0x19)
			return;
		if(goz_32b6(0x7e) != 0)
			return;
		f6_ptr()[0x21] = (u8)((FUN_1fa0() & 3) ^ 0xff);
		f6_ptr()[0x20] = (u8)((FUN_1fa0() & 3) - 2);
		f6_ptr()[0x0f] = (u8)(FUN_1fa0() & 0x0f);
		f6_ptr()[0x22] = (u8)((FUN_1fa0() & 0x0f) + 0x1e);
		return;
	}

	g_game.password.saved[0] = 0;
	g_game.password.saved[1] = 0;
	g_game.password.saved[2] = 0;
	g_game.password.saved[3] = 0;

	n = (u8)((u8)a->hsize - 1);
	if(n != 0) {
		a->hsize = (u16)((a->hsize & 0xff00) | n);
		a->vsize = (u16)((a->vsize & 0xff00) | n);
		FUN_262f(0x0c);
		return;
	}
	if((a->sprctl0 & 0x20) != 0)
		FUN_35f7();
	else
		a->u.t27_ship_half.coda = 1;
}

/*
 * ai_suit_77a4 - guest t$7F @$77A4 (spacesuit falling into portal).
 * First tick (+$20==0): arm +$20=1, FUN_2762 + $1CC2 cart streams
 * (type+8 pri $FB, type+$2B pri $F9) -- shrink bed; end FUN_1cad($0B).
 * Every tick: FUN_1c55; +$1F - 1, at 0 free with +$1F left as it was;
 * else store it and goz_3128 shrinks.
 * Spawn +$1F large (~$3C); HSIZ/VSIZ = +$1F<<4. The ending overlays
 * point t$7F at $1750 instead.
 */
void ai_suit_77a4(void)
{
	Actor *a = cur_actor();
	u8 n;

	if(a->u.t7f_suit.armed == 0) {
		a->u.t7f_suit.armed = 1;
		FUN_2762(0x08);
		goz_1cc2(0xfb); /* guest LDY #$FB */
		FUN_2762(0x2b);
		goz_1cc2(0xf9); /* guest LDY #$F9 */
	}
	FUN_1c55(4, 6);
	n = (u8)(a->u.t7f_suit.scale - 1);
	if(n == 0) {
		(void)FUN_1cad(0x0b);
		FUN_35f7();
		return;
	}
	a->u.t7f_suit.scale = n;
	goz_3128(n);
}

/*
 * ai_dock_hud_7fb2 - guest t$4D @$7FB2 (lives numeral + 4 password letters).
 * Template AI: FUN_2762($0A) glyph table, then +$1F selects slot:
 *   +$1F==4: lives @$8006 -- g_ram $14DC/$14E7 from $82 (DEX while $DF),
 *            blink when $83!=0 and ($08&8)==0 via CTL1 SKIP; else bind.
 *   +$1F=0..3: password letter from $74,X; blank $0B -> SKIP; else FUN_276e
 *            from type_rec+$0A table and clear SKIP. $29+$86 cursor pen pulse.
 *
 * Host: type-table slot for $4D may be empty after load_stage clears
 * $9D..$10 -- FUN_1a4c before FUN_2762, only then: it writes $E2, which
 * the guest's AI leaves alone. Digit words from g_ram@$14DC,
 * not the fake Ghidra DAT_14dc .bss (that drew a flashing strip).
 *
 * Menu/stage stream uses AI $9E7F (ai_menu_digit_9e7f): same body after
 * FUN_1b02(+$20) scroll cancel. Dock stays on $7FB2 (no world scroll).
 */
void ai_dock_hud_7fb2(void)
{
	Actor *a = cur_actor();
	u8 slot = a->u.t4d_dock_hud.slot;
	u8 idx;
	u8 *tab;
	u8 lo, hi;
	u16 table;
	u16 rec;

	if(RAM(0x4314 + 0x4d * 2 + 1) == 0)
		FUN_1a4c(0x4d);
	FUN_15b5(0x4d);
	table = g_game.actor_sys.type_slot;
	rec = (u16)(RAM(table) | (RAM(table + 1) << 8));
	if((u8)(rec >> 8) == 0)
		return;
	g_game.actor_sys.type_rec = (short)rec;

	FUN_2762(0x0a);

	if(slot == 4) {
		/* Lives digit @$8006 */
		if(g_game.dock.bonus_countup != 0) {
			g_game.dock.bonus_countup = (u8)(g_game.dock.bonus_countup - 1);
			if(g_game.dock.bonus_countup == 0)
				FUN_1cad(4);
		} else if((g_game.camera.frame & 8) == 0 && g_game.dock.blink != 0) {
			a->sprctl1 = (u8)(a->sprctl1 | 4);
			return;
		}
		idx = (u8)g_game.session.lives;
		if(g_game.dock.bonus_countup != 0) {
			if(idx == 0) {
				a->sprctl1 = (u8)(a->sprctl1 | 4);
				return;
			}
			idx = (u8)(idx - 1);
		}
		if((s8)idx < 0) {
			a->sprctl1 = (u8)(a->sprctl1 | 4);
			return;
		}
		a->image = (u16)(g_ram[(u16)(0x14dc + idx)] |
			((u16)g_ram[(u16)(0x14e7 + idx)] << 8));
		a->sprctl0 = 0x45;
		a->pal[0] = 8;
		a->pal[1] = 0xcc;
		a->sprctl1 = 0x10;
		return;
	}

	/* Password letter @$7FDB: X = +$1F slot into $74 */
	idx = slot;
	if(g_game.password.opened != 0 && idx == (u8)g_game.password.cursor) {
		u8 pen = (u8)((a->pal[0] + 1) & 7);
		pen = (u8)(pen | 8);
		if(pen >= 0x0d)
			pen = 8;
		a->pal[0] = pen;
	} else {
		a->pal[0] = 0x0c;
	}

	{
		u8 letter = g_game.password.shown[idx];
		if(letter == 0x0b) {
			a->sprctl1 = (u8)(a->sprctl1 | 4);
			return;
		}
		tab = f6_ptr();
		lo = tab[(u16)(letter << 1)];
		hi = tab[(u16)((letter << 1) + 1)];
		FUN_276e(lo, hi);
		a->sprctl1 = (u8)(a->sprctl1 & 0xfb);
	}
}

/*
 * ai_ending_7b - guest t$7B @$8228 (lake sparkle).
 * +$1F countdown wander via $246A/$2472; at 0 re-roll X/Y in lake band.
 */
void ai_ending_7b(void)
{
	static const s8 tab_dx[8] = { 0, 2, 3, 2, 0, -2, -3, -2 };
	static const s8 tab_dy[8] = { -3, -2, 0, 2, 3, 2, 0, -2 };
	Actor *a = cur_actor();
	u8 n;
	u8 idx;
	u8 base;
	u8 r;

	n = a->u.t7b_sparkle.countdown;
	if(n != 0) {
		n = (u8)(n - 1);
		if(n == 0) {
			FUN_35f7();
			return;
		}
		a->u.t7b_sparkle.countdown = n;
		idx = (u8)(FUN_1fa0() & 7);
		FUN_1b02((u8)(tab_dx[idx] << 1));
		FUN_1afe((u8)tab_dy[idx]);
		/* $824C CLC; SBC #$CF takes y - $D0, and frees below $D0 */
		if((u8)a->y < 0xd0) {
			FUN_35f7();
			return;
		}
		base = (u8)((u8)a->y - 0xd0);
	} else {
		if((FUN_1fa0() & 1) != 0)
			return;
		a->x = (u16)((a->x & 0xff00) | (u8)((FUN_1faf() & 0x7f) + 0x10));
		do {
			base = (u8)(FUN_1fa0() & 0x3f);
		} while(base >= 0x31);
		a->y = (u8)(base + 0xcf);
	}
	/* guest $827B: HSIZ = (base<<1) + (rand&$1F)+$0A */
	r = (u8)((FUN_1faf() & 0x1f) + 0x0a);
	a->hsize = (u16)((a->hsize & 0xff00) | (u8)((base << 1) + r));
}

/*
 * ai_menu_digit_9e7f - guest menu t$4D @$9E7F.
 * LDY #$20 / LDA ($3D),Y / JSR $1B02 then same body as $7FB2.
 * +$20 is usually 1 -- cancels listwalk X-1 so letters stay put.
 */
void ai_menu_digit_9e7f(void)
{
	FUN_1b02(cur_actor()->u.t4d_dock_hud.scroll_dx);
	ai_dock_hud_7fb2();
}

/*
 * ai_container_1e - guest t$1E (triangle weapon case; cart AI).
 * If $73!=0 (t$0F already claimed) free. Else shimmer; laser kill ->
 * score $50 + $3031 + $1F93 (unless hit-class $6A==2). Miss: bump.
 */
void ai_container_1e(void)
{
	if(g_game.ship.weapons[3] != 0) {
		FUN_35f7();
		return;
	}
	if((g_game.camera.frame & 3) == 0)
		FUN_1c55(1, 3);
	if(FUN_1fff() != 0) {
		if(g_game.box.hit_type != 2) {
			FUN_2269(0x50);
			(void)FUN_3031();
			FUN_1f93();
			return;
		}
	}
	FUN_2289();
}

/*
 * ai_ending_7e - guest t$7E (fireworks; cart-loaded).
 * Drift by +$20/+21; grow H/VSIZ; spray sparkles; free at +$1F>=$32.
 */
void ai_ending_7e(void)
{
	Actor *a = cur_actor();
	u8 n;
	u16 hs;

	FUN_1c55(1, 3);
	a->sprctl0 = (u8)(a->sprctl0 ^ (FUN_1fa0() & 0x30));
	n = (u8)(a->u.t7e_firework.age + 1);
	a->u.t7e_firework.age = n;
	if(n < 0x0a) {
		FUN_1b02(a->u.t7e_firework.vel_x);
		FUN_1afe(a->u.t7e_firework.vel_y);
		return;
	}
	if(n == 0x0a) {
		FUN_2762(0x0f);
		goz_1cc2(0x64); /* guest LDY #$64 */
	}
	if(n < 0x14) {
		hs = a->hsize;
		hs = (u16)(hs + a->u.t7e_firework.grow);
		a->hsize = hs;
		a->vsize = hs;
		goz_3182(0x0f, 6);
		goz_3182(0x0f, 6);
		goz_3182(0x0f, 6);
		goz_3182(0x0f, 6);
		return;
	}
	if(n >= 0x32) {
		FUN_35f7();
		return;
	}
	if(FUN_1fa0() < 0x1e)
		a->pal[0] = 0;
	hs = a->vsize;
	hs = (u16)(hs + 0x0a);
	a->vsize = hs;
	FUN_1afe(1);
}

/*
 * ai_song_arm_stub - guest t$98..$9D: the type's AI entry is the stub
 * LDA #$0D / LDY #fd18 / JMP $3286, with the song data after it (NEAR
 * t$9B @$9316 Y=$45, menu t$98 @$967F, ending t$9D @$7A60). Y is the
 * stub's operand at $2D+3.
 */
static void ai_song_arm_stub(void)
{
	byte fd18 = RAM(g_game.actor_sys.ai_vector + 3);

	goz_music_arm(0x0d, fd18);
}

/*
 * FUN_165f - guest $165F, the AI dispatch (JMP ($2D)). Dispatches on the
 * actor's type, not on the overlay address in $2D: each type runs one
 * code family on every stage, only relocated (docs/types.txt), while
 * one overlay address holds different types' code on different stages.
 * t$4D is the exception - the dock and the menu install different code.
 * t$49 (dock pad art) has an RTS for its AI.
 */
void FUN_165f(void)

{
	static byte s_ai_unknown[256];
	u8 type = cur_actor()->type;

	switch(type) {
	case 0x01: ai_player_7402(); break;
	case 0x02: ai_weapon_738a(); break;
	case 0x03: ai_part_7376(); break;
	case 0x04: ai_shield_71b3(); break;
	case 0x05: ai_shot_7053(); break;
	case 0x06: ai_part_6f3d(); break;
	case 0x07: ai_scale_6cc8(); break;
	case 0x08: ai_spawner_6c3f(); break;
	case 0x09: ai_sign_67a3(); break;
	case 0x0a: ai_t0a_6761(); break;
	case 0x0b: ai_death_6744(); break;
	case 0x0c: ai_twin_6681(); break;
	case 0x0d: ai_sonic_65ec(); break;
	case 0x0e: ai_vlaser_653f(); break;
	case 0x0f: ai_hunter_63d5(); break;
	case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15:
	case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b:
	case 0x1c: case 0x1d: ai_queue_1750(); break;
	case 0x1e: ai_container_1e(); break;
	case 0x1f: ai_emitter_7ad8(); break;
	case 0x20: ai_vbeam_7c58(); break;
	case 0x21: ai_eye_8439(); break;
	case 0x22: ai_hold_89d2(); break;
	case 0x23: case 0x24: ai_barrier_7f6d(); break;
	case 0x26: ai_the_end_7cca(); break;
	case 0x27: ai_ending_27(); break;
	case 0x28: ai_ending_28(); break;
	case 0x29: ai_floor_755d(); break;
	case 0x2a: ai_rock_7537(); break;
	case 0x2b: ai_missile_794e(); break;
	case 0x2c: ai_shooter_79b9(); break;
	case 0x2d: ai_hostile_7906(); break;
	case 0x2e: ai_bee_7b56(); break;
	case 0x2f: ai_dragon_75d8(); break;
	case 0x30: ai_tail_77fa(); break;
	case 0x31: ai_blob_7542(); break;
	case 0x32: ai_ship_32(); break;
	case 0x33: ai_eye_8d8c(); break;
	case 0x34: ai_dish_8a9e(); break;
	case 0x35: ai_shot_7f99(); break;
	case 0x36: ai_frog_36(); break;
	case 0x37: ai_city_7756(); break;
	case 0x38: ai_static_38(); break;
	case 0x39: ai_shot_39(); break;
	case 0x3a: ai_star_86a5(); break;
	case 0x3b: ai_eye_75bd(); break;
	case 0x3c: ai_arm_778d(); break;
	case 0x3d: ai_wasp_3d(); break;
	case 0x3e: ai_missile_3e(); break;
	case 0x3f: ai_spike_759b(); break;
	case 0x40: ai_urchin_7619(); break;
	case 0x41: ai_tentacle_7fea(); break;
	case 0x42: ai_gun_8e6f(); break;
	case 0x43: ai_gunner_9148(); break;
	case 0x44: ai_eye_44(); break;
	case 0x45: ai_shot_7e16(); break;
	case 0x46: ai_elevator_8100(); break;
	case 0x47: ai_electric_81d1(); break;
	case 0x48: ai_pilot_8171(); break;
	case 0x49: break;
	case 0x4a: ai_park_753c(); break;
	case 0x4b: ai_turret_7c30(); break;
	case 0x4c: ai_menu_pin_74fd(); break;
	case 0x4d:
		if(g_game.actor_sys.ai_vector == 0x7fb2 || g_game.actor_sys.ai_vector == 0x8006)
			ai_dock_hud_7fb2();
		else if(g_game.actor_sys.ai_vector == 0x9e7f || g_game.camera.docked == 0)
			ai_menu_digit_9e7f();
		else
			ai_dock_hud_7fb2();
		break;
	case 0x4e: ai_blob_7728(); break;
	case 0x4f: ai_tank_77ba(); break;
	case 0x50: ai_shell_7a03(); break;
	case 0x51: ai_howitzer_7829(); break;
	case 0x52: ai_bubble_7898(); break;
	case 0x53: ai_shroom_78f6(); break;
	case 0x54: ai_platform_7a91(); break;
	case 0x55: ai_block_7de9(); break;
	case 0x56: ai_crystal_7534(); break;
	case 0x57: ai_mountain_8581(); break;
	case 0x58: ai_crystal_79de(); break;
	case 0x59: ai_spinner_7909(); break;
	case 0x5a: ai_fractal_7869(); break;
	case 0x5b: ai_brain_7633(); break;
	case 0x5c: ai_station_774d(); break;
	case 0x5d: ai_robot_head_5d(); break;
	case 0x5e: ai_robot_legs_5e(); break;
	case 0x5f: ai_hostile_761f(); break;
	case 0x60: ai_vmissile_7d45(); break;
	case 0x61: ai_plant_76a8(); break;
	case 0x62: ai_omelet_7999(); break;
	case 0x63: ai_blast_8b3b(); break;
	case 0x64: ai_seafloor_2311(); break;
	case 0x65: ai_coil_7fc6(); break;
	case 0x66: ai_hostile_7716(); break;
	case 0x67: ai_sucker_7ac5(); break;
	case 0x68: ai_eyes_89d4(); break;
	case 0x69: ai_jelly_69(); break;
	case 0x6a: ai_solid_7ac6(); break;
	case 0x6b: ai_scenery_7b72(); break;
	case 0x6c: ai_break_7c71(); break;
	case 0x6d: FUN_27dc(); break;
	case 0x6e: case 0x72: ai_column_7f96(); break;
	case 0x6f: ai_break_7fec(); break;
	case 0x70: case 0x73: case 0x74: case 0x75: ai_pipe_1fe9(); break;
	case 0x71: ai_break_81f7(); break;
	case 0x76: ai_flame_8bd0(); break;
	case 0x77: ai_box_7771(); break;
	case 0x78: case 0x7a: break;	/* ending: $808C, $8013 are RTS */
	case 0x79: ai_ending_79(); break;
	case 0x7b: ai_ending_7b(); break;
	case 0x7c: ai_gate_7a77(); break;
	case 0x7d: ai_warn_863b(); break;
	case 0x7e: ai_ending_7e(); break;
	case 0x7f: ai_suit_77a4(); break;
	case 0x80: ai_ending_80(); break;
	case 0x81: ai_ending_81(); break;
	case 0x82: ai_drip_rock_7876(); break;
	case 0x83: ai_acid_782d(); break;
	case 0x84: ai_fuzz_84(); break;
	case 0x85: ai_tent_85(); break;
	case 0x86: ai_truck_777e(); break;
	case 0x87: ai_near_87(); break;
	case 0x88: ai_near_88(); break;
	case 0x89: ai_near_89(); break;
	case 0x8a: ai_near_8a(); break;
	case 0x8b: ai_zeta_8b(); break;
	case 0x8c: ai_zeta_8c(); break;
	case 0x8d: ai_zeta_8d(); break;
	case 0x8e: ai_zeta_8e(); break;
	case 0x8f: ai_zeta_8f(); break;
	case 0x90: ai_near_90(); break;
	case 0x91: ai_botz_91(); break;
	case 0x92: ai_botz_92(); break;
	case 0x93: ai_botz_93(); break;
	case 0x94: ai_bar_7c92(); break;
	case 0x95: ai_digi_8d90(); break;
	case 0x96: ai_final_96(); break;
	case 0x97: ai_face_75f5(); break;
	case 0x98: case 0x99: case 0x9a: case 0x9b: case 0x9c: case 0x9d:
		ai_song_arm_stub();
		break;
	default:
		if(!s_ai_unknown[type]) {
			s_ai_unknown[type] = 1;
			glog("FUN_165f: no AI for t$%02X ($2D=$%04X)\n", type, g_game.actor_sys.ai_vector);
		}
		break;
	}
}

/*
 * update_objects - walk the active object list for one frame.
 *
 * Guest: FUN_15cc ($15cc). For each object (DAT_003d): resolve type table
 * (FUN_15b5), load AI vector into DAT_002d, dispatch FUN_165f, then cull /
 * unlink off-screen via FUN_1662 / FUN_362a.
 *
 * Record layout: see Actor / GOZ_OBJ_SIZE. List ends when type (+2) == $FF.
 * After a full walk DAT_003d may leave the pool (e.g. $1573) - ignore that.
 */
void update_objects(void)

{
	byte bVar1;
	char in_C;
	int walk;

	g_digi_eye_lit = 0;
	g_game.actor_sys.brain_ran = 0;
	g_game.actor_sys.hit_count = 0;
	FUN_2ff4();
	FUN_366b();
	walk = 0;
	do {
		if(++walk > 256) {
			/* Phase 0: broken next-link - don't hang the host. */
			return;
		}
		/* Freed slots must not run AI (type byte often still set). */
		if(actor_is_free(cur_addr())) {
			return;
		}
		{
			int ba_n = 0;
			do {
				FUN_15b5(cur_actor()->type);
				/* $4C/$4D = type-table slot; word@slot = record; record+2 = AI */
				{
					ushort table = g_game.actor_sys.type_slot;
					g_game.actor_sys.type_rec = (short)(RAM(table) | (RAM(table + 1) << 8));
					g_game.actor_sys.ai_vector = (ushort)(RAM(g_game.actor_sys.type_rec + 2) |
						(RAM(g_game.actor_sys.type_rec + 3) << 8));
				}
				s_ai_carry = 0;
				if((g_game.camera.docked == 0) && ((g_game.camera.scroll_gate & 4) == 0)) {
					s_ai_carry = FUN_1b02(0xff);
				}
				DAT_35f6 = 0;
				g_game.actor_sys.cull_skip = 0;
				g_game.actor_sys.redispatch = 0;
				FUN_165f();
				if(s_walk_abort) {
					s_walk_abort = 0;
					return;
				}
				if(++ba_n > 64)
					break; /* Phase 0: free-redispatch runaway */
			} while(g_game.actor_sys.redispatch != 0);
		}
		FUN_1729();
		if((g_game.actor_sys.cull_skip == 0) && FUN_1662()) {
			if(cur_actor()->type == 5) {
				bVar1 = g_game.actor_sys.hit_count - 1;
				do {
					if(hit_actor(bVar1) == cur_addr()) {
						hit_drop(bVar1);
						break;
					}
					bVar1 = bVar1 - 1;
				} while(-1 < (char)bVar1);
			}
			set_f6_addr(cur_addr());
			FUN_362a();
			set_cur_addr(f6_addr());
		}
		{
			ushort cur = cur_addr();
			FUN_366b();
			/* No advance = list end or unhealed break. Do not re-AI cur. */
			if(cur_addr() == cur)
				return;
		}
		if(cur_actor()->type == 0xff) {
			return;
		}
		in_C = 0xfe < cur_actor()->type;
		if(in_C) {
			return;
		}
	} while(true);
}

void FUN_0906(char param_1)

{
	char cStack0000;

	g_game.session.scripted = g_game.session.scripted + 1;
	do {
		g_game.camera.frame = g_game.camera.frame + 1;
		cStack0000 = param_1;
		FUN_1766();
		update_objects();
		FUN_190e();
		FUN_12cb();
		FUN_0b7f();
		FUN_2203();
		g_game.session.coda_timer = 0;
		param_1 = cStack0000 + -1;
	} while(param_1 != 0);
	g_game.session.scripted = 0;
	return;
}

/*
 * load_stage - reset world state and spawn/load the current stage.
 *
 * Guest: FUN_07c3 ($07c3). Clears audio channels, zeros a ZP range, inits
 * object pool (FUN_33d8), runs Suzy math setup (FUN_4161), and spawns
 * objects via FUN_3420. DAT_002f selects stage/mode.
 */
void load_stage(void)

{
	char cVar1;
	bool bVar2;

	FUN_3b16();
	FUN_36c6();
	FUN_0926();
	g_game.ship.pad_prev = 0xff;
	g_game.ship.pad_new = 0xff;
	g_game.ship.buttons = 0xff;
	g_game.session.spare = 0xff;
	g_game.ship.shield_pulse = 0x14;
	cVar1 = 38;
	do {
		g_ram[(ushort)(byte)(cVar1 + 6)] = 0;
		cVar1 = cVar1 + -1;
	} while(-1 < cVar1);
	game_unpack_range(g_ram, 0x06, 0x2c);
	g_game.ship.laser_target = 0x0101;
	g_game.camera.tile_wait = 1;
	g_game.script.wait[4] = 1;
	g_game.box.off = 1;
	g_game.ship.hit_box_off = 1;
	DAT_0371 = 1;
	g_game.ship.shield_energy = 0xf0;
	g_game.ship.shield_on = 0;
	g_game.ship.fire_armed = 0;
	g_game.ship.fire_cooldown = 0;
	g_game.ship.laser_x = 200;
	g_game.script.lane = 4;
	g_game.session.scripted = 0;
	FUN_33d8();
	g_game.cart.fill = g_game.cart.heap;
	/* Guest: CLC ADC #$9F == byte ($2F-$61). FUN_42c9 -> $4161. */
	{
		byte x_42c9 = FUN_42c9((byte)(g_game.session.stage - 0x61));
		FUN_4161((byte)g_game.cart.index, x_42c9, (byte)(g_game.cart.index >> 8));
	}
	/* STX/STY $30/$31 = script start (= $4E before fill) */
	g_game.camera.script_ptr = g_game.cart.fill;
	/* A=1, X/Y = dest; fill stage stream */
	FUN_41d3(1, (byte)g_game.cart.fill, (byte)(g_game.cart.fill >> 8));
	/*
	 * Guest after $41D3: STX $4E / STY $4F (end ptr from $41FE $00/$01).
	 * Without this, $1A4C type fills restart at the script base and smash
	 * unread stream bytes ($30 still inside the payload).
	 */
	g_game.cart.fill = g_game.cart.dst;
	/*
	 * Clear type-table HI for slots $9D..$10 (keep $00..$0F boot templates).
	 * Guest: $15B5($9D); LDY#1; LDX#$9D; STA ($4C),Y; $4C-=2; DEX; CPX#$0F.
	 */
	FUN_15b5(0x9d);
	{
		byte x_clr = 0x9d;
		ushort slot;

		do {
			slot = g_game.actor_sys.type_slot;
			RAM(slot + 1) = 0;
			g_game.actor_sys.type_slot = (u16)(g_game.actor_sys.type_slot - 2);
			x_clr--;
		} while(x_clr != 0x0f);
	}
	g_game.palette.stage = FUN_19a5();
	g_game.ship.start_y = FUN_19a5();
	g_game.session.preroll = FUN_19a5();
	while(true) {
		cVar1 = FUN_19a5();
		if(cVar1 == -1) break;
		/* A = stream byte from FUN_19a5 */
		FUN_1a4c(cVar1);
	}
	set_cur_addr(0x4450);
	/*
	 * Guest: LDY#3 / LDA#$F2 / STA ($3D),Y / INY / LDA#$14 / STA ($3D),Y
	 * then LDA $3D/$3E / STA $1509/$150A (score back -> head).
	 */
	actor_set_next(GOZ_POOL_BASE, 0x14f2);
	g_ram[0x1509] = 0x50;
	g_ram[0x150a] = 0x44;
	FUN_3420(6);
	set_tip_part_addr(f6_addr());
	FUN_3420(2);
	set_nose_part_addr(f6_addr());
	FUN_3420(1);
	/* copy $00F6/$00F7 -> $003F/$0040 */
	set_player_addr(f6_addr());
	FUN_3420(3);
	set_exhaust_part_addr(f6_addr());
	cVar1 = 3;
	do {
		if(g_game.ship.weapons[cVar1] != 0) {
			FUN_3420(cVar1 + 12);
			f6_ptr()[0x1f] = 1;
		}
		cVar1 = cVar1 + -1;
	} while(-1 < cVar1);
	FUN_3420(4);
	set_shield_part_addr(f6_addr());
	FUN_1265();
	g_game.camera.y = 0x9d;
	if(g_game.ship.start_y != 0) {
		bVar2 = 0x62 < g_game.ship.start_y;
		player_ptr()[9] = (byte)(g_game.ship.start_y + 0x9d);
		player_ptr()[10] = (byte)bVar2;
	}
	if(g_game.session.preroll != 0) {
		FUN_0906(g_game.session.preroll);
	}
	FUN_0906(4);
	suzy_wait_blit();
	FUN_0968(g_game.palette.stage);
	return;
}

/*
 * goz_dock_exit_to_stage - host stand-in for guest dock $85-wait wake.
 *
 * Guest after X>=$8C: SFX #$0B, JSR $0954 (fade to black @$0968 idx0),
 * STZ $20, $13=1, $0F94 #$10 (16 black frames), then $2F/$84<-$87,
 * $62=0; caller load_stage.
 *
 * Host: arm the fade (no nested FUN_0954), hold black 16 passes (settle
 * 15, the 16th loads), epilogue + load_stage; $85 stays set to the load.
 * $13 = 1 through the black hold, as $0F41 sets it. Returns 1 on the
 * tick it loads the stage.
 */
int goz_dock_exit_to_stage(void)

{
	/* Phase 1: wait nibble lerp to black. */
	if(s_dock_exit_fade == 1) {
		if(g_game.hud.anim_busy != 0)
			return 0;
		g_game.palette.blackout = 0;
		g_game.session.xfer_timer = 1;
		s_dock_exit_settle = 15;
		s_dock_exit_fade = 2;
		return 0;
	}

	/* Phase 2: black hold (objects still tick like nested FUN_0f9d). */
	if(s_dock_exit_fade == 2) {
		if(s_dock_exit_settle != 0) {
			s_dock_exit_settle = (byte)(s_dock_exit_settle - 1);
			return 0;
		}
		s_dock_exit_fade = 0;

		g_game.session.stage = g_game.session.next_stage;
		g_game.session.saved_stage = (char)g_game.session.next_stage;
		g_game.session.exit_armed = 0;
		g_game.camera.docked = 0;
		g_game.dock.auto_fly = 0;
		g_game.script.ended = 0;

		load_stage();
		(void)goz_verify_load_stage_fill();
		return 1;
	}

	if(g_game.camera.docked == 0)
		return 0;
	/* Guest $0F30 / $74A2: exit only when $85 (Xlo>=$8C). $1C alone is the
	 * land auto-fly steer flag (FUN_2dc1 forces Left) and must not exit. */
	if(g_game.dock.gate_passed == 0)
		return 0;

	/* Guest $0F37..$0F3C: SFX then start fade (do not nest FUN_0954). */
	FUN_1cad(0x0b);
	g_game.palette.fade = 0;
	g_game.palette.blackout = 1;
	FUN_0968(0);
	s_dock_exit_fade = 1;
	s_dock_exit_settle = 0;
	return 0;
}

/* FUN_0d79 - enter dock: $87<-$2F, $2F=0, $62=1, clamps C0/75/1C,
 * load_stage($00). Also FUN_0968($dba[$87&7]), FUN_103c($87) password
 * unpack into $78..$7B, copy -> $74..$77. */
void FUN_0d79(void)

{
	char cVar1;

	g_game.session.next_stage = g_game.session.stage;
	g_game.session.stage = 0;
	g_game.session.dock_crashed = 0;
	g_game.camera.docked = 1;
	g_game.dock.gate_passed = 0;
	g_game.dock.y_max = 0xc0;
	g_game.dock.y_min = 0x75;
	g_game.dock.x_min = 0x1c;
	load_stage();
	FUN_0968(g_ram[(ushort)((g_game.session.next_stage & 7) + 0xdba)]);
	RAM(tip_part_addr() + 1) = RAM(tip_part_addr() + 1) | 4;
	FUN_103c(g_game.session.next_stage);
	cVar1 = 3;
	do {
		g_game.password.shown[cVar1] = g_game.password.trial[cVar1];
		cVar1 = cVar1 + -1;
	} while(-1 < cVar1);
	return;
}

/*
 * goz_host_enter_dock_from_portal - host stand-in for guest portal fade
 * → $0DE7 dock stay (not FUN_0f53).
 *
 * Guest $052B: $0954 / $0DE7 / $07C3. $0DE7 calls $0D79 (upper clamps
 * $89=$C0/$8A=$75/$8B=$1C) then nests LAB_0E3F until $85 fly-out.
 * FUN_0f53 is only the $10/lives path: it switches to tube clamps via
 * $0D6C and was wrongly used for portal — ship snapped into the lower
 * tube. Host: run $0D79 entry, keep upper clamps, return $62=1 so
 * main_loop can fly the bay; goz_dock_exit_to_stage on X>=$8C.
 * dump_after_boss_dock: $89/$8A/$8B = C0/75/1C, player Y~$B1.
 */
static void goz_host_enter_dock_from_portal(void)
{
	ushort pl;
	byte bVar1;
	char cVar2;
	byte ad;

	g_game.session.warn_arm = g_game.session.warn_pending;
	g_game.dock.blink = 0;
	ad = g_game.session.dock_flags;

	/* Guest $0DE7..: the stage bonus, and a life on the $0FC2 stages. */
	if((4 < g_game.session.stage) && (g_game.session.stage != 4)) {
		FUN_225e(5);
		g_game.dock.bonus_countup = 0;
		bVar1 = 3;
		do {
			if(g_game.session.stage == g_ram[(ushort)(bVar1 + 0xfc2)]) {
				g_game.session.lives = g_game.session.lives + 1;
				g_game.dock.blink = g_game.dock.blink + 1;
				g_game.dock.bonus_countup = 0x14;
				break;
			}
			bVar1 = bVar1 - 1;
		} while(-1 < (char)bVar1);
	}
	FUN_0d79();

	/* Keep C + RAM clamps on upper bay (sync_from_ram can otherwise
	 * restore a prior tube $89/$8A/$8B from g_ram). */
	g_game.dock.y_max = 0xc0;
	g_game.dock.y_min = 0x75;
	g_game.dock.x_min = 0x1c;

	/* Guest $0E17: AD bit6 → find next t$01 and FUN_362a (add-on handoff). */
	if((g_game.session.dock_flags & DOCK_NO_PAD) != 0) {
		set_cur_addr(player_addr());
		FUN_23ba(1);
		FUN_362a();
	}
	cVar2 = 3;
	do {
		g_game.password.saved[cVar2] = g_game.password.shown[cVar2];
		cVar2 = cVar2 + -1;
	} while(-1 < cVar2);

	/* Upper bay stay — do NOT FUN_0d6c / do NOT set $15 (elevator arm). */
	g_game.dock.land_arm = 0;
	g_game.dock.gate_passed = 0;
	g_game.dock.auto_fly = 0;
	g_game.script.ended = 0;
	g_game.session.coda_timer = 0;
	g_game.session.scripted = 0;
	g_game.dock.auto_park = 0;
	g_game.camera.docked = 1;
	g_game.dock.land_arm = 0;
	g_game.camera.docked = 1;
	/* Cancel any in-progress host dock-exit fade / land cutscene. */
	s_dock_exit_fade = 0;
	s_dock_exit_settle = 0;
	s_dock_land_phase = 0;
	s_dock_land_settle = 0;
	s_dock_land_skip_score = 0;
	s_dock_land_arm = 0;
	s_dock_via = DOCK_VIA_PORTAL;
	g_game.dock.gate_passed = 0;
	g_game.dock.auto_fly = 0;
	g_game.script.ended = 0;
	g_game.session.coda_timer = 0;
	g_game.dock.auto_park = 0;

	pl = goz_find_player();
	if(pl != 0) {
		set_player_addr(pl);
		RAM(pl + 0x1f) = 0;
	}
}

/*
 * LAB_0cde dock join -- split across attract phases so elev/pilot/fly-out
 * animate. SETUP elev $17; ELEV; pilot $1A; BOARD (FUN_0f92); FLY wait $85;
 * FADE via goz_dock_exit (SFX $0B + black). Skip from portal/brain here.
 */
static void goz_host_0c4b_dock_setup(byte saved_2f, byte ab_is_b)
{
	g_game.session.difficulty = ab_is_b ? 1 : 0;
	g_game.session.restarted = 1;
	g_game.session.stage = saved_2f;
	FUN_0d79();
	FUN_2ff4();
	FUN_23ba(0x46);
	f6_ptr()[9] = 0xfc;
	player_ptr()[9] = 0xc0;
	player_ptr()[7] = 0x41;
	player_ptr()[0x1f] = 1;
	g_game.dock.land_arm = 1;
	g_game.session.exit_armed = 1;
	player_ptr()[5] = 0x4d;
	player_ptr()[6] = 0x29;
	FUN_1cad(9);
	g_game.dock.elev_timer = (char)g_ram[(ushort)(g_game.session.difficulty + 0xd66)];
	g_game.dock.elev_dy = 0xff;
}

/*
 * FUN_0f53 - enter dock after $10 coda (death / script $FF).
 *
 * Guest $0F53: $0D79, STA $15=1, $3D/$F6=$3F, FUN_23a1, FUN_23b6(1),
 * $3F<-$F6 (lower t$01), FUN_35f7 frees $3D (upper ship), JMP $0F16
 * (tube clamps, unlock, STZ $85/$1B/$9A, wait $85 -- no INC $1C).
 *
 * $15 gates t$47 only; does NOT start pilot land cutscene (that is
 * LAB_0e8f while nested in FUN_0de7). Host: free upper, bind lower,
 * tube stay with $1C=0 for manual fly-out via goz_dock_exit_to_stage.
 * $3D is left on the freed upper ship. With $AD bit 5 the guest takes
 * $0F8A (STZ $67, JMP $0F37): the exit, whose SFX $0B plays here.
 */
void FUN_0f53(void)

{
	ushort pl;
	ushort upper;

	g_game.dock.bonus_countup = 0;
	g_game.dock.blink = 1;
	g_game.session.restarted = 1;
	FUN_07bb();
	FUN_0d79();
	g_game.dock.land_arm = 1;
	/* Death respawn: never arm pilot land cutscene. */
	s_dock_land_arm = 0;
	s_dock_land_phase = 0;
	s_dock_land_settle = 0;
	s_dock_via = DOCK_VIA_DEATH;

	/*
	 * Guest: $3D/$F6 = $3F, advance, find next t$01, $3F = found,
	 * FUN_35f7 frees old $3D (upper). After load_stage, $3F is usually
	 * the first t$01 (upper); next is lower bay ship.
	 */
	pl = player_addr();
	if(pl < GOZ_POOL_BASE || pl >= GOZ_POOL_END ||
		RAM(pl + 2) != 0x01) {
		set_f6_addr(GOZ_POOL_BASE);
		FUN_23b6(1);
		pl = f6_addr();
	}
	if(pl != 0 && RAM(pl + 2) == 0x01) {
		upper = pl;
		set_cur_addr(upper);
		set_player_addr(upper);
		set_f6_addr(upper);
		FUN_23a1();
		FUN_23b6(1);
		pl = f6_addr();
		if(pl != 0 && RAM(pl + 2) == 0x01) {
			set_player_addr(pl);
			set_cur_addr(upper);
			FUN_35f7();
		} else {
			/* Only one t$01 -- keep it. */
			pl = upper;
			set_cur_addr(pl);
		}
	}

	if((g_game.session.dock_flags & DOCK_SKIP) == 0 && pl != 0) {
		/* Guest JMP $0F16: tube clamps, manual fly ($1C stays 0). */
		FUN_0d6c();
		player_ptr()[9] = (byte)(player_ptr()[9] - 3);
		g_game.session.damage = 0;
		player_ptr()[0x1f] = 0;
		g_game.session.exit_armed = 0;
		g_game.dock.gate_passed = 0;
		g_game.session.scripted = 0;
		g_game.dock.auto_park = 0;
		g_game.dock.auto_fly = 0;
	}
	else {
		g_game.session.damage = 0;
		FUN_1cad(0xb);
	}
	g_game.camera.docked = 1;
	g_game.dock.gate_passed = 0;
	g_game.dock.auto_fly = 0;
	g_game.script.ended = 0;
	g_game.session.coda_timer = 0;
	g_game.session.scripted = 0;
	g_game.dock.auto_park = 0;
	g_game.camera.docked = 1;
	g_game.dock.gate_passed = 0;
	g_game.dock.auto_fly = 0;
	g_game.script.ended = 0;
	g_game.session.coda_timer = 0;
	g_game.dock.auto_park = 0;
	g_game.dock.land_arm = 1;
	return;
}

static void goz_host_attract_enter_menu(void)
{
	g_game.dock.blink = 1;
	g_game.session.dock_flags = 2;
	g_game.session.stage = 3;
	load_stage();
	g_game.session.difficulty = (byte)(g_game.session.difficulty + 1);
	g_game.session.stage = 4;
	FUN_2326();
	memset(g_game.password.shown, 0x0b, sizeof g_game.password.shown);
	s_attract_phase = GOZ_ATTRACT_MENU;
	s_attract_timer = 0;
}

/*
 * goz_cold_boot - host entry matching guest FUN_0400 through menu, without
 * nesting main_loop_tick / FUN_0c4b. SDL then drives goz_host_frame.
 *
 * Guest keeps cart-resident banks and only clears pages $00/$200/$300.
 * PC: zero RAM, load cart @$0B67 -> @$0400, page clears, FUN_0765 + menu.
 * Returns 1 on success, 0 on failure.
 */
int goz_cold_boot(void)
{
	memset(g_ram, 0, sizeof g_ram);
	game_unpack(g_ram);
	if(goz_load_cart_resident() != 0 || g_ram[0x33d6] != 0xff)
		goz_install_pool_seeds();

	boot_hw_init();
	goz_host_clear_dock_fsms();
	s_dock_stage_override = -1;
	FUN_0765();
	/* Faithful $0400: menu next (title is FUN_0dc2 / game-over only). */
	goz_host_attract_enter_menu();
	goz_sync_to_ram();
	return 1;
}

/* goz_host_attract_enter_title - OURS. $0DC2 up to its FUN_0f9d loop. */
static void goz_host_attract_enter_title(void)
{
	goz_host_clear_dock_fsms();
	FUN_07bb();
	g_game.session.stage = 2;
	g_game.session.bombs_off = (char)(g_game.session.bombs_off + 1);
	load_stage();
	s_gameover_passes = 1 + 0xff * 3;
	s_jmp_0501 = 0;
	s_attract_phase = GOZ_ATTRACT_TITLE;
}

/*
 * poll_input - joypad / option-button handling for the frame.
 *
 * Guest: FUN_0619 ($0619). Reads Suzy $FCB0/$FCB1 (DAT_fcb0/fcb1).
 * $FCB0 bits: UP=$80 DOWN=$40 LEFT=$20 RIGHT=$10 A=$01 B=$02
 * (OPT1=$08 OPT2=$04). Dpad drives type$01 actor x/y; A/B are fire, not
 * motion. Edge-detects option via FUN_0715; with no option press it ends in
 * FUN_0699 ($061E BEQ $0699), every tick. Some paths inlined JMP LAB_0501
 * (now main_loop_tick).
 * Menus / option semantics still TBD - position mapping is enough for now.
 * [open] The Pause wait is not unrolled across ticks: $FCB1 cannot change
 * inside it. SDL never sets Pause (Space is the host pause).
 */
void poll_input(void)

{
	u8 uVar1;
	u8 uVar2;
	u8 uVar3;
	byte bVar4;
	char cVar5;
	char in_stack_00000000;

	bVar4 = FUN_0715();
	if((bVar4 & 1) != 0) {
		cVar5 = 4;
		do {
			in_stack_00000000 = cVar5;
			suzy_wait_blit();
			/* FUN_0699 returns C: BCC continue / BCS early RTS */
			if(FUN_0699() != 0) {
				return;
			}
			cVar5 = in_stack_00000000 + -1;
		} while(-1 < cVar5);
		FUN_3b16();
		uVar3 = DAT_fdbc;
		uVar2 = DAT_fdb8;
		uVar1 = DAT_fda8;
		g_ram[PAUSE_LINK] = 0x20;
		g_ram[PAUSE_LINK + 1] = 0x07;
		g_ram[PAUSE_Y] = (u8)(g_game.camera.y + 0x26);
		g_ram[PAUSE_Y + 1] = (u8)((g_game.camera.y + 0x26) >> 8);
		in_stack_00000000 = DAT_fdac;
		DAT_fdac = 0xff;
		DAT_fdbc = 0xff;
		DAT_fda8 = 0;
		DAT_fdb8 = 0;
		do {
			g_game.session.paused = 1;
			suzy_wait_blit();
			/* BCS LAB_067e - restore saved regs and exit */
			if(FUN_0699() != 0) {
				g_game.session.object_song = 0;
				g_game.session.paused = 0;
				g_ram[PAUSE_LINK] = g_ram[PAUSE_LINK + 1] = 0;
				DAT_fda8 = uVar1;
				DAT_fdac = in_stack_00000000;
				DAT_fdb8 = uVar2;
				DAT_fdbc = uVar3;
				return;
			}
			bVar4 = FUN_0715();
		} while((bVar4 & 1) == 0);
		DAT_fda8 = uVar1;
		DAT_fdb8 = uVar2;
		DAT_fdbc = uVar3;
		DAT_fdac = in_stack_00000000;
		g_ram[PAUSE_LINK] = g_ram[PAUSE_LINK + 1] = 0;
		g_game.session.object_song = 0;
		g_game.session.paused = 0;
		return;
	}
	(void)FUN_0699();
}

void FUN_0f9d(void)

{
	FUN_0b7f();
	g_game.camera.frame = g_game.camera.frame + 1;
	g_guest_passes++;
	update_objects();
	if(s_jmp_0501)
		return;
	FUN_12cb();
	suzy_wait_blit();
	poll_input();
	return;
}

/*
 * FUN_0954 - guest $0954. Fade / settle colors to template 0 (black @$099F).
 * Sets $07=0, $20=1, FUN_0968(0), then FUN_0f9d until $9B==0 (nibble lerp
 * done via $0B7F + $0576 push). Host dock-exit unrolls across frames
 * (goz_dock_exit_to_stage) so SDL can Present the fade; nested callers
 * (portal $13 / $10 coda) still use this blocking form.
 */
void FUN_0954(void)

{
	g_game.palette.fade = 0;
	g_game.palette.blackout = 1;
	FUN_0968(0);
	do {
		FUN_0f9d();
	} while(g_game.hud.anim_busy != 0);
	g_game.palette.blackout = 0;
	return;
}

void FUN_0f92(void)

{
	char cStack0000;

	cStack0000 = 5;
	do {
		FUN_0f9d();
		cStack0000 = cStack0000 + -1;
	} while(cStack0000 != 0);
	return;
}

void FUN_0f94(char param_1)

{
	char cStack0000;

	do {
		cStack0000 = param_1;
		FUN_0f9d();
		param_1 = cStack0000 + -1;
	} while(param_1 != 0);
	return;
}

/*
 * FUN_0fae - guest $0FAE: FUN_0f9d's frame, then FUN_190e's queue spawn.
 */
void FUN_0fae(void)
{
	FUN_0f9d();
	FUN_190e();
}

void FUN_1058(void)

{
	FUN_0fae();
	FUN_0fae();
	FUN_1cad(3);
	return;
}

/*
 * FUN_0c4b - post-boot / menu->game cinematic gate (guest $0C4B).
 * Option->FUN_1064 password; A/B leaves menu with $2F saved.
 * Then: load_stage($01) portal wait (~77) -> load_stage($38) brain wait
 * (~150). Any button in either wait -> LAB_0cde (skips remaining intros).
 * Live: portal mash -> LAB_0cde with saw38=0/digi=0; restore $2F then dock.
 * LAB_0cde -> FUN_0d79 (dock $2F=0/$62=1; $87 keeps password idx).
 * After dock roll-out: $2F<-$87, $84<-$87, $62=0; $13 countdown ->
 * load_stage(password idx) - ZORT field is $06 (same id as HIT).
 * Brain digi (t$95 AI @$8D90, overlay sample @$7A90) runs under $38 via
 * update_objects; joy abort inside sample loop. Digi: FUN_2762(8) then
 * ($F6)->VOL x4 @$FD20/28/30/38, ctl=$18, len $46/$47=$12D6, passes $5D
 * (exit at 3), palette eyes via $FDA7/$FDB7. See ai_digi_8d90.
 *
 * SDL: do not call -- use goz_cold_boot / goz_host_frame attract phases.
 */
void FUN_0c4b(void)

{
	u8 uVar1;
	byte bVar2;
	char cVar3;

	g_game.dock.blink = 1;
	g_game.session.dock_flags = 2;
	g_game.session.stage = 3;
	load_stage();
	g_game.session.difficulty = g_game.session.difficulty + 1;
	g_game.session.stage = 4;
	FUN_2326();
	memset(g_game.password.shown, 0x0b, sizeof g_game.password.shown);
	do {
		FUN_0fae();
		if((DAT_fcb0 & 8) != 0) {
			cVar3 = 4;
			do {
				FUN_0fae();
				cVar3 = cVar3 + -1;
			} while(-1 < cVar3);
			FUN_1064();
		}
		bVar2 = DAT_fcb0 & 3;
	} while(bVar2 == 0);
	FUN_1cad(4);
	uVar1 = g_game.session.stage;
	g_game.session.difficulty = bVar2 == 2;
	do {
	} while(DAT_fcb0 != 0);
	g_game.session.stage = 1;
	load_stage();
	cVar3 = 77;
	do {
		FUN_0f9d();
		if(DAT_fcb0 != 0) goto LAB_0cde;
		cVar3 = cVar3 + -1;
	} while(-1 < cVar3);
	FUN_0954();
	g_game.session.stage = 0x38;
	load_stage();
	cVar3 = -0x6a;
	do {
		FUN_0f9d();
		if(DAT_fcb0 != 0) goto LAB_0cde;
		cVar3 = cVar3 + -1;
	} while(cVar3 != 0);
	FUN_0954();
LAB_0cde:
	g_game.session.restarted = 1;
	g_game.session.stage = uVar1;
	FUN_0d79();
	FUN_2ff4();
	FUN_23ba(0x46);
	f6_ptr()[9] = 0xfc;
	player_ptr()[9] = 0xc0;
	player_ptr()[7] = 0x41;
	player_ptr()[0x1f] = 1;
	g_game.dock.land_arm = 1;
	g_game.session.exit_armed = 1;
	player_ptr()[5] = 0x4d;
	player_ptr()[6] = 0x29;
	FUN_1cad(9);
	g_game.dock.elev_timer = g_ram[(ushort)(g_game.session.difficulty + 0xd66)];
	g_game.dock.elev_dy = 0xff;
	do {
		FUN_0f9d();
	} while(g_game.dock.elev_timer != 0);
	FUN_2ff4();
	FUN_23ba(0x48);
	f6_ptr()[7] = 0x27;
	bVar2 = g_game.session.difficulty;
	f6_ptr()[9] = g_ram[(ushort)(g_game.session.difficulty + 0xd68)];
	g_game.dock.pilot_timer = g_ram[(ushort)(bVar2 + 0xd6a)];
	g_game.dock.pilot_dx = 1;
	do {
		FUN_0f9d();
	} while(g_game.dock.pilot_timer != 0);
	if(g_game.session.difficulty == 0) {
		g_game.session.scripted = 0;
		FUN_0f92();
		set_f6_addr(player_addr());
		FUN_23a1();
		FUN_23b6(1);
		set_player_addr(f6_addr());
		g_game.dock.auto_fly = g_game.dock.auto_fly + 1;
		FUN_0d6c();
	}
	else {
		FUN_0f92();
		g_game.dock.auto_fly = g_game.dock.auto_fly + 1;
	}
	player_ptr()[9] = player_ptr()[9] + -3;
	g_game.session.damage = 0;
	player_ptr()[0x1f] = 0;
	g_game.session.exit_armed = 0;
	g_game.dock.gate_passed = 0;
	goz_host_finish_dock_exit_wait();
	FUN_1cad(0xb);
	FUN_0954();
	g_game.session.xfer_timer = 1;
	FUN_0f94(0x10);
	g_game.session.stage = g_game.session.next_stage;
	g_game.session.saved_stage = g_game.session.next_stage;
	g_game.session.exit_armed = 0;
	g_game.camera.docked = 0;
	return;
}

/*
 * One FUN_1064-style step.
 * Returns: 0 = stay in password, 1 = HIT -> menu, 2 = MISS (SFX done;
 * caller enters PW_FAIL_REL -- wait A/B release then FUN_0765 + menu).
 */
static int goz_host_password_step(void)
{
	byte edge;
	char cVar1;
	char trial;

	FUN_0fae();
	edge = FUN_1156();
	if((edge & 0x20) == 0) {
		FUN_1058();
		g_game.password.cursor = (char)(g_game.password.cursor - 1);
		if(g_game.password.cursor < 0)
			g_game.password.cursor = 0;
		return 0;
	}
	if((edge & 0x10) == 0) {
		FUN_1058();
		if(g_game.password.cursor != 3)
			g_game.password.cursor = (char)(g_game.password.cursor + 1);
		return 0;
	}
	if((edge & 0x40) == 0) {
		FUN_1cad(4);
		cVar1 = (char)(g_game.password.shown[g_game.password.cursor] + 1);
		if(cVar1 == 11)
			cVar1 = 0;
		g_game.password.shown[g_game.password.cursor] = (byte)cVar1;
		return 0;
	}
	if((edge & 0x80) == 0) {
		FUN_1cad(4);
		cVar1 = (char)(g_game.password.shown[g_game.password.cursor] - 1);
		if(cVar1 < 0)
			cVar1 = 10;
		g_game.password.shown[g_game.password.cursor] = (byte)cVar1;
		return 0;
	}
	if((DAT_fcb0 & 0xc0) == 0)
		g_game.password.repeat = 10;
	if(g_game.password.repeat == 0) {
		if((DAT_fcb0 & 0x80) != 0) {
			FUN_1cad(4);
			cVar1 = (char)(g_game.password.shown[g_game.password.cursor] - 1);
			if(cVar1 < 0)
				cVar1 = 10;
			g_game.password.shown[g_game.password.cursor] = (byte)cVar1;
			return 0;
		}
		if((DAT_fcb0 & 0x40) != 0) {
			FUN_1cad(4);
			cVar1 = (char)(g_game.password.shown[g_game.password.cursor] + 1);
			if(cVar1 == 11)
				cVar1 = 0;
			g_game.password.shown[g_game.password.cursor] = (byte)cVar1;
			return 0;
		}
	} else {
		g_game.password.repeat = (u8)(g_game.password.repeat - 1);
	}
	if((DAT_fcb0 & 3) == 0)
		return 0;
	/* A/B: trial passwords 58..1 (guest FUN_1064). */
	trial = 58;
	do {
		FUN_103c(trial);
		cVar1 = 3;
		while(g_game.password.shown[cVar1] ==
			g_game.password.trial[cVar1]) {
			cVar1 = (char)(cVar1 - 1);
			if(cVar1 < 0) {
				g_game.session.stage = (byte)trial;
				g_game.session.next_stage = (byte)trial;
				g_game.session.saved_stage = trial;
				g_game.password.stage = (byte)trial;
				cVar1 = 3;
				do {
					g_game.password.saved[cVar1] =
						g_game.password.shown[cVar1];
					cVar1 = (char)(cVar1 - 1);
				} while(cVar1 >= 0);
				g_game.session.warn_pending = 0;
				return 1; /* HIT -> menu */
			}
		}
		trial = (char)(trial - 1);
	} while(trial != 0);
	FUN_1cad(5);
	cVar1 = 3;
	do {
		g_game.password.shown[cVar1] = 0xb;
		cVar1 = (char)(cVar1 - 1);
	} while(cVar1 >= 0);
	/* Guest: wait A/B release then FUN_0765 + FUN_0c4b (menu reset). */
	return 2;
}

/* goz_host_attract_dock_setup - OURS. Guest $0CDE on a key in the intros:
 * the dock is set up before the next pass, in the key's own tick. The
 * brain's laugh (host PCM) stops. */
static void goz_host_attract_dock_setup(void)
{
	goz_pcm_stop();
	goz_host_0c4b_dock_setup(s_attract_saved_2f, (byte)(s_attract_ab == 2));
	s_attract_phase = GOZ_ATTRACT_DOCK_ELEV;
}

/* goz_host_attract_tick - OURS. One pass of the screen loop s_attract_phase
 * names; TITLE is $0DC2's 766 FUN_0f9d passes, or t$26's JMP $0501.
 * A timer of N runs N+1 passes, the last at 0: PORTAL $4D (X=$4D
 * DEX/BPL), BOARD 4 ($0F92's five).
 * Divergence: after game over the menu waits for every key up. The guest's
 * $0C4B checks A/B one pass after loading stage 3 from the cart, which on
 * the Lynx outlasts a tap; here the load is instant and the key that ended
 * game over would start a game. */
static void goz_host_attract_tick(void)
{
	byte ab;

	switch(s_attract_phase) {
	case GOZ_ATTRACT_TITLE:
		FUN_0f9d();
		if(!s_jmp_0501 && s_gameover_passes == 1 + 0xff * 3)
			FUN_2326();
		if(!s_jmp_0501 && --s_gameover_passes != 0)
			break;
		s_jmp_0501 = 0;
		if(g_game.password.saved[0] == 11)
			memset(g_game.password.saved, 0, 4);
		FUN_0765();
		goz_host_attract_enter_menu();
		s_menu_key_up_wait = 1;
		break;

	case GOZ_ATTRACT_MENU:
		FUN_0fae();
		if(s_menu_key_up_wait) {
			if(DAT_fcb0 == 0)
				s_menu_key_up_wait = 0;
			break;
		}
		if((DAT_fcb0 & 8) != 0) {
			s_attract_timer = 5;
			s_attract_phase = GOZ_ATTRACT_PW_DELAY;
			break;
		}
		ab = (byte)(DAT_fcb0 & 3);
		if(ab != 0) {
			FUN_1cad(4);
			g_game.session.difficulty = (ab == 2) ? 1 : 0;
			s_attract_saved_2f = g_game.session.stage;
			s_attract_ab = ab;
			s_attract_phase = GOZ_ATTRACT_JOY_REL;
		}
		break;

	case GOZ_ATTRACT_PW_DELAY:
		FUN_0fae();
		if(s_attract_timer != 0) {
			s_attract_timer = (byte)(s_attract_timer - 1);
			break;
		}
		goz_host_password_enter();
		break;

	case GOZ_ATTRACT_PASSWORD:
		ab = (byte)goz_host_password_step();
		if(ab == 1)
			s_attract_phase = GOZ_ATTRACT_MENU;
		else if(ab == 2)
			s_attract_phase = GOZ_ATTRACT_PW_FAIL_REL;
		break;

	case GOZ_ATTRACT_PW_FAIL_REL:
		/*
		 * Guest FUN_1064 after SFX $05: FUN_0fae until (fcb0&3)==0, then
		 * FUN_0765 + FUN_0c4b. SDL: same wait, then FUN_0765 + menu enter
		 * (do not nest FUN_0c4b).
		 */
		FUN_0fae();
		if((DAT_fcb0 & 3) != 0)
			break;
		if(g_game.password.saved[0] == 11) {
			ab = 3;
			do {
				g_game.password.saved[ab] = 0;
				ab = (byte)(ab - 1);
			} while((char)ab >= 0);
		}
		FUN_0765();
		goz_host_attract_enter_menu();
		break;

	case GOZ_ATTRACT_JOY_REL:
		g_guest_passes++;
		if(DAT_fcb0 != 0)
			break;
		g_game.session.stage = 1;
		load_stage();
		s_attract_timer = 0x4d; /* guest X=$4D DEX/BPL: 78 passes, the last at 0 */
		s_attract_phase = GOZ_ATTRACT_PORTAL;
		break;

	case GOZ_ATTRACT_PORTAL:
		FUN_0f9d();
		/* Portal or brain: any button -> dock cutscene (LAB_0cde). */
		if(DAT_fcb0 != 0) {
			goz_host_attract_dock_setup();
			break;
		}
		if(s_attract_timer != 0) {
			s_attract_timer = (byte)(s_attract_timer - 1);
			break;
		}
		FUN_0954();
		g_game.session.stage = 0x38;
		load_stage();
		s_attract_timer = 150; /* guest ~$96 */
		s_attract_phase = GOZ_ATTRACT_BRAIN;
		break;

	case GOZ_ATTRACT_BRAIN:
		FUN_0f9d();
		if(DAT_fcb0 != 0) {
			goz_host_attract_dock_setup();
			break;
		}
		/*
		 * Guest digi blocks inside one FUN_0f9d -- brain wait (cVar3~$96)
		 * does not advance during the laugh. Freeze host timer the same
		 * way or post-digi idle (bubbles) collapses to ~0.
		 */
		if(goz_pcm_playing())
			break;
		if(s_attract_timer == 0) {
			g_game.palette.fade = 0;
			g_game.palette.blackout = 1;
			FUN_0968(0);
			s_attract_phase = GOZ_ATTRACT_BRAIN_FADE;
			break;
		}
		s_attract_timer = (byte)(s_attract_timer - 1);
		break;

	case GOZ_ATTRACT_BRAIN_FADE:
		/*
		 * Guest FUN_0954 nests FUN_0f9d (0b7f + objects + blit). Digi idle
		 * STA $FDB7 after lerp so eyes stay lit; it does not poke $032x
		 * (host mirrors $032x only when $20==0 -- avoids fade soft-lock).
		 */
		if(DAT_fcb0 != 0) {
			g_game.palette.blackout = 0;
			goz_host_attract_dock_setup();
			break;
		}
		FUN_0b7f();
		g_game.camera.frame = (byte)(g_game.camera.frame + 1);
		g_guest_passes++;
		update_objects();
		FUN_12cb();
		suzy_wait_blit();
		poll_input();
		if(g_game.hud.anim_busy == 0) {
			g_game.palette.blackout = 0;
			goz_host_attract_dock_setup();
		}
		break;

	case GOZ_ATTRACT_DOCK_SETUP:
		goz_host_attract_dock_setup();
		break;

	case GOZ_ATTRACT_DOCK_ELEV:
		FUN_0f9d();
		if(g_game.dock.elev_timer == 0) {
			goz_host_0c4b_dock_arm_pilot();
			s_attract_phase = GOZ_ATTRACT_DOCK_PILOT;
		}
		break;

	case GOZ_ATTRACT_DOCK_PILOT:
		FUN_0f9d();
		if(g_game.dock.pilot_timer == 0) {
			s_attract_timer = 4;
			s_attract_phase = GOZ_ATTRACT_DOCK_BOARD;
		}
		break;

	case GOZ_ATTRACT_DOCK_BOARD:
		FUN_0f9d();
		if(s_attract_timer != 0) {
			s_attract_timer = (byte)(s_attract_timer - 1);
			break;
		}
		goz_host_0c4b_dock_arm_flyout();
		s_attract_phase = GOZ_ATTRACT_DOCK_FLY;
		break;

	case GOZ_ATTRACT_DOCK_FLY:
		/* Auto-fly via $1C; goz_dock_exit arms SFX $0B + fade on $85. */
		FUN_0f9d();
		goz_dock_exit_to_stage();
		if(s_dock_exit_fade != 0)
			s_attract_phase = GOZ_ATTRACT_DOCK_FADE;
		break;

	case GOZ_ATTRACT_DOCK_FADE:
		FUN_0f9d();
		goz_dock_exit_to_stage();
		if(s_dock_exit_fade == 0) {
			s_attract_phase = GOZ_ATTRACT_OFF;
			s_attract_timer = 0;
		}
		break;

	default:
		s_attract_phase = GOZ_ATTRACT_OFF;
		break;
	}
}

/* LAB_0501 -- keep looping frames until lives < 0 (tools / non-SDL). */
void main_loop_tick(void)
{
	while(g_game.session.lives >= 0)
		main_loop_frame();
}

void FUN_0dc2(void)

{
	char cVar1;
	char cStack0000;

	/* ASM JMP FUN_0dc2 (e.g. LAB_0572) restarts here - not JSR */
LAB_0dc2:
	FUN_07bb();
	g_game.session.stage = 2;
	g_game.session.bombs_off = g_game.session.bombs_off + 1;
	load_stage();
	FUN_0f9d();
	FUN_2326();
	cVar1 = -1;
	do {
		cStack0000 = cVar1;
		FUN_0f9d();
		FUN_0f9d();
		FUN_0f9d();
		cVar1 = cStack0000 + -1;
	} while(cVar1 != 0);
	/* JMP LAB_0501 - shared main loop (inlined by Ghidra) */
	while(g_game.password.saved[0] == 11) {
		cVar1 = 3;
		do {
			g_game.password.saved[cVar1] = 0;
			cVar1 = cVar1 + -1;
		} while(-1 < cVar1);
	}
	FUN_0765();
	FUN_0c4b();
	load_stage();
	/* LAB_0501 - extracted */
	main_loop_tick();
	/* LAB_0572: JMP FUN_0dc2 - tail restart, not recursive JSR */
	goto LAB_0dc2;
}

/*
 * boot_and_run - cold boot / hardware bring-up, then enter the game.
 *
 * Guest: FUN_0400 ($0400). boot_hw_init, then menu/stage setup
 * (FUN_0c4b, load_stage), then main_loop_tick.
 * When lives exhaust, hands off to FUN_0dc2 (title/restart).
 */
void boot_and_run(void)
{
	boot_hw_init();
	FUN_0765();
	FUN_0c4b();
	load_stage();
	main_loop_tick();
	FUN_0dc2();
}

/* Returns 6502 carry: SEC=1 (option toggled), CLC=0 (no action / other paths). */
byte FUN_0699(void)

{
	byte bVar1;
	char cVar2;
	char in_stack_00000000;

	if((DAT_fcb1 & 1) == 0) {
		bVar1 = FUN_06ff();
		if((bVar1 & 4) != 0) {
			cVar2 = 4;
			do {
				in_stack_00000000 = cVar2;
				suzy_wait_blit();
				cVar2 = in_stack_00000000 + -1;
			} while(-1 < cVar2);
			if((DAT_fcb1 & 1) != 0) goto LAB_06a7;
			g_game.session.music_off = g_game.session.music_off ^ 0x80;
		}
		return 0; /* CLC */
	}
	if((DAT_fcb0 & 4) == 0) {
		if((DAT_fcb0 & 8) == 0) {
			return 0; /* CLC */
		}
		FUN_0926();
		do {
			suzy_wait_blit();
		} while((DAT_fcb0 & 8) != 0);
		while(g_game.password.saved[0] == 11) {
			cVar2 = 3;
			do {
				g_game.password.saved[cVar2] = 0;
				cVar2 = cVar2 + -1;
			} while(-1 < cVar2);
		}
		FUN_0765();
		FUN_0c4b();
		load_stage();
		/* LAB_0501 - extracted */
		main_loop_tick();
		FUN_0dc2();
		return 0; /* JMP LAB_0501 - does not RTS with C; Phase0 stub */
	}
LAB_06a7:
	g_game.video.dispctl = g_game.video.dispctl ^ 2;
	g_game.video.sprsys = g_game.video.sprsys ^ 8;
	DAT_fc92 = g_game.video.sprsys;
	do {
		suzy_wait_blit();
	} while((DAT_fcb0 & 4) != 0);
	return 1; /* SEC */
}

void FUN_0de7(void)

{
	byte bVar1;
	char cVar2;
	byte ad;

	g_game.session.warn_arm = g_game.session.warn_pending;
	g_game.dock.blink = 0;
	/* Ending bit5 lives in $AD — keep C shadow and RAM aligned. */
	ad = g_game.session.dock_flags;

	if((4 < g_game.session.stage) && (g_game.session.stage != 4)) {
		FUN_225e(5);
		g_game.dock.bonus_countup = 0;
		bVar1 = 3;
		do {
			if(g_game.session.stage == g_ram[(ushort)(bVar1 + 0xfc2)]) {
				g_game.session.lives = g_game.session.lives + 1;
				g_game.dock.blink = g_game.dock.blink + 1;
				g_game.dock.bonus_countup = 0x14;
				break;
			}
			bVar1 = bVar1 - 1;
		} while(-1 < (char)bVar1);
	}
	FUN_0d79();
	if((g_game.session.dock_flags & DOCK_NO_PAD) != 0) {
		set_cur_addr(player_addr());
		FUN_23ba(1);
		FUN_362a();
	}
	cVar2 = 3;
	do {
		g_game.password.saved[cVar2] = g_game.password.shown[cVar2];
		cVar2 = cVar2 + -1;
	} while(-1 < cVar2);
	/* Re-read after dock load_stage (does not clear $AD). */
	ad = g_game.session.dock_flags;
	if((ad & DOCK_SKIP) == 0) {
LAB_0e3f:
		FUN_0f9d();
		if(g_game.session.dock_crashed != 0) {
			g_game.session.lives = g_game.session.lives + -1;
			g_game.dock.blink = 1;
			g_game.session.coda_timer = 19;
			cVar2 = g_game.session.coda_timer;
			do {
				g_game.session.coda_timer = cVar2;
				FUN_0f9d();
				cVar2 = g_game.session.coda_timer + -1;
			} while(cVar2 != 0);
			g_game.session.pickups_off = 1;
			g_game.session.damage = 0;
			if(g_game.session.lives < 0) {
				g_game.camera.docked = 0;
				g_game.session.coda_timer = cVar2;
				FUN_0dc2();
				return;
			}
			FUN_0f9d();
			g_game.session.coda_timer = 0;
			g_game.session.dock_crashed = 0;
			FUN_07bb();
			g_game.dock.land_arm = 1;
			player_ptr()[0x1f] = 1;
			player_ptr()[1] = player_ptr()[1] | 4;
			goto LAB_0e97;
		}
		if(g_game.dock.gate_passed == 0) goto LAB_0e8b;
		goto LAB_0f37;
	}
LAB_0f3c:
	FUN_0954();
	g_game.session.xfer_timer = 1;
	FUN_0f94(0x10);
	g_game.session.stage = g_game.session.next_stage;
	g_game.session.saved_stage = g_game.session.next_stage;
	g_game.session.exit_armed = 0;
	g_game.camera.docked = 0;
	return;
LAB_0e8b:
	if(g_game.dock.land_arm != 0) goto code_r0x0e8f;
	goto LAB_0e3f;
code_r0x0e8f:
	FUN_225e(1);
	FUN_0f92();
LAB_0e97:
	g_game.dock.pilot_dx = 0xff;
	g_game.dock.pilot_timer = 30;
	do {
		FUN_0f9d();
	} while(g_game.dock.pilot_timer != 0);
	FUN_0f92();
	g_game.dock.elev_dy = 1;
	g_game.dock.elev_timer = 40;
	FUN_1cad(9);
	do {
		FUN_0f9d();
	} while(g_game.dock.elev_timer != 0);
	FUN_0f92();
	set_f6_addr(player_addr());
	FUN_23b6(0x48);
	f6_ptr()[9] = 0xe8;
	f6_ptr()[7] = (byte)(f6_ptr()[7] + 1);
	g_game.dock.pilot_dx = 1;
	g_game.dock.pilot_timer = 45;
	FUN_0f92();
	g_game.dock.elev_dy = 0xff;
	g_game.dock.elev_timer = 0x28;
	FUN_1cad(9);
	do {
		FUN_0f9d();
	} while(g_game.dock.pilot_timer != 0);
	FUN_0f92();
	set_f6_addr(player_addr());
	FUN_23a1();
	FUN_23b6(1);
	set_player_addr(f6_addr());
	g_game.dock.auto_fly = g_game.dock.auto_fly + 1;
	FUN_0d6c();
	player_ptr()[9] = (byte)(player_ptr()[9] - 3);
	g_game.session.damage = 0;
	player_ptr()[0x1f] = 0;
	g_game.session.exit_armed = 0;
	g_game.dock.gate_passed = 0;
	g_game.session.scripted = 0;
	/* Guest $0F30 waits FUN_0f9d until $85 (auto-fly via $1C). Nested
	 * under SDL that soft-locks — host land uses goz_host_dock_land_tick. */
	goz_host_finish_dock_exit_wait();
LAB_0f37:
	FUN_1cad(0xb);
	goto LAB_0f3c;
}

/*
 * OURS. A docked tick, one pass of guest FUN_0de7's LAB_0E3F loop (and
 * of $0F53's wait): FUN_0f9d, then the dock's checks - the crash and the
 * land cutscene (goz_host_dock_land_tick), the fly-out
 * (goz_dock_exit_to_stage). The main loop's scroll, script, spawn queue,
 * laser tip and $10 coda do not run in the dock. On the fly-out's
 * load a portal dock finishes the main loop pass it was called from
 * ($0545..$054E); a death dock goes straight back to $0515.
 */
static void goz_dock_pass(void)
{
	FUN_0f9d();
	goz_host_dock_land_tick();
	if(s_dock_land_phase != 0 || !goz_dock_exit_to_stage())
		return;
	if(s_dock_via == DOCK_VIA_PORTAL) {
		FUN_2203();
		FUN_0b7f();
		suzy_wait_blit();
		poll_input();
	} else
		g_game.session.xfer_timer = 0;
	s_dock_via = 0;
}

/*
 * OURS. A tick of the $10 coda's fade: one pass of guest FUN_0954's
 * FUN_0f9d loop. On the pass that ends it ($9B clear) the rest of
 * $055B..$0568 runs in the same tick: STZ $10, DEC $82, then either the
 * game over (goz_host_frame sees $82 < 0) or $2F=$84 and $0F53. After
 * script $FF ($0E!=0) the fly-out loads the next playable stage; a death
 * leaves $0E=0, so $87 stays the stage to retry.
 */
static void goz_coda_fade_pass(void)
{
	byte stage_clear;

	FUN_0f9d();
	if(g_game.hud.anim_busy != 0)
		return;
	g_game.palette.blackout = 0;
	s_coda_fade = 0;
	g_game.session.coda_timer = 0;
	g_game.session.lives = (char)(g_game.session.lives - 1);
	if(g_game.session.lives < 0)
		return;
	stage_clear = (byte)g_game.script.ended;
	g_game.session.stage = g_game.session.saved_stage;
	FUN_0f53();
	if(stage_clear) {
		byte n = goz_next_playable_stage(g_game.session.next_stage);
		g_game.session.next_stage = n;
		g_game.session.saved_stage = (char)n;
	}
	g_game.session.xfer_timer = 0;
}

/*
 * main_loop_frame - guest LAB_0515 ($0515): one gameplay frame, run from
 * the host SDL loop.
 * Guest frame (dump_level1): INC $08 / $5A; $1766; $190E; $15CC; $12CB;
 * $13 fade ($052B); $2203; $0B7F; $0576; poll; then $10 ($0551):
 *   $10==0 -> next frame
 *   else DEC $10 / BNE next
 *   else INC $10 / JSR $0954 / STZ $10 / DEC $82 / BMI $0DC2
 *        else $2F=$84 / $0F53 / $07C3 / STZ $13
 * Guest $0F53 nests wait-for-$85 then epilogue+$07C3. Host cannot nest
 * that under SDL -- portal uses goz_host_enter_dock_from_portal (upper
 * bay); $10/lives uses FUN_0f53 (tube). Fly-out is goz_dock_exit_to_stage()
 * (same epilogue + load_stage($87)).
 * Script $FF sets $0E=1 and $10=$13 -- stop stream and start that coda.
 */
void main_loop_frame(void)
{
	FUN_40e8();
	if(s_coda_fade != 0) {
		goz_coda_fade_pass();
		return;
	}
	if(g_game.camera.docked != 0) {
		goz_dock_pass();
		return;
	}
	g_game.camera.frame = g_game.camera.frame + 1;
	g_guest_passes++;
	g_play_passes++;
	g_game.camera.phase3 = (s8)(g_game.camera.phase3 - 1);
	if(g_game.camera.phase3 < 0) {
		g_game.camera.phase3 = 2;
	}
	FUN_1766();
	FUN_190e();
	update_objects();
	FUN_12cb();

	/* Guest $052B..$0544 — $13 fade: JSR $0954 / $0DE7 / $07C3.
	 * Portal (t$09): $1B=1, no $AD bit5 → $0DE7 dock stay (upper bay
	 * clamps from $0D79). Ending bit5 → $0DE7 $0F3C then load_stage.
	 * Host cannot nest $0DE7 LAB_0E3F under SDL — portal uses
	 * goz_host_enter_dock_from_portal (upper stay); fly-out via
	 * goz_dock_exit_to_stage when X>=$8C. FUN_0f53 is the $10/lives
	 * tube path only, not portal.
	 */
	if(g_game.session.xfer_timer != 0) {
		if((byte)g_game.session.xfer_timer == 0x10)
			FUN_0968(0);
		g_game.session.xfer_timer = (char)(g_game.session.xfer_timer - 1);
		if(g_game.session.xfer_timer == 0) {
			FUN_0954();
			if(g_game.session.exit_armed != 0 && (g_game.session.dock_flags & DOCK_SKIP) == 0) {
				/*
				 * Portal (t$09): upper-bay dock stay (guest $0DE7), not
				 * FUN_0f53 tube. Fly-out via goz_dock_exit_to_stage.
				 */
				byte dest = g_game.session.stage;
				goz_host_enter_dock_from_portal();
				if(g_game.session.next_stage == 0 && dest == 0) {
					byte n = goz_next_playable_stage((byte)g_game.session.saved_stage);
					g_game.session.next_stage = n;
					g_game.session.saved_stage = (char)n;
				}
				g_game.session.exit_armed = 0;
				g_game.session.xfer_timer = 0;
				/* $0DE7 does not return to this pass while docked. */
				return;
			} else {
				/* Death / ending ($AD bit5) / clear-$1B: guest $0DE7+$07C3 */
				FUN_0de7();
				load_stage();
			}
		}
	}

	FUN_2203();
	FUN_0b7f();
	suzy_wait_blit();
	poll_input();

	/* Guest $0551..$055B — $10 coda (death arm / script $FF): arm the fade */
	if(g_game.session.coda_timer != 0) {
		g_game.session.coda_timer = (char)(g_game.session.coda_timer - 1);
		if(g_game.session.coda_timer == 0) {
			g_game.session.coda_timer = 1;
			g_game.palette.fade = 0;
			g_game.palette.blackout = 1;
			FUN_0968(0);
			s_coda_fade = 1;
		}
	}
}

/*
 * FUN_1064 - password entry UI (guest $1064).
 * Letters in $74..$77 (nibble idx 0..10 = ABENORSTXYZ; $0B=blank).
 * Screen left->right is $77..$74 (rev of mem); cursor $86=0..3 (3=mem
 * right / screen left). Up/Down wrap blank<->A and A<->Z.
 * A/B: trial idx 58..1 via FUN_103c; HIT STA $2F/$87/$84/$80 @$1123.
 * Table name ZORT stores as mem TROZ. SFX $03 enter, $04 letter, $05 fail.
 */
void FUN_1064(void)

{
	char cVar1;
	char cStack0000;

	g_game.password.opened = g_game.password.opened + 1;
	g_game.password.repeat = 0;
	cVar1 = 3;
	do {
		g_game.password.shown[cVar1] = g_game.password.saved[cVar1];
		cVar1 = cVar1 + -1;
	} while(-1 < cVar1);
	cVar1 = FUN_1cad(3);
	g_game.password.pad_last = cVar1 + -1;
	g_game.password.cursor = 3;
LAB_107d:
	do {
		while(true) {
			while(true) {
				while(true) {
					FUN_0fae();
					g_game.scratch.tmp[0] = FUN_1156();
					if((g_game.scratch.tmp[0] & 0x20) != 0) break;
					FUN_1058();
					g_game.password.cursor = g_game.password.cursor + -1;
					if(g_game.password.cursor < 0) {
						g_game.password.cursor = 0;
					}
				}
				if((g_game.scratch.tmp[0] & 0x10) != 0) break;
				FUN_1058();
				if(g_game.password.cursor != 3) {
					g_game.password.cursor = g_game.password.cursor + 1;
				}
			}
			if((g_game.scratch.tmp[0] & 0x40) != 0) break;
LAB_10cd:
			FUN_1cad(4);
			cVar1 = g_game.password.shown[g_game.password.cursor] + 1;
			if(cVar1 == 11) {
				cVar1 = 0;
			}
			g_game.password.shown[g_game.password.cursor] = cVar1;
		}
		if((g_game.scratch.tmp[0] & 0x80) == 0) {
LAB_10e7:
			FUN_1cad(4);
			cVar1 = g_game.password.shown[g_game.password.cursor] + -1;
			if(cVar1 < 0) {
				cVar1 = 10;
			}
			g_game.password.shown[g_game.password.cursor] = cVar1;
			goto LAB_107d;
		}
		if((DAT_fcb0 & 0xc0) == 0) {
			g_game.password.repeat = 10;
		}
		if(g_game.password.repeat == 0) {
			if((DAT_fcb0 & 0x80) != 0) {
				FUN_0fae();
				FUN_0fae();
				goto LAB_10e7;
			}
			if((DAT_fcb0 & 0x40) != 0) {
				FUN_0fae();
				FUN_0fae();
				goto LAB_10cd;
			}
		}
		else {
			g_game.password.repeat = (u8)(g_game.password.repeat - 1);
		}
		if((DAT_fcb0 & 3) != 0) {
			cVar1 = 58;
			do {
				cStack0000 = cVar1;
				/* A = trial index (PHA'd but A unchanged) */
				FUN_103c(cVar1);
				cVar1 = 3;
				while(g_game.password.shown[cVar1] == g_game.password.trial[cVar1]) {
					cVar1 = cVar1 + -1;
					if(cVar1 < 0) {
						g_game.session.stage = cStack0000;
						g_game.session.next_stage = cStack0000;
						g_game.session.saved_stage = cStack0000;
						g_game.password.stage = cStack0000;
						cVar1 = 3;
						do {
							g_game.password.saved[cVar1] =
								g_game.password.shown[cVar1];
							cVar1 = cVar1 + -1;
						} while(-1 < cVar1);
						g_game.session.warn_pending = 0;
						return;
					}
				}
				cVar1 = cStack0000 + -1;
			} while(cVar1 != 0);
			FUN_1cad(5);
			cVar1 = 3;
			do {
				g_game.password.shown[cVar1] = 0xb;
				cVar1 = cVar1 + -1;
			} while(-1 < cVar1);
			do {
				FUN_0fae();
			} while((DAT_fcb0 & 3) != 0);
			while(g_game.password.saved[0] == 11) {
				cVar1 = 3;
				do {
					g_game.password.saved[cVar1] = 0;
					cVar1 = cVar1 + -1;
				} while(-1 < cVar1);
			}
			FUN_0765();
			FUN_0c4b();
			load_stage();
			/* LAB_0501 - extracted */
			main_loop_tick();
			FUN_0dc2();
			return;
		}
	} while(true);
}

/* goz_host_frame - OURS. One host frame: the attract tick, or
 * main_loop_frame. Out of lives is FUN_0dc2, the title: guest $0562 in
 * play, $0E63 in the dock only after the zap pause has undocked. */
void goz_host_frame(void)
{
	if(s_attract_phase != GOZ_ATTRACT_OFF) {
		goz_host_attract_tick();
		return;
	}
	main_loop_frame();
	if(g_game.session.lives < 0 && g_game.camera.docked == 0)
		goz_host_attract_enter_title();
}
