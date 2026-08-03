typedef unsigned char   undefined;

typedef unsigned char    undefined1;
typedef unsigned short    undefined2;
typedef unsigned char byte;
typedef unsigned short *pointer16;
typedef unsigned short ushort;
typedef unsigned char bool;
#define true 1

#include <stdio.h>
#include <string.h>
/* Ghidra: function type for indirect calls / jump tables */
typedef void code(void);
/* Ghidra: pack high,low bytes into a 16-bit word */
#define CONCAT11(hi, lo) ((ushort)((((ushort)(byte)(hi)) << 8) | (byte)(lo)))
/* Ghidra: carry out of unsigned 8-bit addition */
#define CARRY1(x, y) ((byte)(((ushort)(byte)(x) + (byte)(y)) >> 8))
/* Guest 16-bit addr -> host pointer into g_ram (Phase 0 scaffolding). */
byte g_ram[0x10000];
#include "goz_aud.h"
#define GUEST_PTR(addr) (&g_ram[(ushort)(addr)])
/* Recover guest addr from a pointer into g_ram (not host pointer bits). */
#define GUEST_ADDR(p) ((ushort)((byte *)(p) - g_ram))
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

/* Phase 0 host API (defined near end of this file). */
int goz_load_dump(const char *path);
int goz_load_rom(const char *path);
byte goz_cart_read(void);
void goz_dock_exit_to_stage(void);
int goz_verify_load_stage_fill(void);
void goz_sync_from_ram(void);
void goz_sync_to_ram(void);
void main_loop_frame(void);
ushort goz_find_player(void);
/* Dock level-select (Gear "GOZ level select"): poke pending stage + CODE HUD. */
int goz_dock_set_stage(byte idx);
int goz_dock_stage_step(int dir); /* +1 / -1; returns new idx or -1 */
/* Clear host dock-exit/land FSMs (not in g_ram). Call after mid-run dump reload. */
void goz_host_clear_dock_fsms(void);
/* After R reload: re-poke last +/- stage if user ever selected one. */
void goz_dock_reapply_stage_override(void);
/*
 * Cold boot / attract (SDL-safe unroll of FUN_0400 + FUN_0dc2 + FUN_0c4b).
 * Dump load (argv) skips attract and jumps straight into gameplay.
 *
 * Guest $0400 runs after the cart loader left a resident image in RAM.
 * PC: memcpy cart @$0B67 -> RAM @$0400 (palettes @$0981, seeds @$33D0,
 * SCB tmpl @$35CA, ... up to pool), then FUN_0765 + menu. No dump_base.
 * Mid-run argv dumps remain optional for RE continue.
 */
int goz_cold_boot(void);
void goz_host_frame(void); /* attract tick or main_loop_frame */
int goz_attract_active(void);
/* Soft voice -> Mikey $FDxx flush + SFX envelope step (guest $377E). */
void goz_audio_tick(void);
/* Music IRQ @$3B36 (runs pattern VM + calls goz_audio_tick). */
void goz_music_tick(void);
/* Guest $3286: FUN_2762(A) + song load $3A71; Y -> $FD18. */
void goz_music_arm(byte song_off, byte fd18);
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

/*
 * GoObj - object/sprite record (Phase 2; X/Y frozen from Gearlynx XY probe).
 *
 * Pool: GOZ_POOL_BASE ($4450), stride GOZ_OBJ_SIZE ($27).
 * Cursor $3D, free count $36, scan $37. Links: +3/+4 next, +$17/+$18 back.
 * Type $01: dock (stage $00) @$481F; level (stage $04) @$44C5.
 * Dock loop ~$05E9/$05EC/$05EE (not $0515 until after pool re-init).
 *
 * Suzy SCB overlay (LOCKED 2026-07): each GoObj *is* a collideable SCB.
 *   +0 SPRCTL0  +1 SPRCTL1  +2 SPRCOLL (= type)  +3/+4 SCBNEXT
 *   +5/+6 SPRIMAGE (mode/anim word)  +7/+8 HPOS  +9/+10 VPOS
 *   CTL1=$10 => reload_depth=1 + palette: +$0B..+$0E H/VSIZ ($0100),
 *   +$0F..+$16 = 8-byte pen palette (+$10/$15/$16 idle-cycle).
 * Display list = pool linked list; FUN_0576 sets SCBNEXT=$4450 each frame.
 * Head @$4450 often t=$A9 mode=$14D8; Y patched to camera before blit.
 * PC soft-Suzy (video.c soft_suzy_blit_scb): paints player from SPRIMAGE
 * packed data + SCB palette; P toggles sprite vs debug rect. Enemies still rects.
 * Colors: $0320 bank lerped by $0B7F; suzy_wait_blit @$05FA copies to $FDA0
 * when $9C set. Dock exit fades via FUN_0968(0) black template then load_stage.
 *
 * X/Y (LE words): +7/+8 = x, +9/+10 = y. Dpad via FUN_1b02 family @$1B0F:
 * Left +x, Right -x, Up -y, Down +y in game feel (guest stick: Up=+y
 * but host swaps Up/Down keys because +Y = screen-down). Clamps ~$748A/$2Exx.
 * A/B do not move x/y. +5/+6 = vertical mode word:
 * idle/L/R stay $294D; Up -> $2A3A; Down -> $29BE; release -> $294D.
 * Same in dock and level. A/B leave it unchanged. Targets are RAM data
 * records in $29xx (anim/sprite-ish; shared frags across modes) - not the
 * per-type AI vector (that is type-table -> $2D -> FUN_165f JMP).
 * Tilt / mode pipeline (frozen from Gear probes):
 *   FUN ~$2DC1: STZ $B1/$B2; $CC=$23>>2; if $14==0 read $FCB0,
 *   Y=(joy>>4)&$0F (or 2 if $1C!=0); A=$2FE4,Y -> $CD/X; signed
 *   step=$2FDC,X: <0 INC $B1 x2, >0 x1, 0 none; $B1->$B2; JSR $2FC5
 *   (apply_joy_step: X+=$2FD4[i], Y+=$2FDC[i] via FUN_1b02/FUN_1afe).
 *   Hold: $23+=2, wrap->0 if >=$1E; $CC=$23>>2 => ($CC+1) apply_joy_step
 *   calls/frame (1..8) - accel ramp (~15 frames / ~64px to max). Joy
 *   center: skip loop, $23=0 (instant stop). Same +/-1 H/V tables; freer
 *   vertical travel is camera/playfield range, not different ship accel.
 *   Then $1E->FUN_1b02, $1F->FUN_1afe once (extras / idle jiggle), STZ both.
 *
 * Playfield / camera (Gear confirm @$2E49.. when $62==0):
 *   X lo clamped [$06,$8C]. Camera word $C8/$C9 tracks player Y:
 *   if (Y-$C8) < $2A -> $C8 = Y-$2A (follow down); if >= $3D ->
 *   $C8 = Y-$3D (follow up). Deadzone yRel in [$2A,$3D). Floor-ish
 *   force $C8=$9D (@$2EA9); ceiling $C8=$FF (@$2E8C). Y also hits
 *   caps ~$5D/$A2 in same block. H ~ one screen; V freer via $C8.
 *
 * Level "crawl": camera $C8 does not auto-advance; type $11 (and peers)
 * scroll dx~-1/frame while player holds still (same sign as Right).
 * Exhaust flame always on - kills enemies on contact (rear weapon);
 * player body hit is separate (godmode CLC @$2381 does not stop flame kills).
 * FUN_2349 under godmode only sees types $2D/$66 vs player - not $11;
 * $11 type byte does not change on "kill" (stays $11 until far cull).
 * Near player: types $02/$03/$04 attached parts - $02 mode $73D1 at
 * d~(+22,0) (forward/laser?); $03 mode $14D8 d~(-5,0); $04 mode $724C
 * d~(-2,-5) (rear/exhaust?). With godmode ON, $11 melee only changes
 * X (scroll) in the $27 blob - no in-pool kill. Staged damage / shield /
 * knockback need godmode OFF probes. Shield = A ($FCB0 bit0); while up,
 * hits still AABB but parts/lives safe; knockback mostly -Y (screen-up),
 * not via $1E/$1F. $68=(FCB0^$FF)&3 ($03=none,$02=A,$01=B,$00=A+B).
 * Shield = A ($68=$02) @$71D0: $AE/$BE (-$14/-1/fr; +2 when not A).
 * Weapons = B ($68=$01) @$739A; hold -> t02f1 $90 (laser beam). Tap/edge
 * arms $11 -> t$05 bomb ($2F48; AI $7053 X+3 + $2878 fall). Hold laser /
 * exhaust / projectiles share death FX via FUN_1f93 (type=$0B, +$1F=3).
 * Exhaust kill (not painted — SKIP part, flame is in t$01 art):
 *   load_stage allocs t$03 -> $58; player JMP $2D7E glues it at xy + (-4,0)
 *   with extents +$1B..1E (L=$12 rear). t$03 AI $7376 -> FUN_2f84 publishes
 *   AABB; hostile FUN_1fff walks that list -> FUN_1f93. Godmode ($2349 CLC)
 *   does not affect this. Laser hold-B is separate geometry inside FUN_1fff.
 * Staged damage ZP $67 via INC @$22CD: 0 full; 1 no shield (A noop);
 * 2 no hold-laser (t02f1 stays $94; tap fire still works). Each hit also
 * FUN_3026 t$07 scale blast at player. Hit at $67==2 -> death arm @$22F0
 * ($10=$13, +$1F=1, f1|=4, $1B=1); $88 unused.
 * Main loop: DEC $10 -> DEC $82 @$0560 -> FUN_0f53 dock stay; fly-out load
 * (BMI -> game over). Stage-up JSR $217Cx3 -> $24A8 then ADC knock tables
 * into $1E/$1F; frame @$2E11 applies via FUN_1b02/1afe. Soft bump same
 * ($1F often -4). Idle/A+B: no shield. level1/dock dumps.
 */
#define GOZ_POOL_BASE   0x4450
#define GOZ_OBJ_SIZE    0x27
/* Guest $33D8/$34B1: 200 slots, stride $27, wrap when $37 hits $62C8.
 * Last object @$62A1; $62C8.. = hit-list tables (not slots). */
#define GOZ_POOL_END    0x62C8

#pragma pack(push, 1)
typedef struct GoObj {
	byte flags0;      /* +0  SPRCTL0 (Suzy); seen $4B/$C5/$61/$71 */
	byte flags1;      /* +1  SPRCTL1; often $10; death arm |=4 */
	byte type;        /* +2  SPRCOLL + game type: $01 player; $02-$04 parts;
	                     $08 spawner; $2D hostile (L1); $05 bomb drop (AI $7053);
	                     $07 explosion FX (FUN_3058/3031 kill; FUN_3026 player
	                     damage; AI often $6CC8 scale / stage tmpl may $653F);
	                     $66 scroll hazard
	                     (AI $7716; +27 when FUN_1FFF commits: B+geometry);
	                     $0B death FX (FUN_1f93; +$1F countdown); $A9 list/camera
	                     head; $FF end.
	                     ZORT L06 overlay: $2B barrier (AI $794E -> $1FC9/
	                     $2289; often free via $35F7 w/o $0B FX), $6A solid/
	                     hazard (AI=$7AC6->JMP $1FE9->$1FFF/$2294; also $72/$74),
	                     $6A mode $7AC9 grey dome; laser spawns $6C $7C95 ->
	                     hit: $3031, +$20=1, mode->$7DC5 wreck (immune;
	                     AI then JMP $1FE9). $6B green same FSM->$7DC5.
	                     Pipe t$72/$74 $84F0/$8B78 lethal $1FE9, no break.
	                     t$71 mode $8237 AI $81F7 ($2289/$1FFF) - wide ext
	                     $14/$0A at Y~$13B X~$A1 (right-side cluster w/
	                     pipes); NOT under spawn. Spawn ship-height solids
	                     = t$6A/$6B buildings only (no floor GoObj). Live
	                     floor-approach $22CD = t$6A dome.
	                     t$76 mode $8C07 AI $8BD0 - VSIZ breathe ($312F) +
	                     HFLIP flicker; +$20+=+$21 triangle; +$1B=A<<1.
	                     t$6E mode $7F99 AI $7F96->$279A->$1FE9 - script
	                     @$181C->FUN_3420 (scroll VM $1784 / ret $1774);
	                     1xspawn -> 4-slot Y-column delta$11 (lethal). Pipe-top
	                     $22CD was t$6E. Not static $72 pipe.
	                     $63 stage; $11 chain $8648 */
	/* STAR L07: t$21 eyeball AI $8439; t$0C twin $6681 → weapon on $21
	 * death ($70 latch); t$2D chain AI $75E2 (vertical path vs BASE). */
	byte next_lo;     /* +3  SCBNEXT / LE next GoObj */
	byte next_hi;     /* +4 */
	byte u05;         /* +5  SPRIMAGE lo - mode/anim / sprite data ptr */
	byte u06;         /* +6  SPRIMAGE hi; idle/L/R=$294D; Up=$2A3A; Down=$29BE */
	byte x_lo;        /* +7  HPOS - +X = screen-right; Left stick adds */
	byte x_hi;        /* +8 */
	byte y_lo;        /* +9  VPOS - +Y = screen-down; Down stick adds */
	byte y_hi;        /* +10 */
	/* CTL1=$10 -> reload_depth=1 + palette on: Suzy reads +$0B..+$16 */
	byte hsiz_lo;     /* +$0B  SPRHSIZ; player $0100 (scale 1.0) */
	byte hsiz_hi;     /* +$0C */
	byte vsiz_lo;     /* +$0D  SPRVSIZ; player $0100 */
	byte vsiz_hi;     /* +$0E */
	byte pal[8];      /* +$0F..+$16 Suzy pens (nibbles); FUN_1c55/1c6f anim */
	byte back_lo;     /* +$17 LE back/prev ptr */
	byte back_hi;     /* +$18 */
	byte pad_19[2];   /* +$19..+$1A - player unused. t$2D: +$19 phase/
	                     counter (steps/wraps); +$1A param (often <-$6C) */
	byte ext_1b;      /* +$1B..+$1E extents / half-sizes (FUN_1662); player
	                     03 0A 04 05 - unchanged on stage-up hits */
	byte ext_1c;
	byte ext_1d;
	byte ext_1e;
	byte state;       /* +$1F  hostile death countdown OR spawner child-type ($2D) */
	byte pad_20[7];   /* +$20..+$26 - 00 on player even through $67=2; +$24
	                     written on some spawns ($2F7x <- $C7) */
} GoObj;
#pragma pack(pop)

byte DAT_36a8;
byte DAT_fc92;
byte DAT_36aa;
byte DAT_fd8b;
ushort IRQ; /* $FFFE/$FFFF IRQ vector (guest); not used as host IRQ yet */
byte DAT_36ab;
byte DAT_fd8a;
undefined1 DAT_fd8c;
byte DAT_fff9;
undefined1 DAT_fc0a;
undefined1 DAT_fc0b;
undefined1 DAT_fc24;
undefined1 DAT_fc25;
undefined1 DAT_fd00;
undefined1 DAT_fd01;
undefined1 DAT_fd08;
undefined1 DAT_fd09;
undefined1 DAT_fd93;
byte DAT_36a9;
undefined1 DAT_fc83;
undefined1 DAT_fc28;
undefined1 DAT_fc2a;
undefined1 DAT_fc90;
undefined1 DAT_36b0;
undefined1 DAT_36ac;
undefined1 DAT_36b2;
undefined1 DAT_36ad;
undefined1 DAT_36b1;
undefined1 DAT_36ae;
undefined1 DAT_36b3;
undefined1 DAT_36af;
char DAT_0000;
char DAT_0001;
/* Ghidra overlay: 16-bit view / pointer through ZP $00/$01 */
undefined1 *_DAT_0000;
undefined1 DAT_fc04;
undefined1 DAT_fc06;
byte DAT_fd92;
char DAT_007c;
byte DAT_0008;
char DAT_005a;
char DAT_0013;
char DAT_0010;
char DAT_0082; /* lives (ZP $82); dock LDX @$801F -> glyph; init 4; DEC @$0560 */
char DAT_0084;
byte DAT_002f; /* stage / mode id (ZP $2F); gameplay often $04 */
byte DAT_00de;
undefined1 DAT_40cd;
undefined1 DAT_fc29;
undefined1 DAT_fc2b;
undefined1 DAT_fd90;
undefined1 DAT_36b4;
undefined1 DAT_fc05;
undefined1 DAT_fc07;
undefined DAT_0372;
undefined1 DAT_1576;
undefined1 DAT_1577;
byte DAT_00c8;
char DAT_0729;
char DAT_00c9;
byte DAT_00c7; /* spawn param @ child +$24; 0 = B-bomb path @$7053 */
char DAT_072a;
undefined1 DAT_fdac;
undefined1 DAT_fdbc;
undefined1 DAT_fdb8;
undefined1 DAT_fda8;
undefined1 DAT_00f5;
byte DAT_fcb1;
byte DAT_fcb0;
undefined1 DAT_000d;
byte DAT_0069;
byte DAT_00e1;
byte DAT_004e;
byte DAT_004f;
undefined1 DAT_0050;
undefined1 DAT_0051;
char DAT_0080;
undefined1 DAT_00af;
byte DAT_00ad;
byte DAT_0007;
byte DAT_0063;
char DAT_0062;
char DAT_0067; /* damage stage 0/1/2; INC @$22CD on hit */
char DAT_00e5;
byte DAT_006f;
undefined1 DAT_00df; /* bonus-life flash; dock lives draw DEX while nonzero */
undefined1 DAT_00b0;
byte DAT_00b1; /* tilt row 0/1/2 from FSM $2DC1 */
byte DAT_00b2; /* copy of $B1 */
undefined1 DAT_00b3;
undefined1 DAT_00b4;
byte DAT_00bb; /* FUN_1FC9 pending score */
byte DAT_00bc; /* FUN_1FC9 FX path select */
byte DAT_0023; /* tilt accel phase (+=2, wrap >=$1E) */
byte DAT_00cc; /* apply_joy_step loop count ($23>>2) */
byte DAT_00cd; /* joy direction index 0..7 from $2FE4 */
byte DAT_0014; /* nonzero -> skip joy->tilt in $2DC1 */
byte DAT_0068;
undefined1 DAT_00b9;
undefined1 DAT_0093; /* shield pulse timer; set $10 on recharge */
undefined1 DAT_00e6;
undefined1 DAT_00e7;
char DAT_0043;
undefined1 DAT_0092;
undefined1 DAT_00ec;
undefined1 DAT_036c;
byte DAT_0368; /* collision box $0368..$036B (vs object extents $E8..$EB) */
byte DAT_0369;
byte DAT_036a;
byte DAT_036b;
undefined1 DAT_0371;
byte DAT_00ae; /* ZP $AE shield energy; init $F0; A-only -$14/-1/fr; +2 else */
byte DAT_00be; /* ZP $BE shield active (1 while A-only sustain) */
byte DAT_0011; /* fire armed this frame (STZ @$2E3F; set @$21C6) */
byte DAT_0012; /* fire ROF cooldown (8->0 @$21AA) */
byte DAT_006b;
byte DAT_006a; /* FUN_1FFF hit class / scratch */
char DAT_0064;
ushort DAT_0030;
byte DAT_004c;
char DAT_004d;
/* Ghidra overlays: 16-bit guest pointers through ZP lo/hi pairs */
undefined1 *_DAT_004c;
undefined1 DAT_0006;
byte DAT_0098;
char DAT_0099;
ushort DAT_003d; /* current object ptr $3D/$3E - pool objs in $4450.. */
ushort DAT_0041; /* $41/$42 - FUN_11a3 / FUN_2349 working object ptr */
undefined1 DAT_1509;
undefined1 DAT_150a;
byte DAT_00f6;
char DAT_00f7;
undefined1 *_DAT_00f6; /* alloc / link working ptr $F6/$F7 */
ushort DAT_0054;
ushort DAT_0052;
undefined1 DAT_003f;
undefined1 DAT_0040;
undefined1 *_DAT_003f;
ushort DAT_0058; /* t$03 rear/exhaust hit-part ptr ($58/$59) */
ushort DAT_0056; /* t$04 shield part ptr ($56/$57) */
char DAT_009a;
undefined1 DAT_4453;
undefined1 DAT_4454;
undefined1 DAT_0020;
char DAT_009b; /* HUD nibble-anim busy; $1F on $300 template load @$0968 */
byte DAT_0046;
byte DAT_0047;
/* Ghidra overlay: 16-bit guest pointer through ZP $46/$47 */
undefined1 *_DAT_0046;
undefined DAT_0981;
undefined DAT_0982;
undefined1 DAT_009c;
char DAT_0083; /* dock blink: !=0 skips bind when ($08&8)==0; :=1 respawn */
undefined1 DAT_0074;
undefined1 DAT_0075;
undefined1 DAT_0076;
undefined1 DAT_0077;
undefined1 DAT_008c;
char DAT_0015;
char DAT_001b;
char DAT_0017;
undefined1 DAT_0016;
char DAT_001a;
undefined1 DAT_0019;
char DAT_001c;
char DAT_001e; /* knock impulse X; apply @$2E15 */
char DAT_001f; /* knock impulse Y; apply @$2E1C; shove often -4 */
char DAT_0085;
byte DAT_0087;
undefined1 DAT_0089; /* dock Y max; FUN_0d6c=$E6 / FUN_0d79=$C0 */
undefined1 DAT_008a; /* dock Y min; FUN_0d6c=$D4 / FUN_0d79=$75 */
undefined1 DAT_008b; /* dock X min (screen-left wall); $39 / $1C */
char DAT_0088; /* death armed (ZP $88); t$47 dock zap / FUN_0de7 DEC lives */
undefined1 DAT_001d;
undefined DAT_0fc6; /* password table $0FC6: packed nibbles, alphabet ABENORSTXYZ */
char DAT_0029;
byte DAT_0081;
char DAT_0086;
char DAT_005d;
ushort DAT_0039;
char DAT_00dc;
undefined DAT_14dc;
undefined DAT_14e7;
undefined1 DAT_14e6;
undefined1 DAT_14f1;
short DAT_004a;
ushort DAT_002d;
byte DAT_000a;
char DAT_00ba;
char DAT_0065;
char DAT_0061;
undefined1 DAT_00bd;
byte DAT_35f6;
byte DAT_00e8;
byte DAT_00e9;
byte DAT_00ea;
byte DAT_00eb;
byte DAT_00da;
byte DAT_00db;
char DAT_000e;
ushort DAT_0044;
char DAT_008d;
char DAT_000b;
byte DAT_0028;
undefined1 DAT_0340;
char DAT_0382;
byte DAT_00a3;
char DAT_00a4;
undefined1 DAT_0024;
undefined1 DAT_0025;
undefined1 DAT_0026;
undefined1 DAT_0027;
char DAT_00e2;
char DAT_00a8;
byte DAT_00aa;
byte DAT_00ab;
byte DAT_00ac;
byte DAT_00a9;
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
char DAT_0021;
char DAT_0022;
byte DAT_0033;
char DAT_0034;
undefined1 DAT_0035;
byte DAT_00bf;
byte DAT_0036; /* free object-slot count (init $C8); in-use ~ $C8-$36.
                  Free mark on slot: +4=$FF (FUN_362a). Type +2 may linger.
                  Link-walk length ~ ($C8-$36)+9 (L1 bias); prefer walk for
                  Suzy list length. */
ushort DAT_0037; /* pool scan ptr $37/$38 (stride $27 from $4450) */
byte DAT_35c9;
undefined DAT_35f1;
ushort DAT_003b; /* guest ptr $3B/$3C */
undefined1 DAT_003c; /* hi byte alias; prefer DAT_003b >> 8 */
char DAT_3688;
char DAT_3689;
#define DAT_3a56 (g_ram[0x3a56])
#define DAT_3a57 (g_ram[0x3a57])
#define DAT_fd19 (g_ram[0xfd19]) /* timer 6 -- not AUD channel */
#define DAT_fd18 (g_ram[0xfd18])
/* AUD $FD20..$FD3F: use goz_aud_read/write (no DAT_fd2x/3x macros). */
#define DAT_39b4 (g_ram[0x39b4])
#define DAT_39b9 (g_ram[0x39b9]) /* voice priority[4] */
#define DAT_3a52 (g_ram[0x3a52])
undefined1 *DAT_00f8; /* guest ptr / word at $F8/$F9 */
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
undefined1 DAT_037e;
undefined1 DAT_037f;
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
undefined1 DAT_0376;
undefined1 DAT_4151;
undefined1 DAT_0377;
undefined1 DAT_4152;
char DAT_4157;
char DAT_4158;
undefined1 DAT_4159;
byte DAT_415a;
byte DAT_415b;
char DAT_4156;
byte DAT_4154;
byte DAT_4155;
byte DAT_428b;
byte DAT_428c;
undefined1 DAT_fcb2;
undefined1 DAT_fd87;
byte DAT_42c7;
byte DAT_42c8;
byte DAT_4312;
byte DAT_4313;
int g_godmode = 1;
int g_damage_enable=1;

/* Forward declarations */
void boot_and_run(void);
void suzy_wait_blit(void);
void poll_input(void);
void main_loop_tick(void); /* LAB_0501 */
byte FUN_0699(void); /* returns 6502 C (SEC/CLC) */
byte FUN_06ff(void);
byte FUN_0715(void);
undefined1 FUN_0765(void);
void FUN_07bb(void);
void load_stage(void);
void FUN_0906(char param_1);
void FUN_0926(void);
void FUN_0954(void);
void FUN_0968(char param_1);
void FUN_0b7f(void);
byte FUN_0bdb(byte param_1, undefined1 param_2);
void FUN_0c4b(void);
void FUN_0d6c(void);
static void goz_host_finish_dock_exit_wait(void);
static void goz_host_enter_dock_from_portal(void);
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
static void goz_host_attract_enter_menu(void);
static void goz_host_attract_enter_title(void);
static void goz_host_attract_tick(void);
void FUN_0d79(void);
void FUN_0dc2(void);
void FUN_0de7(void);
void FUN_0f53(void);
void FUN_0f92(void);
void FUN_0f94(char param_1);
void FUN_0f9d(void);
void FUN_0fae(void);
void FUN_103c(char param_1);
void FUN_1044(byte param_1, byte param_2);
void FUN_1058(void);
void FUN_1064(void);
byte FUN_1156(void);
void FUN_11a3(void); /* load/transform extents from ($41) into $E8..$EB */
void FUN_1265(void);
void FUN_1281(void);
void FUN_128c(byte param_1);
void FUN_129d(byte param_1);
void FUN_12a7(void);
void FUN_12cb(void);
void FUN_15b5(char param_1);
void update_objects(void);
void FUN_165f(void);
byte FUN_1662(void);
void FUN_1729(void);
void FUN_1766(void);
void cart_script_vm(void);
void FUN_190e(void);
void FUN_191c(void);
void FUN_1935(void);
undefined1 FUN_19a5(void);
void cart_script_vm_19c2(void);
void cart_script_vm_19d1(char param_1);
void cart_script_vm_19e5(void);
void cart_script_vm_1a04(void);
void FUN_1a45(undefined1 param_1);
void FUN_1a4c(char param_1);
void FUN_1a58(void);
void FUN_1aaa(byte param_1);
void FUN_1afe(byte param_1); /* add signed delta to GoObj Y */
void FUN_1b02(byte param_1); /* add signed delta to GoObj X */
void FUN_1bad(void); /* copy parent xy ($3D) -> child ($F6) */
void FUN_1b19(byte delta); /* add signed delta to child Y ($F6) */
void FUN_1b1d(byte delta); /* add signed delta to child X ($F6) */
byte FUN_2f48(byte a_flag, byte x_off, byte y_off); /* spawn t$05 bomb (B-fire) */
byte FUN_3058(void); /* spawn t$07 explosion FX on kill */
byte FUN_3031(void); /* spawn t$07 FX variant (guest $3031; $BC!=0 path) */
byte FUN_3080(void); /* bomb-death tiny FX at bomb XY; keep $F6 on bomb */
byte FUN_3026(void); /* spawn t$07 player-damage FX (guest $3026; no SFX) */
void FUN_3018(void); /* guest $3018: XOR child CTL0 with (rng<<2)&$30 */
void FUN_1b59(void); /* guest $1B59: place child at parent AABB center */
void FUN_31fc(byte phase_off); /* INC (obj+Y)&$0F → H/VSIZ lo breathe */
void FUN_1fc1(byte score); /* like $1FC9 but $BC=1 -> FUN_3031 on hit */
void ai_blob_7542(void); /* guest t$31 scale-blob AI $7542 */
void ai_blob_7728(void); /* guest t$4E NERB breathe-blob AI $7728 */
void ai_urchin_7619(void); /* guest t$40 STAB sea-urchin AI $7619 */
void ai_spike_759b(void); /* guest t$3F STAB urchin spike AI $759B */
void ai_bubble_7898(void); /* guest t$52 NERB floor bubble AI $7898 */
void ai_shroom_78f6(void); /* guest t$53 NERB ceiling/floor mushroom AI $78F6 */
void ai_sucker_7ac5(void); /* guest t$67 NERB scale-sucker tube AI $7AC5 */
void ai_jelly_69(void); /* guest t$69 NERB onion+tentacle (cart AI) */
void ai_robot_head_5d(void); /* guest t$5D TREY walker head */
void ai_robot_legs_5e(void); /* guest t$5E TREY walker legs */
void ai_eye_44(void); /* guest t$44 TREY floating eye (fires t$35) */
void ai_static_38(void); /* guest t$38 TREY static orb hazard */
void ai_crystal_7534(void); /* guest t$56 grow-crystal — @$7534 / BROT @$76A8 */
void FUN_2772(void); /* SPRIMAGE = type_rec + $48:$49 - $100 (guest $2772) */
void FUN_2784(byte y_lo, byte x_hi); /* like $276E but write child ($F6) */
byte FUN_325d(byte delta); /* circ-spawn t$56 neighbor; 1=SEC fail */
void FUN_1aba(byte pos_off, byte frac_off); /* integrate +$22 vel into pos */
void FUN_2878(void); /* bomb gravity: +$22 += $0200, integrate into Y */
void FUN_276e(byte y_lo, byte x_hi); /* SPRIMAGE = type_rec + (X:Y) - $100 */
byte FUN_2f84(void); /* register ($3D) hit box; no $61 cap (parts/exhaust) */
byte FUN_2f88(void); /* register ($3D) in $62C8 hit list; 1=freed ($61>=$1F) */
byte FUN_1b34(byte type, byte x_off, byte y_off); /* typed spawn+place; C=fail */
byte FUN_1fa0(void); /* PRNG byte (guest $1FA0) */
byte FUN_1faf(void); /* PRNG byte (guest $1FAF; arm jitter) */
byte FUN_1be0(byte count, byte type); /* spawn count of type at ($3D) xy */
byte FUN_1b42(byte type, byte x_off, byte y_off); /* 347d spawn+place (dragon seg) */
void FUN_262b(byte a_off, byte b7); /* path VM with $B7 preset (guest $262B) */
byte FUN_239d(void); /* follow ($F6)+$17/$18 back link; 1=SEC null */
void FUN_1bbe(void); /* copy ($F6) xy -> ($3D) */
void ai_eye_75bd(void); /* guest t$3B ANEX eye AI $75BD */
void ai_arm_778d(void); /* guest t$3C ANEX tentacle AI $778D */
void ai_dragon_75d8(void); /* guest t$2F BARE dragon head AI $75D8 */
void ai_tail_77fa(void); /* guest t$30 BARE dragon segment AI $77FA */
void FUN_1fe9(void); /* guest $1FE9: FUN_1fff then player-bump (no RNG gate) */
void ai_missile_794e(void); /* guest t$2B ZORT missile AI $794E */
void ai_shooter_79b9(void); /* guest t$2C ZORT shooter AI $79B9 */
void ai_solid_7ac6(void); /* guest t$6A ZORT ground/dome AI $7AC6 */
void ai_platform_7a91(void); /* guest t$54 NYET dish platform @$7A91 → $1FE9 */
void ai_barrier_7f6d(void); /* guest t$23/$24 STAX barriers @$7F6D/@$8030 */
void ai_hold_89d2(void); /* guest t$22 end-gate scroll hold @$89D2 */
void ai_mountain_8581(void); /* guest t$57 mountain solid — TRYX @$8581 / ZAXX @$78B7 */
void ai_crystal_79de(void); /* guest t$58 BROT crystal barrier @$79DE → $1FE9 */
void ai_floor_755d(void); /* guest t$29 EBYX/TRAX mid divider — @$755D / @$75A5 */
void ai_bar_7c92(void); /* guest t$94 TRYX metal bar solid @$7C92 */
void ai_scenery_7b72(void); /* guest t$6B ZORT green tower AI $7B72 */
void ai_break_7c71(void); /* guest t$6C ZORT breakable AI $7C71 */
void ai_break_7fec(void); /* guest t$6F ZORT cone AI $7FEC */
void ai_break_81f7(void); /* guest t$71 ZORT dome AI $81F7 */
void ai_box_7771(void); /* guest t$77 BOXX destructible crate AI $7771 */
void ai_column_7f96(void); /* guest t$6E ZORT column/flame AI $7F96 */
void ai_flame_8bd0(void); /* guest t$76 ZORT stretch flame AI $8BD0 */
void ai_pipe_1fe9(void); /* guest t$72/$73/$74 JMP $279A/$1FE9 */
void FUN_261f(void); /* path VM @ $25FF (spawner walk) */
void FUN_262f(byte a_off); /* path VM @ type_rec+A (t$2D) */
byte FUN_288f(byte a_base); /* t$2D Y bounce / X nudge; Z from $D4 */
void ai_spawner_6c3f(void); /* guest t$08 spawner AI $6C3F */
void ai_hostile_7906(void); /* guest t$2D hostile AI $7906 / STAR $75E2 */
void ai_face_75f5(void); /* guest t$97 secret-level face @$75F5 */
void ai_eye_8439(void); /* guest t$21 STAR eyeball AI $8439 */
void ai_twin_6681(void); /* guest t$0C STAR eye-twin / pickup weapon $6681 */
void ai_sonic_65ec(void); /* guest t$0D sonic beam pickup @$65EC */
void ai_hunter_63d5(void); /* guest t$0F hunter/chaser weapon @$63D5 */
void ai_container_1e(void); /* guest t$1E triangle weapon case (cart AI) */
void ai_frog_36(void); /* guest t$36 BRAN cannon frog @$8722 */
void ai_station_774d(void); /* guest t$5C BRAN space station @$774D */
void ai_brain_7633(void); /* guest t$5B BRAN brain @$7633 */
void ai_rock_7537(void); /* guest t$2A ROXX rock @$7537 */
void ai_drip_rock_7876(void); /* guest t$82 STYX drip rock @$7876 */
void ai_acid_782d(void); /* guest t$83 STYX acid drop @$782D */
void ai_bee_7b56(void); /* guest t$2E ROXX bee @$7B56 */
void ai_eyes_89d4(void); /* guest t$68 YARB twin-eyes @$89D4 */
void ai_tent_85(void); /* guest t$85 NEST floor tentacle @$75CE */
void ai_fuzz_84(void); /* guest t$84 NEST bouncing fuzz ball @$781C */
void ai_coil_7fc6(void); /* guest t$65 YARB coil @$7FC6 */
void ai_zeta_8b(void); /* guest t$8B ZETA side platform/generator @$7549 */
void ai_zeta_8c(void); /* guest t$8C ZETA track turret @$7CAF */
void ai_zeta_8d(void); /* guest t$8D ZETA platform stub @$8DBE */
void ai_zeta_8e(void); /* guest t$8E ZETA eye boss @$7EFD */
void ai_zeta_8f(void); /* guest t$8F ZETA grow/shrink chaser cloud @$910A */
void ai_near_87(void); /* guest t$87 NEAR beating heart boss @$793D */
void ai_near_88(void); /* guest t$88 NEAR heart blood drop @$7CB3 */
void ai_near_89(void); /* guest t$89 NEAR giant teeth @$83B8 */
void ai_near_8a(void); /* guest t$8A NEAR sliding claw @$8669 */
void ai_near_90(void); /* guest t$90 NEAR jaw body @$8815 */
void ai_botz_91(void); /* guest t$91 BOTZ probe head @$763C */
void ai_botz_92(void); /* guest t$92 BOTZ probe body @$7824; collides ZEBA t$65 */
void ai_botz_93(void); /* guest t$93 BOTZ probe arm @$7A86 */
void ai_final_96(void); /* guest t$96 final twin-brain boss @$7508 */
void ai_ending_27(void); /* guest t$27 ending ship half @$760A */
void ai_ending_28(void); /* guest t$28 welcome-home text (cart-loaded) */
void ai_ending_79(void); /* guest t$79 rising planet @$82A7 */
void ai_ending_7b(void); /* guest t$7B lake sparkle @$8228 */
void ai_ending_7e(void); /* guest t$7E fireworks (cart-loaded) */
void ai_ending_80(void); /* guest t$80 portal color panel @$7DF5 / @$7543 */
void ai_suit_77a4(void); /* guest t$7F portal spacesuit shrink @$77A4; ending overlays JMP $1750 */
void ai_ending_81(void); /* guest t$81 sun quadrant @$83AF */
void ai_ending_9d(void); /* guest t$9D ending ambient @$7A60 -> $3286 */
static int goz_ai_is_song_arm_stub(ushort pc);
static void ai_song_arm_stub(void); /* LDA #$0D / LDY #fd18 / JMP $3286 */
void ai_plant_76a8(void); /* guest t$61 plant — YARB @$76A8 / BROT @$8CD7 */
void ai_omelet_7999(void); /* guest t$62 omelet — YARB @$7999 / BROT @$8F8C */
void ai_dish_8a9e(void); /* guest t$34 XTNT megaphone dish @$8A9E */
void ai_eye_8d8c(void); /* guest t$33 XTNT pulsing eye @$8D8C */
void ai_digi_8d90(void); /* guest t$95 brain digi / eye flash @$8D90 */
byte FUN_23d4(byte param_1); /* find type A via back-links (no $07 stop) */
byte FUN_1bfe(byte score, byte hp_off); /* chip HP at +Y; 1=SEC already 0 */
void ai_shot_7f99(void); /* guest t$35 STAR twin shot AI $7F99 */
void ai_city_7756(void); /* guest t$37 STAR city solid AI $7756 */
void ai_tentacle_7fea(void); /* guest t$41 STAR eye/tentacle AI $7FEA */
void ai_missile_3e(void); /* guest t$3E long R→L missile (cart-loaded) */
void ai_star_86a5(void); /* guest t$3A STAR 8-way turret AI $86A5 */
void ai_shot_39(void); /* guest t$39 STAR turret shot (cart-loaded) */
void ai_ship_32(void); /* guest t$32 cart file $33; late STAR @$921D */
void ai_turret_7c30(void); /* guest t$4B STAR aim turret AI $7C30 */
void ai_shot_7e16(void); /* guest t$45 STAR turret shot AI $7E16 */
void ai_gun_8e6f(void); /* guest t$42 STAR manned gun base AI $8E6F */
void ai_gunner_9148(void); /* guest t$43 STAR gun operator AI $9148 */
void ai_wasp_3d(void); /* guest t$3D STAR wasp (cart file $3E) */
void ai_hostile_7716(void); /* guest t$66 solo AI $7716 */
void ai_hostile_761f(void); /* guest t$5F AI $761F */
void ai_vmissile_7d45(void); /* guest t$60 NEXA/TRAX vertical missile */
void ai_tank_77ba(void); /* guest t$4F TRAX floor tank @$77BA */
void ai_truck_777e(void); /* guest t$86 SNEX rear-turret truck @$777E */
void ai_howitzer_7829(void); /* guest t$51 EBYX tracked howitzer @$7829 */
void ai_shell_7a03(void); /* guest t$50 EBYX arcing shell @$7A03 */
void ai_spinner_7909(void); /* guest t$59 SEBB @$7909; ANEX t$11 overlays JMP $1750 */
void ai_fractal_7869(void); /* guest t$5A SEBB Game-of-Life boss @$7869 */
void ai_vbeam_7c58(void); /* guest t$20 SEBB vertical beam @$7C58 */
void ai_emitter_7ad8(void); /* guest t$1F SEBB beam emitter @$7AD8 */
byte FUN_117f(void); /* Y-proximity ($3D) vs ($F6); 1=SEC within ~6px */
void ai_blast_8b3b(void); /* guest t$63 meteor/blast AI $8B3B */
void ai_queue_1750(void); /* guest $1750 scroll-cancel; t$11/$12/$13/$14/$15/$16/$19 */
void ai_seafloor_2311(void); /* guest t$64 YARB rocky floor @$2311 via $7E84 */
void ai_gate_7a77(void); /* guest t$7C portal gate AI $7A77 */
void ai_electric_81d1(void); /* guest t$47 dock electric pad AI $81D1 */
void ai_park_753c(void); /* guest t$4A dock land surrogate AI $753C */
void ai_pilot_8171(void); /* guest t$48 dock pilot AI $8171 */
void ai_elevator_8100(void); /* guest t$46 dock elevator AI $8100 */
void ai_warn_863b(void); /* guest t$7D dock warning sign AI $863B */
void ai_dock_hud_7fb2(void); /* guest t$4D lives/password digit AI $7FB2 */
void ai_menu_digit_9e7f(void); /* guest menu t$4D AI $9E7F: +$20 scroll cancel + HUD */
void ai_menu_pin_74fd(void); /* guest menu t$4C AI $74FD: pin X=$1C Y=$AB */
void ai_sign_67a3(void); /* guest t$09 ENTER PORTAL sign AI $67A3 */
void FUN_1fc9(byte score); /* laser/bomb hit+kill with score A (guest $1FC9) */
void FUN_2762(byte a_off); /* $F6 = type_rec($4A) + A */
void ai_death_6744(void); /* guest t$0B death FX AI $6744 */
byte FUN_1fff(void); /* laser/projectile hit vs ($3D); 1=SEC hit */
byte FUN_2289(void); /* hostile vs player bump; 1=SEC damaged */
void FUN_1f93(void); /* arm hostile death: +$1F=3, type=$0B */
void FUN_1c55(byte param_1, byte param_2);
void FUN_1c37(byte param_1, byte param_2); /* palette blend ascending (guest $1C37) */
void FUN_1c6f(byte param_1, byte param_2);
byte FUN_1c98(byte param_1);
byte FUN_1cad(byte param_1);
void FUN_2203(void);
void FUN_225e(byte param_1); /* BCD add A -> $33..$35 (stage/bonus); gated $6F.7 */
void FUN_2269(byte param_1); /* BCD add A -> $32..$35 (combat); gated $6F.7 */
void FUN_2326(void);
byte FUN_2349(void); /* returns 6502 C: SEC=hit, CLC=miss */
void FUN_2385(void);
byte FUN_23a1(void); /* follow ($F6)+3/+4; 0=CLC ok, 1=SEC null */
void FUN_23b6(byte param_1);
byte FUN_23ba(byte param_1); /* find type A ahead in list; 0=CLC found, 1=SEC miss */
byte FUN_23ee(byte param_1); /* find type A via back-links; 0=CLC found, 1=SEC miss */
void FUN_2fc5(byte index); /* apply_joy_step: X+=$2FD4[i] Y+=$2FDC[i] */
void FUN_2dc1(void); /* player tilt / joy -> steps + $68 */
void ai_player_7402(void); /* guest player AI entry $7402 */
void ai_shot_7053(void); /* guest t$05 B-bomb AI $7053 (X+3 + gravity) */
void ai_vlaser_653f(void); /* guest t$0E vertical laser pickup AI $653F */
void ai_scale_6cc8(void); /* guest t$00 AI $6CC8 (HSIZ/VSIZ pulse) */
byte FUN_1a0e(void); /* bomb/hostile gate; 0=main 1=alt 2=freed */
void FUN_1a28(void); /* mark $70,X + set +$1F=1 after hit */
void ai_shield_71b3(void); /* guest t$04 part AI $71B3 (shield) */
void ai_weapon_738a(void); /* guest t$02 part AI $738A (B laser) */
void ai_part_7376(void); /* guest t$03 rear hit-part AI $7376 */
void ai_part_6f3d(void); /* guest t$06 AI $6F3D (laser tip pens) */
static void player_level_clamp_x_2e3f(void);
static void player_camera_follow_2e69(void);
static void player_dock_clamps_747c(void);
static void player_apply_tilt_mode_word(void);
static void player_refresh_hitbox_2f20(void);
static void player_attach_parts_2d7e(void);
static void part_shield_recharge_719a(void);
static void goz_portal_enter_from_sign(byte *sign);
byte FUN_21aa(void); /* fire ROF arm; C=1 if armed */
void FUN_2ff4(void);
void FUN_33d8(void);
void FUN_3420(undefined1 param_1);
void FUN_345d(undefined1 param_1);
void FUN_347d(undefined1 param_1);
byte FUN_34b1(void); /* returns 6502 C: SEC=fail, CLC=ok */
void FUN_35f7(void);
void FUN_362a(void);
void FUN_366b(void);
void FUN_368a(void);
void FUN_36b5(void);
void FUN_36c6(void);
byte audio_voice(undefined1 param_1, byte param_2, undefined1 param_3);
void FUN_371f(byte param_1);
undefined1 FUN_3763(undefined1 param_1);
void FUN_382c(byte param_1);
void FUN_3947(byte param_1);
void FUN_3a58(void);
void FUN_3b16(void);
void FUN_3b29(byte param_1);
void goz_audio_tick(void); /* FUN_377e */
void FUN_40ca(byte param_1);
void FUN_40ce(void);
void FUN_4161(byte param_1, undefined1 param_2, byte param_3);
void FUN_4182(byte param_1, undefined1 param_2, byte param_3);
void FUN_41d3(char param_1, undefined1 param_2, undefined1 param_3);
void FUN_41fe(void);
void FUN_428d(byte param_1);
byte FUN_42c9(byte param_1);
//#pragma warning(disable:4101)
#pragma warning(disable:4996)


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
	return !(g_ram[p] == 0xbb && g_ram[(ushort)(p + 1)] == 0xbb);
}

/* Dock +/- browse: normal playable rows, plus TRYX secret idx 55 (BBBB). */
static int goz_dock_stage_ok(byte idx)
{
	if(idx == 55)
		return 1;
	return goz_stage_slot_set(idx);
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
 * main_loop_tick / main_loop_frame - guest LAB_0515 ($0515).
 *
 * Guest frame (dump_level1): INC $08 / $5A; $1766; $190E; $15CC; $12CB;
 * $13 fade ($052B); $2203; $0B7F; $0576; poll; then $10 ($0551):
 *   $10==0 -> next frame
 *   else DEC $10 / BNE next
 *   else INC $10 / JSR $0954 / STZ $10 / DEC $82 / BMI $0DC2
 *        else $2F=$84 / $0F53 / $07C3 / STZ $13
 * Guest $0F53 nests wait-for-$85 then epilogue+$07C3. Host cannot nest
 * that under SDL — portal uses goz_host_enter_dock_from_portal (upper
 * bay); $10/lives uses FUN_0f53 (tube). Fly-out is goz_dock_exit_to_stage()
 * (same epilogue + load_stage($87)).
 * Script $FF sets $0E=1 and $10=$13 — stop stream and start that coda.
 */
void main_loop_tick(void);

void main_loop_tick(void);

/*
 * goz_host_dock_land_tick - host stand-in for guest FUN_0de7 land path.
 *
 * Guest (dock nested LAB_0E3F): $15!=0 -> FUN_225e(1)/FUN_0f92 then
 * LAB_0E97 pilot/elevator timers; $88 -> DEC lives, pause, then LAB_0E97.
 * Timers $1A/$17 are DECed by t$48/t$46 AI during update_objects.
 * Host advances phases across main_loop frames (no nested FUN_0f9d).
 *
 * Phases: 0 idle; 1 zap pause; 2 score settle; 3 wait pilot1; 4 elev settle;
 * 5 wait elev down; 6 pilot to lower deck; 7 elev-up arm; 8 wait pilot2;
 * 9 board lower t$01 + arm $1C auto-fly; 10 wait $85 then dock exit.
 */
static void goz_host_dock_land_tick(void)
{
	ushort pl;

	if(DAT_0062 == 0) {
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
	if(DAT_0088 != 0 && s_dock_land_phase == 0) {
		DAT_0088 = 0;
		g_ram[0x88] = 0;
		DAT_0082 = (char)(DAT_0082 - 1);
		g_ram[0x82] = (byte)DAT_0082;
		DAT_0083 = 1;
		g_ram[0x83] = 1;
		if(DAT_0082 < 0) {
			DAT_0062 = 0;
			g_ram[0x62] = 0;
			DAT_0015 = 0;
			g_ram[0x15] = 0;
			return;
		}
		s_dock_land_skip_score = 1;
		s_dock_land_arm = 1;
		s_dock_land_settle = 19; /* guest $10=$13 */
		DAT_0010 = 0x13;
		g_ram[0x10] = 0x13;
		s_dock_land_phase = 1;
		return;
	}

	/* Land cutscene: only when t$4A / zap armed s_dock_land_arm.
	 * FUN_0f53 death also sets $15 (gates t$47) but must NOT run pilot
	 * anim -- guest JMP $0F16 for manual tube fly-out only. */
	if(s_dock_land_phase == 0 && s_dock_land_arm != 0 &&
		s_dock_exit_fade == 0 && DAT_0020 == 0) {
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
	case 1: /* zap pause done: guest blank ship then LAB_0e97 */
		DAT_0010 = 0;
		g_ram[0x10] = 0;
		FUN_07bb();
		DAT_0015 = 1;
		g_ram[0x15] = 1;
		DAT_001d = 1;
		DAT_0067 = 0;
		g_ram[0x1d] = 1;
		g_ram[0x67] = 0;
		pl = (ushort)CONCAT11(DAT_0040, DAT_003f);
		if(pl < GOZ_POOL_BASE || pl >= GOZ_POOL_END ||
			g_ram[(ushort)(pl + 2)] != 0x01)
			pl = goz_find_player();
		if(pl != 0) {
			g_ram[(ushort)(pl + 0x1f)] = 1;
			g_ram[(ushort)(pl + 1)] =
				(byte)(g_ram[(ushort)(pl + 1)] | 4);
		}
		/* fall through into land timers */
	case 2: /* score settle done -> LAB_0e97 */
		DAT_0019 = 0xff;
		DAT_001a = 30;
		g_ram[0x19] = DAT_0019;
		g_ram[0x1a] = (byte)DAT_001a;
		s_dock_land_phase = 3;
		break;
	case 3:
		if(DAT_001a != 0)
			break;
		s_dock_land_settle = 5;
		s_dock_land_phase = 4;
		break;
	case 4:
		DAT_0016 = 1;
		DAT_0017 = 40;
		g_ram[0x16] = DAT_0016;
		g_ram[0x17] = (byte)DAT_0017;
		FUN_1cad(9);
		s_dock_land_phase = 5;
		break;
	case 5:
		if(DAT_0017 != 0)
			break;
		s_dock_land_settle = 5;
		s_dock_land_phase = 6;
		break;
	case 6:
		/* Snap pilot onto lower deck (guest LAB_0e97 after elev down). */
		_DAT_00f6 = _DAT_003f;
		DAT_00f6 = DAT_003f;
		DAT_00f7 = (char)DAT_0040;
		g_ram[0xf6] = DAT_00f6;
		g_ram[0xf7] = (byte)DAT_00f7;
		FUN_23b6(0x48);
		_DAT_00f6[9] = 0xe8;
		_DAT_00f6[7] = (byte)(_DAT_00f6[7] + 1);
		DAT_0019 = 1;
		DAT_001a = 45;
		g_ram[0x19] = DAT_0019;
		g_ram[0x1a] = (byte)DAT_001a;
		s_dock_land_settle = 5;
		s_dock_land_phase = 7;
		break;
	case 7:
		DAT_0016 = 0xff;
		DAT_0017 = 0x28;
		g_ram[0x16] = DAT_0016;
		g_ram[0x17] = (byte)DAT_0017;
		FUN_1cad(9);
		s_dock_land_phase = 8;
		break;
	case 8:
		if(DAT_001a != 0)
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
		_DAT_00f6 = _DAT_003f;
		DAT_00f6 = DAT_003f;
		DAT_00f7 = (char)DAT_0040;
		g_ram[0xf6] = DAT_00f6;
		g_ram[0xf7] = (byte)DAT_00f7;
		FUN_23a1();
		FUN_23b6(1);
		_DAT_003f = _DAT_00f6;
		DAT_003f = DAT_00f6;
		DAT_0040 = (byte)DAT_00f7;
		g_ram[0x3f] = DAT_003f;
		g_ram[0x40] = DAT_0040;
		DAT_001c = (char)(DAT_001c + 1);
		g_ram[0x1c] = (byte)DAT_001c;
		FUN_0d6c();
		_DAT_003f[9] = (byte)(_DAT_003f[9] - 3);
		DAT_0067 = 0;
		_DAT_003f[0x1f] = 0;
		DAT_001b = 0;
		DAT_0085 = 0;
		DAT_009a = 0;
		g_ram[0x1b] = 0;
		g_ram[0x85] = 0;
		g_ram[0x9a] = 0;
		s_dock_land_phase = 10;
		break;
	case 10:
		/* Guest $0F30: FUN_0f9d until $85 (auto-fly via $1C).
		 * Leave $15 set — gates t$47 through fade; load_stage clears ZP. */
		if(DAT_0085 == 0)
			break;
		s_dock_land_phase = 0;
		break;
	default:
		s_dock_land_phase = 0;
		break;
	}
}

/*
 * main_loop_frame - ONE gameplay frame. Use from the host SDL loop.
 */
void main_loop_frame(void)
{
	DAT_0008 = DAT_0008 + 1;
	DAT_005a = DAT_005a + -1;
	if(DAT_005a < 0) {
		DAT_005a = 2;
	}
	FUN_1766();
	FUN_190e();
	/*
	 * Zap wait (s_dock_land_phase==1): publish settle as $10 before
	 * listwalk so ai_player_7402 sees the guest countdown ($13..$01).
	 * Guest nested FUN_0f9d keeps $10 live; host main_loop would clear
	 * it when $62!=0 (below) unless phase 1 is exempt.
	 */
	if(s_dock_land_phase == 1 && s_dock_land_settle != 0) {
		DAT_0010 = (char)s_dock_land_settle;
		g_ram[0x10] = s_dock_land_settle;
	}
	update_objects();
	FUN_12cb();
	/* Dock land / $88 first (may clear phase on $85 handoff). */
	goz_host_dock_land_tick();
	/* Fly-out X>=$8C — idle dock only (land tick owns cutscene). */
	if(s_dock_land_phase == 0)
		goz_dock_exit_to_stage();

	/* Guest $052B..$0544 — $13 fade: JSR $0954 / $0DE7 / $07C3.
	 * Portal (t$09): $1B=1, no $AD bit5 → $0DE7 dock stay (upper bay
	 * clamps from $0D79). Ending bit5 → $0DE7 $0F3C then load_stage.
	 * Host cannot nest $0DE7 LAB_0E3F under SDL — portal uses
	 * goz_host_enter_dock_from_portal (upper stay); fly-out via
	 * goz_dock_exit_to_stage when X>=$8C. FUN_0f53 is the $10/lives
	 * tube path only, not portal.
	 */
	if(DAT_0013 != 0) {
		if((byte)DAT_0013 == 0x10)
			FUN_0968(0);
		DAT_0013 = (char)(DAT_0013 - 1);
		if(DAT_0013 == 0) {
			FUN_0954();
			if(DAT_001b != 0 && (DAT_00ad & 0x20) == 0 &&
				(g_ram[0xad] & 0x20) == 0) {
				/*
				 * Portal (t$09): upper-bay dock stay (guest $0DE7), not
				 * FUN_0f53 tube. Fly-out via goz_dock_exit_to_stage.
				 */
				byte dest = DAT_002f;
				goz_host_enter_dock_from_portal();
				if(DAT_0087 == 0 && dest == 0) {
					byte n = goz_next_playable_stage((byte)DAT_0084);
					DAT_0087 = n;
					DAT_0084 = (char)n;
					g_ram[0x87] = n;
					g_ram[0x84] = n;
				}
				DAT_001b = 0;
				DAT_0013 = 0;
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

	/* Guest $0551..$0570 — $10 coda (death arm / script $FF) */
	if(DAT_0010 != 0) {
		/*
		 * Host stays in main_loop while docked; guest is nested in $0F53
		 * wait. Dock stream $FF must not re-enter FUN_0f53 / burn lives /
		 * cascade $87 (seen: 04→06→07→08 with no fly-out).
		 * Zap pause keeps $10 for ai_player (settle owns the countdown).
		 */
		if(DAT_0062 != 0) {
			if(s_dock_land_phase != 1) {
				DAT_0010 = 0;
				DAT_000e = 0;
				g_ram[0x10] = 0;
				g_ram[0x0e] = 0;
			}
		} else {
			DAT_0010 = (char)(DAT_0010 - 1);
			if(DAT_0010 == 0) {
				DAT_0010 = 1; /* guest INC $10 before $0954 */
				FUN_0954();
				DAT_0010 = 0;
				DAT_0082 = (char)(DAT_0082 - 1);
				if(DAT_0082 >= 0) {
					byte stage_clear = (byte)DAT_000e;

					DAT_002f = DAT_0084;
					g_ram[0x2f] = (byte)DAT_002f;
					FUN_0f53();
					/*
					 * Script $FF ($0E!=0): fly-out loads next playable.
					 * Death coda leaves $0E=0 so $87 stays retry stage.
					 */
					if(stage_clear) {
						byte n = goz_next_playable_stage(DAT_0087);
						DAT_0087 = n;
						DAT_0084 = (char)n;
						g_ram[0x87] = n;
						g_ram[0x84] = n;
					}
					DAT_0013 = 0;
				}
			}
		}
	}
}

/* LAB_0501 — keep looping frames until lives < 0 (tools / non-SDL). */
void main_loop_tick(void)
{
	while(DAT_0082 >= 0)
		main_loop_frame();
}

/*
 * boot_and_run - cold boot / hardware bring-up, then enter the game.
 *
 * Guest: FUN_0400 ($0400). Zeros pages, programs Suzy/Mikey, sets IRQ,
 * runs menu/stage setup (FUN_0c4b, load_stage), then main_loop_tick.
 * When lives exhaust, hands off to FUN_0dc2 (title/restart).
 */
// FUN_0400
void boot_and_run(void)

{
	byte bVar1;
	char cVar2;

	bVar1 = 0;
	do {
		g_ram[(ushort)(bVar1)] = 0;
		g_ram[(ushort)(bVar1 + 0x200)] = 0;
		g_ram[(ushort)(bVar1 + 0x300)] = 0;
		bVar1 = bVar1 - 1;
	} while(bVar1 != 0);
	DAT_36a8 = 8;
	DAT_fc92 = 8;
	DAT_36aa = 10;
	DAT_fd8b = 10;
	DAT_36ab = 10;
	DAT_fd8a = 10;
	DAT_fd8c = 4;
	DAT_00de = 0;
	DAT_fff9 = DAT_fff9 | 8;
	IRQ = 0x40af; /* guest IRQ vector -> FUN_40af */
	bVar1 = 0xf;
	do {
		(&DAT_0372)[bVar1] = 6;
		(&DAT_0372)[(byte)(bVar1 - 1)] = 0x12;
		bVar1 = bVar1 - 2;
	} while(-1 < (char)bVar1);
	DAT_40cd = 0;
	FUN_3a58();
	DAT_fc0a = 0x18;
	DAT_fc0b = 0xe0;
	DAT_fc24 = 2;
	DAT_fc25 = 0;
	DAT_fd00 = 0x9e;
	DAT_fd01 = 0x18;
	DAT_fd08 = 0x68;
	DAT_fd09 = 0x9f;
	DAT_fd93 = 0x29;
	DAT_36a9 = 0xc;
	FUN_40ce();
	DAT_fc83 = 0xf3;
	DAT_fc28 = 0x7f;
	DAT_fc29 = 0;
	DAT_fc2a = 0x7f;
	DAT_fc2b = 0;
	DAT_fc90 = 1;
	DAT_fd90 = 0;
	DAT_36b0 = 0x18;
	DAT_36ac = 0x18;
	DAT_36b2 = 0xe0;
	DAT_36ad = 0xe0;
	DAT_36b1 = 0x34;
	DAT_36ae = 0x34;
	DAT_36b3 = 0xc0;
	DAT_36af = 0xc0;
	DAT_36b4 = 0;
	/* Guest: copy 32 bytes from $0320 -> Mikey color regs $FDA0..$FDBF.
	   Dest uses ushort wrap (bVar1 - 0x260). Stub until MMIO/palette exists. */
	// _DAT_0000 = (undefined1 *)800;
	// bVar1 = 0x1f;
	// do {
	// 	g_ram[(ushort)(bVar1 - 0x260)] = _DAT_0000[(ushort)bVar1];
	// 	bVar1 = bVar1 - 1;
	// } while(-1 < (char)bVar1);
	DAT_fc04 = 0;
	DAT_fc05 = 0;
	DAT_fc06 = 0;
	DAT_fc07 = 0;
	DAT_36a9 = DAT_36a9 | 1;
	DAT_fd92 = DAT_36a9;
	do {
		cVar2 = 3;
		do {
			g_ram[(ushort)(byte)(cVar2 + 0x7c)] = 0;
			cVar2 = cVar2 + -1;
		} while(-1 < cVar2);
	} while(DAT_007c == 11);
	FUN_0765();
	FUN_0c4b();
	load_stage();
	/* LAB_0501 - extracted */
	main_loop_tick();
	FUN_0dc2();
	return;
}



// WARNING: Removing unreachable block (RAM,0x05f0)
// WARNING: Removing unreachable block (RAM,0x05f7)
// WARNING: Removing unreachable block (RAM,0x05fe)
// WARNING: Removing unreachable block (RAM,0x0608)
// WARNING: Removing unreachable block (RAM,0x0610)
// WARNING: Removing unreachable block (RAM,0x0612)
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
 *   - Flip buffer state ($36AC/$36AD/$36B4)
 *   - If $9C!=0: copy 32B $0320 -> $FDA0 (LDA ($00),Y / STA $FDA0,Y @$0608),
 *     then STZ $9C. Ghidra dropped this as "unreachable" -- it is live.
 * Soft Suzy / ship colors depend on that push; FUN_0b7f sets $9C after lerp.
 */
// FUN_0576
void suzy_wait_blit(void)

{
	byte y;

	/* Phase 0: no Suzy hardware - do not spin on DAT_fc92. */
	DAT_fc92 = (byte)(DAT_fc92 & (byte)~1);

	/* Guest $05FA..$0610 -- push working palette bank to Mikey. */
	if(DAT_009c != 0) {
		byte eye_g = g_ram[0xfda7];
		byte eye_br = g_ram[0xfdb7];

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
		DAT_009c = 0;
		g_ram[0x9c] = 0;
	}
}



/*
 * poll_input - joypad / option-button handling for the frame.
 *
 * Guest: FUN_0619 ($0619). Reads Suzy $FCB0/$FCB1 (DAT_fcb0/fcb1).
 * $FCB0 bits: UP=$80 DOWN=$40 LEFT=$20 RIGHT=$10 A=$01 B=$02
 * (OPT1=$08 OPT2=$04). Dpad drives type$01 GoObj x/y; A/B are fire, not
 * motion. Edge-detects option via FUN_0715; may call FUN_0699 (pause /
 * option UI). Some paths inlined JMP LAB_0501 (now main_loop_tick).
 * Menus / option semantics still TBD - position mapping is enough for now.
 */
// FUN_0619
void poll_input(void)

{
	undefined1 uVar1;
	undefined1 uVar2;
	undefined1 uVar3;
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
		DAT_1576 = 0x20;
		DAT_1577 = 7;
		DAT_0729 = DAT_00c8 + 0x26;
		DAT_072a = DAT_00c9 + (0xd9 < DAT_00c8);
		in_stack_00000000 = DAT_fdac;
		DAT_fdac = 0xff;
		DAT_fdbc = 0xff;
		DAT_fda8 = 0;
		DAT_fdb8 = 0;
		do {
			DAT_00f5 = 1;
			suzy_wait_blit();
			/* BCS LAB_067e - restore saved regs and exit */
			if(FUN_0699() != 0) {
				DAT_000d = 0;
				DAT_00f5 = 0;
				DAT_1576 = 0;
				DAT_1577 = 0;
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
		DAT_1576 = 0;
		DAT_1577 = 0;
		DAT_000d = 0;
		DAT_00f5 = 0;
		return;
	}
	if((DAT_fcb1 & 1) != 0) {
		if((DAT_fcb0 & 4) == 0) {
			if((DAT_fcb0 & 8) != 0) {
				FUN_0926();
				do {
					suzy_wait_blit();
				} while((DAT_fcb0 & 8) != 0);
				while(DAT_007c == 11) {
					cVar5 = 3;
					do {
						g_ram[(ushort)(byte)(cVar5 + 0x7c)] = 0;
						cVar5 = cVar5 + -1;
					} while(-1 < cVar5);
				}
				FUN_0765();
				FUN_0c4b();
				load_stage();
				/* LAB_0501 - extracted */
				main_loop_tick();
				FUN_0dc2();
				return;
			}
			return;
		}
LAB_06a7:
		DAT_36a9 = DAT_36a9 ^ 2;
		DAT_36a8 = DAT_36a8 ^ 8;
		DAT_fc92 = DAT_36a8;
		do {
			suzy_wait_blit();
		} while((DAT_fcb0 & 4) != 0);
		return;
	}
	bVar4 = FUN_06ff();
	if((bVar4 & 4) != 0) {
		cVar5 = 4;
		do {
			in_stack_00000000 = cVar5;
			suzy_wait_blit();
			cVar5 = in_stack_00000000 + -1;
		} while(-1 < cVar5);
		if((DAT_fcb1 & 1) != 0) goto LAB_06a7;
		DAT_00de = DAT_00de ^ 0x80;
	}
	return;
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
			DAT_00de = DAT_00de ^ 0x80;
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
		while(DAT_007c == 11) {
			cVar2 = 3;
			do {
				g_ram[(ushort)(byte)(cVar2 + 0x7c)] = 0;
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
	DAT_36a9 = DAT_36a9 ^ 2;
	DAT_36a8 = DAT_36a8 ^ 8;
	DAT_fc92 = DAT_36a8;
	do {
		suzy_wait_blit();
	} while((DAT_fcb0 & 4) != 0);
	return 1; /* SEC */
}



byte FUN_06ff(void)

{
	byte bVar1;

	bVar1 = DAT_fcb0 ^ DAT_0069;
	DAT_0069 = DAT_fcb0;
	return bVar1 & DAT_fcb0;
}



byte FUN_0715(void)

{
	byte bVar1;

	bVar1 = DAT_fcb1 ^ DAT_00e1;
	DAT_00e1 = DAT_fcb1;
	return bVar1 & DAT_fcb1;
}



undefined1 FUN_0765(void)

{
	char cVar1;
	byte bVar2;
	char cStack0000;

	DAT_004e = 0xc4;
	DAT_004f = 99;
	cVar1 = 15;
	do {
		cStack0000 = cVar1;
		/* A holds loop counter (PHA'd but A unchanged) - arg to FUN_1a45 */
		FUN_1a45(cVar1);
		cVar1 = cStack0000 + -1;
	} while(cVar1 != 0);
	DAT_0050 = DAT_004e;
	DAT_0051 = DAT_004f;
	DAT_0080 = 4;
	DAT_002f = 4;
	DAT_0084 = 4;
	DAT_0007 = 0;
	DAT_00f5 = 0;
	bVar2 = 3;
	do {
		g_ram[(ushort)(bVar2 - 0x3e4)] = 0;
		g_ram[(ushort)(byte)(bVar2 + 0x32)] = 0;
		bVar2 = bVar2 - 1;
	} while(-1 < (char)bVar2);
	DAT_1576 = 0;
	DAT_1577 = 0;
	DAT_0063 = 0;
	DAT_0062 = 0;
	DAT_0067 = 0;
	DAT_00e5 = 0;
	DAT_006f = 0;
	DAT_00df = 0;
	DAT_00af = 1;
	DAT_00b0 = 0;
	DAT_00ad = 2;
	FUN_07bb();
	DAT_0082 = 4;
	return 0xff;
}



void FUN_07bb(void)

{
	char cVar1;

	cVar1 = 3;
	do {
		g_ram[(ushort)(byte)(cVar1 + 0x70)] = 0;
		cVar1 = cVar1 + -1;
	} while(-1 < cVar1);
	return;
}



// WARNING: Globals starting with '_' overlap smaller symbols at the same address

/*
 * load_stage - reset world state and spawn/load the current stage.
 *
 * Guest: FUN_07c3 ($07c3). Clears audio channels, zeros a ZP range, inits
 * object pool (FUN_33d8), runs Suzy math setup (FUN_4161), and spawns
 * objects via FUN_3420. DAT_002f selects stage/mode.
 */
// FUN_07c3
void load_stage(void)

{
	char cVar1;
	bool bVar2;

	FUN_3b16();
	FUN_36c6();
	FUN_0926();
	DAT_00b3 = 0xff;
	DAT_00b4 = 0xff;
	DAT_0068 = 0xff;
	DAT_00b9 = 0xff;
	DAT_0093 = 0x14;
	cVar1 = 38;
	do {
		g_ram[(ushort)(byte)(cVar1 + 6)] = 0;
		cVar1 = cVar1 + -1;
	} while(-1 < cVar1);
	/*
	 * Guest STZ $06..$2C is one ZP image. Host keeps C shadows for several
	 * of those bytes — must clear them too or sync_to_ram restores stale
	 * values after this fill (seen: $0A=7 from t$96 parks FUN_1766 forever
	 * via bit0, so stage $05 script never spawns ending objects).
	 */
	DAT_0008 = 0;
	DAT_000a = 0;
	DAT_000b = 0;
	DAT_000e = 0;
	DAT_0010 = 0;
	DAT_0011 = 0;
	DAT_0012 = 0;
	DAT_0013 = 0;
	DAT_0014 = 0;
	/* Guest STZ $06..$2C includes $15 (land/elevator arm). C shadow was
	 * omitted -- dock left DAT_0015=1 and sync_to_ram restored it after
	 * load (ZORT dump $15=1 vs Gear 0). */
	DAT_0015 = 0;
	DAT_0016 = 0;
	DAT_0017 = 0;
	DAT_0019 = 0;
	DAT_001a = 0;
	DAT_001b = 0;
	DAT_001c = 0;
	DAT_001d = 0; /* portal/ending $0A=7 one-shot; stale skips scroll park */
	DAT_001e = 0;
	DAT_001f = 0;
	DAT_0020 = 0;
	DAT_0021 = 0;
	DAT_0022 = 0;
	DAT_0023 = 0;
	DAT_0028 = 0;
	DAT_0029 = 0;
	g_ram[0x08] = 0;
	g_ram[0x0a] = 0;
	g_ram[0x0b] = 0;
	g_ram[0x0e] = 0;
	g_ram[0x10] = 0;
	g_ram[0x13] = 0;
	g_ram[0x14] = 0;
	g_ram[0x15] = 0;
	g_ram[0x1b] = 0;
	g_ram[0x1d] = 0;
	DAT_00e6 = 1;
	DAT_00e7 = 1;
	DAT_0043 = 1;
	/* Channel-4 script timer. cart_script_vm reads/writes g_ram[$8E+ch] only
	 * (never DAT_0092). Arm g_ram[$92]=1 so the next FUN_1766 runs FD and
	 * fills $0340; do not put $92 in goz_sync_* or a stale C copy re-fires
	 * the script every frame (random stage skips). */
	DAT_0092 = 1;
	g_ram[0x92] = 1;
	DAT_00ec = 1;
	DAT_036c = 1;
	DAT_0371 = 1;
	DAT_00ae = 0xf0;
	DAT_00be = 0;
	DAT_0011 = 0;
	DAT_0012 = 0;
	DAT_006b = 200;
	DAT_0064 = 4;
	DAT_009a = 0;
	FUN_33d8();
	DAT_004e = DAT_0050;
	DAT_004f = DAT_0051;
	g_ram[0x4e] = DAT_004e;
	g_ram[0x4f] = (byte)DAT_004f;
	/* Guest: CLC ADC #$9F == byte ($2F-$61). FUN_42c9 -> $4161. */
	{
		byte x_42c9 = FUN_42c9((byte)(DAT_002f - 0x61));
		FUN_4161(DAT_4312, x_42c9, DAT_4313);
	}
	/* STX/STY $30/$31 = script start (= $4E before fill) */
	DAT_0030 = CONCAT11(DAT_004f, DAT_004e);
	g_ram[0x30] = (byte)DAT_0030;
	g_ram[0x31] = (byte)(DAT_0030 >> 8);
	/* A=1, X/Y = dest; fill stage stream */
	FUN_41d3(1, DAT_004e, DAT_004f);
	/*
	 * Guest after $41D3: STX $4E / STY $4F (end ptr from $41FE $00/$01).
	 * Without this, $1A4C type fills restart at the script base and smash
	 * unread stream bytes ($30 still inside the payload).
	 */
	DAT_004e = (byte)DAT_0000;
	DAT_004f = (byte)DAT_0001;
	g_ram[0x4e] = DAT_004e;
	g_ram[0x4f] = (byte)DAT_004f;
	/*
	 * Clear type-table HI for slots $9D..$10 (keep $00..$0F boot templates).
	 * Guest: $15B5($9D); LDY#1; LDX#$9D; STA ($4C),Y; $4C-=2; DEX; CPX#$0F.
	 */
	FUN_15b5(0x9d);
	{
		byte x_clr = 0x9d;
		ushort slot;

		do {
			slot = (ushort)CONCAT11(DAT_004d, DAT_004c);
			g_ram[(ushort)(slot + 1)] = 0;
			{
				byte old_lo = DAT_004c;
				DAT_004c = (byte)(DAT_004c - 2);
				if(old_lo < 2)
					DAT_004d = (char)((byte)DAT_004d - 1);
			}
			_DAT_004c = GUEST_PTR(CONCAT11(DAT_004d, DAT_004c));
			g_ram[0x4c] = DAT_004c;
			g_ram[0x4d] = (byte)DAT_004d;
			x_clr--;
		} while(x_clr != 0x0f);
	}
	DAT_0006 = FUN_19a5();
	DAT_0098 = FUN_19a5();
	DAT_0099 = FUN_19a5();
	/* Guest keeps $98/$99 in ZP for the whole stage; host must mirror or
	 * dumps show 0 and any ZP reader sees a miss. */
	g_ram[0x98] = DAT_0098;
	g_ram[0x99] = (byte)DAT_0099;
	while(true) {
		cVar1 = FUN_19a5();
		if(cVar1 == -1) break;
		/* A = stream byte from FUN_19a5 */
		FUN_1a4c(cVar1);
	}
	DAT_003d = 0x4450;
	g_ram[0x3d] = 0x50;
	g_ram[0x3e] = 0x44;
	/*
	 * Guest: LDY#3 / LDA#$F2 / STA ($3D),Y / INY / LDA#$14 / STA ($3D),Y
	 * then LDA $3D/$3E / STA $1509/$150A (score back -> head).
	 * Host used orphan DAT_4453/4454/1509/150a -- never touched g_ram, so
	 * head.next stayed garbage (TAIL=A900) and FUN_191c often could not
	 * advance $3D off head (few t$10). Fixed to write g_ram.
	 */
	g_ram[0x4453] = 0xf2;
	g_ram[0x4454] = 0x14;
	g_ram[0x1509] = 0x50;
	g_ram[0x150a] = 0x44;
	DAT_4453 = 0xf2;
	DAT_4454 = 0x14;
	DAT_1509 = 0x50;
	DAT_150a = 0x44;
	FUN_3420(6);
	DAT_0054 = CONCAT11(DAT_00f7, DAT_00f6);
	FUN_3420(2);
	DAT_0052 = CONCAT11(DAT_00f7, DAT_00f6);
	FUN_3420(1);
	/* copy $00F6/$00F7 -> $003F/$0040 */
	DAT_003f = DAT_00f6;
	DAT_0040 = DAT_00f7;
	_DAT_00f6 = &g_ram[(ushort)CONCAT11(DAT_00f7, DAT_00f6)];
	_DAT_003f = _DAT_00f6;
	FUN_3420(3);
	DAT_0058 = CONCAT11(DAT_00f7, DAT_00f6); /* t$03 rear kill volume */
	cVar1 = 3;
	do {
		if(g_ram[(ushort)(byte)(cVar1 + 0x70)] != 0) {
			FUN_3420(cVar1 + 12);
			_DAT_00f6 = &g_ram[(ushort)CONCAT11(DAT_00f7, DAT_00f6)];
			_DAT_00f6[0x1f] = 1;
		}
		cVar1 = cVar1 + -1;
	} while(-1 < cVar1);
	FUN_3420(4);
	DAT_0056 = CONCAT11(DAT_00f7, DAT_00f6);
	FUN_1265();
	DAT_00c8 = 0x9d;
	DAT_00c9 = 0;
	/*
	 * Guest $08E0: LDA $98 / BEQ; CLC ADC #$9D / STA ($3F),Y / INY;
	 * LDA#0 ADC#0 / STA ($3F),Y. Host used g_ram[(ushort)(_DAT_003f+9)]
	 * which truncates the host pointer -- lo never hit the ship, hi did
	 * (carry). Defaults Y=$00A2 + hi=1 -> $01A2; camera @$2E7A then
	 * clamps Ylo to $5D -> $015D (into ZORT t$6A). Gear stays $013D
	 * ($98=$A0 + $9D). Write via object pointer / guest addr.
	 */
	if(DAT_0098 != 0) {
		bVar2 = 0x62 < DAT_0098;
		_DAT_003f[9] = (byte)(DAT_0098 + 0x9d);
		_DAT_003f[10] = (byte)bVar2;
	}
	if(DAT_0099 != 0) {
		/* X = DAT_0099 */
		FUN_0906(DAT_0099);
	}
	FUN_0906(4);
	suzy_wait_blit();
	FUN_0968(DAT_0006);
	return;
}



void FUN_0906(char param_1)

{
	char cStack0000;

	DAT_009a = DAT_009a + 1;
	do {
		DAT_0008 = DAT_0008 + 1;
		cStack0000 = param_1;
		FUN_1766();
		update_objects();
		FUN_190e();
		FUN_12cb();
		FUN_0b7f();
		FUN_2203();
		DAT_0010 = 0;
		param_1 = cStack0000 + -1;
	} while(param_1 != 0);
	DAT_009a = 0;
	return;
}



/*
 * FUN_0926 - clear HUD color banks and push palette to Mikey.
 * Guest $0926. Zeros $300..$31F and $320..$33F, TRB #$20 @$36B4, then spins
 * until ($36B4 & $20) is set again (display/Suzy handoff). Ghidra turned that
 * wait into `while(true)` and dropped the $0320->$FDA0 copy. PC: skip the
 * hardware wait (same pattern as suzy_wait_blit), keep the copy + $9C=1.
 */
// FUN_0926
void FUN_0926(void)

{
	byte bVar1;

	bVar1 = 0x1f;
	do {
		g_ram[(ushort)(bVar1 + 0x300)] = 0;
		g_ram[(ushort)(bVar1 + 0x320)] = 0;
		bVar1 = bVar1 - 1;
	} while(-1 < (char)bVar1);

	DAT_36b4 = (byte)(DAT_36b4 & (byte)~0x20);
	/* Guest: do { LDA $36B4; AND #$20; BEQ } while bit5 clear. No flip IRQ. */

	bVar1 = 0x1f;
	do {
		g_ram[(ushort)(0xfda0 + bVar1)] = g_ram[(ushort)(0x320 + bVar1)];
		bVar1 = bVar1 - 1;
	} while(-1 < (char)bVar1);
	DAT_009c = 1;
}



/*
 * FUN_0954 - guest $0954. Fade / settle colors to template 0 (black @$099F).
 * Sets $07=0, $20=1, FUN_0968(0), then FUN_0f9d until $9B==0 (nibble lerp
 * done via $0B7F + $0576 push). Host dock-exit unrolls across frames
 * (goz_dock_exit_to_stage) so SDL can Present the fade; nested callers
 * (portal $13 / $10 coda) still use this blocking form.
 */
// FUN_0954
void FUN_0954(void)

{
	DAT_0007 = 0;
	DAT_0020 = 1;
	FUN_0968(0);
	do {
		FUN_0f9d();
	} while(DAT_009b != 0);
	DAT_0020 = 0;
	return;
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
// FUN_0968
void FUN_0968(char param_1)

{
	byte bVar1;
	byte idx;
	ushort ptr;

	idx = (byte)(param_1 << 1);
	ptr = (ushort)(g_ram[(ushort)(0x0981 + idx)] |
		(g_ram[(ushort)(0x0982 + idx)] << 8));
	DAT_0046 = (byte)ptr;
	DAT_0047 = (byte)(ptr >> 8);
	_DAT_0046 = GUEST_PTR(ptr);
	bVar1 = 0x1f;
	DAT_009b = 0x1f;
	g_ram[0x9b] = 0x1f;
	do {
		g_ram[(ushort)(0x300 + bVar1)] = g_ram[(ushort)(ptr + bVar1)];
		bVar1 = bVar1 - 1;
	} while(-1 < (char)bVar1);
	return;
}



/*
 * FUN_0b7f - guest $0B7F. Nibble-lerp $0320/$0330 toward $0300/$0310.
 * If $07 < 0, only run when ($08 & 7) == 0 (throttle). When $9B busy:
 * one step via FUN_0BDB, set $9C so suzy_wait_blit pushes to $FDA0.
 */
// FUN_0b7f
void FUN_0b7f(void)

{
	undefined1 uVar1;
	char cVar2;
	byte bVar3;

	/* Guest: BPL skip; BMI path: AND $08/#$07 / BEQ continue / RTS. */
	if((char)DAT_0007 < 0 && (DAT_0008 & 7) != 0) {
		return;
	}
	if(DAT_009b != 0) {
		DAT_009b = 0;
		g_ram[0x9b] = 0;
		bVar3 = 0xf;
		do {
			DAT_0046 = g_ram[(ushort)(0x300 + bVar3)] & 0xf;
			/* A = $320,X; Y = 1 (reload $9B if stepped) */
			uVar1 = FUN_0bdb(g_ram[(ushort)(0x320 + bVar3)], 1);
			g_ram[(ushort)(0x320 + bVar3)] = uVar1;
			DAT_0046 = g_ram[(ushort)(0x310 + bVar3)] & 0xf;
			DAT_0047 = FUN_0bdb(g_ram[(ushort)(0x330 + bVar3)], 1);
			DAT_0046 = g_ram[(ushort)(0x310 + bVar3)] >> 4;
			cVar2 = FUN_0bdb(g_ram[(ushort)(0x330 + bVar3)] >> 4, 1);
			g_ram[(ushort)(0x330 + bVar3)] =
				(byte)((cVar2 << 4) | DAT_0047);
			bVar3 = bVar3 - 1;
		} while(-1 < (char)bVar3);
		DAT_009c = 1;
		g_ram[0x9c] = 1;
		g_ram[0x9b] = (byte)DAT_009b;
	}
	return;
}



byte FUN_0bdb(byte param_1, undefined1 param_2)

{
	param_1 = param_1 & 0xf;
	if(param_1 != DAT_0046) {
		if(param_1 < DAT_0046) {
			DAT_009b = param_2;
			return param_1 + 1 & 0xf;
		}
		param_1 = param_1 - 1;
		DAT_009b = param_2;
	}
	return param_1;
}



// WARNING: Globals starting with '_' overlap smaller symbols at the same address

/*
 * Host attract / cold boot (SDL-safe).
 *
 * Guest $0400: hw init -> FUN_0765 -> FUN_0c4b (menu) -> load_stage -> play.
 * Guest game-over: FUN_0dc2 title ($2F=2, timed) -> FUN_0765 -> FUN_0c4b.
 * Nested FUN_0fae/FUN_0f9d/FUN_1064 soft-lock under SDL -- phases below.
 * Dump load leaves attract OFF (jump into mid-run state).
 */

int goz_attract_active(void)
{
	return s_attract_phase != GOZ_ATTRACT_OFF;
}

static void goz_host_attract_enter_menu(void)
{
	DAT_0083 = 1;
	DAT_00ad = 2;
	g_ram[0x83] = 1;
	g_ram[0xad] = 2;
	DAT_002f = 3;
	g_ram[0x2f] = 3;
	load_stage();
	DAT_0063 = (byte)(DAT_0063 + 1);
	g_ram[0x63] = DAT_0063;
	DAT_002f = 4;
	g_ram[0x2f] = 4;
	FUN_2326();
	DAT_0074 = 0xb;
	DAT_0075 = 0xb;
	DAT_0076 = 0xb;
	DAT_0077 = 0xb;
	g_ram[0x74] = 0xb;
	g_ram[0x75] = 0xb;
	g_ram[0x76] = 0xb;
	g_ram[0x77] = 0xb;
	s_attract_phase = GOZ_ATTRACT_MENU;
	s_attract_timer = 0;
}

static void goz_host_attract_enter_title(void)
{
	goz_host_clear_dock_fsms();
	FUN_07bb();
	DAT_002f = 2;
	g_ram[0x2f] = 2;
	DAT_00e5 = (char)(DAT_00e5 + 1);
	g_ram[0xe5] = (byte)DAT_00e5;
	load_stage();
	FUN_2326();
	/* Guest: 256*3 FUN_0f9d then menu. PC: that timer OR any button. */
	s_attract_timer = 0; /* counts frames; 0xFF*3 guest ~= 768 */
	s_attract_phase = GOZ_ATTRACT_TITLE;
}

/*
 * LAB_0cde dock join -- split across attract phases so elev/pilot/fly-out
 * animate. SETUP elev $17; ELEV; pilot $1A; BOARD (FUN_0f92); FLY wait $85;
 * FADE via goz_dock_exit (SFX $0B + black). Skip from portal/brain here.
 */
static void goz_host_0c4b_dock_setup(byte saved_2f, byte ab_is_b)
{
	DAT_0063 = ab_is_b ? 1 : 0;
	g_ram[0x63] = DAT_0063;
	DAT_008c = 1;
	g_ram[0x8c] = 1;
	DAT_002f = saved_2f;
	g_ram[0x2f] = saved_2f;
	FUN_0d79();
	FUN_2ff4();
	FUN_23ba(0x46);
	g_ram[(ushort)(GUEST_ADDR(_DAT_00f6) + 9)] = 0xfc;
	g_ram[(ushort)(GUEST_ADDR(_DAT_003f) + 9)] = 0xc0;
	g_ram[(ushort)(GUEST_ADDR(_DAT_003f) + 7)] = 0x41;
	g_ram[(ushort)(GUEST_ADDR(_DAT_003f) + 0x1f)] = 1;
	DAT_0015 = 1;
	DAT_001b = 1;
	g_ram[0x15] = 1;
	g_ram[0x1b] = 1;
	g_ram[(ushort)(GUEST_ADDR(_DAT_003f) + 5)] = 0x4d;
	g_ram[(ushort)(GUEST_ADDR(_DAT_003f) + 6)] = 0x29;
	FUN_1cad(9);
	DAT_0017 = (char)g_ram[(ushort)(DAT_0063 + 0xd66)];
	DAT_0016 = 0xff;
	g_ram[0x17] = (byte)DAT_0017;
	g_ram[0x16] = 0xff;
}

static void goz_host_0c4b_dock_arm_pilot(void)
{
	/* Elev done -- kill SFX $09 voice (guest t$46 FUN_371f($F7)). */
	FUN_371f(0xf7);
	FUN_2ff4();
	FUN_23ba(0x48);
	g_ram[(ushort)(GUEST_ADDR(_DAT_00f6) + 7)] = 0x27;
	g_ram[(ushort)(GUEST_ADDR(_DAT_00f6) + 9)] =
		g_ram[(ushort)(DAT_0063 + 0xd68)];
	DAT_001a = (char)g_ram[(ushort)(DAT_0063 + 0xd6a)];
	DAT_0019 = 1;
	g_ram[0x1a] = (byte)DAT_001a;
	g_ram[0x19] = 1;
}

/*
 * Guest after pilot wait: board ship / INC $1C / tube clamps, then
 * FUN_0f9d until $85 (fly-out). Do NOT force $85 -- that skipped the
 * bay exit (old goz_host_finish_dock_exit_wait soft-lock workaround).
 */
static void goz_host_0c4b_dock_arm_flyout(void)
{
	if(DAT_0063 == 0) {
		DAT_009a = 0;
		g_ram[0x9a] = 0;
		_DAT_00f6 = _DAT_003f;
		DAT_00f6 = DAT_003f;
		DAT_00f7 = (char)DAT_0040;
		g_ram[0xf6] = DAT_00f6;
		g_ram[0xf7] = (byte)DAT_00f7;
		FUN_23a1();
		FUN_23b6(1);
		_DAT_003f = _DAT_00f6;
		DAT_003f = DAT_00f6;
		DAT_0040 = (byte)DAT_00f7;
		g_ram[0x3f] = DAT_003f;
		g_ram[0x40] = DAT_0040;
		DAT_001c = (char)(DAT_001c + 1);
		g_ram[0x1c] = (byte)DAT_001c;
		FUN_0d6c();
	} else {
		DAT_001c = (char)(DAT_001c + 1);
		g_ram[0x1c] = (byte)DAT_001c;
	}
	g_ram[(ushort)(GUEST_ADDR(_DAT_003f) + 9)] =
		(byte)(g_ram[(ushort)(GUEST_ADDR(_DAT_003f) + 9)] - 3);
	DAT_0067 = 0;
	g_ram[0x67] = 0;
	g_ram[(ushort)(GUEST_ADDR(_DAT_003f) + 0x1f)] = 0;
	DAT_001b = 0;
	DAT_0085 = 0;
	DAT_009a = 0;
	g_ram[0x1b] = 0;
	g_ram[0x85] = 0;
	g_ram[0x9a] = 0;
	/* Keep dock mode so goz_dock_exit_to_stage sees X>=$8C. */
	DAT_0062 = 1;
	g_ram[0x62] = 1;
	s_dock_exit_fade = 0;
	s_dock_exit_settle = 0;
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
		DAT_0086 = (char)(DAT_0086 - 1);
		if(DAT_0086 < 0)
			DAT_0086 = 0;
		g_ram[0x86] = (byte)DAT_0086;
		return 0;
	}
	if((edge & 0x10) == 0) {
		FUN_1058();
		if(DAT_0086 != 3)
			DAT_0086 = (char)(DAT_0086 + 1);
		g_ram[0x86] = (byte)DAT_0086;
		return 0;
	}
	if((edge & 0x40) == 0) {
		FUN_1cad(4);
		cVar1 = (char)(g_ram[(ushort)(byte)(DAT_0086 + 0x74)] + 1);
		if(cVar1 == 11)
			cVar1 = 0;
		g_ram[(ushort)(byte)(DAT_0086 + 0x74)] = (byte)cVar1;
		return 0;
	}
	if((edge & 0x80) == 0) {
		FUN_1cad(4);
		cVar1 = (char)(g_ram[(ushort)(byte)(DAT_0086 + 0x74)] - 1);
		if(cVar1 < 0)
			cVar1 = 10;
		g_ram[(ushort)(byte)(DAT_0086 + 0x74)] = (byte)cVar1;
		return 0;
	}
	if((DAT_fcb0 & 0xc0) == 0)
		DAT_005d = 10;
	if(DAT_005d == 0) {
		if((DAT_fcb0 & 0x80) != 0) {
			FUN_1cad(4);
			cVar1 = (char)(g_ram[(ushort)(byte)(DAT_0086 + 0x74)] - 1);
			if(cVar1 < 0)
				cVar1 = 10;
			g_ram[(ushort)(byte)(DAT_0086 + 0x74)] = (byte)cVar1;
			return 0;
		}
		if((DAT_fcb0 & 0x40) != 0) {
			FUN_1cad(4);
			cVar1 = (char)(g_ram[(ushort)(byte)(DAT_0086 + 0x74)] + 1);
			if(cVar1 == 11)
				cVar1 = 0;
			g_ram[(ushort)(byte)(DAT_0086 + 0x74)] = (byte)cVar1;
			return 0;
		}
	} else {
		DAT_005d = (char)(DAT_005d - 1);
	}
	if((DAT_fcb0 & 3) == 0)
		return 0;
	/* A/B: trial passwords 58..1 (guest FUN_1064). */
	trial = 58;
	do {
		FUN_103c(trial);
		cVar1 = 3;
		while(g_ram[(ushort)(byte)(cVar1 + 0x74)] ==
			g_ram[(ushort)(byte)(cVar1 + 0x78)]) {
			cVar1 = (char)(cVar1 - 1);
			if(cVar1 < 0) {
				DAT_002f = (byte)trial;
				DAT_0087 = (byte)trial;
				DAT_0084 = trial;
				DAT_0080 = (byte)trial;
				g_ram[0x2f] = DAT_002f;
				g_ram[0x87] = DAT_0087;
				g_ram[0x84] = (byte)DAT_0084;
				g_ram[0x80] = DAT_0080;
				cVar1 = 3;
				do {
					g_ram[(ushort)(byte)(cVar1 + 0x7c)] =
						g_ram[(ushort)(byte)(cVar1 + 0x74)];
					cVar1 = (char)(cVar1 - 1);
				} while(cVar1 >= 0);
				DAT_00af = 0;
				g_ram[0xaf] = 0;
				return 1; /* HIT -> menu */
			}
		}
		trial = (char)(trial - 1);
	} while(trial != 0);
	FUN_1cad(5);
	cVar1 = 3;
	do {
		g_ram[(ushort)(byte)(cVar1 + 0x74)] = 0xb;
		cVar1 = (char)(cVar1 - 1);
	} while(cVar1 >= 0);
	DAT_0074 = 0xb;
	DAT_0075 = 0xb;
	DAT_0076 = 0xb;
	DAT_0077 = 0xb;
	/* Guest: wait A/B release then FUN_0765 + FUN_0c4b (menu reset). */
	return 2;
}

static void goz_host_password_enter(void)
{
	char cVar1;

	DAT_0029 = (byte)(DAT_0029 + 1);
	g_ram[0x29] = DAT_0029;
	DAT_005d = 0;
	g_ram[0x5d] = 0;
	cVar1 = 3;
	do {
		g_ram[(ushort)(byte)(cVar1 + 0x74)] =
			g_ram[(ushort)(byte)(cVar1 + 0x7c)];
		cVar1 = (char)(cVar1 - 1);
	} while(cVar1 >= 0);
	cVar1 = (char)FUN_1cad(3);
	DAT_0081 = (byte)(cVar1 - 1);
	g_ram[0x81] = DAT_0081;
	DAT_0086 = 3;
	g_ram[0x86] = 3;
	s_attract_phase = GOZ_ATTRACT_PASSWORD;
}

static void goz_host_attract_tick(void)
{
	byte ab;

	switch(s_attract_phase) {
	case GOZ_ATTRACT_TITLE:
		FUN_0f9d();
		if(s_attract_timer < 0xff)
			s_attract_timer = (byte)(s_attract_timer + 1);
		/* Guest ~768 FUN_0f9d (256*3); we count frames (~256) OR button. */
		if(DAT_fcb0 != 0 || s_attract_timer >= 0xff) {
			FUN_0765();
			goz_host_attract_enter_menu();
		}
		break;

	case GOZ_ATTRACT_MENU:
		FUN_0fae();
		if((DAT_fcb0 & 8) != 0) {
			s_attract_timer = 5;
			s_attract_phase = GOZ_ATTRACT_PW_DELAY;
			break;
		}
		ab = (byte)(DAT_fcb0 & 3);
		if(ab != 0) {
			FUN_1cad(4);
			s_attract_saved_2f = DAT_002f;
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
		if(DAT_007c == 11 || g_ram[0x7c] == 0xb) {
			ab = 3;
			do {
				g_ram[(ushort)(byte)(ab + 0x7c)] = 0;
				ab = (byte)(ab - 1);
			} while((char)ab >= 0);
			DAT_007c = 0;
		}
		FUN_0765();
		goz_host_attract_enter_menu();
		break;

	case GOZ_ATTRACT_JOY_REL:
		FUN_0fae();
		if(DAT_fcb0 != 0)
			break;
		DAT_0063 = (s_attract_ab == 2) ? 1 : 0;
		g_ram[0x63] = DAT_0063;
		DAT_002f = 1;
		g_ram[0x2f] = 1;
		load_stage();
		s_attract_timer = 78; /* guest cVar3=77 downto -1 */
		s_attract_phase = GOZ_ATTRACT_PORTAL;
		break;

	case GOZ_ATTRACT_PORTAL:
		FUN_0f9d();
		/* Portal or brain: any button -> dock cutscene (LAB_0cde). */
		if(DAT_fcb0 != 0) {
			s_attract_phase = GOZ_ATTRACT_DOCK_SETUP;
			break;
		}
		if(s_attract_timer != 0) {
			s_attract_timer = (byte)(s_attract_timer - 1);
			break;
		}
		/* Guest FUN_0954 nests until $9B==0 -- kick black template only. */
		DAT_0007 = 0;
		DAT_0020 = 1;
		FUN_0968(0);
		DAT_009b = 0;
		DAT_0020 = 0;
		g_ram[0x07] = 0;
		g_ram[0x20] = 0;
		g_ram[0x9b] = 0;
		DAT_002f = 0x38;
		g_ram[0x2f] = 0x38;
		load_stage();
		s_attract_timer = 150; /* guest ~$96 */
		s_attract_phase = GOZ_ATTRACT_BRAIN;
		break;

	case GOZ_ATTRACT_BRAIN:
		FUN_0f9d();
		if(DAT_fcb0 != 0) {
			s_attract_phase = GOZ_ATTRACT_DOCK_SETUP;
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
			DAT_0007 = 0;
			DAT_0020 = 1;
			g_ram[0x07] = 0;
			g_ram[0x20] = 1;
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
			DAT_0020 = 0;
			g_ram[0x20] = 0;
			s_attract_phase = GOZ_ATTRACT_DOCK_SETUP;
			break;
		}
		FUN_0b7f();
		DAT_0008 = (byte)(DAT_0008 + 1);
		g_ram[0x08] = DAT_0008;
		update_objects();
		FUN_12cb();
		suzy_wait_blit();
		poll_input();
		if(DAT_009b == 0) {
			DAT_0020 = 0;
			g_ram[0x20] = 0;
			s_attract_phase = GOZ_ATTRACT_DOCK_SETUP;
		}
		break;

	case GOZ_ATTRACT_DOCK_SETUP:
		/* Cancel brain laugh if still ringing (portal/brain/fade skip). */
		goz_pcm_stop();
		goz_host_0c4b_dock_setup(s_attract_saved_2f,
			(byte)(s_attract_ab == 2));
		s_attract_phase = GOZ_ATTRACT_DOCK_ELEV;
		break;

	case GOZ_ATTRACT_DOCK_ELEV:
		FUN_0f9d();
		if(DAT_0017 == 0) {
			goz_host_0c4b_dock_arm_pilot();
			s_attract_phase = GOZ_ATTRACT_DOCK_PILOT;
		}
		break;

	case GOZ_ATTRACT_DOCK_PILOT:
		FUN_0f9d();
		if(DAT_001a == 0) {
			/* Guest FUN_0f92: five FUN_0f9d then board / INC $1C. */
			s_attract_timer = 5;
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

void goz_host_frame(void)
{
	if(s_attract_phase != GOZ_ATTRACT_OFF) {
		goz_host_attract_tick();
		return;
	}
	main_loop_frame();
	/* Guest $0551 BMI -> FUN_0dc2 when lives exhausted. */
	if(DAT_0082 < 0)
		goz_host_attract_enter_title();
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

/*
 * Cart-resident bank after the title blob: cart @$0B67 == RAM @$0400.
 * Holds FUN_0968 color table @$0981 + templates, score SCBs, pool seeds
 * @$33D0, SCB template @$35CA, and other tables load_stage needs. Stops
 * before object pool @$4450. Not a RAM dump -- bytes from gates.lnx.
 */
#define GOZ_CART_RESIDENT_OFF  0x0b67u
#define GOZ_CART_RESIDENT_RAM  0x0400u
#define GOZ_CART_RESIDENT_LEN  0x4050u /* $0400 .. $444F */

static int goz_load_cart_resident(void)
{
	if(g_rom_size < GOZ_CART_RESIDENT_OFF + GOZ_CART_RESIDENT_LEN) {
		fprintf(stderr,
			"goz: cart resident short (need @$%04X+%u)\r\n",
			(unsigned)GOZ_CART_RESIDENT_OFF,
			(unsigned)GOZ_CART_RESIDENT_LEN);
		return -1;
	}
	memcpy(g_ram + GOZ_CART_RESIDENT_RAM,
		g_rom + GOZ_CART_RESIDENT_OFF,
		GOZ_CART_RESIDENT_LEN);
	fprintf(stderr,
		"goz: cart resident @$%04X -> RAM @$%04X (%u bytes)\r\n",
		(unsigned)GOZ_CART_RESIDENT_OFF,
		(unsigned)GOZ_CART_RESIDENT_RAM,
		(unsigned)GOZ_CART_RESIDENT_LEN);
	return 0;
}

/*
 * goz_cold_boot - host entry matching guest FUN_0400 through menu, without
 * nesting main_loop_tick / FUN_0c4b. SDL then drives goz_host_frame.
 *
 * Guest keeps cart-resident banks and only clears pages $00/$200/$300.
 * PC: zero RAM, load cart @$0B67 -> @$0400, page clears, FUN_0765 + menu.
 * Returns 1 on success, 0 on failure.
 */
// FUN_0400 (host entry; see also boot_and_run)
int goz_cold_boot(void)
{
	byte bVar1;
	char cVar2;

	memset(g_ram, 0, sizeof g_ram);
	if(goz_load_cart_resident() != 0 || g_ram[0x33d6] != 0xff)
		goz_install_pool_seeds();

	/* Guest FUN_0400: clear only pages $00, $200, $300 -- not all RAM.
	 * Resident @$0400+ (incl. palette table / seeds) stays intact. */
	bVar1 = 0;
	do {
		g_ram[(ushort)(bVar1)] = 0;
		g_ram[(ushort)(bVar1 + 0x200)] = 0;
		g_ram[(ushort)(bVar1 + 0x300)] = 0;
		bVar1 = (byte)(bVar1 - 1);
	} while(bVar1 != 0);
	DAT_36a8 = 8;
	DAT_fc92 = 8;
	DAT_36aa = 10;
	DAT_fd8b = 10;
	DAT_36ab = 10;
	DAT_fd8a = 10;
	DAT_fd8c = 4;
	DAT_00de = 0;
	DAT_fff9 = DAT_fff9 | 8;
	IRQ = 0x40af;
	bVar1 = 0xf;
	do {
		(&DAT_0372)[bVar1] = 6;
		(&DAT_0372)[(byte)(bVar1 - 1)] = 0x12;
		bVar1 = (byte)(bVar1 - 2);
	} while((char)bVar1 >= 0);
	DAT_40cd = 0;
	FUN_3a58();
	DAT_fc0a = 0x18;
	DAT_fc0b = 0xe0;
	DAT_fc24 = 2;
	DAT_fc25 = 0;
	DAT_fd00 = 0x9e;
	DAT_fd01 = 0x18;
	DAT_fd08 = 0x68;
	DAT_fd09 = 0x9f;
	DAT_fd93 = 0x29;
	DAT_36a9 = 0xc;
	FUN_40ce();
	DAT_fc83 = 0xf3;
	DAT_fc28 = 0x7f;
	DAT_fc29 = 0;
	DAT_fc2a = 0x7f;
	DAT_fc2b = 0;
	DAT_fc90 = 1;
	DAT_fd90 = 0;
	DAT_36b0 = 0x18;
	DAT_36ac = 0x18;
	DAT_36b2 = 0xe0;
	DAT_36ad = 0xe0;
	DAT_36b1 = 0x34;
	DAT_36ae = 0x34;
	DAT_36b3 = 0xc0;
	DAT_36af = 0xc0;
	DAT_36b4 = 0;
	DAT_fc04 = 0;
	DAT_fc05 = 0;
	DAT_fc06 = 0;
	DAT_fc07 = 0;
	DAT_36a9 = (byte)(DAT_36a9 | 1);
	DAT_fd92 = DAT_36a9;
	do {
		cVar2 = 3;
		do {
			g_ram[(ushort)(byte)(cVar2 + 0x7c)] = 0;
			cVar2 = (char)(cVar2 - 1);
		} while(cVar2 >= 0);
	} while(DAT_007c == 11);
	DAT_007c = 0;
	g_ram[0x7c] = 0;
	goz_host_clear_dock_fsms();
	s_dock_stage_override = -1;
	FUN_0765();
	/* Faithful $0400: menu next (title is FUN_0dc2 / game-over only). */
	goz_host_attract_enter_menu();
	goz_sync_to_ram();
	return 1;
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
	undefined1 uVar1;
	byte bVar2;
	char cVar3;

	DAT_0083 = 1;
	DAT_00ad = 2;
	DAT_002f = 3;
	load_stage();
	DAT_0063 = DAT_0063 + 1;
	DAT_002f = 4;
	FUN_2326();
	DAT_0074 = 0xb;
	DAT_0075 = 0xb;
	DAT_0076 = 0xb;
	DAT_0077 = 0xb;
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
	uVar1 = DAT_002f;
	DAT_0063 = bVar2 == 2;
	do {
	} while(DAT_fcb0 != 0);
	DAT_002f = 1;
	load_stage();
	cVar3 = 77;
	do {
		FUN_0f9d();
		if(DAT_fcb0 != 0) goto LAB_0cde;
		cVar3 = cVar3 + -1;
	} while(-1 < cVar3);
	FUN_0954();
	DAT_002f = 0x38;
	load_stage();
	cVar3 = -0x6a;
	do {
		FUN_0f9d();
		if(DAT_fcb0 != 0) goto LAB_0cde;
		cVar3 = cVar3 + -1;
	} while(cVar3 != 0);
	FUN_0954();
LAB_0cde:
	DAT_008c = 1;
	DAT_002f = uVar1;
	FUN_0d79();
	FUN_2ff4();
	FUN_23ba(0x46);
	g_ram[(ushort)(_DAT_00f6 + 9)] = 0xfc;
	g_ram[(ushort)(_DAT_003f + 9)] = 0xc0;
	g_ram[(ushort)(_DAT_003f + 7)] = 0x41;
	g_ram[(ushort)(_DAT_003f + 0x1f)] = 1;
	DAT_0015 = 1;
	DAT_001b = 1;
	g_ram[(ushort)(_DAT_003f + 5)] = 0x4d;
	g_ram[(ushort)(_DAT_003f + 6)] = 0x29;
	FUN_1cad(9);
	DAT_0017 = g_ram[(ushort)(DAT_0063 + 0xd66)];
	DAT_0016 = 0xff;
	do {
		FUN_0f9d();
	} while(DAT_0017 != 0);
	FUN_2ff4();
	FUN_23ba(0x48);
	g_ram[(ushort)(_DAT_00f6 + 7)] = 0x27;
	bVar2 = DAT_0063;
	g_ram[(ushort)(_DAT_00f6 + 9)] = g_ram[(ushort)(DAT_0063 + 0xd68)];
	DAT_001a = g_ram[(ushort)(bVar2 + 0xd6a)];
	DAT_0019 = 1;
	do {
		FUN_0f9d();
	} while(DAT_001a != 0);
	if(DAT_0063 == 0) {
		DAT_009a = 0;
		FUN_0f92();
		_DAT_00f6 = _DAT_003f;
		FUN_23a1();
		FUN_23b6(1);
		_DAT_003f = _DAT_00f6;
		DAT_001c = DAT_001c + 1;
		FUN_0d6c();
	}
	else {
		FUN_0f92();
		DAT_001c = DAT_001c + 1;
	}
	g_ram[(ushort)(_DAT_003f + 9)] = g_ram[(ushort)(_DAT_003f + 9)] + -3;
	DAT_0067 = 0;
	g_ram[(ushort)(_DAT_003f + 0x1f)] = 0;
	DAT_001b = 0;
	DAT_0085 = 0;
	goz_host_finish_dock_exit_wait();
	FUN_1cad(0xb);
	FUN_0954();
	DAT_0013 = 1;
	FUN_0f94(0x10);
	DAT_002f = DAT_0087;
	DAT_0084 = DAT_0087;
	DAT_001b = 0;
	DAT_0062 = 0;
	return;
}



/* FUN_0d6c - set dock tube clamps: Ymax=$89=$E6, Ymin=$8A=$D4, Xmin=$8B=$39 */
void FUN_0d6c(void)

{
	DAT_0089 = 0xe6;
	DAT_008a = 0xd4;
	DAT_008b = 0x39;
	return;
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
	DAT_009a = 0;
	DAT_0085 = 1;
	DAT_001c = 1;
	g_ram[0x85] = 1;
	g_ram[0x1c] = 1;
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
	char cVar2;
	byte ad;

	DAT_00b0 = DAT_00af;
	DAT_0083 = 0;
	ad = (byte)(DAT_00ad | g_ram[0xad]);
	DAT_00ad = ad;
	g_ram[0xad] = ad;

	FUN_0d79();

	/* Keep C + RAM clamps on upper bay (sync_from_ram can otherwise
	 * restore a prior tube $89/$8A/$8B from g_ram). */
	DAT_0089 = 0xc0;
	DAT_008a = 0x75;
	DAT_008b = 0x1c;
	g_ram[0x89] = 0xc0;
	g_ram[0x8a] = 0x75;
	g_ram[0x8b] = 0x1c;

	/* Guest $0E17: AD bit6 → find next t$01 and FUN_362a (add-on handoff). */
	if((DAT_00ad & 0x40) != 0) {
		DAT_003d = CONCAT11(DAT_0040, DAT_003f);
		FUN_23ba(1);
		FUN_362a();
	}
	cVar2 = 3;
	do {
		g_ram[(ushort)(byte)(cVar2 + 0x7c)] = g_ram[(ushort)(byte)(cVar2 + 0x74)];
		cVar2 = cVar2 + -1;
	} while(-1 < cVar2);

	/* Upper bay stay — do NOT FUN_0d6c / do NOT set $15 (elevator arm). */
	DAT_0015 = 0;
	DAT_0085 = 0;
	DAT_001c = 0;
	DAT_000e = 0;
	DAT_0010 = 0;
	DAT_009a = 0;
	DAT_0014 = 0;
	DAT_0067 = 0;
	DAT_0062 = 1;
	DAT_0068 = (byte)((DAT_fcb0 ^ 0xFF) & 3);
	g_ram[0x15] = 0;
	g_ram[0x62] = 1;
	/* Cancel any in-progress host dock-exit fade / land cutscene. */
	s_dock_exit_fade = 0;
	s_dock_exit_settle = 0;
	s_dock_land_phase = 0;
	s_dock_land_settle = 0;
	s_dock_land_skip_score = 0;
	s_dock_land_arm = 0;
	g_ram[0x85] = 0;
	g_ram[0x1c] = 0;
	g_ram[0x0e] = 0;
	g_ram[0x10] = 0;
	g_ram[0x14] = 0;
	g_ram[0x68] = DAT_0068;

	pl = goz_find_player();
	if(pl != 0) {
		DAT_003f = (byte)pl;
		DAT_0040 = (byte)(pl >> 8);
		DAT_003d = pl;
		g_ram[0x3f] = DAT_003f;
		g_ram[0x40] = DAT_0040;
		_DAT_003f = GUEST_PTR(pl);
		g_ram[(ushort)(pl + 0x1f)] = 0;
	}
}



/* FUN_0d79 - enter dock: $87<-$2F, $2F=0, $62=1, clamps C0/75/1C,
 * load_stage($00). Also FUN_0968($dba[$87&7]), FUN_103c($87) password
 * unpack into $78..$7B, copy -> $74..$77. */
void FUN_0d79(void)

{
	char cVar1;

	DAT_0087 = DAT_002f;
	DAT_002f = 0;
	DAT_0088 = 0;
	DAT_0062 = 1;
	DAT_0085 = 0;
	DAT_0089 = 0xc0;
	DAT_008a = 0x75;
	DAT_008b = 0x1c;
	load_stage();
	FUN_0968(g_ram[(ushort)((DAT_0087 & 7) + 0xdba)]);
	g_ram[(ushort)(DAT_0054 + 1)] = g_ram[(ushort)(DAT_0054 + 1)] | 4;
	FUN_103c(DAT_0087);
	cVar1 = 3;
	do {
		g_ram[(ushort)(byte)(cVar1 + 0x74)] = g_ram[(ushort)(byte)(cVar1 + 0x78)];
		cVar1 = cVar1 + -1;
	} while(-1 < cVar1);
	return;
}



void FUN_0dc2(void)

{
	char cVar1;
	char cStack0000;

	/* ASM JMP FUN_0dc2 (e.g. LAB_0572) restarts here - not JSR */
LAB_0dc2:
	FUN_07bb();
	DAT_002f = 2;
	DAT_00e5 = DAT_00e5 + 1;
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
	while(DAT_007c == 11) {
		cVar1 = 3;
		do {
			g_ram[(ushort)(byte)(cVar1 + 0x7c)] = 0;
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



// WARNING: Globals starting with '_' overlap smaller symbols at the same address

void FUN_0de7(void)

{
	byte bVar1;
	char cVar2;
	byte ad;

	DAT_00b0 = DAT_00af;
	DAT_0083 = 0;
	/* Ending bit5 lives in $AD — keep C shadow and RAM aligned. */
	ad = (byte)(DAT_00ad | g_ram[0xad]);
	DAT_00ad = ad;
	g_ram[0xad] = ad;

	if((4 < DAT_002f) && (DAT_002f != 4)) {
		FUN_225e(5);
		DAT_00df = 0;
		bVar1 = 3;
		do {
			if(DAT_002f == g_ram[(ushort)(bVar1 + 0xfc2)]) {
				DAT_0082 = DAT_0082 + 1;
				DAT_0083 = DAT_0083 + 1;
				DAT_00df = 0x14;
				break;
			}
			bVar1 = bVar1 - 1;
		} while(-1 < (char)bVar1);
	}
	FUN_0d79();
	if((DAT_00ad & 0x40) != 0) {
		DAT_003d = CONCAT11(DAT_0040, DAT_003f);
		FUN_23ba(1);
		FUN_362a();
	}
	cVar2 = 3;
	do {
		g_ram[(ushort)(byte)(cVar2 + 0x7c)] = g_ram[(ushort)(byte)(cVar2 + 0x74)];
		cVar2 = cVar2 + -1;
	} while(-1 < cVar2);
	/* Re-read after dock load_stage (does not clear $AD). */
	ad = (byte)(DAT_00ad | g_ram[0xad]);
	DAT_00ad = ad;
	g_ram[0xad] = ad;
	if((ad & 0x20) == 0) {
LAB_0e3f:
		FUN_0f9d();
		if(DAT_0088 != 0) {
			DAT_0082 = DAT_0082 + -1;
			DAT_0083 = 1;
			DAT_0010 = 19;
			cVar2 = DAT_0010;
			do {
				DAT_0010 = cVar2;
				FUN_0f9d();
				cVar2 = DAT_0010 + -1;
			} while(cVar2 != 0);
			DAT_001d = 1;
			DAT_0067 = 0;
			if(DAT_0082 < 0) {
				DAT_0062 = 0;
				DAT_0010 = cVar2;
				FUN_0dc2();
				return;
			}
			FUN_0f9d();
			DAT_0010 = 0;
			DAT_0088 = 0;
			FUN_07bb();
			DAT_0015 = 1;
			g_ram[(ushort)(_DAT_003f + 0x1f)] = 1;
			g_ram[(ushort)(_DAT_003f + 1)] = g_ram[(ushort)(_DAT_003f + 1)] | 4;
			goto LAB_0e97;
		}
		if(DAT_0085 == 0) goto LAB_0e8b;
		goto LAB_0f37;
	}
LAB_0f3c:
	FUN_0954();
	DAT_0013 = 1;
	FUN_0f94(0x10);
	DAT_002f = DAT_0087;
	DAT_0084 = DAT_0087;
	DAT_001b = 0;
	DAT_0062 = 0;
	return;
LAB_0e8b:
	if(DAT_0015 != 0) goto code_r0x0e8f;
	goto LAB_0e3f;
code_r0x0e8f:
	FUN_225e(1);
	FUN_0f92();
LAB_0e97:
	DAT_0019 = 0xff;
	DAT_001a = 30;
	do {
		FUN_0f9d();
	} while(DAT_001a != 0);
	FUN_0f92();
	DAT_0016 = 1;
	DAT_0017 = 40;
	FUN_1cad(9);
	do {
		FUN_0f9d();
	} while(DAT_0017 != 0);
	FUN_0f92();
	_DAT_00f6 = _DAT_003f;
	FUN_23b6(0x48);
	_DAT_00f6[9] = 0xe8;
	_DAT_00f6[7] = (byte)(_DAT_00f6[7] + 1);
	DAT_0019 = 1;
	DAT_001a = 45;
	FUN_0f92();
	DAT_0016 = 0xff;
	DAT_0017 = 0x28;
	FUN_1cad(9);
	do {
		FUN_0f9d();
	} while(DAT_001a != 0);
	FUN_0f92();
	_DAT_00f6 = _DAT_003f;
	FUN_23a1();
	FUN_23b6(1);
	_DAT_003f = _DAT_00f6;
	DAT_003f = DAT_00f6;
	DAT_0040 = (byte)DAT_00f7;
	g_ram[0x3f] = DAT_003f;
	g_ram[0x40] = DAT_0040;
	DAT_001c = DAT_001c + 1;
	FUN_0d6c();
	_DAT_003f[9] = (byte)(_DAT_003f[9] - 3);
	DAT_0067 = 0;
	_DAT_003f[0x1f] = 0;
	DAT_001b = 0;
	DAT_0085 = 0;
	DAT_009a = 0;
	/* Guest $0F30 waits FUN_0f9d until $85 (auto-fly via $1C). Nested
	 * under SDL that soft-locks — host land uses goz_host_dock_land_tick. */
	goz_host_finish_dock_exit_wait();
LAB_0f37:
	FUN_1cad(0xb);
	goto LAB_0f3c;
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
 */
void FUN_0f53(void)

{
	ushort pl;
	ushort upper;

	DAT_00df = 0;
	DAT_0083 = 1;
	DAT_008c = 1;
	FUN_07bb();
	FUN_0d79();
	DAT_0015 = 1;
	g_ram[0x15] = 1;
	/* Death respawn: never arm pilot land cutscene. */
	s_dock_land_arm = 0;
	s_dock_land_phase = 0;
	s_dock_land_settle = 0;

	/*
	 * Guest: $3D/$F6 = $3F, advance, find next t$01, $3F = found,
	 * FUN_35f7 frees old $3D (upper). After load_stage, $3F is usually
	 * the first t$01 (upper); next is lower bay ship.
	 */
	pl = (ushort)CONCAT11(DAT_0040, DAT_003f);
	if(pl < GOZ_POOL_BASE || pl >= GOZ_POOL_END ||
		g_ram[(ushort)(pl + 2)] != 0x01) {
		DAT_00f6 = (byte)GOZ_POOL_BASE;
		DAT_00f7 = (char)(GOZ_POOL_BASE >> 8);
		_DAT_00f6 = GUEST_PTR(GOZ_POOL_BASE);
		FUN_23b6(1);
		pl = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
	}
	if(pl != 0 && g_ram[(ushort)(pl + 2)] == 0x01) {
		upper = pl;
		DAT_003d = upper;
		DAT_003f = (byte)upper;
		DAT_0040 = (byte)(upper >> 8);
		g_ram[0x3d] = (byte)upper;
		g_ram[0x3e] = (byte)(upper >> 8);
		g_ram[0x3f] = DAT_003f;
		g_ram[0x40] = DAT_0040;
		_DAT_003f = GUEST_PTR(upper);
		DAT_00f6 = (byte)upper;
		DAT_00f7 = (char)(upper >> 8);
		_DAT_00f6 = GUEST_PTR(upper);
		g_ram[0xf6] = DAT_00f6;
		g_ram[0xf7] = (byte)DAT_00f7;
		FUN_23a1();
		FUN_23b6(1);
		pl = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
		if(pl != 0 && g_ram[(ushort)(pl + 2)] == 0x01) {
			DAT_003f = (byte)pl;
			DAT_0040 = (byte)(pl >> 8);
			g_ram[0x3f] = DAT_003f;
			g_ram[0x40] = DAT_0040;
			_DAT_003f = GUEST_PTR(pl);
			/* $3D still upper -- free it (guest FUN_35f7). */
			DAT_003d = upper;
			FUN_35f7();
			DAT_003d = pl;
			g_ram[0x3d] = (byte)pl;
			g_ram[0x3e] = (byte)(pl >> 8);
		} else {
			/* Only one t$01 -- keep it. */
			pl = upper;
			DAT_003d = pl;
			_DAT_003f = GUEST_PTR(pl);
		}
	}

	if((DAT_00ad & 0x20) == 0 && pl != 0) {
		/* Guest JMP $0F16: tube clamps, manual fly ($1C stays 0). */
		FUN_0d6c();
		_DAT_003f[9] = (byte)(_DAT_003f[9] - 3);
		DAT_0067 = 0;
		_DAT_003f[0x1f] = 0;
		DAT_001b = 0;
		DAT_0085 = 0;
		DAT_009a = 0;
		DAT_0014 = 0;
		DAT_001c = 0;
		g_ram[0x1b] = 0;
		g_ram[0x85] = 0;
		g_ram[0x9a] = 0;
		g_ram[0x14] = 0;
		g_ram[0x1c] = 0;
	}
	else {
		DAT_0067 = 0;
	}
	FUN_1cad(0xb);
	DAT_0062 = 1;
	DAT_0085 = 0;
	DAT_001c = 0;
	DAT_000e = 0;
	DAT_0010 = 0;
	DAT_009a = 0;
	DAT_0014 = 0;
	DAT_0068 = (byte)((DAT_fcb0 ^ 0xFF) & 3);
	g_ram[0x62] = 1;
	g_ram[0x85] = 0;
	g_ram[0x1c] = 0;
	g_ram[0x0e] = 0;
	g_ram[0x10] = 0;
	g_ram[0x68] = DAT_0068;
	g_ram[0x14] = 0;
	g_ram[0x15] = 1;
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



void FUN_0f9d(void)

{
	FUN_0b7f();
	DAT_0008 = DAT_0008 + 1;
	update_objects();
	FUN_12cb();
	suzy_wait_blit();
	poll_input();
	return;
}



void FUN_0fae(void)

{
	FUN_0b7f();
	DAT_0008 = DAT_0008 + 1;
	update_objects();
	FUN_12cb();
	suzy_wait_blit();
	poll_input();
	FUN_190e();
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
// FUN_103c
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



/*
 * FUN_1044 - unpack one password table byte into $78+Y / $78+Y-1.
 * Guest: LDA $0FC6,X / LSR*4 -> ($78),Y / AND #$0F -> ($78),Y-1.
 */
// FUN_1044
void FUN_1044(byte param_1, byte param_2)

{
	byte bVar1;

	bVar1 = g_ram[(ushort)(0x0fc6 + param_1)];
	g_ram[(ushort)(param_2 + 0x78)] = bVar1 >> 4;
	g_ram[(ushort)((byte)(param_2 - 1) + 0x78)] = bVar1 & 0xf;
	return;
}



void FUN_1058(void)

{
	FUN_0fae();
	FUN_0fae();
	FUN_1cad(3);
	return;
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

	DAT_0029 = DAT_0029 + 1;
	DAT_005d = 0;
	cVar1 = 3;
	do {
		g_ram[(ushort)(byte)(cVar1 + 0x74)] = g_ram[(ushort)(byte)(cVar1 + 0x7c)];
		cVar1 = cVar1 + -1;
	} while(-1 < cVar1);
	cVar1 = FUN_1cad(3);
	DAT_0081 = cVar1 + -1;
	DAT_0086 = 3;
LAB_107d:
	do {
		while(true) {
			while(true) {
				while(true) {
					FUN_0fae();
					DAT_0046 = FUN_1156();
					if((DAT_0046 & 0x20) != 0) break;
					FUN_1058();
					DAT_0086 = DAT_0086 + -1;
					if(DAT_0086 < 0) {
						DAT_0086 = 0;
					}
				}
				if((DAT_0046 & 0x10) != 0) break;
				FUN_1058();
				if(DAT_0086 != 3) {
					DAT_0086 = DAT_0086 + 1;
				}
			}
			if((DAT_0046 & 0x40) != 0) break;
LAB_10cd:
			FUN_1cad(4);
			cVar1 = g_ram[(ushort)(byte)(DAT_0086 + 0x74)] + 1;
			if(cVar1 == 11) {
				cVar1 = 0;
			}
			g_ram[(ushort)(byte)(DAT_0086 + 0x74)] = cVar1;
		}
		if((DAT_0046 & 0x80) == 0) {
LAB_10e7:
			FUN_1cad(4);
			cVar1 = g_ram[(ushort)(byte)(DAT_0086 + 0x74)] + -1;
			if(cVar1 < 0) {
				cVar1 = 10;
			}
			g_ram[(ushort)(byte)(DAT_0086 + 0x74)] = cVar1;
			goto LAB_107d;
		}
		if((DAT_fcb0 & 0xc0) == 0) {
			DAT_005d = 10;
		}
		if(DAT_005d == 0) {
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
			DAT_005d = DAT_005d + -1;
		}
		if((DAT_fcb0 & 3) != 0) {
			cVar1 = 58;
			do {
				cStack0000 = cVar1;
				/* A = trial index (PHA'd but A unchanged) */
				FUN_103c(cVar1);
				cVar1 = 3;
				while(g_ram[(ushort)(byte)(cVar1 + 0x74)] == g_ram[(ushort)(byte)(cVar1 + 0x78)]) {
					cVar1 = cVar1 + -1;
					if(cVar1 < 0) {
						DAT_002f = cStack0000;
						DAT_0087 = cStack0000;
						DAT_0084 = cStack0000;
						DAT_0080 = cStack0000;
						cVar1 = 3;
						do {
							g_ram[(ushort)(byte)(cVar1 + 0x7c)] =
								g_ram[(ushort)(byte)(cVar1 + 0x74)];
							cVar1 = cVar1 + -1;
						} while(-1 < cVar1);
						DAT_00af = 0;
						return;
					}
				}
				cVar1 = cStack0000 + -1;
			} while(cVar1 != 0);
			FUN_1cad(5);
			cVar1 = 3;
			do {
				g_ram[(ushort)(byte)(cVar1 + 0x74)] = 0xb;
				cVar1 = cVar1 + -1;
			} while(-1 < cVar1);
			do {
				FUN_0fae();
			} while((DAT_fcb0 & 3) != 0);
			while(DAT_007c == 11) {
				cVar1 = 3;
				do {
					g_ram[(ushort)(byte)(cVar1 + 0x7c)] = 0;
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



byte FUN_1156(void)

{
	byte bVar1;

	DAT_0046 = DAT_fcb0 ^ 0xff;
	bVar1 = DAT_0046 ^ DAT_0081;
	DAT_0081 = DAT_0046;
	return bVar1 ^ 0xff | DAT_0046;
}

/*
 * FUN_117f - guest $117F. Compare Y of ($3D) vs ($F6).
 * Returns 1=SEC if |dY| < 6 (hi==0 && lo<6, or hi==$FF && lo>=$FA),
 * else 0=CLC. Used by t$59 to bounce off peer/path markers.
 */
// FUN_117f
byte FUN_117f(void)
{
	byte *cur = GUEST_PTR(DAT_003d);
	byte *peer = GUEST_PTR(CONCAT11((byte)DAT_00f7, DAT_00f6));
	ushort diff;
	byte hi;

	diff = (ushort)((cur[9] | ((ushort)cur[10] << 8)) -
			(peer[9] | ((ushort)peer[10] << 8)));
	DAT_0046 = (byte)diff;
	hi = (byte)(diff >> 8);
	if(hi == 0) {
		if(DAT_0046 >= 6)
			return 0;
		return 1;
	}
	if(hi != 0xff)
		return 0;
	if(DAT_0046 < 0xfa)
		return 0;
	return 1;
}

/*
 * FUN_11a3 - load object extents from ($41) into $E8..$EB and clip to
 * screen space (sets DAT_00ec if off-screen). Guest $11A3.
 * Y' = Y - $9D (16-bit); X absolute. Flip extents via SPRCTL0 $10/$20.
 */
// FUN_11a3
void FUN_11a3(void)
{
	byte *obj;
	byte ext_t, ext_r, ext_b, ext_l;
	byte tmp;
	ushort y;
	ushort x;
	ushort t;
	char thi;

	obj = GUEST_PTR(DAT_0041);
	DAT_00ec = 0;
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

	/* Y' = Y - $9D */
	y = (ushort)(obj[9] | ((ushort)obj[10] << 8));
	y = (ushort)(y - 0x9d);
	DAT_0046 = (byte)y;
	DAT_0047 = (byte)(y >> 8);

	/* top: Y' - ext_t -> $E8; hi==0 && >=$C8 or hi>0 -> EC; hi<0 -> 0 */
	t = (ushort)(y - ext_t);
	thi = (char)(t >> 8);
	if(thi == 0) {
		DAT_00e8 = (byte)t;
		if(DAT_00e8 >= 0xc8) {
			DAT_00ec = 1;
			return;
		}
	} else if(thi > 0) {
		DAT_00ec = 1;
		return;
	} else {
		DAT_00e8 = 0;
	}

	/* bot: Y' + ext_b -> $EA; clamp $C7; hi<0 -> EC */
	t = (ushort)(y + ext_b);
	thi = (char)(t >> 8);
	if(thi == 0) {
		DAT_00ea = (byte)t;
		if(DAT_00ea >= 0xc8)
			DAT_00ea = 0xc7;
	} else if(thi < 0) {
		DAT_00ec = 1;
		return;
	} else {
		DAT_00ea = 0xc7;
	}

	/* X left: X - ext_l -> $EB; hi==0 && >=$A0 or hi>0 -> EC; hi<0 -> 0 */
	x = (ushort)(obj[7] | ((ushort)obj[8] << 8));
	DAT_0046 = (byte)x;
	DAT_0047 = (byte)(x >> 8);
	t = (ushort)(x - ext_l);
	thi = (char)(t >> 8);
	if(thi == 0) {
		DAT_00eb = (byte)t;
		if(DAT_00eb >= 0xa0) {
			DAT_00ec = 1;
			return;
		}
	} else if(thi > 0) {
		DAT_00ec = 1;
		return;
	} else {
		DAT_00eb = 0;
	}

	/* X right: X + ext_r -> $E9; clamp $9F; hi<0 -> EC */
	t = (ushort)(x + ext_r);
	thi = (char)(t >> 8);
	if(thi == 0) {
		DAT_00e9 = (byte)t;
		if(DAT_00e9 >= 0xa0)
			DAT_00e9 = 0x9f;
	} else if(thi < 0) {
		DAT_00ec = 1;
		return;
	} else {
		DAT_00e9 = 0x9f;
	}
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
	char cVar1;

	DAT_00dc = 0;
	/* LDX #$F2 / LDY #$14 -> DAT_0039 */
	DAT_0039 = 0x14f2;
	if(DAT_0063 != 0) {
		FUN_1281();
		FUN_128c(0);
		return;
	}
	FUN_12a7();
	FUN_12a7();
	cVar1 = 3;
	do {
		/* A = $32,X score digit byte; falls through from FUN_1281 path */
		FUN_128c(g_ram[(ushort)(byte)(cVar1 + 0x32)]);
		cVar1 = cVar1 + -1;
	} while(-1 < cVar1);
	return;
}



void FUN_1281(void)

{
	char cVar1;

	cVar1 = 3;
	do {
		FUN_128c(g_ram[(ushort)(byte)(cVar1 + 0x32)]);
		cVar1 = cVar1 + -1;
	} while(-1 < cVar1);
	return;
}



void FUN_128c(byte param_1)

{
	/* Guest PHX only preserves X for caller; not a real 2nd arg */
	FUN_129d(param_1 >> 4);
	FUN_129d(param_1 & 0xf);
	return;
}



void FUN_129d(byte param_1)

{
	if((DAT_00dc == 0) && (param_1 == 0)) {
		param_1 = 10;
	}
	else {
		DAT_00dc = 1;
	}
	g_ram[(ushort)(DAT_0039 + 5)] = g_ram[(ushort)(0x14dc + param_1)];
	g_ram[(ushort)(DAT_0039 + 6)] = g_ram[(ushort)(0x14e7 + param_1)];
	/* DAT_0039 is guest addr into g_ram, not a host pointer */
	DAT_0039 = (ushort)(g_ram[(ushort)(DAT_0039 + 3)] |
	                    ((ushort)g_ram[(ushort)(DAT_0039 + 4)] << 8));
	return;
}



void FUN_12a7(void)

{
	/* Blank glyph = digit table index 10 @$14E6/$14F1 (in g_ram, not .bss). */
	g_ram[(ushort)(DAT_0039 + 5)] = g_ram[0x14e6];
	g_ram[(ushort)(DAT_0039 + 6)] = g_ram[0x14f1];
	DAT_0039 = (ushort)(g_ram[(ushort)(DAT_0039 + 3)] |
	                    ((ushort)g_ram[(ushort)(DAT_0039 + 4)] << 8));
	return;
}



/*
 * FUN_12cb - stamp camera $C8/$C9 onto score digit SCBs @$14F2..$1573.
 * Guest: $3D=$14F2; X=10; each: (+9/+10)=$C8/$C9; JSR $366B; DEX.
 * Chain is outside the $4450 pool (type $FF glyphs); $366B must follow it.
 */
void FUN_12cb(void)

{
	char cStack0000;

	DAT_003d = 0x14f2;
	cStack0000 = 10;
	do {
		g_ram[(ushort)(DAT_003d + 9)] = DAT_00c8;
		g_ram[(ushort)(DAT_003d + 10)] = DAT_00c9;
		FUN_366b();
		cStack0000 = cStack0000 + -1;
	} while(cStack0000 != 0);
	return;
}



/*
 * FUN_15b5 - type id -> template table slot ptr in $4C/$4D (guest $15B5).
 * slot = type*2 + $4314. Sets _DAT_004c into g_ram.
 */
void FUN_15b5(char param_1)

{
	ushort p;

	p = (ushort)(((ushort)(byte)param_1 << 1) + 0x4314);
	DAT_004c = (byte)p;
	DAT_004d = (char)(p >> 8);
	_DAT_004c = GUEST_PTR(p);
	g_ram[0x4c] = DAT_004c;
	g_ram[0x4d] = (byte)DAT_004d;
	return;
}



// WARNING: Globals starting with '_' overlap smaller symbols at the same address

/*
 * update_objects - walk the active object list for one frame.
 *
 * Guest: FUN_15cc ($15cc). For each object (DAT_003d): resolve type table
 * (FUN_15b5), load AI vector into DAT_002d, dispatch FUN_165f, then cull /
 * unlink off-screen via FUN_1662 / FUN_362a.
 *
 * Record layout: see GoObj / GOZ_OBJ_SIZE. List ends when type (+2) == $FF.
 * After a full walk DAT_003d may leave the pool (e.g. $1573) - ignore that.
 */
// FUN_15cc
void update_objects(void)

{
	byte bVar1;
	char in_C;
	int walk;

	g_digi_eye_lit = 0;
	DAT_00bd = 0;
	DAT_0061 = 0;
	FUN_2ff4();
	FUN_366b();
	walk = 0;
	do {
		if(++walk > 256) {
			/* Phase 0: broken next-link - don't hang the host. */
			return;
		}
		/* Freed slots must not run AI (type byte often still set). */
		if(g_ram[(ushort)(DAT_003d + 4)] == 0xff) {
			return;
		}
		{
			int ba_n = 0;
			do {
				FUN_15b5(g_ram[(ushort)(DAT_003d + 2)]);
				/* $4C/$4D = type-table slot; word@slot = record; record+2 = AI */
				{
					ushort table = CONCAT11(DAT_004d, DAT_004c);
					DAT_004a = (short)(g_ram[table] | (g_ram[(ushort)(table + 1)] << 8));
					DAT_002d = (ushort)(g_ram[(ushort)(DAT_004a + 2)] |
						(g_ram[(ushort)(DAT_004a + 3)] << 8));
					_DAT_004c = GUEST_PTR(table);
				}
				if((DAT_0062 == 0) && ((DAT_000a & 4) == 0)) {
					FUN_1b02(0xff);
				}
				DAT_35f6 = 0;
				DAT_0065 = 0;
				DAT_00ba = 0;
				FUN_165f();
				if(++ba_n > 64)
					break; /* Phase 0: free-redispatch runaway */
			} while(DAT_00ba != 0);
		}
		FUN_1729();
		/* Guest: FUN_1662 sets C; Ghidra left bare `in_C` unassigned (MSVC
		   debug fill 0xCC -> /RTCu crash). Use the return value. */
		in_C = (char)FUN_1662();
		if((DAT_0065 == 0) && (in_C != 0)) {
			if(g_ram[(ushort)(DAT_003d + 2)] == 5) {
				bVar1 = DAT_0061 - 1;
				do {
					if(((char)DAT_003d == g_ram[(ushort)(bVar1 + 0x62c8)]) &&
						((char)(DAT_003d >> 8) == g_ram[(ushort)(bVar1 + 0x62ec)])) {
						g_ram[(ushort)(bVar1 + 0x62ec)] = 0;
						break;
					}
					bVar1 = bVar1 - 1;
				} while(-1 < (char)bVar1);
			}
			DAT_00f6 = (byte)DAT_003d;
			DAT_00f7 = (char)(DAT_003d >> 8);
			_DAT_00f6 = GUEST_PTR(DAT_003d);
			FUN_362a();
			DAT_003d = CONCAT11(DAT_00f7, DAT_00f6);
		}
		{
			ushort cur = DAT_003d;
			FUN_366b();
			/* No advance = list end or unhealed break. Do not re-AI cur. */
			if(DAT_003d == cur)
				return;
		}
		if(g_ram[(ushort)(DAT_003d + 2)] == 0xff) {
			return;
		}
		in_C = 0xfe < g_ram[(ushort)(DAT_003d + 2)];
		if(in_C) {
			return;
		}
	} while(true);
}



void FUN_165f(void)

{
	/*
	 * Guest JMP (DAT_002d) - map 6502 AI addr to C.
	 * Song arm stubs (LDA #$0D / LDY #fd18 / JMP $3286) must win before
	 * address cases: cart overlays reuse PCs (ANEX song @$7BC5 was
	 * wrongly mapped to ai_queue_1750).
	 */
	if(goz_ai_is_song_arm_stub(DAT_002d)) {
		ai_song_arm_stub();
		return;
	}
	switch(DAT_002d) {
	case 0x7402:
		ai_player_7402();
		break;
	case 0x7053:
		ai_shot_7053();
		break;
	case 0x653F:
		ai_vlaser_653f(); /* t$0E vertical laser pickup */
		break;
	case 0x6C3F:
		ai_spawner_6c3f(); /* t$08 */
		break;
	case 0x7906:
	case 0x75E2:
		ai_hostile_7906(); /* t$2D chain -- BASE $7906 / STAR $75E2 (path data differs) */
		break;
	case 0x75F5:
		ai_face_75f5(); /* t$97 secret faces (SPRIMAGE $761F, AI $75F5) */
		break;
	case 0x8439:
		ai_eye_8439(); /* t$21 STAR eyeball */
		break;
	case 0x6681:
		ai_twin_6681(); /* t$0C STAR twin → ship weapon after $21 dies */
		break;
	case 0x65EC:
		ai_sonic_65ec(); /* t$0D sonic beam pickup */
		break;
	case 0x63D5:
		ai_hunter_63d5(); /* t$0F hunter/chaser addon */
		break;
	case 0x7F99:
		ai_shot_7f99(); /* t$35 shot from twin */
		break;
	case 0x7F19:
		ai_shot_7f99(); /* t$35 TREY on-demand relocate */
		break;
	case 0x7756:
		ai_city_7756(); /* t$37 STAR floating city (solid) */
		break;
	case 0x7FEA:
	case 0x75F0:
		ai_tentacle_7fea(); /* t$41 STAR @$7FEA / TENT @$75F0 */
		break;
	case 0x86A5:
		ai_star_86a5(); /* t$3A STAR 8-way star turret */
		break;
	case 0x8524:
		ai_missile_794e(); /* t$2B STAR relocate of ZORT $794E */
		break;
	case 0x858F:
		ai_shooter_79b9(); /* t$2C STAR relocate of ZORT $79B9 */
		break;
	case 0x921D:
		ai_ship_32(); /* t$32 dump_ingame2_star load addr (cart-reloc) */
		break;
	case 0x7C30:
		ai_turret_7c30(); /* t$4B STAR directional turret */
		break;
	case 0x7E16:
	case 0x855D:
	case 0x8F7E:
		ai_shot_7e16(); /* t$45 — STAR/TREY/ZETA @$8F7E */
		break;
	case 0x8E6F:
		/* STAR t$42 gun @$8E6F; ZETA overlay puts vmissile mid-body here */
		if(g_ram[(ushort)(DAT_003d + 2)] == 0x42)
			ai_gun_8e6f();
		break;
	case 0x9148:
		/* STAR t$43 gunner; ZETA overlay has t$8F mid-body at $9148 */
		if(g_ram[(ushort)(DAT_003d + 2)] == 0x43)
			ai_gunner_9148();
		break;
	case 0x910A:
		ai_zeta_8f(); /* t$8F ZETA grey chaser cloud */
		break;
	case 0x92E9:
		ai_eye_44(); /* t$44 ZETA reloc of TREY eye */
		break;
	case 0x93BC:
		ai_blob_7728(); /* t$4E ZETA reloc of NERB blob */
		break;
	case 0x9316:
		/* NEAR (and similar) song arm: LDA #$0D / LDY #$45 / JMP $3286 */
		ai_song_arm_stub();
		break;
	case 0x931E:
		/* STAR t$3D wasp -- same PC as NEAR song data +1; gate by type. */
		if(g_ram[(ushort)(DAT_003d + 2)] == 0x3d)
			ai_wasp_3d();
		break;
	case 0x7716:
		ai_hostile_7716(); /* t$66 solo */
		break;
	case 0x7591:
		ai_hostile_7716(); /* t$66 RAZE relocate */
		break;
	case 0x761F:
	case 0x7C8E:
		ai_hostile_761f(); /* t$5F (NEXA reloc @$7C8E) */
		break;
	case 0x7D45:
	case 0x7920:
	case 0x8E5C:
		ai_vmissile_7d45(); /* t$60 — NEXA/TRAX/ZETA @$8E5C */
		break;
	case 0x77BA:
		ai_tank_77ba(); /* t$4F TRAX floor tank */
		break;
	case 0x777E:
		ai_truck_777e(); /* t$86 SNEX rear-turret truck */
		break;
	case 0x7829:
		ai_howitzer_7829(); /* t$51 EBYX tracked howitzer */
		break;
	case 0x7A03:
	case 0x8DE1:
		ai_shell_7a03(); /* t$50 EBYX shell / ZETA dart (same body) */
		break;
	case 0x7549:
		ai_zeta_8b(); /* t$8B ZETA side platform */
		break;
	case 0x7CAF:
		ai_zeta_8c(); /* t$8C ZETA track turret */
		break;
	case 0x8DBE:
		ai_zeta_8d(); /* t$8D ZETA platform (dies with $0C) */
		break;
	case 0x8D90:
		ai_digi_8d90(); /* t$95 brain digi laugh + eye flash */
		break;
	case 0x7EFD:
		ai_zeta_8e(); /* t$8E ZETA shielded-eye boss */
		break;
	case 0x793D:
		ai_near_87(); /* t$87 NEAR beating heart */
		break;
	case 0x7CB3:
		ai_near_88(); /* t$88 NEAR heart blood */
		break;
	case 0x83B8:
		ai_near_89(); /* t$89 NEAR giant teeth */
		break;
	case 0x8669:
		ai_near_8a(); /* t$8A NEAR sliding claw */
		break;
	case 0x8815:
		ai_near_90(); /* t$90 NEAR jaw body */
		break;
	case 0x763C:
		ai_botz_91(); /* t$91 BOTZ probe head */
		break;
	case 0x7824:
		/*
		 * Overlay collision: BOTZ t$92 probe body @$7824 vs ZEBA t$65
		 * coil (YARB $7FC6 reloc). Bare case->botz made coils run probe
		 * AI (float/chase) instead of path+$1FC9 coil. Dispatch by type.
		 */
		if(g_ram[(ushort)(DAT_003d + 2)] == 0x65)
			ai_coil_7fc6();
		else
			ai_botz_92();
		break;
	case 0x7A86:
		ai_botz_93(); /* t$93 BOTZ probe arm */
		break;
	case 0x7508:
		ai_final_96(); /* t$96 final twin-brain boss */
		break;
	case 0x760A:
		ai_ending_27(); /* t$27 ending ship half */
		break;
	case 0x82A7:
	case 0x7C4B: /* portal-stage t$79 tmpl */
		ai_ending_79(); /* t$79 rising planet */
		break;
	case 0x8228:
		ai_ending_7b(); /* t$7B lake sparkle */
		break;
	case 0x7DF5:
	case 0x7543: /* portal-stage t$80 tmpl */
		ai_ending_80(); /* t$80 portal color panel */
		break;
	case 0x77A4:
		/*
		 * Overlay collision: portal t$7F suit body @$77A4 vs ending
		 * t$11 trampoline JMP $1750 at the same PC (dump: 4C 50 17).
		 * Bare case -> suit armed $FB x4 during load_stage and blocked
		 * ending BGM (~$DC). Peek guest bytes.
		 */
		{
			byte *ai = GUEST_PTR(0x77A4);

			if(ai[0] == 0x4c &&
				(ushort)(ai[1] | ((ushort)ai[2] << 8)) == 0x1750)
				ai_queue_1750();
			else
				ai_suit_77a4(); /* t$7F spacesuit shrink */
		}
		break;
	case 0x83AF:
		ai_ending_81(); /* t$81 sun quadrant */
		break;
	case 0x7A60:
		ai_ending_9d(); /* t$9D ending ambient -> $3286 */
		break;
	case 0x7DB2:
		ai_hostile_7716(); /* t$66 BOTZ reloc of solo ship */
		break;
	case 0x7A7C:
		/*
		 * Overlay collision: EBYX t$1B BG JMP $1750 @$7A7C vs TRAX t$66
		 * solo-ship body at the same PC (A2 88... = BASE $7716 reloc).
		 * Bare case -> ai_queue_1750 left TRAX ships on X-1 only (spawn
		 * staircase, +$1A stuck at 0). Peek guest bytes.
		 */
		{
			byte *ai = GUEST_PTR(0x7A7C);

			if(ai[0] == 0x4c &&
				(ushort)(ai[1] | ((ushort)ai[2] << 8)) == 0x1750)
				ai_queue_1750();
			else
				ai_hostile_7716();
		}
		break;
	case 0x7909:
		/*
		 * Overlay collision: SEBB t$59 spinner body @$7909 vs ANEX t$11
		 * trampoline JMP $1750 at the same PC. Peek guest bytes.
		 */
		{
			byte *ai = GUEST_PTR(0x7909);

			if(ai[0] == 0x4c &&
				(ushort)(ai[1] | ((ushort)ai[2] << 8)) == 0x1750)
				ai_queue_1750();
			else
				ai_spinner_7909();
		}
		break;
	case 0x7869:
		ai_fractal_7869(); /* t$5A SEBB Game-of-Life boss */
		break;
	case 0x7C58:
		ai_vbeam_7c58(); /* t$20 SEBB vertical beam */
		break;
	case 0x7AD8:
		ai_emitter_7ad8(); /* t$1F SEBB beam emitter */
		break;
	case 0x8B3B:
	case 0x8E64:
		ai_blast_8b3b(); /* t$63 blast — BASE @$8B3B / XTNT @$8E64 */
		break;
	case 0x8722:
		ai_frog_36(); /* t$36 BRAN cannon frog */
		break;
	case 0x774D:
		ai_station_774d(); /* t$5C BRAN space station */
		break;
	case 0x7633:
		ai_brain_7633(); /* t$5B BRAN brain */
		break;
	case 0x7C76:
		ai_shot_39(); /* t$39 BRAN relocate */
		break;
	case 0x7AE9:
		ai_shot_7e16(); /* t$45 BRAN station side-bolt */
		break;
	/* $7BC5: ANEX t$9B song stub (handled above); was false BG map. */
	case 0x1750:
	case 0x87C2:
	case 0x7E54: /* BROT t$15 BG strip -- JMP $1750 */
	case 0x93C3: /* t$11 alt template -- JMP $1750 */
	case 0x8DA8: /* TERA t$11 -- JMP $1750 */
	case 0x9067: /* TERA t$19 lower BG -- JMP $1750 */
	case 0x82AA: /* NERB t$16 BG -- JMP $1750 */
	case 0x7B9D: /* ROXX t$13 BG -- JMP $1750 */
	case 0x8DF3: /* YARB t$12 -- JMP $1750 */
	case 0x8E06: /* YARB t$14 BG -- JMP $1750 */
	case 0x8FA3: /* XTNT t$16 BG -- JMP $1750 */
	case 0x7C89: /* SEBB t$17 BG -- JMP $1750 */
	case 0x7830: /* SZZZ t$18 BG -- JMP $1750 */
	case 0x7C5D: /* TRAX t$10 BG -- JMP $1750 */
	case 0x7D02: /* RATT t$1A BG -- JMP $1750 */
	case 0x80D6: /* YARR t$1D BG -- JMP $1750 */
	case 0x7C04: /* ZYRB t$1C BG -- JMP $1750 */
		ai_queue_1750(); /* scroll-cancel BG / queue */
		break;
	case 0x7E84: /* YARB t$64 rocky seafloor -- JMP $2311 */
	case 0x2311:
		ai_seafloor_2311();
		break;
	case 0x7A77:
		ai_gate_7a77(); /* t$7C portal gate — FUN_1c55(1,3) */
		break;
	case 0x81D1:
		ai_electric_81d1(); /* t$47 dock electric landing pad */
		break;
	case 0x753C:
		ai_park_753c(); /* t$4A dock land surrogate / auto-park */
		break;
	case 0x8171:
		ai_pilot_8171(); /* t$48 dock pilot */
		break;
	case 0x8100:
		ai_elevator_8100(); /* t$46 dock elevator */
		break;
	case 0x81B9:
		break; /* t$49 dock pad art — RTS */
	case 0x863B:
		ai_warn_863b(); /* t$7D LAND HERE warning */
		break;
	case 0x7FB2:
	case 0x8006:
		ai_dock_hud_7fb2(); /* t$4D lives + password digits (dock) */
		break;
	case 0x9E7F:
		ai_menu_digit_9e7f(); /* menu/stage t$4D: +$20 cancel then HUD */
		break;
	case 0x74FD:
		ai_menu_pin_74fd(); /* menu t$4C title art pin */
		break;
	case 0x967F:
		ai_ending_9d(); /* menu t$98: same $0D/$40 -> $3286 as t$9D */
		break;
	case 0x67A3:
		ai_sign_67a3(); /* t$09 ENTER PORTAL — $0A park + touch */
		break;
	case 0x6744:
		ai_death_6744(); /* t$0B death FX */
		break;
	case 0x6CC8:
		ai_scale_6cc8(); /* t$00 scale pulse — not bomb */
		break;
	case 0x71B3:
		ai_shield_71b3();
		break;
	case 0x738A:
		ai_weapon_738a();
		break;
	case 0x7376:
		ai_part_7376(); /* t$03 rear kill volume — FUN_2f84 */
		break;
	case 0x6F3D:
		ai_part_6f3d(); /* t$06 laser tip — $1C55 pens */
		break;
	case 0x7542:
		ai_blob_7542(); /* t$31 scale blob — $31FC + bump + $1FC1 #$99 */
		break;
	case 0x7728:
	case 0x7813:
		ai_blob_7728(); /* t$4E NERB/STAB blob (STAB reloc @$7813) */
		break;
	case 0x7619:
		ai_urchin_7619(); /* t$40 STAB urchin */
		break;
	case 0x759B:
		ai_spike_759b(); /* t$3F STAB spike */
		break;
	case 0x7898:
		ai_bubble_7898(); /* t$52 NERB bubble — Y-2 + jitter X */
		break;
	case 0x78F6:
		ai_shroom_78f6(); /* t$53 NERB mushroom — VSIZ pulse + $1FE9 */
		break;
	case 0x7AC5:
		ai_sucker_7ac5(); /* t$67 NERB sucker — proximity H/VSIZ grow */
		break;
	case 0x7B16:
		ai_eye_44(); /* t$44 TREY floating eye */
		break;
	case 0x7BE8:
		ai_robot_head_5d(); /* t$5D TREY walker head */
		break;
	case 0x7F52:
		ai_robot_legs_5e(); /* t$5E TREY walker legs */
		break;
	/* t$69 cart-relocated; no fixed dump PC — type fallback below. */
	case 0x7534:
		ai_crystal_7534(); /* t$56 grow crystal — XRXS @$7534 */
		break;
	case 0x76a8:
		/*
		 * Address collision: YARB t$61 plant @$76A8 vs BROT t$56 crystal
		 * reloc @$76A8 (same cart page, different overlay). Dispatch by
		 * type — bare case→plant made BROT crystals spawn t$61/t$62 via
		 * FUN_1a45 cart-load (PC-only plants; Gear runs real crystal AI).
		 */
		if(g_ram[(ushort)(DAT_003d + 2)] == 0x61)
			ai_plant_76a8();
		else
			ai_crystal_7534();
		break;
	case 0x8CD7:
		ai_plant_76a8(); /* t$61 plant when overlay loads at @$8CD7 */
		break;
	case 0x7537:
	case 0x7578:
		ai_rock_7537(); /* t$2A ROXX/STYX rock (STYX reloc @$7578) */
		break;
	case 0x7876:
		ai_drip_rock_7876(); /* t$82 STYX drip rock */
		break;
	case 0x782D:
		ai_acid_782d(); /* t$83 STYX acid drop */
		break;
	case 0x7b56:
		ai_bee_7b56(); /* t$2E ROXX bee swarm */
		break;
	case 0x89d4:
	case 0x78D8:
		ai_eyes_89d4(); /* t$68 YARB/NEST twin eyes (NEST reloc @$78D8) */
		break;
	case 0x75CE:
		ai_tent_85(); /* t$85 NEST floor tentacle */
		break;
	case 0x781C:
		ai_fuzz_84(); /* t$84 NEST fuzz ball */
		break;
	case 0x7ACA:
		ai_blast_8b3b(); /* t$63 NEST reloc */
		break;
	case 0x7fc6:
		ai_coil_7fc6(); /* t$65 YARB coil */
		break;
	case 0x7999:
	case 0x8F8C:
		ai_omelet_7999(); /* t$62 omelet — YARB @$7999 / overlay @$8F8C */
		break;
	case 0x8a9e:
		ai_dish_8a9e(); /* t$34 XTNT megaphone dish */
		break;
	case 0x8d8c:
		ai_eye_8d8c(); /* t$33 XTNT pulsing eye */
		break;
	case 0x75BD:
		ai_eye_75bd(); /* t$3B ANEX eye — park $0A + spawn arms */
		break;
	case 0x778D:
		ai_arm_778d(); /* t$3C ANEX tentacle — jitter about eye */
		break;
	case 0x75D8:
		ai_dragon_75d8(); /* t$2F BARE dragon head — park + path + HP */
		break;
	case 0x77FA:
		ai_tail_77fa(); /* t$30 BARE dragon segment — follow chain */
		break;
	case 0x794E:
		ai_missile_794e(); /* t$2B ZORT missile */
		break;
	case 0x79B9:
		ai_shooter_79b9(); /* t$2C ZORT shooter (spawns $2B) */
		break;
	case 0x7AC6:
		ai_solid_7ac6(); /* t$6A ground / grey dome */
		break;
	case 0x7A91:
		ai_platform_7a91(); /* t$54 NYET floating dish platform */
		break;
	case 0x7F6D:
	case 0x8030:
		ai_barrier_7f6d(); /* t$23 H-bar / t$24 V-bar STAX */
		break;
	case 0x89D2:
		ai_hold_89d2(); /* t$22 end-gate scroll-hold timer */
		break;
	case 0x8581:
	case 0x78B7:
		ai_mountain_8581(); /* t$57 mountain — TRYX @$8581 / ZAXX @$78B7 */
		break;
	case 0x79DE:
		ai_crystal_79de(); /* t$58 BROT vertical crystal barrier */
		break;
	case 0x755D:
	case 0x75A5:
	case 0x7593:
	case 0x7569:
		ai_floor_755d(); /* t$29 mid divider — EBYX/TRAX/TRYX/SNEX */
		break;
	case 0x7C92:
		ai_bar_7c92(); /* t$94 metal bar (TRYX stationary / later oscillates) */
		break;
	case 0x7B72:
		ai_scenery_7b72(); /* t$6B green tower (scroll-cancel) */
		break;
	case 0x7C71:
		ai_break_7c71(); /* t$6C breakable */
		break;
	case 0x7FEC:
		ai_break_7fec(); /* t$6F cone */
		break;
	case 0x81F7:
		ai_break_81f7(); /* t$71 dome */
		break;
	case 0x7771:
	case 0x7683:
		ai_box_7771(); /* t$77 BOXX/NEXA crate (NEXA reloc @$7683) */
		break;
	case 0x7F96:
		/*
		 * Address collision: ZORT t$6E column AI @$7F96, but NERB
		 * relocates t$2F dragon head to the same PC after preloading
		 * $4E/$52/$53/$67/$55. Dispatch by type — column only if not
		 * dragon (NERB dump: $7F96 = LDA #$05 / STA $0A …).
		 */
		if(g_ram[(ushort)(DAT_003d + 2)] == 0x2f) {
			ai_dragon_75d8();
			break;
		}
		/* fallthrough — ZORT column / flame */
	case 0x279A:
	case 0x84ED:
		ai_column_7f96(); /* t$6E / t$72 → $279A stack + $1FE9 */
		break;
	case 0x81B8:
		ai_tail_77fa(); /* t$30 NERB relocate of BARE $77FA */
		break;
	case 0x1FE9:
	case 0x8B75:
	case 0x8563:
		ai_pipe_1fe9(); /* t$73/$74 JMP $1FE9 */
		break;
	case 0x81E0:
	case 0x2831:
		ai_pipe_1fe9(); /* t$70 → $2831 VSIZ latch + $1FE9 */
		break;
	case 0x8BD0:
		ai_flame_8bd0(); /* t$76 ZORT stretch/flicker flame */
		break;
	default:
		/*
		 * Cart-relocated / unmapped AI PCs: dispatch by GoObj type (+$02).
		 * Scroll-cancel BG/queue: t$11..$19 (as used) JMP $1750.
		 * If the type-table word is wrong/unrelocated, still run cancel.
		 */
		if(goz_ai_is_song_arm_stub(DAT_002d)) {
			ai_song_arm_stub();
			break;
		}
		{
			byte type_id = g_ram[(ushort)(DAT_003d + 2)];

			if(type_id == 0x10 || type_id == 0x11 || type_id == 0x12 ||
				type_id == 0x13 || type_id == 0x14 || type_id == 0x15 ||
				type_id == 0x16 || type_id == 0x17 || type_id == 0x18 ||
				type_id == 0x19 || type_id == 0x1a || type_id == 0x1b ||
				type_id == 0x1c || type_id == 0x1d)
				ai_queue_1750();
			else if(type_id == 0x64)
				ai_seafloor_2311();
			else if(type_id == 0x47)
				ai_electric_81d1();
			else if(type_id == 0x07)
				ai_scale_6cc8(); /* player/kill blast FX */
			else if(type_id == 0x4a)
				ai_park_753c();
			else if(type_id == 0x48)
				ai_pilot_8171();
			else if(type_id == 0x46)
				ai_elevator_8100();
			else if(type_id == 0x7d)
				ai_warn_863b();
			else if(type_id == 0x4d) {
				if(DAT_0062 == 0)
					ai_menu_digit_9e7f();
				else
					ai_dock_hud_7fb2();
			} else if(type_id == 0x4c)
				ai_menu_pin_74fd();
			else if(type_id == 0x98)
				ai_ending_9d();
			else if(type_id == 0x7c)
				ai_gate_7a77();
			else if(type_id == 0x09)
				ai_sign_67a3();
			else if(type_id == 0x63)
				ai_blast_8b3b(); /* cart-loaded tmpl AI $8B3B */
			else if(type_id == 0x31)
				ai_blob_7542(); /* cart overlay AI $7542 */
			else if(type_id == 0x4e)
				ai_blob_7728();
			else if(type_id == 0x40)
				ai_urchin_7619();
			else if(type_id == 0x3f)
				ai_spike_759b();
			else if(type_id == 0x52)
				ai_bubble_7898();
			else if(type_id == 0x53)
				ai_shroom_78f6();
			else if(type_id == 0x67)
				ai_sucker_7ac5();
			else if(type_id == 0x69)
				ai_jelly_69(); /* cart-loaded onion+tentacle */
			else if(type_id == 0x5d)
				ai_robot_head_5d();
			else if(type_id == 0x5e)
				ai_robot_legs_5e();
			else if(type_id == 0x44)
				ai_eye_44();
			else if(type_id == 0x38)
				ai_static_38();
			else if(type_id == 0x5f)
				ai_hostile_761f(); /* cart-reloc; BASE @$761F */
			else if(type_id == 0x97)
				ai_face_75f5(); /* secret idx55 faces */
			else if(type_id == 0x60)
				ai_vmissile_7d45();
			else if(type_id == 0x8b)
				ai_zeta_8b();
			else if(type_id == 0x8c)
				ai_zeta_8c();
			else if(type_id == 0x8d)
				ai_zeta_8d();
			else if(type_id == 0x8e)
				ai_zeta_8e();
			else if(type_id == 0x8f)
				ai_zeta_8f();
			else if(type_id == 0x87)
				ai_near_87();
			else if(type_id == 0x88)
				ai_near_88();
			else if(type_id == 0x89)
				ai_near_89();
			else if(type_id == 0x8a)
				ai_near_8a();
			else if(type_id == 0x90)
				ai_near_90();
			else if(type_id == 0x91)
				ai_botz_91();
			else if(type_id == 0x92)
				ai_botz_92();
			else if(type_id == 0x93)
				ai_botz_93();
			else if(type_id == 0x96)
				ai_final_96();
			else if(type_id == 0x27)
				ai_ending_27();
			else if(type_id == 0x28)
				ai_ending_28(); /* cart-loaded; AI PC varies */
			else if(type_id == 0x79)
				ai_ending_79();
			else if(type_id == 0x7b)
				ai_ending_7b();
			else if(type_id == 0x7e)
				ai_ending_7e(); /* cart-loaded; AI PC varies */
			else if(type_id == 0x80)
				ai_ending_80();
			else if(type_id == 0x7f)
				ai_suit_77a4();
			else if(type_id == 0x81)
				ai_ending_81();
			else if(type_id == 0x9d)
				ai_ending_9d();
			else if(type_id == 0x4f)
				ai_tank_77ba();
			else if(type_id == 0x86)
				ai_truck_777e();
			else if(type_id == 0x51)
				ai_howitzer_7829();
			else if(type_id == 0x50)
				ai_shell_7a03();
			else if(type_id == 0x59)
				ai_spinner_7909();
			else if(type_id == 0x5a)
				ai_fractal_7869();
			else if(type_id == 0x20)
				ai_vbeam_7c58();
			else if(type_id == 0x1f)
				ai_emitter_7ad8();
			else if(type_id == 0x66)
				ai_hostile_7716(); /* cart-reloc; BASE @$7716 / RAZE @$7591 */
			else if(type_id == 0x36)
				ai_frog_36();
			else if(type_id == 0x5c)
				ai_station_774d();
			else if(type_id == 0x5b)
				ai_brain_7633();
			else if(type_id == 0x56)
				ai_crystal_7534(); /* cart overlay AI $7534 */
			else if(type_id == 0x2a)
				ai_rock_7537(); /* ROXX/STYX reloc; same body @$7537 */
			else if(type_id == 0x82)
				ai_drip_rock_7876();
			else if(type_id == 0x83)
				ai_acid_782d();
			else if(type_id == 0x2e)
				ai_bee_7b56(); /* ROXX bee; AI @$7B56 */
			else if(type_id == 0x68)
				ai_eyes_89d4(); /* YARB/NEST twin eyes */
			else if(type_id == 0x85)
				ai_tent_85();
			else if(type_id == 0x84)
				ai_fuzz_84();
			else if(type_id == 0x65)
				ai_coil_7fc6(); /* YARB @$7FC6 / ZEBA @$7824 */
			else if(type_id == 0x61)
				ai_plant_76a8();
			else if(type_id == 0x62)
				ai_omelet_7999();
			else if(type_id == 0x33)
				ai_eye_8d8c();
			else if(type_id == 0x95)
				ai_digi_8d90(); /* brain intro digi (cart @$8D90) */
			else if(type_id == 0x34)
				ai_dish_8a9e();
			else if(type_id == 0x3b)
				ai_eye_75bd();
			else if(type_id == 0x3c)
				ai_arm_778d();
			else if(type_id == 0x2f)
				ai_dragon_75d8();
			else if(type_id == 0x30)
				ai_tail_77fa();
			else if(type_id == 0x2d)
				ai_hostile_7906();
			else if(type_id == 0x21)
				ai_eye_8439();
			else if(type_id == 0x0c)
				ai_twin_6681();
			else if(type_id == 0x0d)
				ai_sonic_65ec();
			else if(type_id == 0x0e)
				ai_vlaser_653f();
			else if(type_id == 0x0f)
				ai_hunter_63d5();
			else if(type_id == 0x1e)
				ai_container_1e();
			else if(type_id == 0x35)
				ai_shot_7f99();
			else if(type_id == 0x37)
				ai_city_7756();
			else if(type_id == 0x41)
				ai_tentacle_7fea();
			else if(type_id == 0x3e)
				ai_missile_3e(); /* cart-loaded; AI addr varies */
			else if(type_id == 0x32)
				ai_ship_32(); /* cart file $33; AI addr varies */
			else if(type_id == 0x4b)
				ai_turret_7c30();
			else if(type_id == 0x45)
				ai_shot_7e16();
			else if(type_id == 0x42)
				ai_gun_8e6f();
			else if(type_id == 0x43)
				ai_gunner_9148();
			else if(type_id == 0x3d)
				ai_wasp_3d();
			else if(type_id == 0x3a)
				ai_star_86a5();
			else if(type_id == 0x39)
				ai_shot_39(); /* cart-loaded from t$3A */
			else if(type_id == 0x2b)
				ai_missile_794e();
			else if(type_id == 0x2c)
				ai_shooter_79b9();
			else if(type_id == 0x6a)
				ai_solid_7ac6();
			else if(type_id == 0x54)
				ai_platform_7a91();
			else if(type_id == 0x23 || type_id == 0x24)
				ai_barrier_7f6d();
			else if(type_id == 0x22)
				ai_hold_89d2();
			else if(type_id == 0x57)
				ai_mountain_8581();
			else if(type_id == 0x58)
				ai_crystal_79de();
			else if(type_id == 0x29)
				ai_floor_755d();
			else if(type_id == 0x94)
				ai_bar_7c92();
			else if(type_id == 0x6b)
				ai_scenery_7b72();
			else if(type_id == 0x6c)
				ai_break_7c71();
			else if(type_id == 0x6f)
				ai_break_7fec();
			else if(type_id == 0x71)
				ai_break_81f7();
			else if(type_id == 0x77)
				ai_box_7771();
			else if(type_id == 0x6e || type_id == 0x72)
				ai_column_7f96();
			else if(type_id == 0x76)
				ai_flame_8bd0();
			else if(type_id == 0x73 || type_id == 0x74 || type_id == 0x70)
				ai_pipe_1fe9();
		}
		break;
	}
	return;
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
// FUN_1662
byte FUN_1662(void)

{
	byte *obj;
	byte e8;
	byte e9;
	byte ea;
	byte eb;
	byte tmp;
	ushort y;
	ushort x;
	ushort t;

	obj = GUEST_PTR(DAT_003d);
	e8 = obj[0x1b];
	e9 = obj[0x1c];
	ea = obj[0x1d];
	eb = obj[0x1e];
	if((obj[0] & 0x20) != 0) {
		tmp = e9;
		e9 = eb;
		eb = tmp;
	}
	if((obj[0] & 0x10) != 0) {
		tmp = e8;
		e8 = ea;
		ea = tmp;
	}
	DAT_00e8 = e8;
	DAT_00e9 = e9;
	DAT_00ea = ea;
	DAT_00eb = eb;

	y = (ushort)(obj[9] | ((ushort)obj[10] << 8));
	t = (ushort)(y - e8);
	DAT_0046 = (byte)y;
	DAT_0047 = (byte)(y >> 8);
	DAT_00da = (byte)t;
	DAT_00db = (byte)(t >> 8);
	if(t >= 0x016c)
		return 1; /* SEC - LAB_16ce */

	t = (ushort)(y + ea);
	DAT_00da = (byte)t;
	DAT_00db = (byte)(t >> 8);
	if(t < 0x0098)
		return 1; /* SEC */

	/* CLC ADC #$E8 / ADC #$03 == X + $03E8 */
	x = (ushort)(obj[7] | ((ushort)obj[8] << 8));
	x = (ushort)(x + 0x03e8);
	DAT_0046 = (byte)x;
	DAT_0047 = (byte)(x >> 8);

	t = (ushort)(x + e9);
	DAT_00da = (byte)t;
	DAT_00db = (byte)(t >> 8);
	if(t < 0x03e3)
		return 1; /* SEC - BCC LAB_16ce */

	t = (ushort)(x - eb);
	DAT_00da = (byte)t;
	DAT_00db = (byte)(t >> 8);
	if(t >= 0x04c4)
		return 1; /* SEC - BCS LAB_16ce */

	return 0; /* CLC - on screen */
}



void FUN_1729(void)

{
	if((g_ram[(ushort)(DAT_003d + 5)] == -0x28) && (g_ram[(ushort)(DAT_003d + 6)] == 20)) {
		g_ram[(ushort)(DAT_003d + 1)] = g_ram[(ushort)(DAT_003d + 1)] | 0x44;
		return;
	}
	if((g_ram[(ushort)(DAT_003d + 1)] & 0x40) != 0) {
		g_ram[(ushort)(DAT_003d + 1)] = g_ram[(ushort)(DAT_003d + 1)] & 0xbb;
	}
	return;
}



void FUN_1766(void)

{
	if((DAT_000a & 1) != 0) {
		return;
	}
	DAT_0064 = 4;
	cart_script_vm();
	DAT_0064 = DAT_0064 + -1;
	do {
		if(g_ram[(ushort)(byte)(DAT_0064 + 0x24)] != 0) {
			cart_script_vm();
		}
		DAT_0064 = DAT_0064 + -1;
	} while(-1 < DAT_0064);
	return;
}



/*
 * Opcode $FE pre-cull (guest ~$18A5): walk pool head, FUN_35f7 types
 * $10..$1D, stop at type>$1D or list end. Ghidra exited only on type>$1D;
 * cold-seed pools (types <=$0F) spun forever. FUN_35f7 already sets $3D
 * to next -- skip FUN_366b after a cull.
 */
static void goz_script_fe_cull_10_1d(void)
{
	byte typ;

	FUN_2ff4();
	for(;;) {
		typ = g_ram[(ushort)(DAT_003d + 2)];
		if(typ > 0x1d)
			break;
		if(typ > 0x0f) {
			FUN_35f7();
			if((byte)(DAT_003d >> 8) == 0)
				break;
			continue;
		}
		FUN_366b();
		if(DAT_3689 == 0)
			break;
	}
}

// WARNING: Globals starting with '_' overlap smaller symbols at the same address

/*
 * cart_script_vm - cart/script bytecode interpreter (shared LAB_1794 body).
 *
 * Guest: FUN_1784 ($1784). Fetches bytes via FUN_19a5; opcode 0xFB and
 * siblings mutate guest RAM / spawn / timers. Ghidra cloned the shared
 * LAB_1794 loop into cart_script_vm_19c2/19d1/19e5/1a04 (different prologues).
 *
 * Spawn place (guest $1812..$1855): after FUN_3420, BCC writes X=$C8 and
 * script Y (+$9D). Types $0C..$0F only get an extra FUN_368a first.
 * Opcode $FC sets $0B then refetches; $0B path walks $10..$1D then back.
 * Opcode $FE (guest $17A5->$18CE): cull $10..$1D, then $8D=5 / 5x FUN_191c.
 * Guest BCS after $366B (next hi==0 / DAT_3689) aborts to LAB_1794.
 */
// FUN_1784
void cart_script_vm(void)

{
	int vm_ops = 0;
	byte sp_a; /* Ghidra register0x22: 6502 SP PHA/PLA slot */
	// byte *pbVar1; /* Ghidra stack pointer - used by commented BADSPACEBASE */
	byte bVar2;
	char cVar3;
	undefined1 uVar4;
	char cVar5;

	if((DAT_000e != 0) ||
		(cVar5 = g_ram[(ushort)(byte)(DAT_0064 + 0x8e)] + -1,
			g_ram[(ushort)(byte)(DAT_0064 + 0x8e)] = cVar5, cVar5 != 0)) {
		return;
	}
	DAT_35f6 = 1;
LAB_1794:
	do {
		if(++vm_ops > 4096)
			return;

		while(true) {
			while(true) {
				// g_ram[(ushort)((short)register0x22 + -1)] = 0x97;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x17;
				bVar2 = FUN_19a5();
				if(bVar2 != 0xfb) break;
				// g_ram[(ushort)((short)register0x22 + -1)] = 0x9a;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
				bVar2 = FUN_19a5();
				if((char)bVar2 < 0) {
					sp_a = bVar2 & 0x7f;
					// g_ram[(ushort)((short)register0x22 + -2)] = 0xb2;
					// g_ram[(ushort)((short)register0x22 + -1)] = 0x18;
					bVar2 = FUN_19a5();
					if((DAT_0044 >> 8) != 0) {
						g_ram[(ushort)(DAT_0044 + (ushort)sp_a)] =
							bVar2 ^ g_ram[(ushort)(DAT_0044 + (ushort)sp_a)];
					}
				}
				else {
					sp_a = bVar2;
					// g_ram[(ushort)((short)register0x22 + -2)] = 0xa2;
					// g_ram[(ushort)((short)register0x22 + -1)] = 0x18;
					uVar4 = FUN_19a5();
					if((DAT_0044 >> 8) != 0) {
						g_ram[(ushort)(DAT_0044 + (ushort)sp_a)] = uVar4;
					}
				}
			}
			if(bVar2 != 0xfd) break;
			cVar5 = 0;
			do {
				sp_a = cVar5;
				// g_ram[(ushort)((short)register0x22 + -2)] = 0x8a;
				// g_ram[(ushort)((short)register0x22 + -1)] = 0x18;
				cVar3 = FUN_19a5();
				bVar2 = sp_a;
				g_ram[(ushort)(0x0340 + (ushort)(bVar2))] = (byte)(cVar3);
				cVar5 = bVar2 + 1;
			} while(cVar3 != -1);
			DAT_0028 = 0;
		}
		if(bVar2 != 0xfe) {
			if(bVar2 == 0xff) {
				if(DAT_0064 != 4) {
					g_ram[(ushort)(byte)(DAT_0064 + 0x24)] = 0;
					return;
				}
				DAT_000e = 1;
				DAT_0010 = 0x13;
				return;
			}
			if(bVar2 == 0xf1) {
				cart_script_vm_19c2();
				return;
			}
			if((bVar2 < 0xf8) && (0xf3 < bVar2)) {
				cart_script_vm_19d1(bVar2);
				return;
			}
			if(bVar2 == 0xfc) {
				DAT_000b = 1;
			}
			else {
				if(bVar2 == 0xf3) {
					cart_script_vm_19e5();
					return;
				}
				if(bVar2 == 0xf2) {
					cart_script_vm_1a04();
					return;
				}
				uVar4 = 0xf7 < bVar2;
				if((bool)uVar4) {
					DAT_35f6 = bVar2 + 8;
				}
				else {
					sp_a = bVar2;
					if(DAT_000b == 0) {
						DAT_003d = CONCAT11(DAT_0040, DAT_003f);
					}
					else {
						DAT_000b = 0;
						// g_ram[(ushort)((short)register0x22 + -2)] = 0xeb;
						// g_ram[(ushort)((short)register0x22 + -1)] = 0x17;
						FUN_2ff4();
						do {
							FUN_366b();
							/* Guest BCS after $366B: no next -> eat params */
							if(DAT_3689 == 0)
								goto LAB_1821;
						} while((g_ram[(ushort)(DAT_003d + 2)] < 0x1e) &&
							(0xf < g_ram[(ushort)(DAT_003d + 2)]));
						FUN_368a();
					}
					bVar2 = sp_a;
					if(bVar2 == 0xb) {
LAB_1821:
						FUN_19a5();
						bVar2 = FUN_19a5();
					}
					else {
						/*
						 * Guest $1812: CPY #$10 BCS skip; CPY #$0C BCC skip;
						 * else FUN_368a — only types $0C..$0F.
						 * Then JSR $3420 / BCC place (CLC=ok). Ghidra wrongly
						 * reused "type>$0F" as the BCC and skipped X=$C8/Y
						 * placement for $66/$2D/$5F/$7C — default Y=$A2,
						 * false $EC, missing gate t$7C at script Y.
						 */
						if(bVar2 < 0x10 && bVar2 >= 0x0c) {
							sp_a = bVar2;
							FUN_368a();
							bVar2 = sp_a;
						}
						FUN_3420(bVar2);
						if(DAT_00f7 == 0)
							goto LAB_1821; /* SEC — alloc fail, eat Y/delay */
						_DAT_00f6[7] = 200;
						_DAT_00f6[8] = 0;
						uVar4 = FUN_19a5();
						_DAT_00f6[9] = uVar4;
						bVar2 = FUN_19a5();
						sp_a = bVar2;
						_DAT_00f6[10] = (byte)((bVar2 & 0x80) != 0);
						bVar2 = _DAT_00f6[9];
						_DAT_00f6[9] = bVar2 + 0x9d;
						_DAT_00f6[10] = _DAT_00f6[10] + (0x62 < bVar2);
						DAT_0044 = CONCAT11(DAT_00f7, DAT_00f6);
						bVar2 = sp_a;
					}
					g_ram[(ushort)(byte)(DAT_0064 + 0x8e)] = bVar2 & 0x7f;
					if((bVar2 & 0x7f) != 0) {
						return;
					}
				}
			}
			goto LAB_1794;
		}
		// g_ram[(ushort)((short)register0x22 + -1)] = 0xd1;
		// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
		goz_script_fe_cull_10_1d();
		/* Opcode $FE (guest $18CE): $8D=5 / 5x FUN_191c. Guest $18F6 BCS
		 * is $366B next-hi==0 (DAT_3689), not the cull-loop type flag. */
		DAT_008d = 5;
		g_ram[0x8d] = 5;
		while(true) {
			// g_ram[(ushort)((short)register0x22 + -1)] = 0xec;
			// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
			FUN_191c();
			DAT_008d = DAT_008d + -1;
			g_ram[0x8d] = (byte)DAT_008d;
			if(DAT_008d == 0) break;
			// g_ram[(ushort)((short)register0x22 + -1)] = 0xf3;
			// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
			FUN_2ff4();
			while(true) {
				// g_ram[(ushort)((short)register0x22 + -1)] = 0xf6;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
				FUN_366b();
				if(DAT_3689 == 0)
					goto LAB_1794;
				cVar5 = 1;
				if((0x1d < g_ram[(ushort)(DAT_003d + 2)]) ||
					(cVar5 = 0xf < g_ram[(ushort)(DAT_003d + 2)], !(bool)cVar5)) break;
				// g_ram[(ushort)((short)register0x22 + -1)] = 9;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x19;
				FUN_1b02(0xd8);
			}
		}
	} while(true);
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
	if((DAT_000a & 4) != 0)
		return;
	DAT_0382 = (char)(DAT_0382 + 1);
	g_ram[0x0382] = (byte)DAT_0382;
	DAT_0043 = (char)(DAT_0043 - 1);
	if(DAT_0043 != 0)
		return;
	FUN_191c();
}

void FUN_191c(void)

{
	ushort head = GOZ_POOL_BASE;

	DAT_0043 = 0x50;
	FUN_2ff4(); /* $3D = $4450 */
	FUN_366b();
	/* Guest always spawns here; if next was stale and $3D never advanced,
	 * $347D would insert before the head and orphan the new object — and
	 * can scramble ZP via back==0. Skip this beat rather than corrupt. */
	if(DAT_003d == head)
		return;
	DAT_00a3 = 0;
	FUN_1935();
	DAT_00a3 = 4;
	FUN_1935();
}

/*
 * FUN_1935 - dequeue one $0340 entry and FUN_347d (guest $1935).
 *   Y=$28; LDA $0340,Y; if $FF, Y=0 retry (guest BRA; we bound wraps)
 *   INY / STY $28; type=(A&$3F)+$10; $35F6=2; JSR $347D
 *   on CC: merge (A>>2)&$30 into (+0); place X/Y from $1985/$198D/$1995/$199D
 *   index = ((A>>2)&$30)>>4 | $A3
 */
void FUN_1935(void)

{
	byte q;
	byte idx;
	byte bits;
	int guard;

	guard = 0;
	for(;;) {
		q = g_ram[(ushort)(0x0340 + DAT_0028)];
		if(q != 0xff)
			break;
		DAT_0028 = 0;
		if(++guard > 16)
			return;
	}
	DAT_0028 = (byte)(DAT_0028 + 1);

	DAT_35f6 = 2;
	g_ram[0x35f6] = 2;
	FUN_347d((byte)((q & 0x3f) + 0x10));
	/* Guest BCS -> RTS (leaves PHA on stack!); we just fail cleanly. */
	if(DAT_00f7 == 0)
		return;

	bits = (byte)((q >> 2) & 0x30);
	_DAT_00f6[0] = (byte)(_DAT_00f6[0] | bits);
	idx = (byte)((bits >> 4) | DAT_00a3);
	_DAT_00f6[7] = g_ram[(ushort)(0x1985 + idx)];
	_DAT_00f6[8] = g_ram[(ushort)(0x198d + idx)];
	_DAT_00f6[9] = g_ram[(ushort)(0x1995 + idx)];
	_DAT_00f6[10] = g_ram[(ushort)(0x199d + idx)];
}



undefined1 FUN_19a5(void)

{
	byte bVar1;
	undefined1 uVar2;

	if(DAT_0064 == 4) {
		/* LDA (DAT_0030) / INC pointer $30/$31 */
		uVar2 = *GUEST_PTR(DAT_0030);
		DAT_0030 = DAT_0030 + 1;
		return uVar2;
	}
	bVar1 = g_ram[(ushort)(byte)(DAT_0064 + 0x94)];
	g_ram[(ushort)(byte)(DAT_0064 + 0x94)] = g_ram[(ushort)(byte)(DAT_0064 + 0x94)] + 1;
	return g_ram[(ushort)(bVar1 + 0x200)];
}



// WARNING: Globals starting with '_' overlap smaller symbols at the same address

/*
 * cart_script_vm_19c2 - script VM entry: read flag byte, FUN_0968, then LAB_1794.
 * Guest: FUN_19c2 ($19c2). Same bytecode loop as cart_script_vm.
 */
// FUN_19c2
void cart_script_vm_19c2(void)

{
	int vm_ops = 0;
	byte sp_a; /* Ghidra register0x22: 6502 SP PHA/PLA slot */
	// byte *pbVar1; /* Ghidra stack pointer - used by commented BADSPACEBASE */
	byte bVar2;
	char cVar3;
	undefined1 uVar4;
	char cVar5;
	byte bStack0000;

	bStack0000 = FUN_19a5();
	FUN_0968(bStack0000 & 0x7f);
	DAT_0007 = bStack0000;
LAB_1794:
	do {
		if(++vm_ops > 4096)
			return;

		while(true) {
			while(true) {
				// g_ram[(ushort)((short)register0x22 + -1)] = 0x97;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x17;
				bVar2 = FUN_19a5();
				if(bVar2 != 0xfb) break;
				// g_ram[(ushort)((short)register0x22 + -1)] = 0x9a;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
				bVar2 = FUN_19a5();
				if((char)bVar2 < 0) {
					sp_a = bVar2 & 0x7f;
					// g_ram[(ushort)((short)register0x22 + -2)] = 0xb2;
					// g_ram[(ushort)((short)register0x22 + -1)] = 0x18;
					bVar2 = FUN_19a5();
					if((DAT_0044 >> 8) != 0) {
						g_ram[(ushort)(DAT_0044 + (ushort)sp_a)] =
							bVar2 ^ g_ram[(ushort)(DAT_0044 + (ushort)sp_a)];
					}
				}
				else {
					sp_a = bVar2;
					// g_ram[(ushort)((short)register0x22 + -2)] = 0xa2;
					// g_ram[(ushort)((short)register0x22 + -1)] = 0x18;
					uVar4 = FUN_19a5();
					if((DAT_0044 >> 8) != 0) {
						g_ram[(ushort)(DAT_0044 + (ushort)sp_a)] = uVar4;
					}
				}
			}
			if(bVar2 != 0xfd) break;
			cVar5 = 0;
			do {
				sp_a = cVar5;
				// g_ram[(ushort)((short)register0x22 + -2)] = 0x8a;
				// g_ram[(ushort)((short)register0x22 + -1)] = 0x18;
				cVar3 = FUN_19a5();
				bVar2 = sp_a;
				g_ram[(ushort)(0x0340 + (ushort)(bVar2))] = (byte)(cVar3);
				cVar5 = bVar2 + 1;
			} while(cVar3 != -1);
			DAT_0028 = 0;
		}
		if(bVar2 != 0xfe) {
			if(bVar2 == 0xff) {
				if(DAT_0064 != 4) {
					g_ram[(ushort)(byte)(DAT_0064 + 0x24)] = 0;
					return;
				}
				DAT_000e = 1;
				DAT_0010 = 0x13;
				return;
			}
			if(bVar2 == 0xf1) {
				cart_script_vm_19c2();
				return;
			}
			if((bVar2 < 0xf8) && (0xf3 < bVar2)) {
				cart_script_vm_19d1(bVar2);
				return;
			}
			if(bVar2 == 0xfc) {
				DAT_000b = 1;
			}
			else {
				if(bVar2 == 0xf3) {
					cart_script_vm_19e5();
					return;
				}
				if(bVar2 == 0xf2) {
					cart_script_vm_1a04();
					return;
				}
				uVar4 = 0xf7 < bVar2;
				if((bool)uVar4) {
					DAT_35f6 = bVar2 + 8;
				}
				else {
					sp_a = bVar2;
					if(DAT_000b == 0) {
						DAT_003d = CONCAT11(DAT_0040, DAT_003f);
					}
					else {
						DAT_000b = 0;
						// g_ram[(ushort)((short)register0x22 + -2)] = 0xeb;
						// g_ram[(ushort)((short)register0x22 + -1)] = 0x17;
						FUN_2ff4();
						do {
							FUN_366b();
							/* Guest BCS after $366B: no next -> eat params */
							if(DAT_3689 == 0)
								goto LAB_1821;
						} while((g_ram[(ushort)(DAT_003d + 2)] < 0x1e) &&
							(0xf < g_ram[(ushort)(DAT_003d + 2)]));
						FUN_368a();
					}
					bVar2 = sp_a;
					if(bVar2 == 0xb) {
LAB_1821:
						FUN_19a5();
						bVar2 = FUN_19a5();
					}
					else {
						/*
						 * Guest $1812: CPY #$10 BCS skip; CPY #$0C BCC skip;
						 * else FUN_368a — only types $0C..$0F.
						 * Then JSR $3420 / BCC place (CLC=ok). Ghidra wrongly
						 * reused "type>$0F" as the BCC and skipped X=$C8/Y
						 * placement for $66/$2D/$5F/$7C — default Y=$A2,
						 * false $EC, missing gate t$7C at script Y.
						 */
						if(bVar2 < 0x10 && bVar2 >= 0x0c) {
							sp_a = bVar2;
							FUN_368a();
							bVar2 = sp_a;
						}
						FUN_3420(bVar2);
						if(DAT_00f7 == 0)
							goto LAB_1821; /* SEC — alloc fail, eat Y/delay */
						_DAT_00f6[7] = 200;
						_DAT_00f6[8] = 0;
						uVar4 = FUN_19a5();
						_DAT_00f6[9] = uVar4;
						bVar2 = FUN_19a5();
						sp_a = bVar2;
						_DAT_00f6[10] = (byte)((bVar2 & 0x80) != 0);
						bVar2 = _DAT_00f6[9];
						_DAT_00f6[9] = bVar2 + 0x9d;
						_DAT_00f6[10] = _DAT_00f6[10] + (0x62 < bVar2);
						DAT_0044 = CONCAT11(DAT_00f7, DAT_00f6);
						bVar2 = sp_a;
					}
					g_ram[(ushort)(byte)(DAT_0064 + 0x8e)] = bVar2 & 0x7f;
					if((bVar2 & 0x7f) != 0) {
						return;
					}
				}
			}
			goto LAB_1794;
		}
		// g_ram[(ushort)((short)register0x22 + -1)] = 0xd1;
		// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
		goz_script_fe_cull_10_1d();
		/* Opcode $FE (guest $18CE): $8D=5 / 5x FUN_191c. Guest $18F6 BCS
		 * is $366B next-hi==0 (DAT_3689), not the cull-loop type flag. */
		DAT_008d = 5;
		g_ram[0x8d] = 5;
		while(true) {
			// g_ram[(ushort)((short)register0x22 + -1)] = 0xec;
			// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
			FUN_191c();
			DAT_008d = DAT_008d + -1;
			g_ram[0x8d] = (byte)DAT_008d;
			if(DAT_008d == 0) break;
			// g_ram[(ushort)((short)register0x22 + -1)] = 0xf3;
			// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
			FUN_2ff4();
			while(true) {
				// g_ram[(ushort)((short)register0x22 + -1)] = 0xf6;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
				FUN_366b();
				if(DAT_3689 == 0)
					goto LAB_1794;
				cVar5 = 1;
				if((0x1d < g_ram[(ushort)(DAT_003d + 2)]) ||
					(cVar5 = 0xf < g_ram[(ushort)(DAT_003d + 2)], !(bool)cVar5)) break;
				// g_ram[(ushort)((short)register0x22 + -1)] = 9;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x19;
				FUN_1b02(0xd8);
			}
		}
	} while(true);
}



// WARNING: Globals starting with '_' overlap smaller symbols at the same address

/*
 * cart_script_vm_19d1 - script VM entry: init a timer/slot from param, then LAB_1794.
 * Guest: FUN_19d1 ($19d1). Same bytecode loop as cart_script_vm.
 */
// FUN_19d1
void cart_script_vm_19d1(char param_1)

{
	int vm_ops = 0;
	byte sp_a; /* Ghidra register0x22: 6502 SP PHA/PLA slot */
	// byte *pbVar1; /* Ghidra stack pointer - used by commented BADSPACEBASE */
	byte bVar2;
	char cVar3;
	undefined1 uVar4;
	char cVar5;
	char cStack0000;

	cStack0000 = param_1 + 12;
	uVar4 = FUN_19a5();
	g_ram[(ushort)(byte)(cStack0000 + 0x94)] = uVar4;
	g_ram[(ushort)(byte)(cStack0000 + 0x24)] = 1;
	g_ram[(ushort)(byte)(cStack0000 + 0x8e)] = 1;
LAB_1794:
	do {
		if(++vm_ops > 4096)
			return;

		while(true) {
			while(true) {
				// g_ram[(ushort)((short)register0x22 + -1)] = 0x97;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x17;
				bVar2 = FUN_19a5();
				if(bVar2 != 0xfb) break;
				// g_ram[(ushort)((short)register0x22 + -1)] = 0x9a;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
				bVar2 = FUN_19a5();
				if((char)bVar2 < 0) {
					sp_a = bVar2 & 0x7f;
					// g_ram[(ushort)((short)register0x22 + -2)] = 0xb2;
					// g_ram[(ushort)((short)register0x22 + -1)] = 0x18;
					bVar2 = FUN_19a5();
					if((DAT_0044 >> 8) != 0) {
						g_ram[(ushort)(DAT_0044 + (ushort)sp_a)] =
							bVar2 ^ g_ram[(ushort)(DAT_0044 + (ushort)sp_a)];
					}
				}
				else {
					sp_a = bVar2;
					// g_ram[(ushort)((short)register0x22 + -2)] = 0xa2;
					// g_ram[(ushort)((short)register0x22 + -1)] = 0x18;
					uVar4 = FUN_19a5();
					if((DAT_0044 >> 8) != 0) {
						g_ram[(ushort)(DAT_0044 + (ushort)sp_a)] = uVar4;
					}
				}
			}
			if(bVar2 != 0xfd) break;
			cVar5 = 0;
			do {
				sp_a = cVar5;
				// g_ram[(ushort)((short)register0x22 + -2)] = 0x8a;
				// g_ram[(ushort)((short)register0x22 + -1)] = 0x18;
				cVar3 = FUN_19a5();
				bVar2 = sp_a;
				g_ram[(ushort)(0x0340 + (ushort)(bVar2))] = (byte)(cVar3);
				cVar5 = bVar2 + 1;
			} while(cVar3 != -1);
			DAT_0028 = 0;
		}
		if(bVar2 != 0xfe) {
			if(bVar2 == 0xff) {
				if(DAT_0064 != 4) {
					g_ram[(ushort)(byte)(DAT_0064 + 0x24)] = 0;
					return;
				}
				DAT_000e = 1;
				DAT_0010 = 0x13;
				return;
			}
			if(bVar2 == 0xf1) {
				cart_script_vm_19c2();
				return;
			}
			if((bVar2 < 0xf8) && (0xf3 < bVar2)) {
				cart_script_vm_19d1(bVar2);
				return;
			}
			if(bVar2 == 0xfc) {
				DAT_000b = 1;
			}
			else {
				if(bVar2 == 0xf3) {
					cart_script_vm_19e5();
					return;
				}
				if(bVar2 == 0xf2) {
					cart_script_vm_1a04();
					return;
				}
				uVar4 = 0xf7 < bVar2;
				if((bool)uVar4) {
					DAT_35f6 = bVar2 + 8;
				}
				else {
					sp_a = bVar2;
					if(DAT_000b == 0) {
						DAT_003d = CONCAT11(DAT_0040, DAT_003f);
					}
					else {
						DAT_000b = 0;
						// g_ram[(ushort)((short)register0x22 + -2)] = 0xeb;
						// g_ram[(ushort)((short)register0x22 + -1)] = 0x17;
						FUN_2ff4();
						do {
							FUN_366b();
							/* Guest BCS after $366B: no next -> eat params */
							if(DAT_3689 == 0)
								goto LAB_1821;
						} while((g_ram[(ushort)(DAT_003d + 2)] < 0x1e) &&
							(0xf < g_ram[(ushort)(DAT_003d + 2)]));
						FUN_368a();
					}
					bVar2 = sp_a;
					if(bVar2 == 0xb) {
LAB_1821:
						FUN_19a5();
						bVar2 = FUN_19a5();
					}
					else {
						/*
						 * Guest $1812: CPY #$10 BCS skip; CPY #$0C BCC skip;
						 * else FUN_368a — only types $0C..$0F.
						 * Then JSR $3420 / BCC place (CLC=ok). Ghidra wrongly
						 * reused "type>$0F" as the BCC and skipped X=$C8/Y
						 * placement for $66/$2D/$5F/$7C — default Y=$A2,
						 * false $EC, missing gate t$7C at script Y.
						 */
						if(bVar2 < 0x10 && bVar2 >= 0x0c) {
							sp_a = bVar2;
							FUN_368a();
							bVar2 = sp_a;
						}
						FUN_3420(bVar2);
						if(DAT_00f7 == 0)
							goto LAB_1821; /* SEC — alloc fail, eat Y/delay */
						_DAT_00f6[7] = 200;
						_DAT_00f6[8] = 0;
						uVar4 = FUN_19a5();
						_DAT_00f6[9] = uVar4;
						bVar2 = FUN_19a5();
						sp_a = bVar2;
						_DAT_00f6[10] = (byte)((bVar2 & 0x80) != 0);
						bVar2 = _DAT_00f6[9];
						_DAT_00f6[9] = bVar2 + 0x9d;
						_DAT_00f6[10] = _DAT_00f6[10] + (0x62 < bVar2);
						DAT_0044 = CONCAT11(DAT_00f7, DAT_00f6);
						bVar2 = sp_a;
					}
					g_ram[(ushort)(byte)(DAT_0064 + 0x8e)] = bVar2 & 0x7f;
					if((bVar2 & 0x7f) != 0) {
						return;
					}
				}
			}
			goto LAB_1794;
		}
		// g_ram[(ushort)((short)register0x22 + -1)] = 0xd1;
		// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
		goz_script_fe_cull_10_1d();
		/* Opcode $FE (guest $18CE): $8D=5 / 5x FUN_191c. Guest $18F6 BCS
		 * is $366B next-hi==0 (DAT_3689), not the cull-loop type flag. */
		DAT_008d = 5;
		g_ram[0x8d] = 5;
		while(true) {
			// g_ram[(ushort)((short)register0x22 + -1)] = 0xec;
			// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
			FUN_191c();
			DAT_008d = DAT_008d + -1;
			g_ram[0x8d] = (byte)DAT_008d;
			if(DAT_008d == 0) break;
			// g_ram[(ushort)((short)register0x22 + -1)] = 0xf3;
			// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
			FUN_2ff4();
			while(true) {
				// g_ram[(ushort)((short)register0x22 + -1)] = 0xf6;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
				FUN_366b();
				if(DAT_3689 == 0)
					goto LAB_1794;
				cVar5 = 1;
				if((0x1d < g_ram[(ushort)(DAT_003d + 2)]) ||
					(cVar5 = 0xf < g_ram[(ushort)(DAT_003d + 2)], !(bool)cVar5)) break;
				// g_ram[(ushort)((short)register0x22 + -1)] = 9;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x19;
				FUN_1b02(0xd8);
			}
		}
	} while(true);
}



// WARNING: Globals starting with '_' overlap smaller symbols at the same address

/*
 * cart_script_vm_19e5 - script VM entry: copy a byte block to $0200 page, then LAB_1794.
 * Guest: FUN_19e5 ($19e5). Same bytecode loop as cart_script_vm.
 */
// FUN_19e5
void cart_script_vm_19e5(void)

{
	int vm_ops = 0;
	byte sp_a; /* Ghidra register0x22: 6502 SP PHA/PLA slot */
	// byte *pbVar1; /* Ghidra stack pointer - used by commented BADSPACEBASE */
	char cVar2;
	undefined1 uVar3;
	char cVar4;
	byte bVar5;
	byte bStack0000;

	DAT_00a4 = FUN_19a5();
	bVar5 = 0;
	do {
		bStack0000 = bVar5;
		uVar3 = FUN_19a5();
		g_ram[(ushort)(bStack0000 + 0x200)] = uVar3;
		bVar5 = bStack0000 + 1;
		DAT_00a4 = DAT_00a4 + -1;
	} while(DAT_00a4 != 0);
	DAT_0024 = 0;
	DAT_0025 = 0;
	DAT_0026 = 0;
	DAT_0027 = 0;
	DAT_00a4 = 0;
LAB_1794:
	do {
		if(++vm_ops > 4096)
			return;

		while(true) {
			while(true) {
				// g_ram[(ushort)((short)register0x22 + -1)] = 0x97;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x17;
				bVar5 = FUN_19a5();
				if(bVar5 != 0xfb) break;
				// g_ram[(ushort)((short)register0x22 + -1)] = 0x9a;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
				bVar5 = FUN_19a5();
				if((char)bVar5 < 0) {
					sp_a = bVar5 & 0x7f;
					// g_ram[(ushort)((short)register0x22 + -2)] = 0xb2;
					// g_ram[(ushort)((short)register0x22 + -1)] = 0x18;
					bVar5 = FUN_19a5();
					if((DAT_0044 >> 8) != 0) {
						g_ram[(ushort)(DAT_0044 + (ushort)sp_a)] =
							bVar5 ^ g_ram[(ushort)(DAT_0044 + (ushort)sp_a)];
					}
				}
				else {
					sp_a = bVar5;
					// g_ram[(ushort)((short)register0x22 + -2)] = 0xa2;
					// g_ram[(ushort)((short)register0x22 + -1)] = 0x18;
					uVar3 = FUN_19a5();
					if((DAT_0044 >> 8) != 0) {
						g_ram[(ushort)(DAT_0044 + (ushort)sp_a)] = uVar3;
					}
				}
			}
			if(bVar5 != 0xfd) break;
			cVar4 = 0;
			do {
				sp_a = cVar4;
				// g_ram[(ushort)((short)register0x22 + -2)] = 0x8a;
				// g_ram[(ushort)((short)register0x22 + -1)] = 0x18;
				cVar2 = FUN_19a5();
				bVar5 = sp_a;
				g_ram[(ushort)(0x0340 + (ushort)(bVar5))] = (byte)(cVar2);
				cVar4 = bVar5 + 1;
			} while(cVar2 != -1);
			DAT_0028 = 0;
		}
		if(bVar5 != 0xfe) {
			if(bVar5 == 0xff) {
				if(DAT_0064 != 4) {
					g_ram[(ushort)(byte)(DAT_0064 + 0x24)] = 0;
					return;
				}
				DAT_000e = 1;
				DAT_0010 = 0x13;
				return;
			}
			if(bVar5 == 0xf1) {
				cart_script_vm_19c2();
				return;
			}
			if((bVar5 < 0xf8) && (0xf3 < bVar5)) {
				cart_script_vm_19d1(bVar5);
				return;
			}
			if(bVar5 == 0xfc) {
				DAT_000b = 1;
			}
			else {
				if(bVar5 == 0xf3) {
					cart_script_vm_19e5();
					return;
				}
				if(bVar5 == 0xf2) {
					cart_script_vm_1a04();
					return;
				}
				uVar3 = 0xf7 < bVar5;
				if((bool)uVar3) {
					DAT_35f6 = bVar5 + 8;
				}
				else {
					sp_a = bVar5;
					if(DAT_000b == 0) {
						DAT_003d = CONCAT11(DAT_0040, DAT_003f);
					}
					else {
						DAT_000b = 0;
						// g_ram[(ushort)((short)register0x22 + -2)] = 0xeb;
						// g_ram[(ushort)((short)register0x22 + -1)] = 0x17;
						FUN_2ff4();
						do {
							FUN_366b();
							/* Guest BCS after $366B: no next -> eat params */
							if(DAT_3689 == 0)
								goto LAB_1821;
						} while((g_ram[(ushort)(DAT_003d + 2)] < 0x1e) &&
							(0xf < g_ram[(ushort)(DAT_003d + 2)]));
						FUN_368a();
					}
					bVar5 = sp_a;
					if(bVar5 == 0xb) {
LAB_1821:
						FUN_19a5();
						bVar5 = FUN_19a5();
					}
					else {
						/*
						 * Guest $1812: types $0C..$0F get FUN_368a; then
						 * JSR $3420 / BCC place (see cart_script_vm note).
						 */
						if(bVar5 < 0x10 && bVar5 >= 0x0c) {
							sp_a = bVar5;
							FUN_368a();
							bVar5 = sp_a;
						}
						FUN_3420(bVar5);
						if(DAT_00f7 == 0)
							goto LAB_1821;
						_DAT_00f6[7] = 200;
						_DAT_00f6[8] = 0;
						uVar3 = FUN_19a5();
						_DAT_00f6[9] = uVar3;
						bVar5 = FUN_19a5();
						sp_a = bVar5;
						_DAT_00f6[10] = (byte)((bVar5 & 0x80) != 0);
						bVar5 = _DAT_00f6[9];
						_DAT_00f6[9] = bVar5 + 0x9d;
						_DAT_00f6[10] = _DAT_00f6[10] + (0x62 < bVar5);
						DAT_0044 = CONCAT11(DAT_00f7, DAT_00f6);
						bVar5 = sp_a;
					}
					g_ram[(ushort)(byte)(DAT_0064 + 0x8e)] = bVar5 & 0x7f;
					if((bVar5 & 0x7f) != 0) {
						return;
					}
				}
			}
			goto LAB_1794;
		}
		// g_ram[(ushort)((short)register0x22 + -1)] = 0xd1;
		// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
		goz_script_fe_cull_10_1d();
		/* Opcode $FE (guest $18CE): $8D=5 / 5x FUN_191c. Guest $18F6 BCS
		 * is $366B next-hi==0 (DAT_3689), not the cull-loop type flag. */
		DAT_008d = 5;
		g_ram[0x8d] = 5;
		while(true) {
			// g_ram[(ushort)((short)register0x22 + -1)] = 0xec;
			// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
			FUN_191c();
			DAT_008d = DAT_008d + -1;
			g_ram[0x8d] = (byte)DAT_008d;
			if(DAT_008d == 0) break;
			// g_ram[(ushort)((short)register0x22 + -1)] = 0xf3;
			// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
			FUN_2ff4();
			while(true) {
				// g_ram[(ushort)((short)register0x22 + -1)] = 0xf6;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
				FUN_366b();
				if(DAT_3689 == 0)
					goto LAB_1794;
				cVar4 = 1;
				if((0x1d < g_ram[(ushort)(DAT_003d + 2)]) ||
					(cVar4 = 0xf < g_ram[(ushort)(DAT_003d + 2)], !(bool)cVar4)) break;
				// g_ram[(ushort)((short)register0x22 + -1)] = 9;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x19;
				FUN_1b02(0xd8);
			}
		}
	} while(true);
}



// WARNING: Globals starting with '_' overlap smaller symbols at the same address

/*
 * cart_script_vm_1a04 - script VM entry: store one byte to slot+0x94, then LAB_1794.
 * Guest: FUN_1a04 ($1a04). Same bytecode loop as cart_script_vm.
 */
// FUN_1a04
void cart_script_vm_1a04(void)

{
	int vm_ops = 0;
	byte sp_a; /* Ghidra register0x22: 6502 SP PHA/PLA slot */
	// byte *pbVar1; /* Ghidra stack pointer - used by commented BADSPACEBASE */
	byte bVar2;
	char cVar3;
	undefined1 uVar4;
	char cVar5;

	uVar4 = FUN_19a5();
	g_ram[(ushort)(byte)(DAT_0064 + 0x94)] = uVar4;
LAB_1794:
	do {
		if(++vm_ops > 4096)
			return;

		while(true) {
			while(true) {
				// g_ram[(ushort)((short)register0x22 + -1)] = 0x97;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x17;
				bVar2 = FUN_19a5();
				if(bVar2 != 0xfb) break;
				// g_ram[(ushort)((short)register0x22 + -1)] = 0x9a;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
				bVar2 = FUN_19a5();
				if((char)bVar2 < 0) {
					sp_a = bVar2 & 0x7f;
					// g_ram[(ushort)((short)register0x22 + -2)] = 0xb2;
					// g_ram[(ushort)((short)register0x22 + -1)] = 0x18;
					bVar2 = FUN_19a5();
					if((DAT_0044 >> 8) != 0) {
						g_ram[(ushort)(DAT_0044 + (ushort)sp_a)] =
							bVar2 ^ g_ram[(ushort)(DAT_0044 + (ushort)sp_a)];
					}
				}
				else {
					sp_a = bVar2;
					// g_ram[(ushort)((short)register0x22 + -2)] = 0xa2;
					// g_ram[(ushort)((short)register0x22 + -1)] = 0x18;
					uVar4 = FUN_19a5();
					if((DAT_0044 >> 8) != 0) {
						g_ram[(ushort)(DAT_0044 + (ushort)sp_a)] = uVar4;
					}
				}
			}
			if(bVar2 != 0xfd) break;
			cVar5 = 0;
			do {
				sp_a = cVar5;
				// g_ram[(ushort)((short)register0x22 + -2)] = 0x8a;
				// g_ram[(ushort)((short)register0x22 + -1)] = 0x18;
				cVar3 = FUN_19a5();
				bVar2 = sp_a;
				g_ram[(ushort)(0x0340 + (ushort)(bVar2))] = (byte)(cVar3);
				cVar5 = bVar2 + 1;
			} while(cVar3 != -1);
			DAT_0028 = 0;
		}
		if(bVar2 != 0xfe) {
			if(bVar2 == 0xff) {
				if(DAT_0064 != 4) {
					g_ram[(ushort)(byte)(DAT_0064 + 0x24)] = 0;
					return;
				}
				DAT_000e = 1;
				DAT_0010 = 0x13;
				return;
			}
			if(bVar2 == 0xf1) {
				cart_script_vm_19c2();
				return;
			}
			if((bVar2 < 0xf8) && (0xf3 < bVar2)) {
				cart_script_vm_19d1(bVar2);
				return;
			}
			if(bVar2 == 0xfc) {
				DAT_000b = 1;
			}
			else {
				if(bVar2 == 0xf3) {
					cart_script_vm_19e5();
					return;
				}
				if(bVar2 == 0xf2) {
					cart_script_vm_1a04();
					return;
				}
				uVar4 = 0xf7 < bVar2;
				if((bool)uVar4) {
					DAT_35f6 = bVar2 + 8;
				}
				else {
					sp_a = bVar2;
					if(DAT_000b == 0) {
						DAT_003d = CONCAT11(DAT_0040, DAT_003f);
					}
					else {
						DAT_000b = 0;
						// g_ram[(ushort)((short)register0x22 + -2)] = 0xeb;
						// g_ram[(ushort)((short)register0x22 + -1)] = 0x17;
						FUN_2ff4();
						do {
							FUN_366b();
							/* Guest BCS after $366B: no next -> eat params */
							if(DAT_3689 == 0)
								goto LAB_1821;
						} while((g_ram[(ushort)(DAT_003d + 2)] < 0x1e) &&
							(0xf < g_ram[(ushort)(DAT_003d + 2)]));
						FUN_368a();
					}
					bVar2 = sp_a;
					if(bVar2 == 0xb) {
LAB_1821:
						FUN_19a5();
						bVar2 = FUN_19a5();
					}
					else {
						/*
						 * Guest $1812: CPY #$10 BCS skip; CPY #$0C BCC skip;
						 * else FUN_368a — only types $0C..$0F.
						 * Then JSR $3420 / BCC place (CLC=ok). Ghidra wrongly
						 * reused "type>$0F" as the BCC and skipped X=$C8/Y
						 * placement for $66/$2D/$5F/$7C — default Y=$A2,
						 * false $EC, missing gate t$7C at script Y.
						 */
						if(bVar2 < 0x10 && bVar2 >= 0x0c) {
							sp_a = bVar2;
							FUN_368a();
							bVar2 = sp_a;
						}
						FUN_3420(bVar2);
						if(DAT_00f7 == 0)
							goto LAB_1821; /* SEC — alloc fail, eat Y/delay */
						_DAT_00f6[7] = 200;
						_DAT_00f6[8] = 0;
						uVar4 = FUN_19a5();
						_DAT_00f6[9] = uVar4;
						bVar2 = FUN_19a5();
						sp_a = bVar2;
						_DAT_00f6[10] = (byte)((bVar2 & 0x80) != 0);
						bVar2 = _DAT_00f6[9];
						_DAT_00f6[9] = bVar2 + 0x9d;
						_DAT_00f6[10] = _DAT_00f6[10] + (0x62 < bVar2);
						DAT_0044 = CONCAT11(DAT_00f7, DAT_00f6);
						bVar2 = sp_a;
					}
					g_ram[(ushort)(byte)(DAT_0064 + 0x8e)] = bVar2 & 0x7f;
					if((bVar2 & 0x7f) != 0) {
						return;
					}
				}
			}
			goto LAB_1794;
		}
		// g_ram[(ushort)((short)register0x22 + -1)] = 0xd1;
		// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
		goz_script_fe_cull_10_1d();
		/* Opcode $FE (guest $18CE): $8D=5 / 5x FUN_191c. Guest $18F6 BCS
		 * is $366B next-hi==0 (DAT_3689), not the cull-loop type flag. */
		DAT_008d = 5;
		g_ram[0x8d] = 5;
		while(true) {
			// g_ram[(ushort)((short)register0x22 + -1)] = 0xec;
			// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
			FUN_191c();
			DAT_008d = DAT_008d + -1;
			g_ram[0x8d] = (byte)DAT_008d;
			if(DAT_008d == 0) break;
			// g_ram[(ushort)((short)register0x22 + -1)] = 0xf3;
			// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
			FUN_2ff4();
			while(true) {
				// g_ram[(ushort)((short)register0x22 + -1)] = 0xf6;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x18;
				FUN_366b();
				if(DAT_3689 == 0)
					goto LAB_1794;
				cVar5 = 1;
				if((0x1d < g_ram[(ushort)(DAT_003d + 2)]) ||
					(cVar5 = 0xf < g_ram[(ushort)(DAT_003d + 2)], !(bool)cVar5)) break;
				// g_ram[(ushort)((short)register0x22 + -1)] = 9;
				// g_ram[(ushort)((short)register0x22 + 0x10000)] = 0x19;
				FUN_1b02(0xd8);
			}
		}
	} while(true);
}



/*
 * FUN_1a45 - force-load type template from cart (guest $1A45).
 * STA $E2 / JSR $15B5 / BRA $1A58 (no "already loaded" check).
 */
void FUN_1a45(undefined1 param_1)

{
	DAT_00e2 = (char)param_1;
	FUN_15b5((char)param_1);
	FUN_1a58();
	return;
}



/*
 * FUN_1a4c - load type template from cart if slot empty (guest $1A4C).
 * A = type id. Table slot ($4C) hi!=0 => already loaded, RTS.
 * Else fall into FUN_1a58.
 */
void FUN_1a4c(char param_1)

{
	DAT_00e2 = param_1;
	FUN_15b5(param_1);
	/* LDY #1 / LDA ($4C),Y / BEQ $1A58 / RTS */
	if(_DAT_004c[1] != 0)
		return;
	FUN_1a58();
	return;
}



/*
 * FUN_1a58 - cart-load type body into $4E/$4F and relocate (guest $1A58).
 * 42c9(type+1) / 4161 seek / store dest into ($4C) + $F6 / 41d3 fill.
 * Then relocate words at +0/+2 via FUN_1aaa (or stub $14D8 if +0 is 0).
 * Guest JMP $0501 if fill end >= $C034 -- port logs and returns.
 */
void FUN_1a58(void)

{
	byte x;

	x = FUN_42c9((byte)(DAT_00e2 + 1));
	FUN_4161(DAT_4312, x, DAT_4313);

	/* Publish current $4E/$4F dest into type slot and $F6/$F7 */
	_DAT_004c[0] = DAT_004e;
	_DAT_004c[1] = DAT_004f;
	DAT_00f6 = DAT_004e;
	DAT_00f7 = (char)DAT_004f;
	_DAT_00f6 = GUEST_PTR(CONCAT11(DAT_004f, DAT_004e));
	g_ram[0xf6] = DAT_00f6;
	g_ram[0xf7] = (byte)DAT_00f7;

	FUN_41d3(1, DAT_004e, DAT_004f);

	/* 41FE leaves end ptr in $00/$01; guest STX $4E / STY $4F */
	DAT_004e = (byte)DAT_0000;
	DAT_004f = (byte)DAT_0001;
	g_ram[0x4e] = DAT_004e;
	g_ram[0x4f] = DAT_004f;

	/*
	 * CPY #$C0 / BEQ; BCC relocate; else JMP $0501.
	 * Y==$C0: CPX #$34 / BCS $0501.
	 * => fatal if end >= $C034.
	 */
	if((byte)DAT_004f > 0xc0 ||
		((byte)DAT_004f == 0xc0 && DAT_004e >= 0x34))
		return;

	/* ORA words at +0; if zero stub $14D8 then relocate +2 only */
	if(_DAT_00f6[0] == 0 && _DAT_00f6[1] == 0) {
		_DAT_00f6[0] = 0xd8;
		_DAT_00f6[1] = 0x14;
		FUN_1aaa(2);
		return;
	}
	FUN_1aaa(0);
	FUN_1aaa(2);
	return;
}



/*
 * FUN_1aaa - add $F6/$F7 to word at ($F6),Y then DEC hi (guest $1AAA).
 * Relocates a pointer stored relative to the load base. Y = 0 or 2.
 */
void FUN_1aaa(byte param_1)

{
	ushort base;
	byte lo;
	byte hi;
	byte nlo;
	byte carry;

	base = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
	lo = g_ram[(ushort)(base + param_1)];
	hi = g_ram[(ushort)(base + param_1 + 1)];
	carry = CARRY1(lo, DAT_00f6);
	nlo = (byte)(lo + DAT_00f6);
	/* ADC $F7 then DEC A */
	hi = (byte)(hi + (byte)DAT_00f7 + carry - 1);
	g_ram[(ushort)(base + param_1)] = nlo;
	g_ram[(ushort)(base + param_1 + 1)] = hi;
	return;
}



/*
 * FUN_1afe - add signed 8-bit delta to GoObj Y word (+9/+10).
 *
 * Guest $1AFE: LDY #9 / BRA $1B04 into shared body with FUN_1b02
 * ($1B02: LDY #7 then same ADC ($3D),Y word). Ghidra often shows these
 * as separate full copies; one leaf, Y selects axis.
 */
// FUN_1afe
void FUN_1afe(byte param_1)

{
	byte bVar1;

	DAT_00a8 = 0;
	if((char)param_1 < 0) {
		DAT_00a8 = -1;
	}
	bVar1 = g_ram[(ushort)(DAT_003d + 9)];
	g_ram[(ushort)(DAT_003d + 9)] = param_1 + bVar1;
	g_ram[(ushort)(DAT_003d + 10)] = DAT_00a8 + g_ram[(ushort)(DAT_003d + 10)] + CARRY1(param_1, bVar1);
	return;
}

/*
 * FUN_1bad - copy parent HPOS/VPOS ($3D) onto child ($F6). Guest $1BAD.
 *
 * Asm is a dual-entry leaf (Ghidra mis-splits it):
 *   $1BAD: LDY #7 / JSR $1BB4 / LDY #9 / fall into $1BB4 / RTS
 *   $1BB4: LDA ($3D),Y / STA ($F6),Y / INY / same / RTS
 * So one word-copy routine is used twice: JSR for +7/+8 (X), fall-through
 * for +9/+10 (Y). Not a switch. Twin reverse at $1BBE/$1BC5 ($F6->$3D).
 * Same BRA-skip pattern as $1AFE/$1B02 (Y=#9 BRA / Y=#7 shared body).
 */
// FUN_1bad
void FUN_1bad(void)
{
	byte *src = GUEST_PTR(DAT_003d);
	byte *dst = _DAT_00f6;

	/* Both words: guest JSR $1BB4 then fall-through $1BB4 */
	dst[7] = src[7];
	dst[8] = src[8];
	dst[9] = src[9];
	dst[10] = src[10];
}

/*
 * FUN_1b19 - add signed 8-bit delta to child Y ($F6+9). Guest $1B19.
 */
// FUN_1b19
void FUN_1b19(byte delta)
{
	byte *dst = _DAT_00f6;
	byte lo;

	DAT_00a8 = 0;
	if((char)delta < 0)
		DAT_00a8 = -1;
	lo = dst[9];
	dst[9] = (byte)(lo + delta);
	dst[10] = (byte)(dst[10] + (byte)DAT_00a8 + CARRY1(delta, lo));
}

/*
 * FUN_1b1d - add signed 8-bit delta to child X ($F6+7). Guest $1B1D.
 */
// FUN_1b1d
void FUN_1b1d(byte delta)
{
	byte *dst = _DAT_00f6;
	byte lo;

	DAT_00a8 = 0;
	if((char)delta < 0)
		DAT_00a8 = -1;
	lo = dst[7];
	dst[7] = (byte)(lo + delta);
	dst[8] = (byte)(dst[8] + (byte)DAT_00a8 + CARRY1(delta, lo));
}



/*
 * FUN_2f48 - spawn typed child near parent. Guest $2F48.
 * B-fire path: A=0 X=$0E Y=$06/$08 -> alloc t$05, place, +$24=A (0).
 * Returns 1 if SEC (fail), 0 if CLC (ok).
 */
// FUN_2f48
byte FUN_2f48(byte a_flag, byte x_off, byte y_off)
{
	DAT_00c7 = a_flag;
	if(DAT_001b != 0) {
		return 1;
	}
	if(a_flag != 0) {
		if((byte)DAT_0061 >= 0x19) {
			return 1;
		}
	}
	else if((byte)DAT_0061 >= 0x24) {
		return 1;
	}

	DAT_35f6 = 1;
	FUN_347d(5);
	if(DAT_00f7 == 0) {
		DAT_35f6 = 0;
		return 1;
	}
	FUN_1bad();
	FUN_1b19(y_off);
	FUN_1b1d(x_off);
	_DAT_00f6[0x24] = DAT_00c7;
	DAT_35f6 = 0;
	return 0;
}

/*
 * FUN_276e - guest $276E. STY $48 / STX $49; (+5/+6) = ($4A)+$48:$49 - $100
 * (ADC lo/hi then DEC A on hi). X=1,Y=$E3 => type_rec+$E3 SPRIMAGE.
 * Sister $2784 writes ($F6) instead (t$69 tentacle pen).
 */
// FUN_276e
void FUN_276e(byte y_lo, byte x_hi)
{
	byte *obj = GUEST_PTR(DAT_003d);
	ushort base = (ushort)DAT_004a;
	ushort add = (ushort)(y_lo | ((ushort)x_hi << 8));
	ushort r = (ushort)(base + add - 0x100);

	obj[5] = (byte)r;
	obj[6] = (byte)(r >> 8);
}

/*
 * FUN_2772 - guest $2772. Same as $276E but addend already in $48/$49.
 * t$56 crystals use this after loading upright/diagonal pen offsets.
 */
// FUN_2772
void FUN_2772(void)
{
	FUN_276e(g_ram[0x48], g_ram[0x49]);
}

/*
 * FUN_2784 - guest $2784. Like $276E but SPRIMAGE lands on child ($F6).
 * t$69: LDX#1 LDY#$C0 after spawn → type_rec+$01C0-$100 on tentacles.
 */
// FUN_2784
void FUN_2784(byte y_lo, byte x_hi)
{
	byte *child = GUEST_PTR(CONCAT11((byte)DAT_00f7, DAT_00f6));
	ushort base = (ushort)DAT_004a;
	ushort add = (ushort)(y_lo | ((ushort)x_hi << 8));
	ushort r = (ushort)(base + add - 0x100);

	child[5] = (byte)r;
	child[6] = (byte)(r >> 8);
}

/*
 * goz_hitlist_register - shared body of guest $2F84 / $2F88.
 * INC $61; $62C8/$62EC,X = $3D; FUN_11a3; $63A0,X=$EC;
 * if $EC==0: store clipped extents $6310/$6358/$6334/$637C,X.
 * X is pre-INC $61 (slot index). Exhaust/laser kill: hostiles FUN_1fff
 * walk these AABBs (not player $0368 / FUN_2349 — godmode-safe).
 */
static byte goz_hitlist_register(byte x)
{
	DAT_0061 = (char)(x + 1);
	g_ram[0x61] = (byte)DAT_0061;

	g_ram[(ushort)(0x62c8 + x)] = (byte)DAT_003d;
	g_ram[(ushort)(0x62ec + x)] = (byte)(DAT_003d >> 8);
	DAT_0041 = DAT_003d;
	FUN_11a3();
	g_ram[(ushort)(0x63a0 + x)] = DAT_00ec;
	if(DAT_00ec != 0)
		return 0;
	g_ram[(ushort)(0x6310 + x)] = DAT_00e8;
	g_ram[(ushort)(0x6358 + x)] = DAT_00ea;
	g_ram[(ushort)(0x6334 + x)] = DAT_00e9;
	g_ram[(ushort)(0x637c + x)] = DAT_00eb;
	return 0;
}

/*
 * FUN_2f84 - guest $2F84. Same register as $2F88 but skips $61>=$1F
 * free/abort (BRA into INC). Used by t$03 exhaust and active t$04 shield.
 */
// FUN_2f84
byte FUN_2f84(void)
{
	return goz_hitlist_register((byte)DAT_0061);
}

/*
 * FUN_2f88 - guest $2F88. Register current obj in per-frame hit list.
 *   if $61>=$1F: FUN_35f7 + strip AI return (host: return 1, caller RTS)
 *   else shared register body.
 */
// FUN_2f88
byte FUN_2f88(void)
{
	byte x = (byte)DAT_0061;

	if(x >= 0x1f) {
		FUN_35f7();
		return 1;
	}
	return goz_hitlist_register(x);
}

/*
 * FUN_1aba - guest $1ABA. Add 16-bit vel at +$22/+23 into frac at
 * Y/Y+1 (usually +$20), then add (delta_hi - old_hi_nibble)/16 into
 * position word at X (9=Y, 7=X). Used by bomb gravity $2878.
 */
// FUN_1aba
void FUN_1aba(byte pos_off, byte frac_off)
{
	byte *obj = GUEST_PTR(DAT_003d);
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
	carry = CARRY1(lo, obj[a6]);
	obj[a6] = (byte)(lo + obj[a6]);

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
}

/*
 * FUN_2878 - guest $2878. Bomb gravity for t$05 AI:
 *   word +$22/+23 += $0200; then FUN_1aba(pos=Y+9, frac=+$20).
 */
// FUN_2878
void FUN_2878(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	ushort vel = (ushort)(obj[0x22] | (obj[0x23] << 8));

	vel = (ushort)(vel + 0x0200);
	obj[0x22] = (byte)vel;
	obj[0x23] = (byte)(vel >> 8);
	FUN_1aba(9, 0x20);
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
	byte *obj = GUEST_PTR(DAT_003d);
	byte st;
	byte v;

	if(DAT_00e5 != 0) {
		FUN_35f7();
		return;
	}
	st = obj[0x24];
	if(st == 0) {
		FUN_1b02(3);
		FUN_2878();
		FUN_276e(0xE3, 1);
		FUN_2f88();
		return;
	}
	st = (byte)(st - 1);
	if(st == 0) {
		FUN_276e(0xB8, 1);
		FUN_1b02(7);
		FUN_2f88();
		return;
	}
	st = (byte)(st - 1);
	if(st == 0) {
		FUN_276e(0x29, 2);
		v = (byte)(obj[0x1f] + 2);
		if(v < 0x50)
			obj[0x1f] = v;
		obj[0x0e] = v;
		obj[0x1b] = v;
		obj[0x1d] = v;
		obj[0x0d] = 0;
		obj[0x1c] = 4;
		obj[0x1e] = 4;
		obj[0] = 0x45;
		obj[0x0f] = 7;
		obj[0x10] = 0xc0;
		FUN_1b02(7);
		FUN_2f88();
		return;
	}
	/* +$24 >= 3 */
	FUN_276e(0x31, 2);
	obj[0x1d] = 0;
	if((DAT_0008 & 1) == 0)
		obj[0x0e] = (byte)(obj[0x0e] + 1);
	obj[0x1b] = (byte)(obj[0x0e] << 2);
	FUN_1afe(0xFD);
	FUN_2f88();
}

/*
 * FUN_3018 - guest $3018. XOR child ($F6) SPRCTL0 with (rng<<2)&$30 —
 * random HFLIP/VFLIP bits on new explosion sparks.
 */
// FUN_3018
void FUN_3018(void)
{
	byte *child = _DAT_00f6;
	byte bits = (byte)((FUN_1fa0() << 2) & 0x30);

	child[0] = (byte)(child[0] ^ bits);
}

/*
 * FUN_1b59 - guest $1B59. Place child ($F6) at parent ($3D) AABB center.
 * Guest $1B78: FUN_1167/$11A3 screen box; if $EC==0:
 *   Y = mid(top,bot) + $9D, X = mid(left,right); else FUN_1BAD.
 * Same midpoint as goz_24a8. Fixes t$36 frog death sparks (and other
 * large-body $3058/$3031 callers) that Phase 0 put at origin+(10,-6).
 */
// FUN_1b59
void FUN_1b59(void)
{
	byte *child = _DAT_00f6;
	byte mid;
	ushort wy;
	ushort wx;

	DAT_0041 = DAT_003d;
	g_ram[0x41] = (byte)DAT_003d;
	g_ram[0x42] = (byte)(DAT_003d >> 8);
	FUN_11a3();
	if(DAT_00ec != 0) {
		FUN_1bad();
		return;
	}
	/* $F3:$F4 = mid(top,bot)+$9D; $F1 = mid(left,right); $F2=0 */
	mid = (byte)(DAT_00e8 + ((byte)(DAT_00ea - DAT_00e8) >> 1));
	wy = (ushort)(mid + 0x9d);
	wx = (ushort)(DAT_00eb + ((byte)(DAT_00e9 - DAT_00eb) >> 1));
	child[9] = (byte)wy;
	child[10] = (byte)(wy >> 8);
	child[7] = (byte)wx;
	child[8] = 0;
}

/*
 * FUN_3058 - spawn t$07 explosion FX (guest $3058).
 * Alloc via FUN_3420(Y=7), +$1F=9, FUN_3018 (CTL0 flicker), FUN_1B59
 * (AABB-center place). Phase 0 used FUN_1bad + (10,-6) -- wrong for large
 * bodies (t$36 frog: guest center is ~+28X/+23Y vs that stub; blasts sat
 * high/left of the body).
 */
// FUN_3058
byte FUN_3058(void)
{
	byte saved = DAT_35f6;

	DAT_35f6 = 3;
	FUN_1cad(1);
	/* Guest $3058: JSR $3420 / BCS fail (carry). Host: DAT_00f7==0 = fail. */
	FUN_3420(7);
	if(DAT_00f7 == 0) {
		DAT_35f6 = saved;
		return 1;
	}
	_DAT_00f6[0x1f] = 9;
	FUN_3018();
	FUN_1b59();
	DAT_35f6 = saved;
	return 0;
}

/*
 * FUN_3031 - guest $3031. Sister of $3058 for FUN_1FC1 ($BC!=0):
 * SFX $02, FUN_3420(7), child +$20=2, FUN_1B59 then FUN_3018.
 */
// FUN_3031
byte FUN_3031(void)
{
	byte saved = DAT_35f6;

	DAT_35f6 = 3;
	FUN_1cad(2);
	FUN_3420(7);
	if(DAT_00f7 == 0) {
		DAT_35f6 = saved;
		return 1;
	}
	_DAT_00f6[0x20] = 2;
	FUN_1b59();
	FUN_3018();
	DAT_35f6 = saved;
	return 0;
}

/*
 * FUN_3080 - guest $3080. Tiny bomb-death FX for FUN_1FFF typ==$05:
 * SFX #0, FUN_3420(7), copy bomb X/Y into child, child +$20=1 +$1F=3.
 * Leaves $F6 on the bomb so caller FUN_362a frees the bomb (not the FX).
 * Was wrongly approximated by FUN_3031 (left $F6 on FX; bomb survived).
 */
// FUN_3080
byte FUN_3080(void)
{
	byte saved = DAT_35f6;
	byte blo = DAT_00f6;
	byte bhi = (byte)DAT_00f7;
	byte *bomb;
	byte *fx;

	DAT_35f6 = 3;
	FUN_1cad(0);
	FUN_3420(7);
	if(DAT_00f7 == 0) {
		DAT_00f6 = blo;
		DAT_00f7 = (char)bhi;
		_DAT_00f6 = GUEST_PTR(CONCAT11(bhi, blo));
		g_ram[0xf6] = blo;
		g_ram[0xf7] = bhi;
		DAT_35f6 = saved;
		return 1;
	}
	fx = _DAT_00f6;
	bomb = GUEST_PTR(CONCAT11(bhi, blo));
	fx[7] = bomb[7];
	fx[8] = bomb[8];
	fx[9] = bomb[9];
	fx[10] = bomb[10];
	fx[0x20] = 1;
	fx[0x1f] = 3;
	/* restore $F6 = bomb for caller FUN_362a */
	DAT_00f6 = blo;
	DAT_00f7 = (char)bhi;
	_DAT_00f6 = bomb;
	g_ram[0xf6] = blo;
	g_ram[0xf7] = bhi;
	DAT_35f6 = saved;
	return 0;
}

/*
 * FUN_3026 - guest $3026. Player-damage blast (from $2294 while $3D=player):
 * $35F6=4, BRA into $3031 body after SFX -- FUN_3420(7), +$20=2, $1B59,
 * $3018. No SFX here ($2294 plays #$0E x3 after $36C6). Kind +$20=2 drives
 * ai_scale_6cc8 LUT pulse (IMG $6D1D on stages where t$07 tmpl AI=$6CC8).
 */
// FUN_3026
byte FUN_3026(void)
{
	byte saved = DAT_35f6;

	DAT_35f6 = 4;
	FUN_3420(7);
	if(DAT_00f7 == 0) {
		DAT_35f6 = saved;
		return 1;
	}
	_DAT_00f6[0x20] = 2;
	FUN_1b59();
	FUN_3018();
	DAT_35f6 = saved;
	return 0;
}

/*
 * FUN_31fc - guest $31FC. Y = phase field; INC & $0F → phase; HSIZ/VSIZ lo
 * from $3213/$321B (16-entry breathe tables). Blobs use +$1F; t$62 chase +$22.
 */
// FUN_31fc
void FUN_31fc(byte phase_off)
{
	static const byte s_hsiz_lo[16] = {
		0, 10, 15, 30, 50, 70, 90, 100, 100, 90, 70, 50, 30, 15, 10, 0
	};
	static const byte s_vsiz_lo[16] = {
		100, 90, 70, 50, 30, 15, 10, 0, 0, 10, 15, 30, 50, 70, 90, 100
	};
	byte *obj = GUEST_PTR(DAT_003d);
	byte phase = (byte)((obj[phase_off] + 1) & 0x0f);

	obj[phase_off] = phase;
	obj[0x0b] = s_hsiz_lo[phase];
	obj[0x0d] = s_vsiz_lo[phase];
}

/* Guest $315E: A=H/VSIZ lo, X=hi → obj +$0B..+$0E. */
static void FUN_315e(byte lo, byte hi)
{
	byte *obj = GUEST_PTR(DAT_003d);

	obj[0x0b] = lo;
	obj[0x0d] = lo;
	obj[0x0c] = hi;
	obj[0x0e] = hi;
}

/* Guest $3170: like $315E but write child ($F6). */
static void FUN_3170(byte lo, byte hi)
{
	byte *child = _DAT_00f6;

	child[0x0b] = lo;
	child[0x0d] = lo;
	child[0x0c] = hi;
	child[0x0e] = hi;
}

/*
 * FUN_1a0e - guest $1A0E. Gate used by pickup weapons ($653F t$0E, kin).
 *   X = type(+2) - $0C; zp $70,X (byte wrap: t$07 -> $6B).
 *   $70,X==0 -> return 0 (Z set / main path).
 *   else if +$1F!=0 -> return 1 (alt path).
 *   else FUN_35f7 + return 2 (freed; guest also PLA PLA to skip AI RTS).
 */
// FUN_1a0e
byte FUN_1a0e(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte slot = (byte)(obj[2] - 0x0C);

	if(g_ram[(byte)(0x70 + slot)] == 0)
		return 0;
	if(obj[0x1f] != 0)
		return 1;
	FUN_35f7();
	return 2;
}

/*
 * FUN_1a28 - guest $1A28 (pickup claim: t$0E/$0C/$0D/$0F).
 * Guest: LDA +$08 (X hi); BMI -> FUN_35f7 (off-list / negative X page).
 * Else set $70,X=1 and +$1F=1 for type-12 slot (X = type-$0C).
 * t$0E → $72 (also freezes SEBB t$1F emitters once claimed).
 */
// FUN_1a28
void FUN_1a28(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte slot;

	if((obj[8] & 0x80) != 0) {
		FUN_35f7();
		return;
	}
	slot = (byte)(obj[2] - 0x0C);
	if(g_ram[(byte)(0x70 + slot)] != 0)
		return;
	g_ram[(byte)(0x70 + slot)] = 1;
	obj[0x1f] = 1;
}

/*
 * ai_vlaser_653f - guest t$0E @$653F (SEBB vertical laser pickup).
 * Unclaimed ($72==0): touch $2349 → SFX+$1A28 claim; else $1FFF and
 * Y+1 every 4 frames (slow drift down). Claimed: anti-cull; spring hover
 * at player+(9,-7) via $28ED×2; FUN_21aa ROF → FUN_2f48(A=3) t$05 with
 * +$24=3 (upward VSIZ beam in ai_shot_7053); JMP $2F84 hitlist.
 * (Was mislabeled as t$07 bomb FX — t$07 is $6CC8 scale pulse.)
 */
static void goz_28ed(byte dx, byte dy);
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
			if((DAT_0008 & 3) == 0)
				FUN_1afe(1);
			return;
		}
		FUN_1cad(4);
		FUN_1a28();
	}

	DAT_0065 = (char)(DAT_0065 + 1);
	if((byte)DAT_001d != 0) {
		FUN_35f7();
		return;
	}
	if((byte)DAT_0010 != 0) {
		FUN_1afe(0xFE);
		return;
	}

	dx = 9;
	dy = 0xf9; /* -7: hover above ship */
	if(DAT_0013 != 0) {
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
 * ai_scale_6cc8 - guest t$00 AI @$6CC8 (was mislabeled as bomb).
 * DEC +$1F; while >=0 write HSIZ/VSIZ lo from LUTs $2FFD/$3003/$3006+$300F
 * by +$20; $FF..$FD clear a pen; else FUN_35f7. Scale pulse only.
 */
// FUN_6cc8 (AI vector; not a Ghidra FUN_ name in dump)
void ai_scale_6cc8(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte t;
	byte x;
	byte v;
	byte kind;

	t = obj[0x1f] - 1;
	obj[0x1f] = t;
	if((char)t >= 0) {
		x = t;
		kind = obj[0x20];
		if(kind == 0) {
			v = g_ram[(ushort)(0x2FFD + x)];
			obj[0x0b] = v;
			obj[0x0d] = v;
		}
		else if(kind == 1) {
			v = g_ram[(ushort)(0x3003 + x)];
			obj[0x0b] = v;
			obj[0x0d] = v;
		}
		else {
			v = g_ram[(ushort)(0x3006 + x)];
			obj[0x0b] = v;
			obj[0x0d] = v;
			v = g_ram[(ushort)(0x300F + x)];
			obj[0x0e] = v;
			obj[0x0c] = v;
		}
		return;
	}
	if(t >= 0xFD) {
		x = (byte)(t - 0xFD + 0x0F);
		obj[x] = 0;
		return;
	}
	FUN_35f7();
}

/*
 * FUN_1b02 - add signed 8-bit delta to GoObj X word (+7/+8).
 *
 * Guest $1B02. Sign-extends param into $A8, ADC into obj at ($3D)+7/+8.
 * Called from apply_joy_step ($2FC5) with delta = $2FD4[index].
 */
// FUN_1b02
void FUN_1b02(byte param_1)

{
	byte bVar1;

	DAT_00a8 = 0;
	if((char)param_1 < 0) {
		DAT_00a8 = -1;
	}
	bVar1 = g_ram[(ushort)(DAT_003d + 7)];
	g_ram[(ushort)(DAT_003d + 7)] = param_1 + bVar1;
	g_ram[(ushort)(DAT_003d + 8)] = DAT_00a8 + g_ram[(ushort)(DAT_003d + 8)] + CARRY1(param_1, bVar1);
	return;
}



/*
 * FUN_1b34 - typed spawn API (guest $1B34).
 * A=type, X/Y = place deltas. JSR $3420; on CC: FUN_1bad + FUN_1b19(Y) +
 * FUN_1b1d(X). Returns 1=SEC fail, 0=CLC ok. Spawner passes X=Y=0.
 */
// FUN_1b34
byte FUN_1b34(byte type, byte x_off, byte y_off)
{
	FUN_3420(type);
	if(DAT_00f7 == 0)
		return 1;
	FUN_1bad();
	FUN_1b19(y_off);
	FUN_1b1d(x_off);
	return 0;
}

/*
 * FUN_1fa0 - guest $1FA0 PRNG. LDA $1FA0,Y / EOR $15CC,Y / EOR $09 / INC $09.
 */
// FUN_1fa0
byte FUN_1fa0(void)
{
	byte y = g_ram[0x09];
	byte a = (byte)(g_ram[(ushort)(0x1FA0 + y)] ^ g_ram[(ushort)(0x15CC + y)] ^ y);
	g_ram[0x09] = (byte)(y + 1);
	return a;
}

/*
 * FUN_1faf - guest $1FAF PRNG (ANEX tentacle jitter).
 * INC $5F; on wrap INC $60&$7F; A = ($5F) EOR $5F EOR $60.
 */
// FUN_1faf
byte FUN_1faf(void)
{
	ushort p;

	g_ram[0x5f] = (byte)(g_ram[0x5f] + 1);
	if(g_ram[0x5f] == 0)
		g_ram[0x60] = (byte)((g_ram[0x60] + 1) & 0x7f);
	p = (ushort)(g_ram[0x5f] | ((ushort)g_ram[0x60] << 8));
	return (byte)(g_ram[p] ^ g_ram[0x5f] ^ g_ram[0x60]);
}

/*
 * FUN_1be0 - guest $1BE0. Spawn `count` objects of `type` at current ($3D)
 * xy via FUN_347d + FUN_1bad. Used by t$3B to birth t$3C tentacles.
 * Returns 1=SEC (stopped on alloc fail), 0=CLC all spawned.
 */
// FUN_1be0
byte FUN_1be0(byte count, byte type)
{
	while(count != 0) {
		FUN_347d(type);
		if(DAT_00f7 == 0)
			return 1;
		FUN_1bad();
		count = (byte)(count - 1);
	}
	return 0;
}

/*
 * ai_eye_75bd - guest t$3B @$75BD (ANEX boss eye).
 * Every frame: STA $0A=#5 (bit0+bit2 — stops script + listwalk scroll).
 * Publish xy to $D7/$D8/$D9 for arms. If +$1F!=0: spawn that many t$3C
 * via $1BE0 then RTS. Else drift/path; FUN_1FFF kill clears $0A.
 */
void ai_eye_75bd(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;
	byte a;

	a = (byte)((FUN_1fa0() << 2) & 0x30);
	obj[0] = (byte)(obj[0] ^ a);

	DAT_000a = 5;
	g_ram[0x0a] = 5;

	g_ram[0xd7] = obj[7];
	g_ram[0xd8] = obj[9];
	g_ram[0xd9] = obj[10];

	DAT_0065 = (char)(DAT_0065 + 1);

	n = obj[0x1f];
	if(n != 0) {
		obj[0x1f] = 0;
		(void)FUN_1be0(n, 0x3c);
		return;
	}

	if(obj[0x20] != 0)
		FUN_262f(0x10);
	else {
		FUN_1b02(0xfe);
		if(obj[7] < 0x50)
			obj[0x20] = 1;
	}

	if(FUN_1fff() != 0) {
		/* Guest: bomb ($6A==5 && $66==2) does not kill */
		if(!(DAT_006a == 5 && g_ram[0x66] == 2)) {
			FUN_2269(0x90);
			FUN_2269(0x90);
			(void)FUN_3031();
			DAT_000a = 0;
			g_ram[0x0a] = 0;
			FUN_1f93();
			return;
		}
	}
	FUN_2289();
}

/*
 * ai_arm_778d - guest t$3C @$778D (ANEX tentacle).
 * If $0A==0 (eye dead / unparked): score + explode + death.
 * Else snap to eye $D7/$D8/$D9, random jitter, bump + FUN_1FFF.
 */
void ai_arm_778d(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte dx;
	byte dy;
	byte t;
	byte f6;
	byte f7;

	DAT_0065 = (char)(DAT_0065 + 1);

	if(DAT_000a == 0) {
		FUN_2269(0x20);
		(void)FUN_3058();
		FUN_1f93();
		return;
	}

	obj[7] = g_ram[0xd7];
	obj[8] = 0;
	obj[9] = g_ram[0xd8];
	obj[10] = g_ram[0xd9];

	/* Signed jitter ~ (rng&$3F)-$20, then optional average axes */
	t = FUN_1faf();
	dx = (byte)((t & 0x3f) - 0x20);
	f6 = (byte)((char)dx >> 1); /* CMP#$80/ROR approx */

	t = FUN_1faf();
	dy = (byte)((t & 0x3f) - 0x20);
	f7 = (byte)((char)dy >> 1);

	if((FUN_1faf() & 2) == 0) {
		dx = f6;
		dy = (byte)(f7 + dy);
	} else if((FUN_1faf() & 2) == 0) {
		dy = f7;
		dx = (byte)(f6 + dx);
	}

	FUN_1b02(dy);
	FUN_1afe(dx);

	{
		byte flicker = (byte)((FUN_1fa0() << 2) & 0x30);
		obj[0] = (byte)(obj[0] ^ flicker);
	}

	FUN_2289();
	if(FUN_1fff() != 0) {
		if(DAT_006a == 5 && g_ram[0x66] == 2) {
			if(FUN_1fa0() >= 0x3c)
				return;
		}
		FUN_2269(0x20);
		(void)FUN_3058();
		FUN_1f93();
	}
}

/*
 * FUN_1b42 - guest $1B42. Like $1B34 but FUN_347d (insert before) + place.
 * Dragon head spawns t$30 segments with X/Y deltas (usually 0,0).
 */
// FUN_1b42
byte FUN_1b42(byte type, byte x_off, byte y_off)
{
	FUN_347d(type);
	if(DAT_00f7 == 0)
		return 1;
	FUN_1bad();
	FUN_1b19(y_off);
	FUN_1b1d(x_off);
	return 0;
}

/*
 * ai_dragon_75d8 - guest t$2F @$75D8 (BARE dragon head).
 * STA $0A=#5 (park scroll). If +$1F!=0 spawn that many t$30 via $1B42
 * with growing HSIZ. Path via tmpl+$C1 bit table + FUN_262B($15).
 * Multi-hit HP +$23; on death STZ $0A, stamp segment +$1F cascade, $1F93.
 */
void ai_dragon_75d8(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;
	byte b8;
	byte bit;
	byte a;
	byte *tab;

	DAT_000a = 5;
	g_ram[0x0a] = 5;
	DAT_0065 = (char)(DAT_0065 + 1);

	n = obj[0x1f];
	if(n != 0) {
		obj[0x1f] = 0;
		DAT_35f6 = 1;
		g_ram[0x35f6] = 1;
		b8 = 0x2d;
		g_ram[0xb8] = b8;
		while(n != 0) {
			if(FUN_1b42(0x30, 0, 0) != 0)
				break;
			_DAT_00f6[0x0b] = b8;
			_DAT_00f6[0x0d] = b8;
			a = (byte)(b8 >> 5);
			_DAT_00f6[0x1b] = a;
			_DAT_00f6[0x1c] = a;
			_DAT_00f6[0x1d] = a;
			_DAT_00f6[0x1e] = a;
			b8 = (byte)(b8 + 6);
			g_ram[0xb8] = b8;
			n = (byte)(n - 1);
		}
	}

	FUN_2762(0xc1);
	tab = _DAT_00f6;
	/* tmpl+$C1 bit table: pick path branch $B7 = 1 or 2 from +$20 */
	{
		byte v = tab[(byte)(obj[0x20] >> 3)];
		signed char i = (signed char)(obj[0x20] & 7);
		byte c = 0;
		do {
			c = (byte)((v >> 7) & 1);
			v = (byte)(v << 1);
			i = (signed char)(i - 1);
		} while(i >= 0);
		bit = (byte)(c + 1); /* guest ROL/AND#1/INC */
	}
	FUN_262b(0x15, bit);

	if(g_ram[0x6e] != 0) {
		byte lim = obj[0x21];
		a = (byte)(obj[0x20] + 1);
		if(a == lim)
			a = obj[0x22];
		obj[0x20] = a;
	}

	FUN_2289();
	if(FUN_1fff() == 0)
		return;

	/* Hit gates: +$24 or (laser $6A==5 && $66==0) or $6A==3 */
	if(obj[0x24] == 0) {
		if(DAT_006a == 3) {
			/* ok */
		} else if(DAT_006a == 5 && g_ram[0x66] == 0) {
			/* ok */
		} else {
			return;
		}
	}

	a = (byte)(obj[0x23] - 1);
	obj[0x23] = a;
	if(a != 0) {
		FUN_1cad(0x0d);
		FUN_2269(0x30);
		return;
	}

	DAT_000a = 0;
	g_ram[0x0a] = 0;
	FUN_2269(0x99);
	(void)FUN_3031();

	DAT_00f6 = (byte)DAT_003d;
	DAT_00f7 = (char)(DAT_003d >> 8);
	_DAT_00f6 = GUEST_PTR(DAT_003d);
	g_ram[0xf6] = DAT_00f6;
	g_ram[0xf7] = (byte)DAT_00f7;
	b8 = 1;
	g_ram[0xb8] = b8;
	for(;;) {
		if(FUN_239d() != 0)
			break;
		a = _DAT_00f6[2];
		if(a == 7)
			continue;
		if(a != 0x30)
			break;
		_DAT_00f6[0x1f] = b8;
		b8 = (byte)(b8 + 1);
		g_ram[0xb8] = b8;
	}
	FUN_1f93();
}

/*
 * ai_tail_77fa - guest t$30 @$77FA (BARE dragon body segment).
 * +$1F==$64: follow next $2F/$30 via $23A1 + $1BBE (snake trail).
 * Else DEC DEC; on negative: score, FX, free. Bump + laser always tested.
 */
void ai_tail_77fa(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte st;
	byte t;

	DAT_0065 = (char)(DAT_0065 + 1);
	FUN_2289();
	(void)FUN_1fff();

	st = obj[0x1f];
	if(st == 0x64) {
		DAT_00f6 = (byte)DAT_003d;
		DAT_00f7 = (char)(DAT_003d >> 8);
		_DAT_00f6 = GUEST_PTR(DAT_003d);
		g_ram[0xf6] = DAT_00f6;
		g_ram[0xf7] = (byte)DAT_00f7;
		for(;;) {
			if(FUN_23a1() != 0) {
				FUN_35f7();
				return;
			}
			t = _DAT_00f6[2];
			if(t == 7)
				continue;
			if(t == 0x2f || t == 0x30) {
				FUN_1bbe();
				return;
			}
			FUN_35f7();
			return;
		}
	}

	st = (byte)(st - 2);
	obj[0x1f] = st;
	if((char)st < 0) {
		FUN_2269(0x10);
		(void)FUN_3058();
		FUN_35f7();
	}
}

/*
 * Path bytecode VM (guest $261F / $262F / $2656).
 * Script in ($5B); index +$1A -> $6C; phase +$19.
 * Op hi-nibble selects handler; move ops apply dx/dy via FUN_1b02/1afe.
 * $2732: repeat count in op; exits VM most frames (sine step).
 */
static int path_vm_advance(byte count, byte stream_y)
{
	byte *obj = GUEST_PTR(DAT_003d);

	g_ram[0x46] = stream_y;
	if(count == 0) {
		obj[0x19] = 0;
		g_ram[0x6c] = stream_y;
		return 0; /* continue same frame */
	}
	if((byte)(count - 1) == obj[0x19]) {
		obj[0x19] = 0;
		obj[0x1a] = stream_y;
		g_ram[0x6c] = stream_y;
		return 1; /* exit VM */
	}
	obj[0x19] = (byte)(obj[0x19] + 1);
	obj[0x1a] = g_ram[0x6c];
	return 1; /* exit VM */
}

static int path_vm_op(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte op = g_ram[0x6d];
	byte x = (byte)((op >> 4) & 0x0E);
	byte y;
	byte dx, dy;

	switch(x) {
	case 0x00:
	case 0x02: {
		/* $266B: load mode word addend -> +5/+6 via $2772 */
		byte lo, hi;
		ushort sum;
		g_ram[0x49] = (byte)(op & 0x3F);
		g_ram[0x6c] = (byte)(g_ram[0x6c] + 1);
		y = g_ram[0x6c];
		g_ram[0x48] = g_ram[(ushort)(CONCAT11(g_ram[0x5c], g_ram[0x5b]) + y)];
		g_ram[0x6c] = (byte)(g_ram[0x6c] + 1);
		lo = (byte)DAT_004a;
		hi = (byte)((ushort)DAT_004a >> 8);
		sum = (ushort)(g_ram[0x48] + lo);
		obj[5] = (byte)sum;
		obj[6] = (byte)(g_ram[0x49] + hi + (sum >> 8) - 1);
		return 0;
	}
	case 0x04:
	case 0x06:
		/* $267C: optional dx / dy then advance */
		y = g_ram[0x6c];
		y = (byte)(y + 1);
		dx = g_ram[(ushort)(CONCAT11(g_ram[0x5c], g_ram[0x5b]) + y)];
		if(dx != 0)
			FUN_1b02(dx);
		y = (byte)(y + 1);
		dy = g_ram[(ushort)(CONCAT11(g_ram[0x5c], g_ram[0x5b]) + y)];
		if(dy != 0)
			FUN_1afe(dy);
		y = (byte)(y + 1);
		return path_vm_advance((byte)(op & 0x3F), y);
	case 0x08: {
		/*
		 * Guest $269A: merge op bits into CTL1 bit2 and CTL0 bits 5-4;
		 * if op&3: pull a word from stream and maybe write HSIZ (+$0B)
		 * and/or VSIZ (+$0D). Stub that only INC $6C desynced spawners
		 * whose scripts use this op (length 1 vs 1+2).
		 */
		byte merge;
		byte ctl;
		byte need;

		merge = (byte)(op & 0x04);
		ctl = (byte)(obj[1] & 0xfb);
		obj[1] = (byte)(ctl | merge);
		merge = (byte)((op << 1) & 0x30);
		ctl = (byte)(obj[0] & 0xcf);
		obj[0] = (byte)(ctl | merge);
		need = (byte)(op & 0x03);
		if(need != 0) {
			byte lo, hi;
			g_ram[0x6c] = (byte)(g_ram[0x6c] + 1);
			y = g_ram[0x6c];
			lo = g_ram[(ushort)(CONCAT11(g_ram[0x5c], g_ram[0x5b]) + y)];
			g_ram[0x6c] = (byte)(g_ram[0x6c] + 1);
			y = g_ram[0x6c];
			hi = g_ram[(ushort)(CONCAT11(g_ram[0x5c], g_ram[0x5b]) + y)];
			g_ram[0x46] = lo;
			g_ram[0x47] = hi;
			if((need & 1) != 0) {
				obj[0x0d] = lo;
				obj[0x0e] = hi;
			}
			if((need & 2) != 0) {
				obj[0x0b] = lo;
				obj[0x0c] = hi;
			}
		}
		g_ram[0x6c] = (byte)(g_ram[0x6c] + 1);
		return 0;
	}
	case 0x0A:
		/* $26F0: JSR $2458 tilt then wait */
		(void)0; /* tilt stub — fall through */
	case 0x0C:
		/* $26F3: wait / count only */
		y = (byte)(g_ram[0x6c] + 1);
		return path_vm_advance((byte)(op & 0x1F), y);
	case 0x0E: {
		/* $26FD: goto / conditional branch */
		byte dest, cond, b7;
		g_ram[0x6c] = (byte)(g_ram[0x6c] + 1);
		y = g_ram[0x6c];
		g_ram[0x6c] = (byte)(g_ram[0x6c] + 1);
		dest = g_ram[(ushort)(CONCAT11(g_ram[0x5c], g_ram[0x5b]) + y)];
		g_ram[0x46] = dest;
		cond = (byte)(op & 0x1F);
		if(cond == 0) {
			g_ram[0x6c] = dest;
			return 0;
		}
		if(cond == 0x1E) {
			g_ram[0x6e] = dest;
			return 0;
		}
		b7 = g_ram[0xb7];
		if(b7 == 2) {
			g_ram[0x6c] = dest;
			return 0;
		}
		/*
		 * Guest $26FD with $B7!=0 && $B7!=2 (dragon path pick $B7=1):
		 * single RTS back into FUN_262B's op loop — do NOT take dest, but
		 * also do NOT exit the VM. $6C is already past the goto; the next
		 * opcode runs this same call.
		 *
		 * Returning 1 here froze BARE's head on the first E1 when +$1A==0
		 * (spawn / reset). With $0A park killing world scroll, the head
		 * stayed at cart place X=$C8 — off the right edge, invisible.
		 */
		if(b7 != 0)
			return 0;
		/*
		 * Random branch (guest $26FD, $B7==0): take dest if (rng & cond)==0.
		 * On miss, fall through — same continue semantics as $B7==1.
		 */
		if((FUN_1fa0() & cond) == 0)
			g_ram[0x6c] = dest;
		return 0;
	}
	default:
		return 1;
	}
}

static void path_vm_run(void)
{
	int guard = 0;

	g_ram[0x6c] = GUEST_PTR(DAT_003d)[0x1a];
	do {
		byte y = g_ram[0x6c];
		ushort base = CONCAT11(g_ram[0x5c], g_ram[0x5b]);
		g_ram[0x6d] = g_ram[(ushort)(base + y)];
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
// FUN_261f
void FUN_261f(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte ylo;
	byte yhi;
	int flat_floor;

	g_ram[0x5b] = 0xFF;
	g_ram[0x5c] = 0x25;
	g_ram[0xb7] = 0;

	flat_floor = (obj[0x1f] == 0x29);
	ylo = obj[9];
	yhi = obj[10];
	/*
	 * If cursor already drifted into the bob block, snap back to the
	 * hold loop and the spawn Y ($5C + #$9D = $00F9 for `08 5c 00`).
	 */
	if(flat_floor && obj[0x1a] >= 8) {
		obj[0x1a] = 0;
		obj[0x19] = 0;
		ylo = 0xf9;
		yhi = 0;
	}
	path_vm_run();
	if(flat_floor) {
		obj[9] = ylo;
		obj[10] = yhi;
		if(obj[0x1a] >= 8) {
			obj[0x1a] = 0;
			obj[0x19] = 0;
		}
	}
}

/*
 * FUN_262f - guest $262F. Path VM at (type_record $4A) + A.
 * t$2D: LDA #$10 / JSR $262F -> script at tmpl+$10.
 */
// FUN_262f
void FUN_262f(byte a_off)
{
	FUN_262b(a_off, 0);
}

/*
 * FUN_262b - guest $262B. Like $262F but STX $B7 first (dragon path pick).
 */
// FUN_262b
void FUN_262b(byte a_off, byte b7)
{
	ushort base = (ushort)((ushort)DAT_004a + a_off);

	g_ram[0xb7] = b7;
	g_ram[0x6e] = 0;
	g_ram[0x5b] = (byte)base;
	g_ram[0x5c] = (byte)(base >> 8);
	path_vm_run();
}

/*
 * ai_face_75f5 - guest t$97 @$75F5 (secret level developer faces).
 * Shared SPRIMAGE $761F; five path scripts at type_rec+$10
 * (offs $15/$25/$2F/$39/$40). +$24==0: FUN_288f(+$25) bounce + SFX $04
 * on floor (staggered +$21/+23 phases). +$24=1..5: path VM only (no bounce).
 * Always bump + FUN_1fc9 #$99. Do not map AI to $761F (BASE t$5F).
 */
// FUN_75f5
void ai_face_75f5(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte sel = obj[0x24];
	ushort tab;
	byte off;

	FUN_2762(0x10);
	if(sel != 0) {
		tab = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
		off = g_ram[(ushort)(tab + (byte)(sel - 1))];
		FUN_262f(off);
	} else if(FUN_288f(obj[0x25]) != 0) {
		(void)FUN_1cad(0x04);
	}
	FUN_2289();
	FUN_1fc9(0x99);
}

/*
 * ai_hostile_7906 - guest t$2D @$7906 (BASE) / @$75E2 (STAR).
 * Same glue: path VM @$10, FUN_288f bounce/scale, bump, palette, $1FFF kill.
 * Motion difference is path bytes in the type record (STAR: mode/wait loop
 * + vertical bounce only -- no X sine steps in the script).
 */
void ai_hostile_7906(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte idx;
	byte score;

	FUN_262f(0x10);
	if(FUN_288f(obj[0x25]) != 0) {
		FUN_1cad(4);
		obj[0x0d] = 0x80;
		obj[0x0e] = 0x00;
	} else {
		obj[0x0d] = 0x00;
		obj[0x0e] = 0x01;
	}

	FUN_2289();

	idx = obj[0x24];
	obj[0x0f] = g_ram[(ushort)(0x32ED + idx)];
	score = g_ram[(ushort)(0x32F1 + idx)];
	if(FUN_1fff() == 0)
		return; /* miss */

	FUN_2269(score);
	if(FUN_3058() != 0) {
		FUN_35f7();
		return;
	}
	FUN_1f93();
}

/*
 * goz_place_rel_f6 - Phase 0 stand-in for guest $28F5/$2913+$1B02/$1AFE.
 * Set current object XY to ($F6) XY + signed (dx,dy).
 */
static void goz_place_rel_f6(byte dx, byte dy)
{
	ushort base = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
	byte *obj;
	ushort bx, by, nx, ny;

	if(base < GOZ_POOL_BASE || base >= GOZ_POOL_END || DAT_00f7 == 0)
		return;
	obj = GUEST_PTR(DAT_003d);
	bx = (ushort)(g_ram[(ushort)(base + 7)] | ((ushort)g_ram[(ushort)(base + 8)] << 8));
	by = (ushort)(g_ram[(ushort)(base + 9)] | ((ushort)g_ram[(ushort)(base + 10)] << 8));
	nx = (ushort)(bx + (signed char)dx);
	ny = (ushort)(by + (signed char)dy);
	obj[7] = (byte)nx;
	obj[8] = (byte)(nx >> 8);
	obj[9] = (byte)ny;
	obj[10] = (byte)(ny >> 8);
}

/*
 * goz_2913 - guest $2913. A = signed step of (player[pos]+off - obj[pos])/4
 * when close (hi 0/$FF), else clamp ±$40. Used by $28ED spring float.
 */
static byte goz_2913(byte *player, byte *obj, byte off, byte pos)
{
	short target;
	short cur;
	short delta;
	byte hi;

	target = (short)(player[pos] | ((ushort)player[(byte)(pos + 1)] << 8));
	target = (short)(target + (signed char)off);
	cur = (short)(obj[pos] | ((ushort)obj[(byte)(pos + 1)] << 8));
	delta = (short)(target - cur);
	hi = (byte)((ushort)delta >> 8);
	if(hi == 0 || hi == 0xff)
		return (byte)(delta >> 2);
	return (byte)((delta < 0) ? 0xc0 : 0x40);
}

/*
 * goz_28ed - guest $28ED. Spring current ($3D) toward player ($3F)+ (X,Y).
 * Pickup weapons call twice per frame (stronger pull / wall jam).
 */
static void goz_28ed(byte dx, byte dy)
{
	ushort pl;
	byte *player;
	byte *obj;

	pl = (ushort)CONCAT11(DAT_0040, DAT_003f);
	if(pl < GOZ_POOL_BASE || pl >= GOZ_POOL_END)
		pl = goz_find_player();
	if(pl == 0)
		return;
	player = GUEST_PTR(pl);
	if((player[8] & 0x80) != 0)
		return;

	DAT_00f6 = (byte)pl;
	DAT_00f7 = (char)(pl >> 8);
	_DAT_00f6 = player;
	g_ram[0xf6] = DAT_00f6;
	g_ram[0xf7] = (byte)DAT_00f7;

	obj = GUEST_PTR(DAT_003d);
	FUN_1b02(goz_2913(player, obj, dx, 7));
	FUN_1afe(goz_2913(player, obj, dy, 9));
}

/*
 * goz_28f5 - guest $28F5. Spring ($3D) toward ($F6)+ (dx,dy) via $2913.
 * BMI on target X hi aborts. Used by t$0F to track container t$1E.
 */
static void goz_28f5(byte dx, byte dy)
{
	ushort base = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
	byte *target;
	byte *obj;

	if(base < GOZ_POOL_BASE || base >= GOZ_POOL_END || DAT_00f7 == 0)
		return;
	if((g_ram[(ushort)(base + 8)] & 0x80) != 0)
		return;
	target = GUEST_PTR(base);
	obj = GUEST_PTR(DAT_003d);
	FUN_1b02(goz_2913(target, obj, dx, 7));
	FUN_1afe(goz_2913(target, obj, dy, 9));
}

static void goz_242a(void);
static void goz_2442(void);

/*
 * ai_hunter_63d5 - guest t$0F @$63D5 (hunter/chaser addon).
 * Unclaimed: follow t$1E container with ±3 jitter ($28F5); if no case,
 * FUN_1a28 claim ($73). Claimed: idle hover at player+(-10,-10) via $28ED
 * (upper-left of ship); while hunting, $242A chase filtered enemies and
 * $2F84 contact kill. Hover between bursts (+$22); B-fire ROF ($21AA)
 * restarts hunt. +$23 hunt timer → $2D then hover.
 * Port: also reject +4=$FF (FUN_362a free mark) — guest leaves type set,
 * so a trimmed t$41 lock would otherwise stick on a ghost slot.
 */
void ai_hunter_63d5(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte gate;
	byte dx, dy;
	byte t;
	byte abs_dy;
	ushort tgt;
	ushort pl;
	byte *player;
	byte *target;

	g_ram[0xdd] = 0;
	FUN_1c55(1, 3);
	gate = FUN_1a0e();
	if(gate == 0) {
		if(FUN_23ba(0x1e) != 0) {
			FUN_1a28();
			goto claimed;
		}
		dx = (byte)((FUN_1fa0() & 7) - 3);
		dy = (byte)((FUN_1fa0() & 7) - 3);
		goz_28f5(dx, dy);
		return;
	}
	if(gate == 2)
		return;

claimed:
	if((byte)DAT_001d != 0) {
		FUN_35f7();
		return;
	}

	/* Dock / fade → force hover path */
	if(((byte)DAT_0062 | (byte)DAT_0013) != 0)
		goto hover;

	if(FUN_21aa() == 0 && obj[0x22] != 0)
		goto hover;

	obj[0x22] = 0;
	DAT_00f6 = obj[0x20];
	DAT_00f7 = (char)obj[0x21];
	_DAT_00f6 = GUEST_PTR(CONCAT11((byte)DAT_00f7, DAT_00f6));
	g_ram[0xf6] = DAT_00f6;
	g_ram[0xf7] = (byte)DAT_00f7;

	if((DAT_0008 & 0x1f) == 0)
		goto advance;

	tgt = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
	/* Freed slots keep type until reuse; +4=$FF means drop the lock. */
	if(tgt != 0 && DAT_00f7 != 0 &&
		g_ram[(ushort)(tgt + 2)] != 0xff &&
		g_ram[(ushort)(tgt + 4)] != 0xff)
		goto have_target;

retarget:
	if(g_ram[0xdd] != 0)
		goto hover;
	g_ram[0xdd] = 1;
	DAT_00f6 = DAT_003f;
	DAT_00f7 = DAT_0040;
	_DAT_00f6 = GUEST_PTR(CONCAT11((byte)DAT_00f7, DAT_00f6));
	g_ram[0xf6] = DAT_00f6;
	g_ram[0xf7] = (byte)DAT_00f7;

advance:
	if(FUN_23a1() != 0)
		goto retarget;
have_target:
	if(DAT_00f7 == 0 || (byte)DAT_00f7 == 0xff)
		goto retarget;
	obj[0x20] = DAT_00f6;
	obj[0x21] = (byte)DAT_00f7;
	tgt = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
	t = g_ram[(ushort)(tgt + 2)];
	if(t == 0xff)
		goto retarget;
	/* FUN_362a free mark — skip ghosts so we can lock remaining t$41 */
	if(g_ram[(ushort)(tgt + 4)] == 0xff)
		goto advance;
	if(t < 0x0c)
		goto advance;
	if(t == 0x08)
		goto advance;
	if(t < 0x10)
		goto advance;
	if(t == 0x25 || t == 0x63)
		goto advance;
	if(g_ram[(ushort)(tgt + 8)] != 0)
		goto advance;
	if(g_ram[(ushort)(tgt + 7)] >= 0xa0)
		goto advance;

	pl = (ushort)CONCAT11(DAT_0040, DAT_003f);
	if(pl < GOZ_POOL_BASE || pl >= GOZ_POOL_END)
		pl = goz_find_player();
	if(pl == 0)
		goto advance;
	player = GUEST_PTR(pl);
	target = GUEST_PTR(tgt);
	{
		short dy16 = (short)((player[9] | ((ushort)player[10] << 8)) -
			(target[9] | ((ushort)target[10] << 8)));
		abs_dy = (byte)((dy16 < 0) ? -dy16 : dy16);
		if(abs_dy >= 0x46)
			goto advance;
	}

	DAT_00f6 = (byte)tgt;
	DAT_00f7 = (char)(tgt >> 8);
	_DAT_00f6 = target;
	g_ram[0xf6] = DAT_00f6;
	g_ram[0xf7] = (byte)DAT_00f7;
	goz_242a();
	(void)FUN_2f84();
	DAT_0065 = (char)(DAT_0065 + 1);
	g_ram[0x65] = (byte)DAT_0065;
	{
		byte timer = (byte)(obj[0x23] - 1);
		obj[0x23] = timer;
		if((char)timer < 0) {
			obj[0x23] = 0x2d;
			obj[0x22] = 1;
		}
	}
	return;

hover:
	dx = 0xf6;
	dy = 0xf6;
	if(DAT_0013 != 0) {
		dx = 0;
		dy = 0;
	}
	if((byte)DAT_0010 != 0) {
		FUN_1b02(2);
		return;
	}
	goz_28ed(dx, dy);
	if(obj[8] != 0)
		goz_28ed(1, 0xf6);
	(void)FUN_2f84();
	DAT_0065 = (char)(DAT_0065 + 1);
	g_ram[0x65] = (byte)DAT_0065;
	obj[0x22] = 1;
	obj[0x23] = 0x2d;
}

/*
 * ai_container_1e - guest t$1E (triangle weapon case; cart AI).
 * If $73!=0 (t$0F already claimed) free. Else shimmer; laser kill →
 * score $50 + $3031 + $1F93 (unless hit-class $6A==2). Miss: bump.
 */
void ai_container_1e(void)
{
	if(g_ram[0x73] != 0) {
		FUN_35f7();
		return;
	}
	if((DAT_0008 & 3) == 0)
		FUN_1c55(1, 3);
	if(FUN_1fff() != 0) {
		if(DAT_006a != 2) {
			FUN_2269(0x50);
			(void)FUN_3031();
			FUN_1f93();
			return;
		}
	}
	FUN_2289();
}

/*
 * ai_sonic_65ec - guest t$0D @$65EC (TREY sonic beam pickup).
 * Unclaimed ($71==0): FUN_2349 touch → claim FUN_1a28 ($71); else $1FFF.
 * Attached: spring float (+$11,-6) via $28ED×2; fire when not dock, B not
 * held, ($08&7)==0 → FUN_2f48(A=2) t$05 +$24=2 (VSIZ grow beam).
 */
void ai_sonic_65ec(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte gate;
	byte dx, dy;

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

	if((byte)DAT_001d != 0) {
		FUN_35f7();
		return;
	}
	if((byte)DAT_0010 != 0) {
		FUN_1b02(2);
		return;
	}

	dx = 0x11;
	dy = 0xfa; /* -6 */
	if(DAT_0013 != 0) {
		dx = 0;
		dy = 0;
	}
	goz_28ed(dx, dy);
	goz_28ed(dx, dy);

	if(((byte)DAT_0062 | (byte)DAT_0013) == 0 &&
		(DAT_0068 & 2) == 0 &&
		(DAT_0008 & 7) == 0) {
		FUN_1cad(4);
		(void)FUN_2f48(2, 0x0f, 0);
	}

	obj[0] = (byte)(obj[0] & 0xdf);
	DAT_0065 = (char)(DAT_0065 + 1);
	(void)FUN_2f84();
}

/*
 * ai_eye_8439 - guest t$21 @$8439 (STAR eyeball).
 * If $70!=0 (twin already collected) free; else path @$09, $1FC9 #$40, bump.
 */
void ai_eye_8439(void)
{
	if(g_ram[0x70] != 0) {
		FUN_35f7();
		return;
	}
	FUN_262f(9);
	FUN_1fc9(0x40);
	FUN_2289();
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
	byte *obj = GUEST_PTR(DAT_003d);
	byte gate;
	byte yoff;

	gate = FUN_1a0e();
	if(gate == 2)
		return;
	if(gate == 0) {
		if(FUN_23ba(0x21) != 0) {
			/* Eyeball gone -- claim as weapon */
			FUN_1a28();
		} else {
			goz_28f5(0, 0xEC); /* guest $6691 */
			if((DAT_0008 & 7) == 0)
				(void)FUN_1b42(0x35, 0xE7, 1);
			(void)FUN_1fff();
			FUN_2289();
			return;
		}
	}

	/* Claimed / home path (guest $66AD+): spring, do not teleport */
	if((byte)DAT_001d != 0) {
		FUN_35f7();
		return;
	}
	if((byte)DAT_0010 != 0) {
		FUN_1b02(2);
		return;
	}
	if(FUN_21aa() != 0)
		(void)FUN_2f48(1, 0x0F, 1);
	obj[0] = (byte)(obj[0] | 0x20);
	yoff = 0x14;
	if(DAT_0013 != 0)
		yoff = 0;
	if(DAT_0062 != 0)
		yoff = 0xEC;
	goz_28ed(0, yoff); /* guest $66E1 JSR $28ED once */
	DAT_0065 = (char)(DAT_0065 + 1);
	(void)FUN_2f84();
}

/*
 * ai_shot_7f99 - guest t$35 @$7F99 (twin spit + t$42 gun shots).
 * $1FC9 #$03; bump; X-16. TREY on-demand reloc ~$7F19 — same body.
 */
void ai_shot_7f99(void)
{
	FUN_1fc9(3);
	FUN_2289();
	FUN_1b02(0xF0);
}

/* t$44 Y-bob table (guest $3387). */
static const char s_eye44_bob[16] = {
	5, 3, 2, 1, 0, -1, -2, -3, -5, -3, -2, -1, 0, 1, 2, 3
};

/*
 * ai_eye_44 - guest t$44 (TREY floating eye; cart file $45 / ~$7B16).
 * $1FC9 #$30; bump; +$1F phase & $0F → Y += $3387[phase]; X-2;
 * DEC +$20, on underflow reload #$0E and FUN_1b42($35, $EC, $09).
 * One sprite — bob is the animation (no frame cycle).
 */
void ai_eye_44(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte phase;
	byte t;
	char dy;

	FUN_1fc9(0x30);
	FUN_2289();

	phase = (byte)((obj[0x1f] + 1) & 0x0f);
	obj[0x1f] = phase;
	dy = (char)g_ram[(ushort)(0x3387 + phase)];
	/* Cold / missing table: bake guest bytes. */
	if(g_ram[0x3387] == 0 && g_ram[0x3388] == 0)
		dy = s_eye44_bob[phase];
	FUN_1afe((byte)dy);
	FUN_1b02(0xfe);

	t = (byte)(obj[0x20] - 1);
	obj[0x20] = t;
	if((char)t >= 0)
		return;
	obj[0x20] = 0x0e;
	(void)FUN_1b42(0x35, 0xec, 0x09);
}

/*
 * ai_static_38 - guest t$38 (TREY static orb; cart file $39).
 * Stationary hazard: FUN_2289 contact damage; FUN_1c55(1,$0F) pen churn;
 * XOR SPRCTL0 bits $10/$20 from (rng<<3) — TV-static flicker. No move/shoot.
 * On-demand load (not in TREY preload) — type-id dispatch only.
 */
void ai_static_38(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	FUN_2289();
	FUN_1c55(1, 0x0f);
	obj[0] = (byte)(obj[0] ^ (byte)((FUN_1fa0() << 3) & 0x30));
}

/*
 * ai_gun_8e6f - guest t$42 @$8E6F (STAR manned gun base).
 * +$20==0: fire — when ($08&7)==0 spawn t$35 at dx=$DD; JMP $1FE9.
 * +$20!=0: DEC each frame (armed by t$43 death); on 0 explode ($1B34 t$07
 * + $3031 + $1F93). Wide solid; not the $4B aim-turret.
 */
void ai_gun_8e6f(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte st = obj[0x20];

	/* +$20 fuse (set by t$43): still fires while counting; die at 0 */
	if(st != 0) {
		st = (byte)(st - 1);
		obj[0x20] = st;
		if(st == 0) {
			if(FUN_1b34(0x07, 0, 0x32) == 0)
				(void)FUN_3031();
			FUN_1f93();
			return;
		}
	}
	if((DAT_0008 & 7) == 0)
		(void)FUN_1b42(0x35, 0xDD, 0);
	FUN_1fe9();
}

/*
 * ai_gunner_9148 - guest t$43 @$9148 (STAR gun operator on t$42).
 * Path+$0E; laser/exhaust ($6A==3): score #$55, find t$42 via $23BA and
 * set its +$20=5 (fuse), FX + $1F93. Killing operator scuttles the gun.
 */
void ai_gunner_9148(void)
{
	FUN_262f(0x0E);
	if(FUN_1fff() == 0)
		return;
	if(DAT_006a != 3)
		return;
	FUN_2269(0x55);
	if(FUN_23ba(0x42) == 0)
		_DAT_00f6[0x20] = 5;
	(void)FUN_3058();
	FUN_1f93();
}

/*
 * ai_wasp_3d - guest t$3D (cart file $3E; dump_ingame2_star AI@$931E).
 * No shots. If $0A!=0: X-2. Anim frame +$20 via tmpl+$0B → $276E.
 * Bump; laser: +$1F HP (tmpl=5) chip score #$05, or kill #$60+$3031+$1F93.
 * Miss: X-2, palette $1C55(9,$0C). Flies left through the stage.
 */
void ai_wasp_3d(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte frame;
	byte *anim;

	if(DAT_000a != 0)
		FUN_1b02(0xFE);
	FUN_2762(0x0B);
	frame = (byte)((obj[0x20] + 1) & 3);
	obj[0x20] = frame;
	anim = _DAT_00f6;
	FUN_276e(anim[(ushort)(frame << 1)],
		anim[(ushort)((frame << 1) + 1)]);
	FUN_2289();
	if(FUN_1fff() != 0) {
		if(obj[0x1f] != 0) {
			obj[0x1f] = (byte)(obj[0x1f] - 1);
			(void)FUN_3058();
			FUN_2269(5);
			return;
		}
		FUN_2269(0x60);
		(void)FUN_3031();
		FUN_1f93();
		return;
	}
	FUN_1b02(0xFE);
	FUN_1c55(9, 0x0C);
}

/*
 * goz_1710 - guest $1710 (A = left cull lo). INC $65; free if X in
 * negative page with Xlo >= A. Returns 1 if FUN_35f7 ran (guest does
 * PLA PLA / JMP $35F7 and never returns into the AI).
 */
static byte goz_1710(byte xmin_lo)
{
	byte *obj = GUEST_PTR(DAT_003d);

	DAT_0065 = 1;
	g_ram[0x65] = 1;
	if((obj[8] & 0x80) != 0 && obj[7] >= xmin_lo) {
		FUN_35f7();
		return 1;
	}
	return 0;
}

/*
 * goz_walker_free_head - free live t$5D at `head` after legs $1710-cull.
 * Sets $3D to head (sync g_ram) then FUN_35f7. No-op if slot not a head.
 */
static void goz_walker_free_head(ushort head)
{
	if(head < GOZ_POOL_BASE || head >= GOZ_POOL_END)
		return;
	if(g_ram[(ushort)(head + 4)] == 0xff)
		return;
	if(g_ram[(ushort)(head + 2)] != 0x5d)
		return;
	DAT_003d = head;
	g_ram[0x3d] = (byte)head;
	g_ram[0x3e] = (byte)(head >> 8);
	FUN_35f7();
}

/*
 * ai_robot_head_5d - guest t$5D (TREY walker head; cart ~$7BE8).
 * +$1F!=0: spawn legs t$5E at (0,+1) once. +$20 death rise then score #$55.
 * +$21 fire latch (from legs): spawn t$45 at (-23,-1), child +$1F=$F6, SFX.
 * Bump + JMP $1FFF (laser on head alone does not kill -- legs arm +$20).
 *
 * Port: INC $65 so head is not $1662-culled while legs ($1710) still live
 * near the left edge (PC orphaned legless heads; Gear culls head first).
 */
void ai_robot_head_5d(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte t;

	DAT_0065 = (char)(DAT_0065 + 1);
	g_ram[0x65] = (byte)DAT_0065;

	if(obj[0x1f] != 0) {
		obj[0x1f] = 0;
		if(FUN_1b34(0x5e, 0, 1) != 0) {
			FUN_35f7();
			return;
		}
	}

	t = obj[0x20];
	if(t != 0) {
		t = (byte)(t - 1);
		obj[0x20] = t;
		if(t == 0) {
			FUN_2269(0x55);
			(void)FUN_3031();
			FUN_1f93();
			return;
		}
		FUN_1afe(3);
	}

	if(obj[0x21] != 0) {
		obj[0x21] = 0;
		if(FUN_1b42(0x45, 0xe9, 0xff) == 0) {
			_DAT_00f6[0x1f] = 0xf6; /* X step -10 */
			FUN_1cad(3);
		}
	}

	FUN_2289();
	(void)FUN_1fff();
}

/*
 * ai_robot_legs_5e - guest t$5E (TREY walker legs; cart ~$7F52).
 * $1710 cull; path @$0E; step SFX when $6E==2; glue head via $23EE+$1BAD
 * at (-4,+1); $6E!=0 arms head +$21 fire; laser hit -> head +$20=$0A + kill.
 *
 * Port: on $1710 free, also free the glued head ($23EE) so PC does not leave
 * a legless t$5D (Gear culls head via $1662 first, then legs $23EE-miss).
 */
void ai_robot_legs_5e(void)
{
	byte hit;
	ushort head;
	byte *obj;

	obj = GUEST_PTR(DAT_003d);
	DAT_0065 = 1;
	g_ram[0x65] = 1;
	if((obj[8] & 0x80) != 0 && obj[7] >= 0xaf) {
		head = 0;
		if(FUN_23ee(0x5d) == 0)
			head = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
		FUN_35f7(); /* free legs */
		if(head != 0)
			goz_walker_free_head(head);
		return;
	}

	FUN_262f(0x0e);
	if(g_ram[0x6e] == 2)
		FUN_1cad(0);

	FUN_2289();
	hit = FUN_1fff();

	if(FUN_23ee(0x5d) != 0) {
		FUN_35f7();
		return;
	}

	FUN_1bad();
	FUN_1b19(1);
	FUN_1b1d(0xfc);

	if(g_ram[0x6e] != 0)
		_DAT_00f6[0x21] = 1;

	if(hit == 0)
		return;

	_DAT_00f6[0x20] = 0x0a;
	FUN_2269(0x30);
	(void)FUN_3031();
	FUN_1f93();
}

/*
 * goz_284c - guest $284C. Copy type_rec[A..A+3] → object +$1B..+$1E.
 */
static void goz_284c(byte a_off)
{
	byte *obj = GUEST_PTR(DAT_003d);
	ushort src = (ushort)((ushort)DAT_004a + a_off);
	byte i;

	for(i = 0; i < 4; i++)
		obj[(byte)(0x1b + i)] = g_ram[(ushort)(src + i)];
}

/*
 * ai_city_7756 - guest t$37 @$7756 (STAR floating city).
 * Not breakable: FUN_1FFF (bomb hit may stub $307F), always FUN_2289.
 * Contact blocks/hurts like ground (godmode OFF + knock).
 */
void ai_city_7756(void)
{
	DAT_0065 = (char)(DAT_0065 + 1);
	if(FUN_1fff() != 0) {
		/* Guest: if $6A==5 JSR $307F (spark) — Phase 0 omit */
		(void)DAT_006a;
	}
	FUN_2289();
}

/* Guest $2391: $F6 = ($3D)+$17/$18 back link. */
static void goz_2391(void)
{
	ushort back = (ushort)(g_ram[(ushort)(DAT_003d + 0x17)] |
		((ushort)g_ram[(ushort)(DAT_003d + 0x18)] << 8));

	DAT_00f6 = (byte)back;
	DAT_00f7 = (char)(back >> 8);
	_DAT_00f6 = GUEST_PTR(back);
	g_ram[0xf6] = DAT_00f6;
	g_ram[0xf7] = (byte)DAT_00f7;
}

static short goz_s16(ushort addr)
{
	return (short)(g_ram[addr] | ((ushort)g_ram[(ushort)(addr + 1)] << 8));
}

/*
 * ai_tentacle_7fea - guest t$41 @$7FEA (STAR city eye + whip chain).
 *
 * Script FB 21 02 / FB 22 0A: +$21=2, +$22=10.
 *   Host (+$21!=0): spawn once, then whip. Eye invulnerable while any
 *   body segment remains (whip path skips host $1FFF).
 *   Body (+$21==0): if back-link is another body, copy +$1F (phase delay
 *   line) and ignore laser; else this is the arm tip — killable.
 * Whip: accumulate $3317/$3327 steps along back-links; first segment gets
 *   fresh phase from tip+$20 via $3367+tip+$24; later segs use lagged +$1F
 *   → traveling sine / S-curve (not a straight windshield wiper).
 */
void ai_tentacle_7fea(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte *seg;
	byte phase;
	byte first;
	ushort acc_x, acc_y;
	short dx, dy;
	int guard;

	if(goz_1710(0x96) != 0)
		return;

	/* ---- body segment (+$21==0) ---- */
	if(obj[0x21] == 0) {
		goz_2391();
		for(guard = 0; guard < 64; guard++) {
			byte t;
			ushort cur = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);

			if(cur < GOZ_POOL_BASE || cur >= GOZ_POOL_END ||
				_DAT_00f6[4] == 0xff)
				break;
			t = _DAT_00f6[2];
			if(t == 0x07) {
				if(FUN_239d() != 0)
					break;
				continue;
			}
			if(t == 0x41 && _DAT_00f6[0x21] == 0) {
				/* Inner link: propagate phase; $1FFF result ignored */
				_DAT_00f6[0x1f] = obj[0x1f];
				(void)FUN_1fff();
				FUN_2289();
				return;
			}
			break;
		}
		/* Arm tip (no further body): killable */
		obj[0] = (byte)(obj[0] ^ (byte)(FUN_1fa0() & 0x30));
		FUN_276e(0xB2, 2);
		goz_284c(0x16);
		if(FUN_1fff() != 0) {
			FUN_2269(0x20);
			(void)FUN_3058();
			FUN_35f7();
			return;
		}
		FUN_2289();
		return;
	}

	/* ---- host / central eye (+$21!=0) ---- */
	if(obj[0x21] >= 2) {
		obj[0x21] = 1;
		(void)FUN_1be0(obj[0x22] ? obj[0x22] : 0x0A, 0x41);
		goz_284c(0x16);
		FUN_2289();
	} else {
		obj[0x21] = 1;
		FUN_2289();
	}

	FUN_276e(0xC0, 3);

	/* Find first body segment on back-link chain ($2391, no pre-step) */
	goz_2391();
	for(guard = 0; guard < 64; guard++) {
		byte t;
		ushort cur = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);

		if(cur < GOZ_POOL_BASE || cur >= GOZ_POOL_END ||
			_DAT_00f6[4] == 0xff)
			goto host_kill;
		t = _DAT_00f6[2];
		if(t == 0x07) {
			if(FUN_239d() != 0)
				goto host_kill;
			continue;
		}
		if(t == 0x41 && _DAT_00f6[0x21] == 0)
			break;
		goto host_kill;
	}
	if(guard >= 64)
		goto host_kill;

	/* Whip layout along back-links */
	acc_x = (ushort)(obj[7] | ((ushort)obj[8] << 8));
	acc_y = (ushort)(obj[9] | ((ushort)obj[10] << 8));
	first = 1;
	for(guard = 0; guard < 16; guard++) {
		seg = _DAT_00f6;
		if(first) {
			phase = (byte)((obj[0x20] + obj[0x23]) & 0x1f);
			obj[0x20] = phase;
			phase = (byte)((g_ram[(ushort)(0x3367 + phase)] + obj[0x24]) & 0x1f);
			seg[0x1f] = phase;
			first = 0;
		} else {
			phase = seg[0x1f];
		}
		dx = goz_s16((ushort)(0x3317 + ((ushort)phase << 1)));
		dy = goz_s16((ushort)(0x3327 + ((ushort)phase << 1)));
		acc_x = (ushort)(acc_x + dx);
		acc_y = (ushort)(acc_y + dy);
		seg[7] = (byte)acc_x;
		seg[8] = (byte)(acc_x >> 8);
		seg[9] = (byte)acc_y;
		seg[10] = (byte)(acc_y >> 8);

		for(;;) {
			if(FUN_239d() != 0)
				return;
			if(_DAT_00f6[2] == 0x07)
				continue;
			if(_DAT_00f6[2] == 0x41 && _DAT_00f6[0x21] == 0)
				break;
			return;
		}
	}
	return;

host_kill:
	/* No body left — eye can die */
	if(FUN_1fff() != 0) {
		FUN_2269(0x80);
		(void)FUN_3031();
		FUN_1f93();
		return;
	}
	FUN_2289();
}

/*
 * ai_missile_3e - guest t$3E (cart file $3F; not in STAR cold $4314).
 * Extents $00,$50,$0A,$00 — long horizontal. Each frame:
 *   $1FFF → on hit: $3058, spawn two t$07 at dx=$3C/$1E, score #$35, $1F93
 *   always $2289 then JMP $1B02 with A=$F1 (X -= 15) — fast R→L.
 */
void ai_missile_3e(void)
{
	if(FUN_1fff() != 0) {
		(void)FUN_3058();
		(void)FUN_1b34(0x07, 0x3C, 0);
		(void)FUN_1b34(0x07, 0x1E, 0);
		FUN_2269(0x35);
		FUN_1f93();
	}
	FUN_2289();
	FUN_1b02(0xF1);
}

/* Guest $25DD: +$1F dir 0..7 → $25EF dx / $25F7 dy via $1B02/$1AFE. */
static void goz_25dd(void)
{
	byte dir = (byte)(GUEST_PTR(DAT_003d)[0x1f] & 7);

	FUN_1b02(g_ram[(ushort)(0x25ef + dir)]);
	FUN_1afe(g_ram[(ushort)(0x25f7 + dir)]);
}

/*
 * ai_star_86a5 - guest t$3A @$86A5 (STAR 8-barrel star turret).
 * Stationary (world scroll only). Each frame: $1FC9 #$50, bump, spawn
 * t$39 at same xy; rotate host +$1F through 0..7 into child +$1F (barrel).
 */
void ai_star_86a5(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte dir;

	FUN_1fc9(0x50);
	FUN_2289();
	FUN_347d(0x39);
	if(DAT_00f7 == 0)
		return;
	FUN_1bad();
	dir = (byte)((obj[0x1f] + 1) & 7);
	obj[0x1f] = dir;
	_DAT_00f6[0x1f] = dir;
}

/*
 * ai_shot_39 - guest t$39 (cart file $3A; shot from t$3A).
 * Path VM tmpl+$0E (sprite mode); $25DD 8-way step; lifetime +$20
 * (tmpl sets $14). +$20==$FF: bump only. Else $1FC9 #$03, bump, DEC life.
 */
void ai_shot_39(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	FUN_262f(0x0E);
	goz_25dd();
	if(obj[0x20] == 0xff) {
		FUN_2289();
		return;
	}
	FUN_1fc9(3);
	FUN_2289();
	obj[0x20] = (byte)(obj[0x20] - 1);
	if(obj[0x20] == 0)
		FUN_35f7();
}

/*
 * FUN_310e - guest $310E. (rng & $CE) - $CF, then if N: INC.
 * With A=3 → $CE=3 $CF=2: returns about -1..+1.
 */
static byte goz_310e(void)
{
	byte a = (byte)(FUN_1fa0() & g_ram[0xce]);

	a = (byte)(a - g_ram[0xcf]); /* guest SEC SBC */
	if((char)a < 0)
		a = (byte)(a + 1);
	return a;
}

/*
 * FUN_30dd - guest $30DD. A=amp mask, X=rng gate.
 * Rarely nudge +$1F/+$20 via $310E; always Y+=+$20, X+=+$1F (tail $1B02).
 */
static void goz_30dd(byte a_mask, byte x_mask)
{
	byte *obj = GUEST_PTR(DAT_003d);

	g_ram[0x46] = x_mask;
	g_ram[0xce] = a_mask;
	g_ram[0xcf] = (byte)((byte)(a_mask + 1) >> 1);
	if((FUN_1fa0() & x_mask) == 0) {
		obj[0x1f] = (byte)(obj[0x1f] + goz_310e());
		obj[0x20] = (byte)(obj[0x20] + goz_310e());
	}
	FUN_1afe(obj[0x20]);
	FUN_1b02(obj[0x1f]);
}

/*
 * ai_ship_32 - guest t$32 (cart file $33).
 * Verified dump_ingame2_star: slot@$9201 AI@$921D — AI bytes == cart.
 *   $262F($0E) path/anim; $30DD(3,7) vel+step; X+=$FF; $1FC9 #$18; $2289.
 */
void ai_ship_32(void)
{
	FUN_262f(0x0E);
	goz_30dd(3, 7);
	FUN_1b02(0xFF);
	FUN_1fc9(0x18);
	FUN_2289();
}

/*
 * goz_24a8 - guest $24A8 octant aim → $C4.
 *
 * Guest: aim-toward object is ($3F); aim-from is ($3D) via $1B78/$11A3.
 * Normally $3F is the player (turrets). t$0F hunter JSR $242A swaps $3F
 * to the hunt target first — must honor ($3F) with no find_player
 * substitute (a stale/freed lock must not redirect onto the ship).
 *   X: C1=5 if aim.x < from_center.x
 *   Y: C0=3 if from_center.y < aim.y
 * Off-screen from-obj ($11A3 $EC!=0) → $C4=0 like guest.
 *
 * $251C[$C4+$C0]+$C1 → $2512 → $C4.
 * Returns 1=SEC fail (off-screen / no aim obj), 0=CLC ok.
 */
static byte goz_24a8(void)
{
	ushort from = DAT_003d;
	ushort aim;
	ushort ax, ay;
	ushort fx, fy;
	byte c0, c1, c2, c3, c4;
	byte abs_dx, abs_dy;
	byte y;
	byte mid;

	/*
	 * Guest reads ($3F) XY with no free-slot check. Do NOT substitute
	 * goz_find_player() when +4=$FF — hunter can still hold a stale lock
	 * on a just-freed enemy (type uncleared); falling back homes on ship.
	 */
	aim = (ushort)CONCAT11(DAT_0040, DAT_003f);
	if(aim == 0 || from < GOZ_POOL_BASE || from >= GOZ_POOL_END) {
		g_ram[0xc4] = 0;
		return 1;
	}

	/* Guest $1B78: $1167 → $11A3 on $3D; SEC if $0371 ($EC) != 0 */
	DAT_0041 = from;
	g_ram[0x41] = (byte)from;
	g_ram[0x42] = (byte)(from >> 8);
	FUN_11a3();
	if(DAT_00ec != 0) {
		g_ram[0xc4] = 0;
		return 1;
	}
	/* $F3:$F4 = mid(top,bot) + $9D; $F1 = mid(left,right); $F2 = 0 */
	mid = (byte)(DAT_00e8 + ((byte)(DAT_00ea - DAT_00e8) >> 1));
	fy = (ushort)(mid + 0x9d);
	fx = (ushort)(DAT_00eb + ((byte)(DAT_00e9 - DAT_00eb) >> 1));

	/* Guest ($3F) = aim-toward object */
	ax = (ushort)(g_ram[(ushort)(aim + 7)] |
		((ushort)g_ram[(ushort)(aim + 8)] << 8));
	ay = (ushort)(g_ram[(ushort)(aim + 9)] |
		((ushort)g_ram[(ushort)(aim + 10)] << 8));

	c0 = 0;
	c1 = 0;
	c4 = 1;

	/* abs(aim.x - F1) → $C2; $C1=5 if aim.x < F1 */
	if(ax >= fx) {
		abs_dx = (byte)(ax - fx);
		if((ax - fx) > 0xFF)
			abs_dx = 0xFF;
	} else {
		c1 = 5;
		abs_dx = (byte)(fx - ax);
		if((fx - ax) > 0xFF)
			abs_dx = 0xFF;
	}
	c2 = abs_dx;

	/* abs(F3 - aim.y) → $C3; $C0=3 if F3 < aim.y */
	if(fy >= ay) {
		abs_dy = (byte)(fy - ay);
		if((fy - ay) > 0xFF)
			abs_dy = 0xFF;
	} else {
		c0 = 3;
		abs_dy = (byte)(ay - fy);
		if((ay - fy) > 0xFF)
			abs_dy = 0xFF;
	}
	c3 = abs_dy;

	/* Guest: LSR abs_dy CMP abs_dx → DEC $C4; else LSR abs_dx CMP abs_dy → INC */
	if((byte)(c3 >> 1) >= c2)
		c4 = (byte)(c4 - 1);
	else if((byte)(c2 >> 1) >= c3)
		c4 = (byte)(c4 + 1);

	y = (byte)(c4 + c0);
	y = (byte)(g_ram[(ushort)(0x251c + y)] + c1);
	g_ram[0xc4] = g_ram[(ushort)(0x2512 + y)];
	return 0;
}

/*
 * goz_2442 - guest $2442. Octant aim then 2× LUT step toward player.
 * dx=$246A[dir]<<1, dy=$2472[dir]<<1. Guest BCS-retries on $24A8 fail;
 * host skips the step (avoid hang).
 */
static void goz_2442(void)
{
	static const byte s_dx[8] = {
		0x00, 0x02, 0x03, 0x02, 0x00, 0xfe, 0xfd, 0xfe
	};
	static const byte s_dy[8] = {
		0xfd, 0xfe, 0x00, 0x02, 0x03, 0x02, 0x00, 0xfe
	};
	byte dir;

	if(goz_24a8() != 0)
		return;
	dir = (byte)(g_ram[0xc4] & 7);
	FUN_1b02((byte)(s_dx[dir] << 1));
	FUN_1afe((byte)(s_dy[dir] << 1));
}

/*
 * goz_2458 - guest $2458. Octant aim then single LUT step ($246A/$2472).
 */
static void goz_2458(void)
{
	static const byte s_dx[8] = {
		0x00, 0x02, 0x03, 0x02, 0x00, 0xfe, 0xfd, 0xfe
	};
	static const byte s_dy[8] = {
		0xfd, 0xfe, 0x00, 0x02, 0x03, 0x02, 0x00, 0xfe
	};
	byte dir;

	(void)goz_24a8();
	dir = (byte)(g_ram[0xc4] & 7);
	FUN_1b02(s_dx[dir]);
	FUN_1afe(s_dy[dir]);
}

/*
 * goz_2411 / goz_240c - guest $2411 / $240C.
 * Forward list walk from ($F6) / from ($3D) next: match type $BF,
 * skip only t$07 FX. Returns 0=CLC found, 1=SEC miss.
 */
static byte goz_2411(void)
{
	ushort cur;
	byte t;

	for(;;) {
		if(DAT_00f7 == 0)
			return 1;
		cur = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
		if(cur == 0)
			return 1;
		_DAT_00f6 = GUEST_PTR(cur);
		g_ram[0xf6] = DAT_00f6;
		g_ram[0xf7] = (byte)DAT_00f7;
		t = g_ram[(ushort)(cur + 2)];
		if(t == DAT_00bf)
			return 0;
		if(t != 0x07)
			return 1;
		if(FUN_23a1() != 0)
			return 1;
	}
}

static byte goz_240c(byte type)
{
	DAT_00bf = type;
	g_ram[0xbf] = type;
	FUN_2385();
	_DAT_00f6 = GUEST_PTR(CONCAT11((byte)DAT_00f7, DAT_00f6));
	g_ram[0xf6] = DAT_00f6;
	g_ram[0xf7] = (byte)DAT_00f7;
	return goz_2411();
}

/* Guest $22E8 — kill player (grab/off-screen): $67=$10=2, SKIP, $1B=1. */
static void goz_22e8(void)
{
	ushort pl = (ushort)CONCAT11((byte)DAT_0040, DAT_003f);

	DAT_0067 = 2;
	g_ram[0x67] = 2;
	DAT_0010 = 2;
	g_ram[0x10] = 2;
	if(pl >= GOZ_POOL_BASE && pl < GOZ_POOL_END) {
		g_ram[(ushort)(pl + 0x1f)] = 1;
		g_ram[(ushort)(pl + 1)] = (byte)(g_ram[(ushort)(pl + 1)] | 4);
	}
	DAT_001b = 1;
	g_ram[0x1b] = 1;
}

/*
 * goz_32b6 - guest $32B6. Spawn type A inserted before player ($3F as $3D),
 * then restore $3D and FUN_1bad (parent xy → child). 0=CLC ok, 1=SEC fail.
 */
static byte goz_32b6(byte type)
{
	ushort saved = DAT_003d;

	DAT_003d = (ushort)CONCAT11((byte)DAT_0040, DAT_003f);
	FUN_347d(type);
	DAT_003d = saved;
	if(DAT_00f7 == 0)
		return 1;
	_DAT_00f6 = GUEST_PTR(CONCAT11((byte)DAT_00f7, DAT_00f6));
	FUN_1bad();
	return 0;
}

/*
 * goz_242a - guest $242A. Temporarily ($3F)=($F6), JSR $2442 (chase
 * toward F6 as if it were the player), restore $3F.
 */
static void goz_242a(void)
{
	byte slo = DAT_003f;
	byte shi = (byte)DAT_0040;

	DAT_003f = DAT_00f6;
	DAT_0040 = (undefined1)DAT_00f7;
	g_ram[0x3f] = DAT_003f;
	g_ram[0x40] = (byte)DAT_0040;
	goz_2442();
	DAT_003f = slo;
	DAT_0040 = (undefined1)shi;
	g_ram[0x3f] = slo;
	g_ram[0x40] = shi;
}

/*
 * Guest $248A: $24A8 aim, then (+$19) face-table[$C4] → $2772.
 * Spawn relocates tmpl+$02D1 → face words (dump: @$7DF5 for rec@$7C24).
 *
 * Guest does NOT write $3F here ($248A = JSR $24A8 only). $24A8 aims
 * ($3D) toward ($3F); in normal play $3F is the player. $242A can
 * temporarily point $3F at another object (hunter chase).
 */
static void goz_248a(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	ushort tab;
	byte idx;
	byte c4;

	(void)goz_24a8();

	tab = (ushort)(obj[0x19] | ((ushort)obj[0x1a] << 8));
	/* Recover face table if +$19 was clobbered (path VM uses same bytes). */
	if(tab < 0x6000 || tab >= 0xA000) {
		tab = (ushort)((ushort)DAT_004a + 0x02d1 - 0x100);
		if(tab < 0x6000 || tab >= 0xA000)
			return;
	}
	c4 = g_ram[0xc4];
	if(c4 > 7)
		c4 = 7;
	idx = (byte)(c4 << 1);
	/* Guest: STA $49 then $48 (hi,lo) before $2772 */
	g_ram[0x49] = g_ram[(ushort)(tab + idx)];
	g_ram[0x48] = g_ram[(ushort)(tab + idx + 1)];
	FUN_2772();
}

/*
 * ai_turret_7c30 - guest t$4B @$7C30 (STAR stationary aim turret).
 * $248A face/aim; every 8 frames when ($08&7)==3 spawn t$45 with vel/place
 * from $33AC..$33BB via $C4→$33A4; $1FC9 #$30; $2289. Not a walker.
 */
void ai_turret_7c30(void)
{
	byte idx;
	byte pat;

	/*
	 * Keep-alive like other fixtures (t$37): spawn X~$C8 is past the
	 * right edge of the 160px view; without $65, any 1662 edge glitch
	 * frees them before they crawl in. Guest AI has no INC $65 — port
	 * needs it so floor turrets survive the approach.
	 */
	DAT_0065 = (char)(DAT_0065 + 1);

	goz_248a();
	if((DAT_0008 & 7) != 3)
		goto turret_hit;

	FUN_347d(0x45);
	if(DAT_00f7 == 0)
		goto turret_hit;
	FUN_1bad();

	idx = g_ram[0xc4];
	pat = g_ram[(ushort)(0x33a4 + idx)];
	if(pat == 0xff) {
		/* Only free the just-spawned shot — never the turret at $3D. */
		if(DAT_00f7 != 0 && _DAT_00f6[2] == 0x45)
			FUN_362a();
		goto turret_hit;
	}
	_DAT_00f6[0x1f] = g_ram[(ushort)(0x33ac + pat)];
	_DAT_00f6[0x23] = g_ram[(ushort)(0x33b1 + pat)];
	_DAT_00f6[0x22] = 0;
	FUN_1b1d(g_ram[(ushort)(0x33b6 + pat)]);
	g_ram[0x33a3] = pat;
	FUN_1b19(g_ram[(ushort)(0x33bb + pat)]);
	_DAT_00f6[5] = 0xd8;
	_DAT_00f6[6] = 0x14;

turret_hit:
	FUN_1fc9(0x30);
	FUN_2289();
}

/*
 * goz_256b - guest $256B. Fold signed X/Y (ASR until both in
 * {-4..3}) into 6-bit index; $C4 = $259D[idx]. Used by $2522.
 */
static void goz_256b(byte x, byte y)
{
	static const byte s_259d[64] = {
		0x10, 0x08, 0x08, 0x08, 0x00, 0x00, 0x00, 0x00,
		0x04, 0x06, 0x07, 0x07, 0x01, 0x01, 0x01, 0x02,
		0x04, 0x05, 0x06, 0x07, 0x01, 0x02, 0x02, 0x03,
		0x04, 0x05, 0x05, 0x06, 0x02, 0x02, 0x03, 0x03,
		0x0c, 0x0b, 0x0b, 0x0a, 0x0e, 0x0e, 0x0d, 0x0d,
		0x0c, 0x0b, 0x0b, 0x0a, 0x0e, 0x0e, 0x0d, 0x0d,
		0x0c, 0x0b, 0x0a, 0x09, 0x0f, 0x0f, 0x0e, 0x0d,
		0x0c, 0x0a, 0x09, 0x09, 0x0f, 0x0f, 0x0f, 0x0e
	};
	byte xa, ya, idx;
	int guard;

	for(guard = 0; guard < 20; guard++) {
		xa = (byte)(x & 0xfc);
		if(xa == 0 || xa == 0xfc) {
			ya = (byte)(y & 0xfc);
			if(ya == 0 || ya == 0xfc)
				break;
		}
		/* ASR both */
		x = (byte)((char)x >> 1);
		y = (byte)((char)y >> 1);
	}
	idx = (byte)(((x << 3) | (y & 7)) & 0x3f);
	g_ram[0xc4] = s_259d[idx];
}

/*
 * goz_2522 - guest $2522. Face/mode for t$45 (and peers).
 * X/Y in: caller passes vel (+$1F) and (+$23 ASR 4). $256B -> $C4;
 * if $C4==$10 RTS (keep SPRIMAGE). Else (+$19) face-table[$2557,$C4]
 * -> $2772 SPRIMAGE, and CTL0 = (CTL0&$CF)|$2567[$C4>>2].
 *
 * Template mode is $14D8 (empty). Without this, soft-Suzy fails and
 * PC falls back to a purple debug rect (gears_t45 img $7C2C).
 */
static void goz_2522(byte x_vel, byte y_fold)
{
	static const byte s_2557[16] = {
		0x00, 0x02, 0x04, 0x06, 0x08, 0x06, 0x04, 0x02,
		0x00, 0x02, 0x04, 0x06, 0x08, 0x06, 0x04, 0x02
	};
	static const byte s_2567[4] = { 0x00, 0x10, 0x30, 0x20 };
	byte *obj = GUEST_PTR(DAT_003d);
	ushort tab;
	byte c4, off, ctl_i;

	goz_256b(x_vel, y_fold);
	c4 = g_ram[0xc4];
	if(c4 == 0x10)
		return;
	if(c4 > 0x0f)
		c4 = 0x0f;

	tab = (ushort)(obj[0x19] | ((ushort)obj[0x1a] << 8));
	if(tab < 0x6000 || tab >= 0xa000)
		return;

	off = s_2557[c4];
	/* Guest: first byte -> $49 (hi), second -> $48 (lo) */
	g_ram[0x49] = g_ram[(ushort)(tab + off)];
	g_ram[0x48] = g_ram[(ushort)(tab + off + 1)];
	FUN_2772();

	ctl_i = (byte)(c4 >> 2);
	if(ctl_i > 3)
		ctl_i = 3;
	obj[0] = (byte)((obj[0] & 0xcf) | s_2567[ctl_i]);
}

/*
 * ai_shot_7e16 - guest t$45 @$7AE9 (walker/station bolt; STAR @$7E16).
 * Bump; X+=+$1F; $288F(#$C8) floor -- on bounce free; else $2522 face
 * from +$1F / (+$23 ASR 4) so SPRIMAGE leaves stub $14D8.
 */
void ai_shot_7e16(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte y23;
	byte y_fold;
	int i;

	FUN_2289();
	FUN_1b02(obj[0x1f]);
	if(FUN_288f(0xC8) != 0) {
		FUN_35f7();
		return;
	}
	/* Guest: four CMP#$80/ROR = signed ASR x4 on +$23 */
	y23 = obj[0x23];
	y_fold = y23;
	for(i = 0; i < 4; i++)
		y_fold = (byte)((char)y_fold >> 1);
	goz_2522(obj[0x1f], y_fold);
}

/*
 * FUN_2762 - guest $2762. $F6/$F7 = type record ($4A) + A.
 */
// FUN_2762
void FUN_2762(byte a_off)
{
	ushort p = (ushort)((ushort)DAT_004a + a_off);

	DAT_00f6 = (byte)p;
	DAT_00f7 = (char)(p >> 8);
	_DAT_00f6 = GUEST_PTR(p);
	g_ram[0xf6] = DAT_00f6;
	g_ram[0xf7] = (byte)DAT_00f7;
}

/*
 * goz_hit_kill_1fcd - shared body of guest $1FC1/$1FC9 after $BB/$BC set.
 * JSR $1FFF; on hit: $3058 (BC==0) or $3031 (BC!=0), then $1F93/$2269.
 */
static void goz_hit_kill_1fcd(void)
{
	if(FUN_1fff() == 0)
		return;
	if(DAT_00bc == 0)
		(void)FUN_3058();
	else
		(void)FUN_3031();
	FUN_1f93();
	FUN_2269(DAT_00bb);
}

/*
 * FUN_1fc9 - guest $1FC9. A = score. $BC=0 -> FUN_3058 on hit.
 */
// FUN_1fc9
void FUN_1fc9(byte score)
{
	DAT_00bb = score;
	DAT_00bc = 0;
	g_ram[0xbb] = score;
	g_ram[0xbc] = 0;
	goz_hit_kill_1fcd();
}

/*
 * FUN_1fc1 - guest $1FC1. A = score. $BC=1 -> FUN_3031 on hit.
 * t$31 blobs JSR with #$99.
 */
// FUN_1fc1
void FUN_1fc1(byte score)
{
	DAT_00bb = score;
	DAT_00bc = 1;
	g_ram[0xbb] = score;
	g_ram[0xbc] = 1;
	goz_hit_kill_1fcd();
}

/*
 * ai_blob_7542 - guest t$31 @$7542 (stage $2E scale blobs).
 * FUN_31FC breathe; FUN_2289 player bump; FUN_1FC1 #$99 laser/exhaust kill.
 */
void ai_blob_7542(void)
{
	FUN_31fc(0x1f);
	FUN_2289();
	FUN_1fc1(0x99);
}

/*
 * ai_blob_7728 - guest t$4E @$7728 (NERB green breathe blob).
 * If $0A!=0: X-2; always X-2; $31FC breathe; bump; $1FC1 #$25.
 * STAB relocates same body to @$7813.
 */
void ai_blob_7728(void)
{
	if(DAT_000a != 0)
		FUN_1b02(0xFE);
	FUN_1b02(0xFE);
	FUN_31fc(0x1f);
	FUN_2289();
	FUN_1fc1(0x25);
}

/*
 * ai_urchin_7619 - guest t$40 @$7619 (STAB sea urchin).
 * INC $65; X jitter (rng&3)-2; free if X page-neg and Xlo<$28.
 * ~40%: toggle SPRCTL0 HFLIP ($20). Bump; $1FC9 #$30.
 * ~40%: spawn t$3F via $1B42 at X=±(rng&$0F) (sign from HFLIP), Y=0;
 * copy parent SPRCTL0 onto spike so diagonal matches spike-side; SFX #4.
 */
void ai_urchin_7619(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte flags;
	byte xoff;

	DAT_0065 = (char)(DAT_0065 + 1);
	g_ram[0x65] = (byte)DAT_0065;

	FUN_1b02((byte)((FUN_1fa0() & 3) - 2));
	if((obj[8] & 0x80) != 0 && obj[7] < 0x28) {
		FUN_35f7();
		return;
	}

	if(FUN_1fa0() < 0x64)
		obj[0] = (byte)(obj[0] ^ (byte)(FUN_1fa0() & 0x20));

	FUN_2289();
	FUN_1fc9(0x30);

	if(FUN_1fa0() >= 0x64)
		return;

	flags = obj[0];
	xoff = (byte)(FUN_1fa0() & 0x0f);
	if((flags & 0x20) != 0)
		xoff = (byte)(0 - xoff);

	if(FUN_1b42(0x3f, xoff, 0) != 0)
		return;
	_DAT_00f6[0] = flags;
	(void)FUN_1cad(4);
}

/*
 * ai_spike_759b - guest t$3F @$759B (STAB urchin spike).
 * INC $65; Y-band cull; step diagonal from SPRCTL0:
 *   bit5 HFLIP → X −5 else +5; bit4 VFLIP → Y +5 else −5
 * (urchin only toggles HFLIP, so spikes fly up-left / up-right from
 * the spiked shell side). Bump; $1FC9 #$07.
 */
void ai_spike_759b(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte flags;
	byte step;

	DAT_0065 = (char)(DAT_0065 + 1);
	g_ram[0x65] = (byte)DAT_0065;

	if(obj[10] == 0) {
		if(obj[9] < 0x8e) {
			FUN_35f7();
			return;
		}
	} else if(obj[9] >= 0x71) {
		FUN_35f7();
		return;
	}

	flags = obj[0];
	step = 5;
	if((flags & 0x20) != 0)
		step = 0xfb;
	FUN_1b02(step);
	step = 5;
	if((flags & 0x10) == 0)
		step = 0xfb;
	FUN_1afe(step);
	FUN_2289();
	FUN_1fc9(7);
}

/*
 * ai_bubble_7898 - guest t$52 @$7898 (NERB floor bubbles).
 * On player touch (FUN_2349): $1F -= 4 (soft Y shove). Always Y-2 (rise);
 * X += (FUN_1FA0&3)-2 with INC if BMI → {-1,0,0,1}.
 */
void ai_bubble_7898(void)
{
	byte dx;

	if(FUN_2349() != 0) {
		DAT_001f = (char)(DAT_001f - 4);
		g_ram[0x1f] = (byte)DAT_001f;
	}
	FUN_1afe(0xFE);
	dx = (byte)((FUN_1fa0() & 3) - 2);
	if((char)dx < 0)
		dx = (byte)(dx + 1);
	FUN_1b02(dx);
}

/* t$53 / t$58 init tables (guest $3309 / $32FF / $32F5; NERB/BROT overlay).
 * At least 10 entries used (t$58 +$1F=$0A → idx 9 → +$1D=$93, vs=$0300). */
static const byte s_shroom_0d[8] = {
	0x34, 0x58, 0x6d, 0xb1, 0x00, 0x39, 0x72, 0xa1
};
static const byte s_shroom_0e[8] = {
	0x00, 0x00, 0x00, 0x00, 0x01, 0x01, 0x01, 0x01
};
static const byte s_shroom_1d[8] = {
	0x0a, 0x11, 0x15, 0x22, 0x31, 0x3c, 0x47, 0x50
};

static byte shroom_tab8(ushort base, byte i, const byte *fallback)
{
	byte v = g_ram[(ushort)(base + i)];
	/* Cold dump / unloaded overlay: use baked guest bytes (idx 0..7 only). */
	if(g_ram[0x32f5] == 0 && g_ram[0x3309] == 0)
		return fallback[i & 7];
	return v;
}

/*
 * ai_shroom_78f6 - guest t$53 @$78F6 (NERB ceiling/floor mushrooms).
 * +$1F==0: set 1, RNG pick VSIZ word (+$0D/+0E) + +$1D from tables.
 * Else: pulse +$0D word ±1 via +$20 phase (bit4 flips sign); JMP $1FE9.
 */
void ai_shroom_78f6(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte idx;
	byte dlo;
	byte dhi;

	if(obj[0x1f] == 0) {
		obj[0x1f] = 1;
		idx = (byte)(FUN_1fa0() & 7);
		obj[0x0d] = shroom_tab8(0x3309, idx, s_shroom_0d);
		obj[0x0e] = shroom_tab8(0x32FF, idx, s_shroom_0e);
		obj[0x1d] = shroom_tab8(0x32F5, idx, s_shroom_1d);
	} else if(obj[0x1f] != 1) {
		/* Guest: force +$1F=1 and re-roll tables from mid-init. */
		obj[0x1f] = 1;
		idx = (byte)(FUN_1fa0() & 7);
		obj[0x0d] = shroom_tab8(0x3309, idx, s_shroom_0d);
		obj[0x0e] = shroom_tab8(0x32FF, idx, s_shroom_0e);
		obj[0x1d] = shroom_tab8(0x32F5, idx, s_shroom_1d);
	}

	dlo = 1;
	dhi = 0;
	obj[0x20] = (byte)(obj[0x20] + 1);
	if((obj[0x20] & 0x10) != 0) {
		dlo = 0xFF;
		dhi = 0xFF;
	}
	{
		byte lo = obj[0x0d];
		byte carry = CARRY1(lo, dlo);

		obj[0x0d] = (byte)(lo + dlo);
		obj[0x0e] = (byte)(obj[0x0e] + dhi + carry);
	}
	FUN_1fe9();
}

/*
 * FUN_2193 / FUN_22dc / FUN_2314 — sucker helpers (guest knock / bite).
 * FUN_217c lives later; local soft-shove matches its Phase 0 body.
 */
static void goz_soft_shove_y4(void)
{
	DAT_001f = (char)(DAT_001f - 4);
	g_ram[0x1f] = (byte)DAT_001f;
}

/*
 * FUN_2193 - guest $2193. Twin of $217C: $24A8 sector → ADC $21D8→$1E /
 * $21D6→$1F. Phase 0: same soft −4 Y shove as FUN_217c (tables open).
 */
static void FUN_2193(void)
{
	goz_soft_shove_y4();
}

/*
 * FUN_22dc - guest $22DC. Harsh sucker bite: FUN_1CAD #$06 ×4, force
 * $67=2 / $10=2, arm player death flags (+$1F=1, f1|=4, $1B=1).
 */
static void FUN_22dc(void)
{
	ushort pl;
	byte *p;
	int i;

	for(i = 0; i < 4; i++)
		FUN_1cad(6);
	DAT_0067 = 2;
	DAT_0010 = 2;
	g_ram[0x67] = 2;
	g_ram[0x10] = 2;

	pl = (ushort)CONCAT11(DAT_0040, DAT_003f);
	if(pl < GOZ_POOL_BASE || pl >= GOZ_POOL_END)
		pl = goz_find_player();
	if(pl == 0)
		return;
	p = GUEST_PTR(pl);
	p[0x1f] = 1;
	p[1] = (byte)(p[1] | 4);
	DAT_001b = 1;
	g_ram[0x1b] = 1;
}

/*
 * FUN_2314 - guest $2314. If FUN_2349 hit: FUN_1CAD #0 + FUN_217C ×2.
 */
static void FUN_2314(void)
{
	if(FUN_2349() == 0)
		return;
	FUN_1cad(0);
	goz_soft_shove_y4();
	goz_soft_shove_y4();
}

/*
 * ai_sucker_7ac5 - guest t$67 @$7AC5 (NERB tube sucker).
 * Path @$1E; mouth proximity ($284C #$12 + $2349): grow HSIZ/VSIZ lo +6
 * (same Suzy scale words t$4E breathes via $31FC), anim $276E(#$B7,#3),
 * nested mouth boxes $1A/$16 with knock $2193×3 / bite $22DC; else laser
 * $1FFF → score #$37 kill or $2314 contact.
 */
void ai_sucker_7ac5(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte hs;
	byte hit;

	if(DAT_000a != 0)
		FUN_1b02(0xFE);
	FUN_262f(0x1E);
	goz_284c(0x12);
	if(FUN_2349() != 0) {
		/* Mouth: inflate both axes (Suzy SPRHSIZ/SPRVSIZ lo). */
		hs = obj[0x0b];
		if((byte)(hs + 6) >= hs) {
			hs = (byte)(hs + 6);
			obj[0x0b] = hs;
			obj[0x0d] = hs;
		}
		FUN_276e(0xB7, 3);
		FUN_1b02(1);
		goz_284c(0x1A);
		if(FUN_2349() != 0) {
			FUN_2193();
			FUN_2193();
			FUN_2193();
		}
		goz_284c(0x16);
		FUN_1b02(5);
		hit = FUN_2349();
		FUN_1b02(0xFB); /* undo the X+5 probe step */
		if(hit != 0)
			FUN_22dc();
		goz_284c(0x0E);
		(void)FUN_1fff();
		return;
	}

	goz_284c(0x0E);
	if(FUN_1fff() != 0) {
		if(DAT_006a != 2) {
			FUN_2269(0x37);
			(void)FUN_3058();
			FUN_1f93();
			return;
		}
	}
	FUN_2314();
	FUN_2314();
	FUN_2314();
}

/*
 * goz_313c - guest $313C. A <<= 4 into lo + $46 hi (Suzy scale word).
 */
static byte goz_313c_lo(byte a)
{
	ushort w = (ushort)a << 4;

	DAT_0046 = (byte)(w >> 8);
	g_ram[0x46] = DAT_0046;
	return (byte)w;
}

/*
 * FUN_312F - guest $312F. Write VSIZ word (+$0D/+0E) from A via $313C.
 * Tentacle breathe: vertical grow/shrink only.
 */
static void FUN_312f(byte a)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte lo = goz_313c_lo(a);

	obj[0x0d] = lo;
	obj[0x0e] = DAT_0046;
}

/*
 * FUN_3124 - guest $3124. Write HSIZ word (+$0B/+0C) from A via $313C.
 * Tentacle fade: thin HSIZ each countdown tick.
 */
static void FUN_3124(byte a)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte lo = goz_313c_lo(a);

	obj[0x0b] = lo;
	obj[0x0c] = DAT_0046;
}

/*
 * FUN_311A - guest $311A. Back-link parent; Z if type==$07 (explosion).
 * Port: also $0B (laser death FX) and freed so tentacles fade after head
 * $1FC9→$1F93 (guest CMP #$07 alone would miss type=$0B).
 * Returns 1 if parent is dead (fade), 0 if still alive.
 */
static byte FUN_311a(void)
{
	ushort back;
	byte t;

	goz_2391();
	back = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
	if(back < GOZ_POOL_BASE || back >= GOZ_POOL_END)
		return 1;
	if(_DAT_00f6[4] == 0xff)
		return 1;
	t = _DAT_00f6[2];
	return (byte)(t == 0x07 || t == 0x0b);
}

/*
 * ai_jelly_69 - guest t$69 (cart body; AI @ tmpl+$10).
 * Dual sprite: onion head (+$1F=1) + tentacles (+$1F=2) spawned at (1,13).
 * Head: bump + $1FC9 #$90. Tentacles: VSIZ pulse via $312F, solid $1FE9
 * (no kill path). On head death: fade (+$1F=3, +$20=$11, $3124 shrink).
 */
void ai_jelly_69(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte phase;
	byte step;
	byte len;
	byte extent;
	byte st = obj[0x1f];

	if(st == 0) {
		obj[0x1f] = 1;
		DAT_35f6 = 1;
		g_ram[0x35f6] = 1;
		if(FUN_1b34(0x69, 1, 0x0d) != 0) {
			FUN_35f7();
			return;
		}
		_DAT_00f6[0x1f] = 2;
		_DAT_00f6[0x0f] = 0x09;
		_DAT_00f6[0x10] = 0xab;
		_DAT_00f6[0x11] = 0xc0;
		FUN_2784(0xc0, 1);
		/* fall through as head (+$1F=1) */
		FUN_2289();
		FUN_1fc9(0x90);
		return;
	}

	st = (byte)(st - 1);
	if(st == 0) {
		/* was 1: onion head */
		FUN_2289();
		FUN_1fc9(0x90);
		return;
	}

	st = (byte)(st - 1);
	if(st != 0) {
		/* was 3+: fade countdown */
		goto jelly_fade;
	}

	/* was 2: tentacles */
	if(FUN_311a() != 0)
		goto jelly_fade_enter;

	if(FUN_1fa0() < 0x1e) {
		obj[0] = (byte)(obj[0] ^ (byte)((FUN_1fa0() << 2) & 0x20));
	}

	step = obj[0x21];
	phase = (byte)(obj[0x20] + step);
	obj[0x20] = phase;
	len = (byte)(phase & 0x3f);
	if((phase & 0x40) != 0)
		len = (byte)(len ^ 0x3f);
	len = (byte)(len + 8);
	FUN_312f(len);
	extent = (byte)(len >> 1);
	extent = (byte)(extent + extent + extent); /* 3*(len/2) */
	obj[0x1d] = extent;
	FUN_1fe9();
	return;

jelly_fade_enter:
	obj[0x1f] = 3;
	obj[0x20] = 0x11;
jelly_fade:
	{
		byte c = obj[0x20];

		c = (byte)(c - 1);
		if(c == 0) {
			FUN_35f7();
			return;
		}
		obj[0x20] = c;
		FUN_3124(c);
		FUN_1fe9();
	}
}

/* t$56 orientation tables (guest $322B..$3255; XRXS overlay). */
static const byte s_cry_ring_y[8] = {
	0xe8, 0xec, 0x00, 0x14, 0x18, 0x14, 0x00, 0xec
};
static const byte s_cry_ring_x[8] = {
	0x00, 0x14, 0x18, 0x14, 0x00, 0xec, 0xe8, 0xec
};
static const byte s_cry_e8[8] = {
	0x1c, 0x14, 0x05, 0x14, 0x1c, 0x14, 0x05, 0x14
};
static const byte s_cry_e9[8] = {
	0x05, 0x14, 0x1c, 0x14, 0x05, 0x14, 0x1c, 0x14
};
static const byte s_cry_flip[8] = {
	0x00, 0x00, 0x00, 0x10, 0x10, 0x30, 0x20, 0x20
};
static const byte s_cry_img_hi[8] = {
	0x02, 0x03, 0x01, 0x03, 0x02, 0x03, 0x01, 0x03
};
static const byte s_cry_img_lo[8] = {
	0x6c, 0x49, 0xd7, 0x49, 0x6c, 0x49, 0xd7, 0x49
};

static byte cry_tab8(ushort base, byte i, const byte *fallback)
{
	byte v = g_ram[(ushort)(base + i)];
	/* Overlay missing (cold dump): use baked guest table. */
	if(g_ram[0x323B] == 0 && g_ram[0x323D] == 0)
		return fallback[i & 7];
	return v;
}

/*
 * FUN_325d - guest $325D. If $0A!=0 RTS (treat as fail). Else ring-offset
 * spawn t$56 via $1B34($322B/$3233,X); child +$20 = (orient+delta)&7.
 * Returns 1=SEC fail, 0=CLC ok. Crystal calls with delta $01 then $FF.
 */
// FUN_325d
byte FUN_325d(byte delta)
{
	byte orient;
	byte x_off;
	byte y_off;
	byte child_dir;

	if(DAT_000a != 0)
		return 1;
	orient = GUEST_PTR(DAT_003d)[0x20] & 7;
	y_off = cry_tab8(0x322B, orient, s_cry_ring_y);
	x_off = cry_tab8(0x3233, orient, s_cry_ring_x);
	if(FUN_1b34(0x56, x_off, y_off) != 0)
		return 1;
	child_dir = (byte)((orient + delta) & 7);
	_DAT_00f6[0x20] = child_dir;
	return 0;
}

/*
 * ai_crystal_7534 - guest t$56 (XRXS @$7534 / BROT reloc @$76A8).
 * +$21!=0: mature (H/VSIZ hi=1), bump + FUN_1FC9 #$39.
 * Else: grow — orientation +$20 picks extents/flips/SPRIMAGE; +$1F from
 * $19→0 scales HSIZ/VSIZ lo; FUN_1FC9 #$40 each frame; bump if phase
 * large. Image addends from $324D/$3255 (upright vs diagonal pens).
 * WARNING: BROT AI PC $76A8 collides with YARB t$61 plant — FUN_165f
 * must type-dispatch (see case 0x76a8).
 */
void ai_crystal_7534(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte phase;
	byte orient;
	byte scale;
	byte a;

	/* Mature: full scale hi, lethal / shootable */
	if(obj[0x21] != 0) {
		obj[0x0e] = 1;
		obj[0x0c] = 1;
		FUN_2289();
		FUN_1fc9(0x39);
		return;
	}

	/* Guest: +$22 → $18=1; JSR $0BED (HUD gate — stubbed). */
	if(obj[0x22] != 0)
		g_ram[0x18] = 1;

	phase = obj[0x1f];
	if(phase == 0x19) {
		orient = obj[0x20] & 7;
		obj[0x1b] = cry_tab8(0x323B, orient, s_cry_e8);
		obj[0x1c] = cry_tab8(0x323D, orient, s_cry_e9);
		obj[0x1d] = 5;
		obj[0x1e] = 5;
		obj[0] = (byte)((obj[0] & 0xCF) |
			cry_tab8(0x3245, orient, s_cry_flip));
		g_ram[0x49] = cry_tab8(0x324D, orient, s_cry_img_hi);
		g_ram[0x48] = cry_tab8(0x3255, orient, s_cry_img_lo);
		FUN_2772();
	}

	phase = (byte)(obj[0x1f] - 1);
	obj[0x1f] = phase;

	if(phase == 0) {
		if(FUN_325d(1) != 0)
			obj[0x1f] = 1;
		else
			(void)FUN_325d(0xff);
	} else if((char)phase < 0) {
		if(phase < 0xEB)
			FUN_1afe(3);
	} else {
		a = (byte)(0x1f - phase);
		scale = (byte)((((((a << 1) | 1) << 1) | 1) << 1) | 1);
		obj[0x0b] = scale;
		obj[0x0d] = scale;
	}

	FUN_1fc9(0x40);
	phase = obj[0x1f];
	if((char)phase < 0 || phase < 0x14)
		FUN_2289();
}

/*
 * ai_hostile_7716 - guest t$66 @$7716 (BASE solo / shootable +27).
 * Anim +$10, path VM tmpl+$18, optional Y nudge, bump, JMP $1FC9 #$27.
 */
void ai_hostile_7716(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte frame;
	byte ylo;
	byte yhi;
	byte *anim;

	obj[0x10] = ((DAT_0008 & 8) != 0) ? (byte)0x88 : (byte)0x58;

	if((DAT_0008 & 1) == 0) {
		FUN_2762(0x10);
		frame = (byte)((obj[0x20] + 1) & 3);
		obj[0x20] = frame;
		anim = _DAT_00f6;
		FUN_276e(anim[(ushort)(frame << 1)],
			anim[(ushort)((frame << 1) + 1)]);
		FUN_262f(0x18);
	}

	ylo = obj[9];
	yhi = obj[10];
	{
		ushort yp = (ushort)((ylo | ((ushort)yhi << 8)) - 0x9d);

		if((byte)(yp >> 8) == 0) {
			if(obj[0x21] < (byte)yp)
				FUN_1afe(0xFB);
		}
	}

	FUN_2289();
	FUN_1fc9(0x27);
}

/*
 * ai_hostile_761f - guest t$5F @$761F (BASE stream type; was frozen blue).
 * X step via $1B02, palette blend, bump, JSR $1FC9 #$10.
 * NEXA relocates same body to @$7C8E.
 */
void ai_hostile_761f(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte st = obj[0x1f];

	obj[0x1c] = 0x12;
	FUN_1b02(st);
	if((char)st >= 0) {
		obj[0] = (byte)(obj[0] | 0x20);
		FUN_1b02(0xFC);
	}
	FUN_1c55(3, 6);
	FUN_2289();
	FUN_1fc9(0x10);
	obj[0x1c] = 0x30;
}

/*
 * ai_vmissile_7d45 - guest t$60 @$7D45 (NEXA vertical missile).
 * Y-only: FUN_1afe(+$1F). Sign of +$1F selects direction (same sprite):
 *   >=0 → set SPRCTL0 VFLIP ($10); <0 → leave flip clear.
 * Palette $1C55(4,6); bump; $1FC9 #$23.
 */
void ai_vmissile_7d45(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte dy = obj[0x1f];

	FUN_1afe(dy);
	if((char)dy >= 0)
		obj[0] = (byte)(obj[0] | 0x10);
	FUN_1c55(4, 6);
	FUN_2289();
	FUN_1fc9(0x23);
}

/*
 * ai_tank_77ba - guest t$4F @$77BA (TRAX floor tank).
 * Once: +$1F=1, X=$FFEF (enter from left). Optional +$21: RNG re-roll
 * +$20 from $33CC {+2,+3,-2,-3} and +$22 fire thresh 0..$0F.
 * Palette $1C37(4,6) if +$20>=0 else $1C55(4,6); X+=+$20.
 * If RNG < +$22: FUN_1b42(t$60, dx=3, dy=$E4) + SFX $0C.
 * Laser $1FC9 #$59; JMP $2289.
 */
void ai_tank_77ba(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte thr;
	byte idx;

	if(obj[0x1f] == 0) {
		obj[0x1f] = 1;
		obj[7] = 0xef;
		obj[8] = 0xff;
	}

	if(obj[0x21] != 0) {
		thr = obj[0x21];
		if(FUN_1fa0() < thr) {
			idx = (byte)(FUN_1fa0() & 3);
			obj[0x20] = g_ram[(ushort)(0x33cc + idx)];
			obj[0x22] = (byte)(FUN_1fa0() & 0x0f);
		}
	}

	if((signed char)obj[0x20] < 0)
		FUN_1c55(4, 6);
	else
		FUN_1c37(4, 6);

	FUN_1b02(obj[0x20]);

	if(FUN_1fa0() < obj[0x22]) {
		(void)FUN_1b42(0x60, 3, 0xe4);
		(void)FUN_1cad(0x0c);
	}

	FUN_1fc9(0x59);
	FUN_2289();
}

/*
 * ai_truck_777e - guest t$86 @$777E (SNEX rear-turret truck).
 * Once: +$1F=1, X=$FFF6. Travels on t$29 floor via +$20 (stream=$02).
 * Stun +$21: while Xhi==0 and +$21!=0, only DEC +$21 every other
 * frame (stops forward roll). Xhi!=0 clears stun.
 * Palette $1C37(4,6) if +$20>=0 else $1C55; X+=+$20.
 * RNG < +$22: FUN_1b42(t$45, $D4, $EE); child +$1F=$FB (rear),
 * +$23=$A7; SFX $0C.
 * Laser $1FFF: only hit_class $03 chips — score $02, SFX $00, INC +$21;
 * at +$21>=$0F score $83 + $3031 + $1F93. Other weapons / miss → bump.
 * Explains "default weapons can't destroy" (need class-3 / exhaust?).
 */
void ai_truck_777e(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte stun;

	if(obj[0x1f] == 0) {
		obj[0x1f] = 1;
		obj[7] = 0xf6;
		obj[8] = 0xff;
	}

	if(obj[8] != 0) {
		obj[0x21] = 0;
	} else {
		stun = obj[0x21];
		if(stun != 0) {
			if((DAT_0008 & 1) == 0) {
				obj[0x21] = (byte)(stun - 1);
			}
			goto truck_hit;
		}
	}

	if((signed char)obj[0x20] < 0)
		FUN_1c55(4, 6);
	else
		FUN_1c37(4, 6);

	FUN_1b02(obj[0x20]);

	if(FUN_1fa0() < obj[0x22]) {
		if(FUN_1b42(0x45, 0xd4, 0xee) == 0) {
			_DAT_00f6[0x1f] = 0xfb;
			_DAT_00f6[0x23] = 0xa7;
			(void)FUN_1cad(0x0c);
		}
	}

truck_hit:
	if(FUN_1fff() != 0 && DAT_006a == 3) {
		FUN_2269(0x02);
		(void)FUN_1cad(0x00);
		stun = (byte)(obj[0x21] + 1);
		obj[0x21] = stun;
		if(stun >= 0x0f) {
			FUN_2269(0x83);
			(void)FUN_3031();
			FUN_1f93();
			return;
		}
	}
	FUN_2289();
}

/*
 * ai_howitzer_7829 - guest t$51 @$7829 (EBYX tracked howitzer).
 * Once: +$1F=1, X=$FFEF (enter from left). Palette $1C55(4,6);
 * X+=+$20 (stream sets +$20=$02). Two independent RNG<$0C fire rolls:
 *   (1) FUN_1b42(t$50, $18, $F7) → child +$1F=1, SFX $04
 *   (2) FUN_1b42(t$50, $F5, $FA) → +$1F stays 0, SFX $04
 * Laser $1FFF: hit and $6A!=3 → score $53, $3031, $1F93; else bump.
 */
void ai_howitzer_7829(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	if(obj[0x1f] == 0) {
		obj[0x1f] = 1;
		obj[7] = 0xef;
		obj[8] = 0xff;
	}

	FUN_1c55(4, 6);
	FUN_1b02(obj[0x20]);

	if(FUN_1fa0() < 0x0c) {
		if(FUN_1b42(0x50, 0x18, 0xf7) == 0) {
			_DAT_00f6[0x1f] = 1;
			(void)FUN_1cad(0x04);
		}
	}

	if(FUN_1fa0() < 0x0c) {
		if(FUN_1b42(0x50, 0xf5, 0xfa) == 0)
			(void)FUN_1cad(0x04);
	}

	if(FUN_1fff() != 0) {
		if(DAT_006a != 3) {
			FUN_2269(0x53);
			(void)FUN_3031();
			FUN_1f93();
			return;
		}
	}
	FUN_2289();
}

/*
 * ai_shell_7a03 - guest t$50 @$7A03 (EBYX howitzer shell).
 * Motion by +$1F (set at spawn):
 *   0: SPRIMAGE type_rec+$0169; X+5, Y-5
 *   1: SPRIMAGE type_rec+$015F; X+10, Y-3
 *  >=2: SPRIMAGE +$0169; X-5; Y +5 if VFLIP else Y-5
 * Then $1FC9 #$05; JMP $2289. (Guest has no +accel gravity — lob is
 * fixed-step; two spawn modes give the up-then-across look.)
 */
void ai_shell_7a03(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte mode = obj[0x1f];
	byte dy;

	if(mode == 0) {
		FUN_276e(0x69, 1);
		FUN_1b02(5);
		FUN_1afe(0xfb);
	} else if(mode == 1) {
		FUN_276e(0x5f, 1);
		FUN_1b02(0x0a);
		FUN_1afe(0xfd);
	} else {
		FUN_276e(0x69, 1);
		FUN_1b02(0xfb);
		dy = 5;
		if((obj[0] & 0x10) == 0)
			dy = 0xfb;
		FUN_1afe(dy);
	}

	FUN_1fc9(0x05);
	FUN_2289();
}

/*
 * ai_fractal_7869 - guest t$5A @$7869 (SEBB midway boss).
 * Controller (+$1F!=0): park scroll $0A=5; 16×16 board at page
 * ($36AD+1); first time seed 5 cells via +$24 lo; then Conway-like
 * scan — neighbor sum 3, or 2+alive → FUN_347d(t$5A) child at grid
 * xy (no motion). +$22 generation budget; extinct or exhausted →
 * score $90, STZ $0A, free.
 * Cell (+$1F==0): bump; $1FC9 #$40; after +$21&$08 gate mark board
 * [+$20]=1 and free — appear/disappear in place (fractal grid).
 */
void ai_fractal_7869(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte *board;
	byte *child;
	byte d2, sum, n, lo, hi;
	byte offs[8] = {0xef, 0xf0, 0xf1, 0xff, 0x01, 0x0f, 0x10, 0x11};
	int i;

	if(obj[0x1f] == 0) {
		/* Ephemeral grid cell */
		FUN_2289();
		FUN_1fc9(0x40);
		if((obj[0x21] & DAT_0008) != 0)
			return;
		g_ram[0xf6] = 0;
		DAT_00f6 = 0;
		hi = (byte)(g_ram[0x36ad] + 1);
		g_ram[0xf7] = hi;
		DAT_00f7 = (char)hi;
		_DAT_00f6 = GUEST_PTR((ushort)((ushort)hi << 8));
		_DAT_00f6[obj[0x20]] = 1;
		FUN_35f7();
		return;
	}

	/* Controller: optional multi-page clear when +$1F>1 (guest BNE) */
	n = obj[0x1f];
	g_ram[0x5d] = 0;
	hi = (byte)(g_ram[0x36ad] + 1);
	g_ram[0x5e] = hi;
	obj[1] = (byte)(obj[1] | 4);
	n = (byte)(n - 1);
	if(n != 0) {
		board = GUEST_PTR((ushort)((ushort)hi << 8));
		for(i = 0; i < 0x100; i++)
			board[i] = 0;
		return;
	}

	DAT_000a = 5;
	g_ram[0x0a] = 5;

	if((obj[0x21] & DAT_0008) != 0)
		return;

	g_ram[0xd2] = 0;
	g_ram[0xd3] = 0;

	if((signed char)obj[0x23] >= 0) {
		/* Seed pattern once; +$24 = board lo within page */
		obj[0x23] = 0xff;
		lo = obj[0x24];
		board = GUEST_PTR((ushort)(lo | ((ushort)hi << 8)));
		board[0x10] = 1;
		board[0x00] = 1;
		board[0x20] = 1;
		board[0x01] = 1;
		board[0x0f] = 1;
		g_ram[0x5d] = 0;
	}

	board = GUEST_PTR((ushort)((ushort)hi << 8));
	g_ram[0x5d] = 0;
	g_ram[0x5e] = hi;

	/* Full-page cellular scan */
	do {
		d2 = g_ram[0xd2];
		sum = 0;
		for(i = 0; i < 8; i++) {
			sum = (byte)(sum + board[(byte)(d2 + offs[i])]);
		}
		if(sum == 3 || (sum == 2 && board[d2] != 0)) {
			FUN_347d(0x5a);
			if(DAT_00f7 != 0) {
				child = GUEST_PTR(CONCAT11((byte)DAT_00f7, DAT_00f6));
				child[0x21] = obj[0x21];
				child[0x20] = d2;
				/* Y from low nibble: n*12 + $9D (16-bit) */
				n = (byte)(d2 & 0x0f);
				n = (byte)(n + n + n);
				n = (byte)(n << 2);
				{
					ushort y = (ushort)(n + 0x9d);
					child[9] = (byte)y;
					child[10] = (byte)(y >> 8);
				}
				/* X from high nibble: n*10 */
				n = (byte)((d2 >> 4) & 0x0f);
				n = (byte)(n + n + n + n + n);
				n = (byte)(n << 1);
				child[7] = n;
				child[8] = 0;
				g_ram[0xd3] = 1;
			}
		}
		d2 = (byte)(d2 + 1);
		g_ram[0xd2] = d2;
	} while(d2 != 0);

	n = (byte)(obj[0x22] - 1);
	if(n != 0) {
		obj[0x22] = n;
		if(g_ram[0xd3] != 0)
			return;
	}
	FUN_2269(0x90);
	DAT_000a = 0;
	g_ram[0x0a] = 0;
	FUN_35f7();
}

/*
 * ai_vbeam_7c58 - guest t$20 @$7C58 (SEBB thin vertical beam).
 * Each frame: INC VSIZ hi (+$0E); +$1B = hi<<2 (top extent); Y-=4
 * ($1AFE #$FC) — grows upward. Laser $1FC9 #$10; JMP $2289 bump.
 * Spawned by t$1F via $1B42($20,0,$FC) every 16 frames.
 */
void ai_vbeam_7c58(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte v;

	v = (byte)(obj[0x0e] + 1);
	obj[0x0e] = v;
	obj[0x1b] = (byte)(v << 2);
	FUN_1afe(0xFC);
	FUN_1fc9(0x10);
	FUN_2289();
}

/*
 * ai_emitter_7ad8 - guest t$1F @$7AD8 (SEBB beam emitter).
 * If $72!=0: $35F7 free. Else bump; laser → insert t$0E before player
 * ($347D), $1BAD on success, $3031 + score $80 + $1F93. Miss: every
 * 16 frames $1B42(t$20, dx=0, dy=$FC) — beam starts just above emitter.
 */
void ai_emitter_7ad8(void)
{
	ushort saved;
	ushort pl;

	if(g_ram[0x72] != 0) {
		FUN_35f7();
		return;
	}
	FUN_2289();
	if(FUN_1fff() != 0) {
		saved = DAT_003d;
		pl = (ushort)CONCAT11(DAT_0040, DAT_003f);
		DAT_003d = pl;
		FUN_347d(0x0e);
		DAT_003d = saved;
		if(DAT_00f7 != 0)
			FUN_1bad();
		(void)FUN_3031();
		FUN_2269(0x80);
		FUN_1f93();
		return;
	}
	if((DAT_0008 & 0x0f) == 0)
		(void)FUN_1b42(0x20, 0x00, 0xFC);
}

/*
 * ai_spinner_7909 - guest t$59 @$7909 (SEBB spinning vertical path).
 * +$1F = signed Y step. While non-zero: find peer t$59 ahead ($23BA) and
 * behind ($23D4); if missing, STZ +$1F (path end / lone). If found and
 * Y within ~6px ($117F), negate +$1F. Then $1AFE(+$1F).
 * Spin: ($08>>1) [& inverted if +$1F<0] &3 → $3397/$339B → $2772.
 * Occasional X+1 when ($0A&4)==0 and ($08&1). HP +$20; laser $1FFF:
 * dmg $0A (or 1 if $6A==2; none if $6A==4), $3058; <0 → score $60,
 * $3031, $1F93. Always $2289 bump.
 */
void ai_spinner_7909(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte frame;
	byte dmg;
	signed char hp;

	if(obj[0x1f] != 0) {
		if(FUN_23ba(0x59) != 0) {
			obj[0x1f] = 0;
		} else {
			if(FUN_117f() != 0)
				obj[0x1f] = (byte)(-(signed char)obj[0x1f]);
			if(FUN_23d4(0x59) != 0) {
				obj[0x1f] = 0;
			} else {
				if(FUN_117f() != 0)
					obj[0x1f] = (byte)(-(signed char)obj[0x1f]);
				FUN_1afe(obj[0x1f]);
			}
		}
	}

	frame = (byte)(DAT_0008 >> 1);
	if((signed char)obj[0x1f] < 0)
		frame ^= 0xff;
	frame &= 3;
	g_ram[0x48] = g_ram[(ushort)(0x3397 + frame)];
	g_ram[0x49] = g_ram[(ushort)(0x339b + frame)];
	FUN_2772();

	if((DAT_000a & 4) == 0 && (DAT_0008 & 1) != 0)
		FUN_1b02(1);

	if(FUN_1fff() != 0) {
		dmg = 0x0a;
		if(DAT_006a != 4) {
			if(DAT_006a == 2)
				dmg = 1;
			(void)FUN_3058();
			hp = (signed char)(obj[0x20] - dmg);
			obj[0x20] = (byte)hp;
			if(hp < 0) {
				FUN_2269(0x60);
				(void)FUN_3031();
				FUN_1f93();
				return;
			}
		}
	}
	FUN_2289();
}

/*
 * dish_shotgun_63 - guest dish retaliate / death fan.
 * Spawn `count` t$63 at X=$F6, Y=(rand&$1F)-$10.
 */
static void dish_shotgun_63(byte count)
{
	byte n;
	byte dy;

	for(n = count; n != 0; n--) {
		dy = (byte)((FUN_1fa0() & 0x1f) - 0x10);
		(void)FUN_1b34(0x63, 0xf6, dy);
	}
}

/*
 * ai_dish_8a9e - guest t$34 @$8A9E (XTNT megaphone / radar body).
 * Once: spawn t$33 eye at (0,0). Hitbox cycle $284C $0E/$12/$16.
 * Laser on primary box: SFX + 7× t$63 shotgun, no self damage.
 * +$1F!=0 (eye signaled kill): 12× shotgun, score $60, $3031, $1F93.
 */
void ai_dish_8a9e(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	if(obj[0x20] == 0) {
		obj[0x20] = 1;
		DAT_35f6 = 1;
		g_ram[0x35f6] = 1;
		(void)FUN_1b34(0x33, 0, 0);
		DAT_35f6 = 0;
		g_ram[0x35f6] = 0;
	}

	goz_284c(0x0e);
	FUN_2289();
	if(FUN_1fff() != 0) {
		(void)FUN_1cad(0x0a);
		dish_shotgun_63(7);
		return;
	}

	goz_284c(0x12);
	FUN_2289();
	(void)FUN_1fff();
	goz_284c(0x16);

	if(obj[0x1f] == 0)
		return;
	(void)FUN_1cad(0x0a);
	dish_shotgun_63(0x0c);
	FUN_2269(0x60);
	(void)FUN_3031();
	FUN_1f93();
}

/*
 * ai_eye_8d8c - guest t$33 @$8D8C (XTNT pulsing eye in dish).
 * Laser: score $60, explode, find t$34 via $23D4 and set its +$1F=1
 * (dish death shotgun), then $1F93. Miss: path @$09 pulse + bump.
 * Only the eye accepts real damage — dish hits just retaliate.
 */
void ai_eye_8d8c(void)
{
	if(FUN_1fff() != 0) {
		FUN_2269(0x60);
		(void)FUN_3058();
		if(FUN_23d4(0x34) != 0)
			return;
		_DAT_00f6[0x1f] = 1;
		FUN_1f93();
		return;
	}
	FUN_262f(0x09);
	FUN_2289();
}

/*
 * Brain digi PCM bake: guest @$8DA3 streams @$7A90 len $12D6 x3 passes
 * with ROR attenuation ($5D = pass). Host expands once into s_digi_pcm.
 */
#define GOZ_DIGI_SAMP_LEN 0x12d6
#define GOZ_DIGI_PASSES 3
#define GOZ_DIGI_PCM_LEN (GOZ_DIGI_SAMP_LEN * GOZ_DIGI_PASSES)
static signed char s_digi_pcm[GOZ_DIGI_PCM_LEN];

static void digi_bake_pcm(void)
{
	int pass;
	int i;
	int n = 0;

	for(pass = 0; pass < GOZ_DIGI_PASSES; pass++) {
		for(i = 0; i < GOZ_DIGI_SAMP_LEN; i++) {
			byte samp = g_ram[(ushort)(0x7a90 + i)];
			byte x = (byte)pass;

			/* Guest: LDX $5D / DEX / BMI skip; else ROR loop. */
			x = (byte)(x - 1);
			if((char)x >= 0) {
				for(;;) {
					byte c = (samp >= 0x80) ? 1 : 0;
					samp = (byte)((samp >> 1) | (byte)(c << 7));
					x = (byte)(x - 1);
					if((char)x < 0)
						break;
				}
			}
			s_digi_pcm[n++] = (signed char)samp;
		}
	}
}

/*
 * Guest digi: STA $FDB7 (hardware pen 7). Host: flag Soft Suzy; mirror
 * $032x only when not fading ($20==0) so FUN_0b7f can finish.
 */
static void digi_eyes_hw(byte g, byte br)
{
	g_ram[0xfda7] = g;
	g_ram[0xfdb7] = br;
	g_digi_eye_lit = 1;
	if(DAT_0020 == 0) {
		g_ram[0x327] = g;
		g_ram[0x337] = br;
	}
}

static void digi_eyes_from_samp(byte samp)
{
	digi_eyes_hw((byte)(samp >> 3), (byte)(samp >> 4));
}

/*
 * ai_digi_8d90 - guest t$95 brain digi @$8D90 (stage $38 overlay).
 * Guest: FUN_1aaa relocates type+$2 -> $8D90. Each AI tick:
 *   STZ $5D; obj+7=$50; if +$1F==0 -> idle @$8D66 (spawn t$2D fluff +
 *   $FDB7 flicker); else DEC +$1F and RTS until zero, then digi @$8DA3
 *   (SEI, stream VOL + eyes, 3 passes, joy abort, CLI @$8E40).
 * Host: fire-and-forget goz_pcm_play (rate GOZ_PCM_RATE_HZ, default 3000);
 * eye scrub from goz_pcm_pos while playing; goz_pcm_stop on joy / dock skip.
 */
// FUN_8d90
void ai_digi_8d90(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte cnt;

	DAT_005d = 0;
	g_ram[0x5d] = 0;
	obj[7] = 0x50;

	/* While laugh plays: scrub eyes; joy aborts PCM (attract skip stops too). */
	if(goz_pcm_playing()) {
		int pos = goz_pcm_pos();
		byte samp;

		if(pos < 0)
			pos = 0;
		if(pos >= GOZ_DIGI_PCM_LEN)
			pos = GOZ_DIGI_PCM_LEN - 1;
		samp = (byte)s_digi_pcm[pos];
		digi_eyes_from_samp(samp);
		if(DAT_fcb0 != 0)
			goz_pcm_stop();
		return;
	}

	cnt = obj[0x1f];
	if(cnt == 0) {
		/* LAB_8d66 -- post-digi / idle: spawn t$2D bubbles + eye flicker */
		byte xoff = (byte)((FUN_1fa0() & 0x3f) - 0x20);
		byte br;
		if(FUN_1b42(0x2d, xoff, 0) == 0) {
			_DAT_00f6[0x24] = 1;
			_DAT_00f6[0x25] = 0xfa;
			(void)FUN_1cad(4);
		}
		/* Guest: STA $FDB7 = RNG (BR packed); G=0. */
		br = FUN_1fa0();
		digi_eyes_hw(0, br);
		return;
	}
	cnt = (byte)(cnt - 1);
	obj[0x1f] = cnt;
	if(cnt != 0)
		return;

	/* ---- digi start (guest @$8DA3); host oneshot, no frame block ---- */
	digi_bake_pcm();
	FUN_2762(8);
	DAT_0046 = (byte)GOZ_DIGI_SAMP_LEN;
	DAT_0047 = (byte)(GOZ_DIGI_SAMP_LEN >> 8);
	g_ram[0x46] = DAT_0046;
	g_ram[0x47] = DAT_0047;
	/* rate/gain 0 -> host defaults (GOZ_PCM_RATE_HZ / GOZ_PCM_GAIN). */
	goz_pcm_play(s_digi_pcm, GOZ_DIGI_PCM_LEN, 0, 0);
	digi_eyes_from_samp((byte)s_digi_pcm[0]);
}

/*
 * ai_blast_8b3b - guest t$63 @$8B3B (BASE) / @$8E64 (XTNT shotgun bolt).
 * Cart-loaded template. If +$1F < 0: +$1F = (FUN_1fa0()&3)+1 (speed 1..4).
 * +$0C = step; X += ~(step<<1) via $1B02 (fast left); +$1C = step<<3.
 * JMP $2308: FUN_2289; on hit FUN_1f93.
 */
void ai_blast_8b3b(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte step = obj[0x1f];
	byte a;

	if((char)step < 0) {
		step = (byte)((FUN_1fa0() & 3) + 1);
		obj[0x1f] = step;
	}
	obj[0x0c] = step;
	a = (byte)(step << 1);
	FUN_1b02((byte)(a ^ 0xFF));
	obj[0x1c] = (byte)(a << 2);
	/* guest JMP $2308 */
	if(FUN_2289() != 0)
		FUN_1f93();
}

/*
 * goz_portal_enter_from_sign - guest t$09 hit path @$686C..$68CA.
 *
 * First touch ($13==0): FUN_2349 vs player; on hit SFX #$0B, $2F<-+$20,
 * $AD<-+$22, $1B=1, $13=$12 (fade). Miss → pens only.
 *
 * Every armed/fade frame (@$689E): temporary FUN_1b02(+5) on the sign,
 * $24A8 octant from sign→player, pull player ($3F) via $21E2/$21E0
 * through $F6 (FUN_1b1d/1b19), then FUN_1b02(-5) to undo the sign nudge.
 * That is what slides the ship into the portal during fade; without the
 * undo, the child t$09 walks +5/frame to the right edge (PC bug).
 *
 * Main loop $13→0 → dock stay / load. Needs godmode OFF for first touch.
 */
static void goz_portal_enter_from_sign(byte *sign)
{
	byte saved_6f;
	byte idx;
	byte dx;
	byte dy;

	if(sign[0x20] == 0xff) {
		g_ram[0x0f] = 1;
		FUN_1c55(4, 7);
		return;
	}
	if(DAT_0013 == 0) {
		saved_6f = DAT_006f;
		DAT_006f = 0; /* guest STZ $6F around FUN_2349 */
		if(FUN_2349() == 0) {
			DAT_006f = saved_6f;
			g_ram[0x0f] = 1;
			FUN_1c55(4, 7);
			return;
		}
		DAT_006f = saved_6f;

		FUN_1cad(0x0b);
		DAT_002f = sign[0x20];
		DAT_00ad = sign[0x22];
		DAT_001b = 1;
		DAT_0013 = 0x12;
		DAT_000e = 0;
		DAT_0010 = 0;
		g_ram[0x2f] = DAT_002f;
		g_ram[0xad] = DAT_00ad;
		g_ram[0x1b] = 1;
		g_ram[0x13] = 0x12;
		g_ram[0x0e] = 0;
		g_ram[0x10] = 0;
	}

	/* Guest @$689E..$68C1 — sign nudge, pull ship, undo nudge */
	FUN_1b02(5);
	(void)goz_24a8();
	idx = (byte)(g_ram[0xc4] & 7);
	DAT_00f6 = DAT_003f;
	DAT_00f7 = (char)DAT_0040;
	_DAT_00f6 = GUEST_PTR(CONCAT11(DAT_0040, DAT_003f));
	g_ram[0xf6] = DAT_00f6;
	g_ram[0xf7] = (byte)DAT_00f7;
	dx = g_ram[(ushort)(0x21e2 + idx)];
	dy = g_ram[(ushort)(0x21e0 + idx)];
	FUN_1b1d(dx);
	FUN_1b19(dy);
	FUN_1b02(0xfb);

	g_ram[0x0f] = 1;
	FUN_1c55(4, 7);
}

/*
 * Guest @$6802: walk list from $4450 (skip types $10..$1D), FUN_3420(9),
 * place child at parent xy (X-1), child +$1F=1 + copy +$20/+22.
 * That child is what FUN_2349-touches; parent stays at +$1F=2.
 */
static void goz_sign_spawn_touch_child(byte *parent)
{
	ushort saved = DAT_003d;
	ushort child;
	byte parent_1f = parent[0x1f];
	byte t;
	int guard;

	DAT_003d = 0x4450;
	FUN_366b();
	for(guard = 0; guard < 256; guard++) {
		if(DAT_003d < GOZ_POOL_BASE || DAT_003d >= GOZ_POOL_END)
			break;
		t = g_ram[(ushort)(DAT_003d + 2)];
		if(t >= 0x1e || t < 0x10)
			break;
		FUN_366b();
	}
	DAT_35f6 = 2;
	g_ram[0x35f6] = 2;
	FUN_3420(9);
	child = (ushort)CONCAT11(DAT_00f7, DAT_00f6);
	DAT_003d = saved;
	if(DAT_00f7 == 0 || child < GOZ_POOL_BASE || child >= GOZ_POOL_END)
		return;

	DAT_00f6 = (byte)child;
	DAT_00f7 = (char)(child >> 8);
	_DAT_00f6 = GUEST_PTR(child);
	FUN_1bad();
	FUN_1b1d(0xff);
	_DAT_00f6[0x1f] = 1;
	_DAT_00f6[0x22] = parent[0x22];
	_DAT_00f6[0x20] = parent[0x20];
	if(parent_1f == 4) {
		_DAT_00f6[0x1f] = 3;
		_DAT_00f6[0] = (byte)(_DAT_00f6[0] | 0x20);
		/* Guest JMP $35F7 frees parent; keep parent for Phase 0 safety. */
	}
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
	byte *obj = GUEST_PTR(DAT_003d);
	byte st;

	if(obj[0x21] != 0) {
		DAT_000a = 2;
		if(obj[7] == 0x50)
			DAT_000a = 7;
		g_ram[0x0a] = DAT_000a;
	}

	/* +$22 bit4: SKIP self and enter touch without +$1F==1 */
	if((obj[0x22] & 0x10) != 0) {
		obj[1] = (byte)(obj[1] | 4);
		obj[0x1d] = 0xe6;
		goz_portal_enter_from_sign(obj);
		return;
	}

	st = obj[0x1f];
	if(st == 4) {
		goz_sign_spawn_touch_child(obj);
		return;
	}
	if(st == 0) {
		obj[0x1f] = 2;
		/* Guest @$67E1: hitbox + pen seed + wide SPRIMAGE, then child */
		goz_284c(0x0f);
		obj[0x12] = 0x88;
		obj[0x16] = 0x88;
		obj[0x15] = 0xcc;
		FUN_276e(0xd2, 0x03);
		goz_sign_spawn_touch_child(obj);
		return;
	}
	if(st == 1) {
		goz_portal_enter_from_sign(obj);
		return;
	}
	if(st == 2) {
		/* Heal dumps / prior PC runs that armed without $276E */
		if(obj[5] == 0x13 && obj[6] == 0x69) {
			goz_284c(0x0f);
			obj[0x12] = 0x88;
			obj[0x16] = 0x88;
			obj[0x15] = 0xcc;
			FUN_276e(0xd2, 0x03);
		}
		/* Guest @$68CD: even shimmer $1C55; always $1C37 on D..F */
		if((DAT_0008 & 3) == 0)
			FUN_1c55(5, 7);
		FUN_1c37(0x0d, 0x0f);
		if(DAT_0013 != 0)
			return;
		/*
		 * Guest @$68E9: expand box, Y-nudge + $2314 (player bump) x2,
		 * restore box, then $2311 = FUN_1fff (stops hold-laser / parks
		 * tip t$06 via $6B) + $2314.
		 */
		goz_284c(0x13);
		FUN_1afe(0x0f);
		FUN_2314();
		FUN_1afe(0xe2);
		FUN_2314();
		FUN_1afe(0x0f);
		goz_284c(0x0f);
		(void)FUN_1fff();
		FUN_2314();
		return;
	}
	FUN_1c55(4, 7);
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
 * ai_electric_81d1 - guest t$47 @$81D1 (electrified dock landing pad).
 * Template $81C1: SPRIMAGE $8216, AI $81D1. Dump: dump_electric_dock_raze.
 *
 * Gates (force SKIP / off): $AD bit7, or $14|$15 nonzero (auto-park / land).
 * Else INC +$1F each tick; bit4 of +$1F selects phase (~16 frames):
 *   clear -> CTL1 |= $04 (SKIP, invisible / no hit)
 *   set   -> CTL1 &= ~$04; FUN_1c55(1,6) pen churn; FUN_2349 vs player;
 *            on hit STA $88 (dock electrocute — host land tick).
 * Rising edge of low nibble==0: FUN_1cad(5) zap SFX.
 */
// FUN_81d1 / tmpl AI $81D1
void ai_electric_81d1(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte st;
	byte ad = (byte)(DAT_00ad | g_ram[0xad]);

	if((ad & 0x80) != 0 || DAT_0014 != 0 || DAT_0015 != 0) {
		obj[1] = (byte)(obj[1] | 4);
		return;
	}

	st = (byte)(obj[0x1f] + 1);
	obj[0x1f] = st;
	if((st & 0x10) == 0) {
		obj[1] = (byte)(obj[1] | 4);
		return;
	}

	if((st & 0x0f) == 0)
		(void)FUN_1cad(5);

	obj[1] = (byte)(obj[1] & 0xfb);
	FUN_1c55(1, 6);
	if(FUN_2349() != 0) {
		DAT_0088 = 1;
		g_ram[0x88] = 1;
	}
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
// FUN_753c / tmpl AI $753C
void ai_park_753c(void)
{
	byte *player;
	ushort pl;
	byte x, y;
	byte ad = (byte)(DAT_00ad | g_ram[0xad]);

	FUN_1c55(4, 6);
	if((DAT_0008 & 3) == 0)
		FUN_1c55(0x0d, 0x0f);

	if((ad & 0x40) != 0)
		return;
	if(DAT_0015 != 0)
		return;

	pl = (ushort)CONCAT11(DAT_0040, DAT_003f);
	if(pl < GOZ_POOL_BASE || pl >= GOZ_POOL_END)
		return;
	player = GUEST_PTR(pl);

	if(DAT_0014 == 0) {
		if(FUN_2349() != 0) {
			DAT_0014 = 1;
			g_ram[0x14] = 1;
		}
		return;
	}

	/* Auto-park: STZ $14 then re-arm while adjusting (guest $755F). */
	DAT_0014 = 0;
	g_ram[0x14] = 0;

	x = player[7];
	if(x >= 0x4b || x < 0x37) {
		DAT_0088 = 1;
		g_ram[0x88] = 1;
		return;
	}
	if(x < 0x41) {
		player[7] = (byte)(x + 1);
		DAT_0014 = 1;
		g_ram[0x14] = 1;
	} else if(x > 0x41) {
		player[7] = (byte)(x - 1);
		DAT_0014 = 1;
		g_ram[0x14] = 1;
	}

	y = player[9];
	if(y < 0xc0) {
		player[9] = (byte)(y + 1);
		DAT_0014 = 1;
		g_ram[0x14] = 1;
	} else if(y > 0xc0) {
		player[9] = (byte)(y - 1);
		DAT_0014 = 1;
		g_ram[0x14] = 1;
	}

	if(DAT_0014 != 0)
		return;

	/* Arrived: arm land cutscene. */
	DAT_0015 = 1;
	DAT_001b = 1;
	g_ram[0x15] = 1;
	g_ram[0x1b] = 1;
	player[0x1f] = 1;
	s_dock_land_arm = 1;
}

/*
 * ai_pilot_8171 - guest t$48 @$8171 (dock tiny pilot).
 * Template $8168: SPRIMAGE $819F, AI $8171. Driven by ZP $19/$1A from
 * FUN_0de7 land cutscene (host goz_host_dock_land_tick).
 *
 * While $1A!=0: DEC $1A, X += $19, CTL0 = (($19>>2)&$20)^$20 | $45.
 * CTL1: $1A==0 -> SKIP; else clear SKIP.
 */
// FUN_8171 / tmpl AI $8171
void ai_pilot_8171(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte ctl1;

	if(DAT_001a != 0) {
		DAT_001a = (char)(DAT_001a - 1);
		g_ram[0x1a] = (byte)DAT_001a;
		obj[7] = (byte)(obj[7] + (byte)DAT_0019);
		obj[0] = (byte)(((((byte)DAT_0019 >> 2) & 0x20) ^ 0x20) | 0x45);
	}

	ctl1 = obj[1];
	if(DAT_001a == 0)
		ctl1 = (byte)(ctl1 | 4);
	else
		ctl1 = (byte)(ctl1 & 0xfb);
	obj[1] = ctl1;
}

/*
 * ai_elevator_8100 - guest t$46 @$8100 (dock elevator).
 * Template $80F5: SPRIMAGE $8135, AI $8100. Driven by ZP $16/$17.
 *
 * Pen blink: store 5 or 8 at +$0F from frame bit3.
 * While $17!=0: DEC $17 and Y += $16 (up to twice/frame). When the
 * second DEC hits 0: FUN_371f($F7) (audio voice clear).
 */
// FUN_8100 / tmpl AI $8100
void ai_elevator_8100(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte pen;

	pen = ((DAT_0008 & 8) != 0) ? (byte)5 : (byte)8;
	obj[0x0f] = pen;

	if(DAT_0017 != 0) {
		DAT_0017 = (char)(DAT_0017 - 1);
		g_ram[0x17] = (byte)DAT_0017;
		obj[9] = (byte)(obj[9] + (byte)DAT_0016);
		/* Guest only cleared on 2nd DEC; also clear on 1st if odd $17. */
		if(DAT_0017 == 0)
			FUN_371f(0xf7);
	}
	if(DAT_0017 != 0) {
		DAT_0017 = (char)(DAT_0017 - 1);
		g_ram[0x17] = (byte)DAT_0017;
		if(DAT_0017 == 0)
			FUN_371f(0xf7);
		obj[9] = (byte)(obj[9] + (byte)DAT_0016);
	}
}

/*
 * ai_warn_863b - guest t$7D @$863B ("Land here for repairs" sign).
 * Template $8630 AI $863B. If +$1F==0 and $B0==0: FUN_35f7 (remove).
 * Else if +$1F==0 and $B0!=0: +$1F=$B0 (arm). Then STZ $AF/$B0,
 * FUN_1c55(1,3). Boot sets $AF=1; first dock enter copies to $B0 so the
 * sign shows once; later deaths with $B0=0 free it immediately.
 */
// FUN_863b / tmpl AI $863B
void ai_warn_863b(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	if(obj[0x1f] == 0) {
		if(DAT_00b0 == 0) {
			FUN_35f7();
			return;
		}
		obj[0x1f] = DAT_00b0;
	}
	DAT_00af = 0;
	DAT_00b0 = 0;
	g_ram[0xaf] = 0;
	g_ram[0xb0] = 0;
	FUN_1c55(1, 3);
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
 * $9D..$10 -- FUN_1a4c before FUN_2762. Digit words from g_ram@$14DC,
 * not the fake Ghidra DAT_14dc .bss (that drew a flashing strip).
 *
 * Menu/stage stream uses AI $9E7F (ai_menu_digit_9e7f): same body after
 * FUN_1b02(+$20) scroll cancel. Dock stays on $7FB2 (no world scroll).
 */
// FUN_7fb2 / tmpl AI $7FB2
void ai_dock_hud_7fb2(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte slot = obj[0x1f];
	byte idx;
	byte *tab;
	byte lo, hi;
	ushort table;
	ushort rec;

	/* Ensure type $4D template is resident and $4A points at it. */
	FUN_1a4c(0x4d);
	FUN_15b5(0x4d);
	table = (ushort)CONCAT11(DAT_004d, DAT_004c);
	rec = (ushort)(g_ram[table] | (g_ram[(ushort)(table + 1)] << 8));
	if((byte)(rec >> 8) == 0)
		return;
	DAT_004a = (short)rec;
	g_ram[0x4a] = (byte)rec;
	g_ram[0x4b] = (byte)(rec >> 8);

	FUN_2762(0x0a);

	if(slot == 4) {
		/* Lives digit @$8006 */
		if(DAT_00df != 0) {
			DAT_00df = (byte)(DAT_00df - 1);
			g_ram[0xdf] = DAT_00df;
			if(DAT_00df == 0)
				FUN_1cad(4);
		} else if((DAT_0008 & 8) == 0 && DAT_0083 != 0) {
			obj[1] = (byte)(obj[1] | 4);
			return;
		}
		idx = (byte)DAT_0082;
		if(DAT_00df != 0) {
			if(idx == 0) {
				obj[1] = (byte)(obj[1] | 4);
				return;
			}
			idx = (byte)(idx - 1);
		}
		if((signed char)idx < 0) {
			obj[1] = (byte)(obj[1] | 4);
			return;
		}
		obj[5] = g_ram[(ushort)(0x14dc + idx)];
		obj[6] = g_ram[(ushort)(0x14e7 + idx)];
		obj[0] = 0x45;
		obj[0x0f] = 8;
		obj[0x10] = 0xcc;
		obj[1] = 0x10;
		return;
	}

	/* Password letter @$7FDB: X = +$1F slot into $74 */
	idx = slot;
	if(DAT_0029 != 0 && idx == (byte)DAT_0086) {
		byte pen = (byte)((obj[0x0f] + 1) & 7);
		pen = (byte)(pen | 8);
		if(pen >= 0x0d)
			pen = 8;
		obj[0x0f] = pen;
	} else {
		obj[0x0f] = 0x0c;
	}

	{
		byte letter = g_ram[(ushort)(0x74 + idx)];
		if(letter == 0x0b) {
			obj[1] = (byte)(obj[1] | 4);
			return;
		}
		tab = GUEST_PTR(CONCAT11((byte)DAT_00f7, DAT_00f6));
		lo = tab[(ushort)(letter << 1)];
		hi = tab[(ushort)((letter << 1) + 1)];
		FUN_276e(lo, hi);
		obj[1] = (byte)(obj[1] & 0xfb);
	}
}

/*
 * ai_menu_digit_9e7f - guest menu t$4D @$9E7F.
 * LDY #$20 / LDA ($3D),Y / JSR $1B02 then same body as $7FB2.
 * +$20 is usually 1 -- cancels listwalk X-1 so letters stay put.
 */
// FUN_9e7f
void ai_menu_digit_9e7f(void)
{
	FUN_1b02(GUEST_PTR(DAT_003d)[0x20]);
	ai_dock_hud_7fb2();
}

/*
 * ai_menu_pin_74fd - guest menu t$4C @$74FD.
 * Each frame STA Xlo=$1C / Ylo=$AB (title / menu art pin after listwalk).
 */
// FUN_74fd
void ai_menu_pin_74fd(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	obj[7] = 0x1c;
	obj[9] = 0xab;
}

/*
 * ai_queue_1750 - guest @$1750 (scroll-cancel BG / queue trampolines).
 *   if $62!=0 or ($0A&4) or ($0382&1): RTS
 *   else LDA #1 / JMP $1B02  -- cancel half of the listwalk X-1 scroll
 *   so queue/BG strips crawl at ~1px/2 frames (notes: dx=-1 idle crawl).
 */
void ai_queue_1750(void)
{
	if(DAT_0062 != 0)
		return;
	if((DAT_000a & 4) != 0)
		return;
	if((g_ram[0x0382] & 1) != 0)
		return;
	FUN_1b02(1);
}

/*
 * ai_death_6744 - guest t$0B @$6744. DEC +$1F; free via FUN_35f7 at 0.
 */
void ai_death_6744(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte t = obj[0x1f];

	if(t == 0)
		return;
	t = (byte)(t - 1);
	obj[0x1f] = t;
	if(t == 0)
		FUN_35f7();
}

static void FUN_217c(void);

/*
 * FUN_1fff - guest $1FFF. Hit-test current ($3D) for laser / registered shots.
 * Returns 1=SEC hit, 0=CLC miss.
 *   FUN_11a3; $EC!=0 -> miss
 *   Laser: $67!=2 && ($68&3)==1; Y band vs ($3F); X via ($52)+7 / $6B / $E6
 *     (candidate update; $6A=2 when $3D==$E6/$E7 from FUN_2203)
 *   Then walk $61 shot AABBs; on overlap apply type side-effects @$20C0:
 *     $04 shield → knock $217C
 *     $0C..$0E addons → bounce ($2143) or explode+clear $70+ (rand <4)
 *     $05 bomb → free (except +$24==2 sonic-beam child)
 *   Godmode ($2349 CLC) does NOT skip these — retail solids still bat addons.
 *   Final C from $6A!=0 if no shot SEC
 */

/* Guest $21CE / $21CC knock deltas (octet index from $24A8). */
static const byte s_knock_x[16] = {
	0x00, 0x02, 0x04, 0x02, 0x00, 0xfe, 0xfc, 0xfe,
	0x03, 0x03, 0x00, 0xfd, 0xfd, 0xfd, 0x00, 0x03
};
static const byte s_knock_y[16] = {
	0xfc, 0xfe, 0x00, 0x02, 0x04, 0x02, 0x00, 0xfe,
	0xfc, 0xfe, 0x03, 0x03, 0x00, 0xfd, 0xfd, 0xfd
};

static byte knock_tab(ushort base, byte idx, const byte *fb)
{
	byte v = g_ram[(ushort)(base + idx)];

	if(g_ram[0x21cc] == 0 && g_ram[0x21ce] == 0)
		return fb[idx & 15];
	return v;
}

/*
 * Guest $2143: shove hitlist obj ($F6) away from solid ($3D).
 * Temporarily aim $3F at the addon for $24A8, then FUN_1b1d/1b19 ×2.
 */
static void goz_1fff_bounce_addon(void)
{
	ushort saved_pl = (ushort)CONCAT11(DAT_0040, DAT_003f);
	ushort weap = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
	byte idx;
	byte dx, dy;

	DAT_003f = (byte)weap;
	DAT_0040 = (byte)(weap >> 8);
	g_ram[0x3f] = DAT_003f;
	g_ram[0x40] = DAT_0040;
	(void)goz_24a8();
	idx = g_ram[0xc4] & 15;

	DAT_00f6 = (byte)weap;
	DAT_00f7 = (char)(weap >> 8);
	_DAT_00f6 = GUEST_PTR(weap);
	g_ram[0xf6] = DAT_00f6;
	g_ram[0xf7] = (byte)DAT_00f7;

	dx = knock_tab(0x21ce, idx, s_knock_x);
	dy = knock_tab(0x21cc, idx, s_knock_y);
	FUN_1b1d(dx);
	FUN_1b1d(dx);
	FUN_1b19(dy);
	FUN_1b19(dy);

	DAT_003f = (byte)saved_pl;
	DAT_0040 = (byte)(saved_pl >> 8);
	g_ram[0x3f] = DAT_003f;
	g_ram[0x40] = DAT_0040;
}

/*
 * Guest $211A: explode+free addon at $F6; clear pickup ZP $70+(type-$0C).
 */
static void goz_1fff_kill_addon(byte hit_x)
{
	ushort saved = DAT_003d;
	byte typ = DAT_006a;

	g_ram[(ushort)(0x62ec + hit_x)] = 0;
	DAT_003d = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
	g_ram[0x3d] = (byte)DAT_003d;
	g_ram[0x3e] = (byte)(DAT_003d >> 8);
	(void)FUN_3031();
	FUN_35f7();
	if(typ >= 0x0c && typ <= 0x0e) {
		g_ram[(ushort)(0x70 + (byte)(typ - 0x0c))] = 0;
	}
	DAT_003d = saved;
	g_ram[0x3d] = (byte)saved;
	g_ram[0x3e] = (byte)(saved >> 8);
}

// FUN_1fff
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
	byte shot_lo;
	byte shot_hi;
	byte typ;

	DAT_006a = 0;
	DAT_0041 = DAT_003d;
	FUN_11a3();
	if(DAT_00ec != 0)
		return 0;

	hos = GUEST_PTR(DAT_003d);

	/* Laser path (hold-B): guest $2012..$2083 then falls into shot walk */
	if(DAT_0067 != 2 && (DAT_0068 & 3) == 1) {
		player = (ushort)CONCAT11(DAT_0040, DAT_003f);
		if(player < GOZ_POOL_BASE || player >= GOZ_POOL_END)
			player = goz_find_player();
		beam = DAT_0052;
		if(beam < GOZ_POOL_BASE || beam >= GOZ_POOL_END)
			beam = player;
		if(player != 0 && beam != 0) {
			pl = GUEST_PTR(player);
			py = (byte)(pl[9] - 0x9d);
			if(py <= DAT_00ea && py >= DAT_00e8 && hos[8] == 0) {
				beam_x = g_ram[(ushort)(beam + 7)];
				/* hostile right edge must reach beam X */
				if(DAT_00e9 >= beam_x) {
					e6 = (ushort)CONCAT11((byte)DAT_00e7, (byte)DAT_00e6);
					if(DAT_003d == e6) {
						/* $46 = EB if EB>=beam_X else beam_X+2 */
						if(DAT_00eb >= beam_x)
							a46 = DAT_00eb;
						else
							a46 = (byte)(beam_x + 2);
						if(a46 <= DAT_006b) {
							DAT_0021 = (char)DAT_003d;
							DAT_0022 = (char)(DAT_003d >> 8);
							DAT_006b = a46;
						}
						DAT_006a = 2;
					} else if(DAT_00eb <= DAT_006b) {
						/* nearer-left candidate for FUN_2203 -> $E6 next frame */
						DAT_0021 = (char)DAT_003d;
						DAT_0022 = (char)(DAT_003d >> 8);
						DAT_006b = DAT_00eb;
					}
				}
			}
		}
	}

	/* Registered projectiles / bombs / addons ($2F84/$2F88 tables) */
	x = (byte)DAT_0061;
	while(x != 0) {
		x = (byte)(x - 1);
		if(g_ram[(ushort)(0x63a0 + x)] != 0)
			continue;
		shot_hi = g_ram[(ushort)(0x62ec + x)];
		if(shot_hi == 0)
			continue;
		if(g_ram[(ushort)(0x6310 + x)] >= DAT_00ea)
			continue;
		if(DAT_00e8 >= g_ram[(ushort)(0x6358 + x)])
			continue;
		if(g_ram[(ushort)(0x637c + x)] >= DAT_00e9)
			continue;
		if(DAT_00eb >= g_ram[(ushort)(0x6334 + x)])
			continue;
		shot_lo = g_ram[(ushort)(0x62c8 + x)];
		DAT_00f6 = shot_lo;
		DAT_00f7 = (char)shot_hi;
		_DAT_00f6 = GUEST_PTR(CONCAT11(DAT_00f7, DAT_00f6));
		g_ram[0xf6] = DAT_00f6;
		g_ram[0xf7] = (byte)DAT_00f7;
		typ = _DAT_00f6[2];
		DAT_006a = typ;
		DAT_0021 = (char)DAT_003d;
		DAT_0022 = (char)(DAT_003d >> 8);

		/* @$20C0 type side-effects (solids rely on these; C often ignored) */
		if(typ == 0x04) {
			FUN_217c();
			return 1;
		}
		if(typ >= 0x0c && typ <= 0x0e) {
			/* dock/fade: detect only */
			if(((byte)DAT_0013 | (byte)DAT_0062) != 0)
				return 1;
			if(FUN_1fa0() < 4)
				goz_1fff_kill_addon(x);
			else
				goz_1fff_bounce_addon();
			return 1;
		}
		if(typ == 0x05) {
			byte mode24 = _DAT_00f6[0x24];

			g_ram[0x66] = mode24;
			if(mode24 != 2) {
				g_ram[(ushort)(0x62ec + x)] = 0;
				if(mode24 != 3)
					(void)FUN_3080(); /* guest $3080; keep $F6=bomb */
				FUN_362a();
			}
			return 1;
		}
		return 1;
	}
	/* Guest $2112: SEC if laser (or other) left $6A nonzero */
	if(DAT_006a != 0)
		return 1;
	return 0;
}

/*
 * FUN_217c - guest $217C. After FUN_24A8 sector index, ADC knock tables
 * $21CE→$1E / $21CC→$1F. Phase 0: 8-way index from hostile vs player
 * delta (skips full $24A8 geometry). Applied later in FUN_2dc1.
 */
static void FUN_217c(void)
{
	/* Guest $21CC/$21CE idx0 after $24A8 — soft shove screen-up. */
	DAT_001f = (char)(DAT_001f - 4);
	g_ram[0x1f] = (byte)DAT_001f;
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
	pl = (ushort)CONCAT11(DAT_0040, DAT_003f);
	if(pl < GOZ_POOL_BASE || pl >= GOZ_POOL_END)
		pl = goz_find_player();
	if(pl == 0 || g_ram[(ushort)(pl + 0x1f)] != 0 || DAT_0013 != 0)
		return 0;

	saved = DAT_003d;
	DAT_003d = pl;
	(void)FUN_3026();
	FUN_36c6();
	FUN_1cad(0x0E);
	FUN_1cad(0x0E);
	FUN_1cad(0x0E);
	DAT_003d = saved;
	if(DAT_0067 == 2) {
		DAT_0010 = 0x13;
		g_ram[(ushort)(pl + 0x1f)] = 1;
		g_ram[(ushort)(pl + 1)] =
			(byte)(g_ram[(ushort)(pl + 1)] | 4);
		DAT_001b = 1;
	} else {
		if(g_damage_enable){
			DAT_0067 = (char)(DAT_0067 + 1);
		}
		/* knock tables use hostile still in $3D */
		FUN_217c();
		FUN_217c();
		FUN_217c();
	}
	return 1;
}

/*
 * FUN_1fe9 - guest $1FE9. JSR $1FFF (laser/shot/addon vs this solid; side
 * effects bounce/kill t$0C..$0E even under godmode) then JMP $2294 player bump.
 * Used by ZORT ground/pipes/wrecks and BROT t$58 crystal barriers.
 */
// FUN_1fe9
void FUN_1fe9(void)
{
	(void)FUN_1fff();
	(void)goz_player_bump_2294();
}

/*
 * ai_seafloor_2311 - guest @$2311 (YARB t$64 via template $7E84 JMP).
 * Not $1750 scroll-cancel -- floor scrolls with the world.
 *   JSR $1FFF (laser vs solid)
 *   JSR $2349; BCC RTS
 *   on hit: SFX #$00, FUN_217c x2 soft shove (lighter than $2294 damage)
 * Stagger is spawn X/Y only; all live tiles CTL0=$85 (no H/VFLIP mix).
 */
// FUN_2311
void ai_seafloor_2311(void)
{
	(void)FUN_1fff();
	if(FUN_2349() == 0)
		return;
	FUN_1cad(0);
	FUN_217c();
	FUN_217c();
}

/*
 * ai_floor_755d - guest t$29 (EBYX @$755D / TRAX @$75A5).
 * Mid-screen path divider. Palette $1C55(5,7). If +$1F!=0: inert RTS.
 * Else: $2294 x3 (no RNG gate — stacks knock/$67 to kill in one touch)
 * then JMP $1FE9. Explains retail "no bounce, instant death" into the
 * floor strip. Cart body identical; AI PC relocates per stage.
 */
void ai_floor_755d(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	FUN_1c55(5, 7);
	if(obj[0x1f] != 0)
		return;
	(void)goz_player_bump_2294();
	(void)goz_player_bump_2294();
	(void)goz_player_bump_2294();
	FUN_1fe9();
}

/*
 * ai_missile_794e - guest t$2B @$794E (ZORT missile from t$2C).
 * FUN_1FC9 #$05; bump; Y += +$20; X -= 3; age +$21; free at $40;
 * every 16 frames FUN_314B trail spawn (another $2B at X-4).
 */
void ai_missile_794e(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte age;

	FUN_1fc9(5);
	FUN_2289();
	FUN_1afe(obj[0x20]);
	FUN_1b02(0xFD);
	age = (byte)(obj[0x21] + 1);
	obj[0x21] = age;
	if(age == 0x40) {
		FUN_35f7();
		return;
	}
	if((age & 0x0f) == 0) {
		/* guest $314B: FUN_1b42($2B, $FC, 0); INC then DEC child +$20 */
		if(FUN_1b42(0x2b, 0xfc, 0) == 0) {
			byte v = _DAT_00f6[0x20];
			_DAT_00f6[0x20] = (byte)(v + 1);
			if(FUN_1b42(0x2b, 0xfc, 0) == 0)
				_DAT_00f6[0x20] = (byte)(_DAT_00f6[0x20] - 1);
		}
	}
}

/*
 * ai_shooter_79b9 - guest t$2C @$79B9 (ZORT shooter).
 * Palette; FUN_1FC1 #$30; bump; X-1; age +$21; every 16 frames spawn $2B.
 */
void ai_shooter_79b9(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte age;

	FUN_1c55(4, 6);
	FUN_1fc1(0x30);
	FUN_2289();
	FUN_1b02(0xFF);
	age = (byte)(obj[0x21] + 1);
	obj[0x21] = age;
	if((age & 0x0f) == 0)
		(void)FUN_1b42(0x2b, 0, 0);
}

/*
 * ai_solid_7ac6 - guest t$6A @$7AC6. JMP $1FE9 only (ground strip).
 * Contact damages + knocks (godmode OFF); no Y clamp in guest.
 */
void ai_solid_7ac6(void)
{
	FUN_1fe9();
}

/*
 * ai_platform_7a91 - guest t$54 @$7A91 (NYET floating dish platform).
 * JMP $1FE9 only — scrolls with stage (no own motion); laser probe +
 * $2294 bump (lethal with godmode OFF). No score/explode (indestructible).
 * Holds t$34/$33 dish pair above it.
 */
void ai_platform_7a91(void)
{
	FUN_1fe9();
}

/*
 * ai_barrier_7f6d - guest t$23 @$7F6D / t$24 @$8030 (STAX barriers).
 * Identical body: $1C55(5,7) palette then JMP $1FE9. No motion; scroll
 * with stage. Indestructible (no score/explode). t$23 = horizontal bar,
 * t$24 = vertical bar (sprite/extents differ; AI shared). Cart @$9370/@$9433.
 */
void ai_barrier_7f6d(void)
{
	FUN_1c55(5, 7);
	FUN_1fe9();
}

/*
 * ai_hold_89d2 - guest t$22 @$89D2 (end-of-stage scroll hold).
 * Invisible helper (SPRIMAGE often $14D8). While +$1F counts down:
 *   ORA $0A,#$02 (hold scroll bit). At 0: STZ $0A, FUN_35f7 free.
 * Not a barrier — PC debug draw shows a rect; Gear paints nothing.
 * Cart @$9352; STAX end dump: xy~$004C,$009D under portal.
 */
void ai_hold_89d2(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;

	n = (byte)(obj[0x1f] - 1);
	if(n == 0) {
		DAT_000a = 0;
		g_ram[0x0a] = 0;
		FUN_35f7();
		return;
	}
	obj[0x1f] = n;
	DAT_000a = (byte)(DAT_000a | 0x02);
	g_ram[0x0a] = DAT_000a;
}

/*
 * ai_mountain_8581 - guest t$57 (TRYX @$8581 / ZAXX @$78B7).
 * goz_1710(#$AF) left-cull; JMP $1FE9 — laser probe + player bump $2294.
 * Not breakable (no score/explode); blocks ship with godmode OFF.
 * Cart body identical across stages; only AI PC relocates.
 */
void ai_mountain_8581(void)
{
	if(goz_1710(0xaf) != 0)
		return;
	FUN_1fe9();
}

/*
 * ai_crystal_79de - guest t$58 @$79DE (BROT vertical crystal barrier).
 * Looks mountain-like; indestructible solid via JMP $1FE9.
 * +$1F==0: already sized — solid only.
 * +$1F!=0: one-shot VSIZ/+ $1D from tables $3309/$32FF/$32F5 (same family
 *   as NERB t$53; index 0..9+ used — e.g. +$1F=$0A → idx 9 → vs=$0300),
 *   then clear +$1F. Bit7 set → RNG idx &7 instead of DEC.
 * Cart @$F898; pair often same X, split Y (ceiling/floor pillars).
 */
void ai_crystal_79de(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte idx;
	byte n;

	n = obj[0x1f];
	if(n != 0) {
		if((signed char)n < 0)
			idx = (byte)(FUN_1fa0() & 7);
		else
			idx = (byte)(n - 1);
		obj[0x0d] = shroom_tab8(0x3309, idx, s_shroom_0d);
		obj[0x0e] = shroom_tab8(0x32FF, idx, s_shroom_0e);
		obj[0x1d] = shroom_tab8(0x32F5, idx, s_shroom_1d);
		obj[0x1f] = 0;
	}
	FUN_1fe9();
}

/*
 * ai_bar_7c92 - guest t$94 @$7C92 (TRYX metal bar / later crushers).
 * +$23!=0: skip motion (TRYX stationary gap under t$29).
 * +$23==0: oscillate — DEC +$21; on underflow reload +$21←+$20, negate
 *   +$1F (Y vel); SFX $02 when reversing to +Y and CTL0 VFLIP clear;
 *   then Y+=+$1F.
 * Hit: $284C #$12 / #$16 extents → $1FFF + $2289 each (blocks/damages;
 *   no score/explode — indestructible). Final $284C #$1A extents only.
 */
void ai_bar_7c92(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte v;

	if(obj[0x23] == 0) {
		v = (byte)(obj[0x21] - 1);
		obj[0x21] = v;
		if((signed char)v < 0) {
			obj[0x21] = obj[0x20];
			v = (byte)(~obj[0x1f] + 1);
			obj[0x1f] = v;
			if((signed char)v >= 0) {
				if((obj[0] & 0x10) == 0)
					(void)FUN_1cad(0x02);
			}
		}
		FUN_1afe(obj[0x1f]);
	}

	goz_284c(0x12);
	(void)FUN_1fff();
	FUN_2289();
	goz_284c(0x16);
	(void)FUN_1fff();
	FUN_2289();
	goz_284c(0x1a);
}

/*
 * FUN_27e2 - guest $27E2. One-shot scale latch from +$1F.
 *
 * If +$1F==0: RTS. Else: X=+$1F; clear +$1F; write X into HSIZ/VSIZ hi
 * (+$0C/+0E) so scale N -> SPRHSIZ/VSIZ = $N00; snapshot +$1B..+$1E into
 * $ED..$F0; then add that base box onto +$1B..+$1E (N-1) times (expand
 * collision with the visual scale). ZORT t$6B spawns with +$1F=2 ->
 * HV=$0200 and doubled hitbox; without this, +$1F stays live and the
 * flicker branch in $7B72 HFLIP-jitters every frame.
 */
// FUN_27e2
static void FUN_27e2(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;
	byte i;
	byte base[4];

	n = obj[0x1f];
	if(n == 0)
		return;
	obj[0x1f] = 0;
	obj[0x0c] = n; /* HSIZ hi */
	obj[0x0e] = n; /* VSIZ hi */

	for(i = 0; i < 4; i++) {
		base[i] = obj[(byte)(0x1b + i)];
		g_ram[(ushort)(0xed + i)] = base[i];
	}

	while(n > 1) {
		n = (byte)(n - 1);
		for(i = 0; i < 4; i++)
			obj[(byte)(0x1b + i)] =
				(byte)(obj[(byte)(0x1b + i)] + base[i]);
	}
}

/*
 * ai_scenery_7b72 - guest t$6B @$7B72 (ZORT green tower).
 * If +$1F!=0: random HFLIP via FUN_1fa0 (one frame before scale latch).
 * FUN_27E2 latches scale from +$1F; JMP $1750 scroll-cancel like t$11.
 */
// FUN_7b72
void ai_scenery_7b72(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	if(obj[0x1f] != 0)
		obj[0] = (byte)(obj[0] ^ (byte)((FUN_1fa0() << 1) & 0x20));
	FUN_27e2();
	ai_queue_1750();
}

/*
 * ai_break_7c71 - guest t$6C @$7C71. If +$20!=0: JMP $1FE9 (wreck solid).
 * Else FUN_27E2 + laser: score $37, FUN_3031, +$20=1, FUN_276e wreck.
 */
void ai_break_7c71(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	if(obj[0x20] != 0) {
		FUN_1fe9();
		return;
	}
	FUN_27e2();
	if(FUN_1fff() == 0)
		return;
	FUN_2269(0x37);
	(void)FUN_3031();
	obj[0x20] = 1;
	FUN_276e(0x67, 2); /* guest LDX#2 LDY#$67 */
}

/*
 * ai_break_7fec - guest t$6F @$7FEC (ZORT destructible cone/tower).
 * Intact (+$1F==0): bump; laser -> FUN_3031, score $80, +$1F=1, fall into
 * wreck path same tick (BRA $800E).
 * Wreck (+$1F!=0): +$1B=$13, FUN_276e($32,$02) -> SPRIMAGE type_rec+$0132
 * ($8110 cracked tower), keep $1FFF. Do NOT FUN_35f7 -- that deleted the
 * wreck (gears_t70 keeps t$6F img $8110; pc_t70 had no t$6F left).
 * Dead $800A JMP $35F7 is unreachable from this AI.
 */
// FUN_7fec
void ai_break_7fec(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	FUN_2289();
	if(obj[0x1f] == 0) {
		if(FUN_1fff() == 0)
			return;
		(void)FUN_3031();
		FUN_2269(0x80);
		obj[0x1f] = 1;
		/* guest BRA $800E -- wreck art this frame */
	}
	obj[0x1b] = 0x13;
	FUN_276e(0x32, 2);
	(void)FUN_1fff();
}

/*
 * ai_break_81f7 - guest t$71 @$81F7 (ZORT dome).
 * Intact (+$1F==0): bump; laser only if $6A==2 (hold-B lock) -> FUN_3031,
 * score $10 x40, +$1F=1, then fall into wreck path same tick.
 * Wreck (+$1F!=0): +$1B=$11, FUN_276e($B1,$02) -> cracked SPRIMAGE
 * (type_rec+$01B1 = $839F), keep testing $1FFF. Do NOT FUN_35f7 -- that
 * deleted the dome top on PC (gears_t71 keeps t$71 img $839F).
 */
// FUN_81f7
void ai_break_81f7(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;

	FUN_2289();
	if(obj[0x1f] == 0) {
		if(FUN_1fff() == 0)
			return;
		if(DAT_006a != 2)
			return;
		(void)FUN_3031();
		for(n = 0x28; n != 0; n--)
			FUN_2269(0x10);
		obj[0x1f] = 1;
		/* guest BRA $8226 -- wreck art this frame */
	}
	obj[0x1b] = 0x11;
	FUN_276e(0xb1, 2);
	(void)FUN_1fff();
}

/*
 * ai_box_7771 - guest t$77 @$7771 (BOXX destructible crate).
 * Stationary solid ($2289). HP in +$1F:
 *   <$54: intact SPRIMAGE (tmpl $77DD); occasional $1C55 flicker
 *   $54..$59: damaged art via $276E(Y=$F5,X=3) → tmpl+$2F5 ($7A5D)
 *   >=$5A: $3031 + score $40 + $1F93 kill
 * Laser hit ($1FFF): +1 if $6A is 2 or 4, else +$0C; $3058 chip FX + score 1.
 */
void ai_box_7771(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte hp = obj[0x1f];
	byte dmg;

	if(hp < 0x54) {
		byte idx = (byte)(hp >> 4);
		if((DAT_0008 & g_ram[(ushort)(0x3313 + idx)]) == 0) {
			FUN_1c55(5, 7);
			FUN_1c55(0x0d, 0x0f);
		}
	}

	FUN_2289();
	if(FUN_1fff() != 0) {
		dmg = 1;
		if(DAT_006a != 4 && DAT_006a != 2)
			dmg = 0x0c;
		hp = (byte)(hp + dmg);
		obj[0x1f] = hp;
		(void)FUN_3058();
		FUN_2269(1);
	}

	hp = obj[0x1f];
	if(hp < 0x54)
		return;
	if(hp < 0x5a) {
		FUN_276e(0xf5, 3); /* damaged crate sprite */
		return;
	}
	(void)FUN_3031();
	FUN_2269(0x40);
	FUN_1f93();
}

/*
 * ai_column_7f96 - guest t$6E/$72 @$7F96/@$84ED → $279A → $27A0 then $1FE9.
 * If +$1F!=0: spawn that many stacked copies (move parent by −ext−1 each),
 * then lethal solid. Vertical column when script loads +$1F.
 * NERB relocates t$2F dragon to $7F96 — FUN_165f must gate by type.
 *
 * Guest $27B0: LDY#$1B / CLC / LDA#0 / SBC ($3D),Y / STA $ED.
 * CLC before SBC forces borrow => $ED = -ext - 1 (not plain -ext).
 * t$6E +$1B=$10 -> $ED=$EF (-$11). gears_t6e Y $120/$131/$142/$153;
 * PC had -$10 so seams overlapped (missing yellow joint pixels).
 */
void ai_column_7f96(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;
	byte saved;
	byte ed;

	n = obj[0x1f];
	if(n != 0) {
		obj[0x1f] = 0;
		/* CLC; LDA #0; SBC (+$1B) => -ext - 1 */
		ed = (byte)(~obj[0x1b]);
		saved = DAT_35f6;
		DAT_35f6 = 1;
		g_ram[0x35f6] = 1;
		n = (byte)(n - 1); /* guest DEX before first spawn test */
		while(n != 0) {
			if(FUN_1b42(obj[2], 0, 0) != 0)
				break;
			_DAT_00f6[0x1f] = 0;
			/* Guest FUN_1afe($ED) on parent ($3D), not child */
			FUN_1afe(ed);
			n = (byte)(n - 1);
		}
		DAT_35f6 = saved;
		g_ram[0x35f6] = saved;
	}
	FUN_1fe9();
}

/*
 * ai_flame_8bd0 - guest t$76 @$8BD0 (ZORT animated flame).
 * Template $8BC0: SPRIMAGE $8C07, AI $8BD0. Dump: gears_t76_flame.
 *
 * ($08&3)==0: EOR SPRCTL0 #$20 (HFLIP flicker).
 * +$20 += +$21 (phase step; stream arms +$21=$03).
 * Triangle from +$20: lo5 = & $1F; if bit5 set EOR #$1F; then +$08.
 * FUN_312F(A) -> VSIZ word (A<<4); ASL A -> +$1B hitbox tracks stretch.
 * JMP $2289 contact damage.
 *
 * PC had no $8BD0 case: VSIZ stayed $0100, +$20 never advanced
 * (gears VSIZ~$0250 +$20~$62 vs pc $0100 +$20=$00).
 */
// FUN_8bd0 / tmpl AI $8BD0
void ai_flame_8bd0(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte phase;
	byte x;

	if((DAT_0008 & 3) == 0)
		obj[0] = (byte)(obj[0] ^ 0x20);

	phase = (byte)(obj[0x21] + obj[0x20]);
	obj[0x20] = phase;

	x = (byte)(phase & 0x1f);
	if((phase & 0x20) != 0)
		x = (byte)(x ^ 0x1f);
	x = (byte)(x + 8);

	FUN_312f(x);
	obj[0x1b] = (byte)(x << 1);
	(void)FUN_2289();
}

/*
 * ai_pipe_1fe9 - guest t$73/$74 JMP $1FE9; t$70 @$81E0 → $2831 (VSIZ latch
 * from +$1F then $1FE9). Lethal solid / flame hazard — not breakable.
 */
void ai_pipe_1fe9(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;

	/* $2837 body when entered via $2831 (t$70) */
	if(g_ram[(ushort)(DAT_003d + 2)] == 0x70) {
		n = obj[0x1f];
		if(n != 0) {
			obj[0x1f] = 0;
			obj[0x0e] = n;
			obj[0x1d] = n;
		}
	}
	FUN_1fe9();
}

/*
 * FUN_2289 - guest $2289. RNG gate when $63==0, then $2294 bump.
 */
// FUN_2289
byte FUN_2289(void)
{
	if(DAT_0063 == 0) {
		if(FUN_1fa0() >= 0x28)
			return 0;
	}
	return goz_player_bump_2294();
}

/*
 * FUN_1f93 - arm hostile death FX (exhaust AI JMP / laser JSR @$1FE0).
 * Guest $1F93: STA #3 to +$1F, STA #$0B to type.
 */
// FUN_1f93
void FUN_1f93(void)

{
	g_ram[(ushort)(DAT_003d + 0x1f)] = 3;
	g_ram[(ushort)(DAT_003d + 2)] = 0x0b;
	return;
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
// FUN_288f
byte FUN_288f(byte a_base)
{
	byte *obj = GUEST_PTR(DAT_003d);
	ushort thresh = (ushort)(a_base + 0x9D);
	ushort vel;
	ushort y;

	g_ram[0xd4] = 0;
	g_ram[0xd5] = (byte)thresh;
	g_ram[0xd6] = (byte)(thresh >> 8);

	vel = (ushort)(obj[0x22] | (obj[0x23] << 8));
	vel = (ushort)(vel + 0x0200);
	obj[0x22] = (byte)vel;
	obj[0x23] = (byte)(vel >> 8);
	FUN_1aba(9, 0x20);

	y = (ushort)(obj[9] | (obj[10] << 8));
	if(y < thresh) {
		/* Guest: FUN_1b02($F6) — omitted (see comment above) */
		return 0;
	}

	/* Clamp to thresh-1, negate velocity */
	if(g_ram[0xd5] == 0)
		g_ram[0xd6] = (byte)(g_ram[0xd6] - 1);
	g_ram[0xd5] = (byte)(g_ram[0xd5] - 1);
	obj[9] = g_ram[0xd5];
	obj[10] = g_ram[0xd6];

	vel = (ushort)(obj[0x22] | (obj[0x23] << 8));
	vel = (ushort)(0 - vel);
	obj[0x22] = (byte)vel;
	obj[0x23] = (byte)(vel >> 8);

	g_ram[0xd4] = (byte)(g_ram[0xd4] - 1);
	return g_ram[0xd4];
}

/*
 * ai_spawner_6c3f - guest t$08 spawner @$6C3F (AI from type table).
 *   if ($0A&2) free
 *   JSR $261F (path @ $25FF)
 *   if +$22 != 0: DEC +$22; RTS
 *   else reload +$22 from +$21; optional RNG (+$24 bit7) / pri bit6;
 *   FUN_1b34(+$1F, 0, 0); on ok maybe copy +$25 -> child[+$24&$3F];
 *   if +$23 == +$20 free else INC +$20
 *
 * TREY floor strips: script `08 5c 00 fb 1f 29 ... fb 1a 00` -- child
 * t$29 at stream Y $5C+$9D=$F9. FUN_261f freezes Y for +$1F==$29 so a
 * path cursor that wanders into the $25FF bob block cannot stair-step
 * the platform (see pc_spawn dumps).
 */
void ai_spawner_6c3f(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte flags;
	byte slot;
	byte child_val;

	if((DAT_000a & 2) != 0) {
		FUN_35f7();
		return;
	}
	FUN_261f();

	if(obj[0x22] != 0) {
		obj[0x22] = (byte)(obj[0x22] - 1);
		return;
	}

	obj[0x22] = obj[0x21];
	flags = obj[0x24];
	if((flags & 0x80) != 0) {
		byte r = FUN_1fa0();
		r = (byte)(r & obj[0x21]);
		obj[0x22] = (byte)(r + obj[0x26]);
	}
	if((flags & 0x40) != 0)
		DAT_35f6 = 1;

	if(FUN_1b34(obj[0x1f], 0, 0) != 0) {
		DAT_35f6 = 0;
		goto post_emit;
	}
	DAT_35f6 = 0;

	slot = (byte)(flags & 0x3F);
	if(slot != 0x3F) {
		child_val = obj[0x25];
		_DAT_00f6[slot] = child_val;
	}

post_emit:
	if(obj[0x23] == obj[0x20]) {
		FUN_35f7();
		return;
	}
	obj[0x20] = (byte)(obj[0x20] + 1);
}



void FUN_1c55(byte param_1, byte param_2)

{
	byte bVar1;
	char cVar2;
	byte bVar3;

	/* Palette nibble blend on GoObj at $3D: pens [X..Y] packed in +$0F..+$16.
	 * FUN_1c98 reads nibble; FUN_1c6f writes (@$1C82 lo / @$1C94 hi).
	 * Player idle @$50D8: when ($08&1)==0 -> FUN_1c55($0D,$0F) (pen shimmer). */
	DAT_00aa = param_1;
	DAT_00ab = param_2;
	/* Y = DAT_00ab */
	DAT_00ac = FUN_1c98(DAT_00ab);
	bVar3 = DAT_00ab;
	do {
		cVar2 = bVar3 - 1; /* DEY */
		bVar1 = FUN_1c98(cVar2);
		cVar2 = cVar2 + 1; /* INY */
		/* A = nibble, Y = index */
		FUN_1c6f(bVar1, cVar2);
		bVar3 = cVar2 - 1;
	} while(bVar3 != DAT_00aa);
	DAT_00a9 = DAT_00ac;
	bVar1 = (bVar3 >> 1) + 0xf;
	if((bVar3 & 1) == 0) {
		DAT_00a9 = DAT_00ac << 4;
		g_ram[(ushort)(DAT_003d + (ushort)bVar1)] = g_ram[(ushort)(DAT_003d + (ushort)bVar1)] & 0xf | DAT_00a9;
	}
	else {
		g_ram[(ushort)(DAT_003d + (ushort)bVar1)] = g_ram[(ushort)(DAT_003d + (ushort)bVar1)] & 0xf0 | DAT_00ac;
	}
	return;
}

/*
 * FUN_1c37 - guest $1C37. Same pen range as $1C55 but shifts ascending
 * (Y from X toward AB). Tank t$4F uses this when +$20>=0 (driving right).
 */
// FUN_1c37
void FUN_1c37(byte param_1, byte param_2)
{
	byte bVar1;
	byte y;

	DAT_00aa = param_1;
	DAT_00ab = param_2;
	DAT_00ac = FUN_1c98(DAT_00aa);
	y = DAT_00aa;
	do {
		y = (byte)(y + 1);
		bVar1 = FUN_1c98(y);
		FUN_1c6f(bVar1, (byte)(y - 1));
	} while(y != DAT_00ab);
	DAT_00a9 = DAT_00ac;
	bVar1 = (byte)((y >> 1) + 0xf);
	if((y & 1) == 0) {
		DAT_00a9 = (byte)(DAT_00ac << 4);
		g_ram[(ushort)(DAT_003d + (ushort)bVar1)] =
			(byte)(g_ram[(ushort)(DAT_003d + (ushort)bVar1)] & 0xf | DAT_00a9);
	} else {
		g_ram[(ushort)(DAT_003d + (ushort)bVar1)] =
			(byte)(g_ram[(ushort)(DAT_003d + (ushort)bVar1)] & 0xf0 | DAT_00ac);
	}
}

void FUN_1c6f(byte param_1, byte param_2)

{
	byte bVar1;

	bVar1 = (param_2 >> 1) + 0xf;
	if((param_2 & 1) == 0) {
		DAT_00a9 = param_1 << 4;
		g_ram[(ushort)(DAT_003d + (ushort)bVar1)] = g_ram[(ushort)(DAT_003d + (ushort)bVar1)] & 0xf | DAT_00a9;
	}
	else {
		DAT_00a9 = param_1;
		g_ram[(ushort)(DAT_003d + (ushort)bVar1)] = g_ram[(ushort)(DAT_003d + (ushort)bVar1)] & 0xf0 | param_1;
	}
	return;
}



byte FUN_1c98(byte param_1)

{
	byte bVar1;

	bVar1 = g_ram[(ushort)(DAT_003d + (ushort)(byte)((param_1 >> 1) + 0xf))];
	if(!(bool)(param_1 & 1)) {
		bVar1 = bVar1 >> 4;
	}
	return bVar1 & 0xf;
}



/*
 * FUN_1cad - SFX by index (guest $1CAD).
 * If $9A!=0, mute (RTS). Else Y=pri @$1CCA,A ; A/X=stream @$1CD9/@$1CE8 ;
 * JSR audio_voice. Notable ids (L1):
 *   $04 enemy kill OR t$2D spawn (pri $21, often preempted by music)
 *   $0E player damage stage-up - x3 @$22B8 (0->1 and 1->2); also the
 *       audible "big" hit before death (no separate death sample)
 *   $06 dead code @$22DF (unreachable); live death-arm @$22F0 is silent
 *   $07/$08 weapon cues; $00..$02 / $09/$0B UI/other
 */
byte FUN_1cad(byte param_1)

{
	undefined1 uStack0000;

	if(DAT_009a != 0) {
		/* Early RTS: A still holds param_1 (caller may DEC A) */
		return param_1;
	}
	uStack0000 = (&DAT_1ce8)[param_1];
	audio_voice((&DAT_1cd9)[param_1], uStack0000, (&DAT_1cca)[param_1]);
	/* Guest leaves A from audio_voice; callers that DEC A expect the index */
	return param_1;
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

	DAT_00e6 = DAT_0021;
	DAT_00e7 = DAT_0022;
	g_ram[0xe6] = (byte)DAT_00e6;
	g_ram[0xe7] = (byte)DAT_00e7;

	if(!(((DAT_0068 & 3) == 1) && (DAT_001b == 0) && (DAT_0067 != 2))) {
		DAT_006b = 200;
		g_ram[0x6b] = 200;
	}

	if(DAT_0052 < GOZ_POOL_BASE || DAT_0054 < GOZ_POOL_BASE)
		return;

	for(guard = 0; guard < 16; guard++) {
		if(DAT_006b >= 0xc9) {
			DAT_006b = 200;
			g_ram[0x6b] = 200;
		}

		tip_x = DAT_006b;
		g_ram[(ushort)(DAT_0054 + 7)] = tip_x;

		nose_x = g_ram[(ushort)(DAT_0052 + 7)];
		/* Guest: SEC SBC tip-nose / BCC → repark $6B=$C8 */
		if(tip_x < nose_x) {
			DAT_006b = 200;
			g_ram[0x6b] = 200;
			continue;
		}

		diff = (byte)((tip_x - nose_x) >> 1);
		g_ram[(ushort)(DAT_0052 + 0x0c)] = diff;

		g_ram[(ushort)(DAT_0054 + 1)] =
			(byte)(g_ram[(ushort)(DAT_0054 + 1)] & 0xfb);
		g_ram[(ushort)(DAT_0054 + 9)] =
			g_ram[(ushort)(DAT_0052 + 9)];
		g_ram[(ushort)(DAT_0054 + 10)] =
			g_ram[(ushort)(DAT_0052 + 10)];
		DAT_006b = 200;
		g_ram[0x6b] = 200;
		g_ram[(ushort)(DAT_0054 + 8)] = 0;
		return;
	}
}



/*
 * FUN_225e - stage/bonus BCD add (guest $225E).
 * BIT $6F / BMI RTS; SED; CLC; ADC $33; BRA share-carry -> $34/$35; CLD;
 * JMP FUN_1265. Callers @$0DF9 (A=5), @$0E91 (A=1) -> +500 / +100 display.
 */
void FUN_225e(byte param_1)

{
	if((DAT_006f & 0x80) != 0) {
		return;
	}
	/* SED decimal ADC chain on $33..$35 - see asm; then: */
	(void)param_1;
	FUN_1265();
}

/*
 * FUN_2269 - combat BCD add (guest $2269).
 * BIT $6F / BMI RTS; SED; CLC; ADC $32; ADC #$00 -> $33..$35; CLD;
 * JMP FUN_1265.
 */
static byte goz_bcd8_adc(byte a, byte b, byte *carry)
{
	unsigned lo = (unsigned)(a & 0x0f) + (unsigned)(b & 0x0f) + *carry;
	unsigned hi;

	*carry = 0;
	if(lo > 9) {
		lo -= 10;
		*carry = 1;
	}
	hi = (unsigned)(a >> 4) + (unsigned)(b >> 4) + *carry;
	*carry = 0;
	if(hi > 9) {
		hi -= 10;
		*carry = 1;
	}
	return (byte)(lo | (hi << 4));
}

void FUN_2269(byte param_1)

{
	byte c;

	if((DAT_006f & 0x80) != 0) {
		return;
	}
	c = 0;
	g_ram[0x32] = goz_bcd8_adc(g_ram[0x32], param_1, &c);
	g_ram[0x33] = goz_bcd8_adc(g_ram[0x33], 0, &c);
	g_ram[0x34] = goz_bcd8_adc(g_ram[0x34], 0, &c);
	g_ram[0x35] = goz_bcd8_adc(g_ram[0x35], 0, &c);
	FUN_1265();
}



// WARNING: Globals starting with '_' overlap smaller symbols at the same address

/*
 * FUN_2326 - guest $2326. Lock player: $1B=1, player +$1F=1, SKIP on
 * player and parts ($54 tip / $56 shield / $52 nose). Uses ZP $3F, not $F6.
 */
void FUN_2326(void)

{
	ushort pl = (ushort)CONCAT11((byte)DAT_0040, DAT_003f);
	byte *player;

	DAT_001b = 1;
	g_ram[0x1b] = 1;

	if(pl >= GOZ_POOL_BASE && pl < GOZ_POOL_END) {
		player = GUEST_PTR(pl);
		player[0x1f] = 1;
		player[1] = (byte)(player[1] | 4);
		_DAT_003f = player;
	}

	if(DAT_0054 >= GOZ_POOL_BASE && DAT_0054 < GOZ_POOL_END)
		g_ram[(ushort)(DAT_0054 + 1)] =
			(byte)(g_ram[(ushort)(DAT_0054 + 1)] | 4);
	if(DAT_0056 >= GOZ_POOL_BASE && DAT_0056 < GOZ_POOL_END)
		g_ram[(ushort)(DAT_0056 + 1)] =
			(byte)(g_ram[(ushort)(DAT_0056 + 1)] | 4);
	if(DAT_0052 >= GOZ_POOL_BASE && DAT_0052 < GOZ_POOL_END)
		g_ram[(ushort)(DAT_0052 + 1)] =
			(byte)(g_ram[(ushort)(DAT_0052 + 1)] | 4);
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

	if(DAT_0062 == 0)
		return 0;
	if(idx < 4 || idx > 58)
		return 0;
	if(!goz_dock_stage_ok(idx))
		return 0;

	DAT_0087 = idx;
	DAT_0084 = (char)idx;
	DAT_0080 = (char)idx;
	g_ram[0x87] = idx;
	g_ram[0x84] = idx;
	g_ram[0x80] = idx;

	FUN_103c((char)idx);
	c = 3;
	do {
		g_ram[(ushort)(byte)(c + 0x74)] = g_ram[(ushort)(byte)(c + 0x78)];
		c = (char)(c - 1);
	} while(c >= 0);

	FUN_0968(g_ram[(ushort)((idx & 7) + 0xdba)]);

	p = (ushort)(0x0fc6 + ((ushort)idx << 1));
	b0 = g_ram[p];
	b1 = g_ram[(ushort)(p + 1)];
	/* Screen order = hi0 lo0 hi1 lo1 (manual CODE). $0B nibble -> '?'. */
	name[0] = ((b0 >> 4) <= 10) ? alpha[b0 >> 4] : '?';
	name[1] = ((b0 & 0x0f) <= 10) ? alpha[b0 & 0x0f] : '?';
	name[2] = ((b1 >> 4) <= 10) ? alpha[b1 >> 4] : '?';
	name[3] = ((b1 & 0x0f) <= 10) ? alpha[b1 & 0x0f] : '?';
	name[4] = 0;
	fprintf(stderr, "stage %u %s\n", (unsigned)idx, name);
	s_dock_stage_override = (int)idx;
	return 1;
}

/*
 * goz_dock_stage_step - numpad +/- browse. dir>0 next, dir<0 prev.
 * Returns new index, or -1 if not docked / no change possible.
 */
int goz_dock_stage_step(int dir)
{
	byte cur;
	byte next;

	if(DAT_0062 == 0)
		return -1;
	cur = DAT_0087;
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
	/* Dump reload / cold re-entry: leave attract unless caller re-enters. */
	s_attract_phase = GOZ_ATTRACT_OFF;
	s_attract_timer = 0;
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

/*
 * FUN_2349 - AABB hit test vs box at $0368..$036B.
 * Guest $2349. Copies $3D/$3E -> $41/$42, FUN_11a3 fills $E8..$EB,
 * then compares. Returns 6502 carry: SEC=1 hit, CLC=0 miss.
 * (Ghidra lost the SEC/CLC; restored from asm at $2381/$2383.)
 * Godmode: always CLC — blocks FUN_2289 damage and other $2349 callers
 * (portal sign touch also misses; turn godmode off to enter portals).
 */
// FUN_2349
byte FUN_2349(void)

{
	if(g_godmode)
		return 0; /* CLC — Gear $2381=$18 */
	if(DAT_009a == '\0' && DAT_006f == '\0') {
		/* LDA $3D / STA $41 ; LDA $3E / STA $42 */
		DAT_0041 = DAT_003d;
		FUN_11a3();
		if((((DAT_00ec == '\0' && DAT_036c == '\0') && (DAT_0368 < DAT_00ea)) &&
			(DAT_00e8 < DAT_036a)) &&
			(((DAT_036b < DAT_00e9 && (DAT_00eb < DAT_0369)) && (DAT_0010 == '\0')))) {
			return 1; /* SEC - hit */
		}
	}
	return 0; /* CLC - miss / gated off */
}



void FUN_2385(void)

{
	DAT_00f6 = g_ram[(ushort)(DAT_003d + 3)];
	DAT_00f7 = g_ram[(ushort)(DAT_003d + 4)];
	return;
}



/*
 * FUN_23a1 - follow next-object link ($F6)+3/+4 -> $F6/$F7.
 * Guest: ORA next; BEQ SEC / else CLC. Return 1=SEC (null), 0=CLC.
 */
// FUN_23a1
byte FUN_23a1(void)
{
	ushort cur = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
	ushort next = (ushort)(g_ram[(ushort)(cur + 3)] |
		((ushort)g_ram[(ushort)(cur + 4)] << 8));

	DAT_00f6 = (byte)next;
	DAT_00f7 = (char)(next >> 8);
	_DAT_00f6 = GUEST_PTR(next);
	g_ram[0xf6] = DAT_00f6;
	g_ram[0xf7] = (byte)DAT_00f7;
	return (byte)(next == 0); /* SEC if null */
}

/*
 * FUN_239d - guest $239D. Like $23A1 but follows back link +$17/+18.
 */
// FUN_239d
byte FUN_239d(void)
{
	ushort cur = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
	ushort back = (ushort)(g_ram[(ushort)(cur + 0x17)] |
		((ushort)g_ram[(ushort)(cur + 0x18)] << 8));

	DAT_00f6 = (byte)back;
	DAT_00f7 = (char)(back >> 8);
	_DAT_00f6 = GUEST_PTR(back);
	g_ram[0xf6] = DAT_00f6;
	g_ram[0xf7] = (byte)DAT_00f7;
	return (byte)(back == 0);
}

/*
 * FUN_1bbe - guest $1BBE. Copy HPOS/VPOS from ($F6) onto ($3D).
 * Dragon segments use this to trail the next $2F/$30 in the chain.
 */
// FUN_1bbe
void FUN_1bbe(void)
{
	byte *src = _DAT_00f6;
	byte *dst = GUEST_PTR(DAT_003d);

	dst[7] = src[7];
	dst[8] = src[8];
	dst[9] = src[9];
	dst[10] = src[10];
}



/*
 * FUN_23b6 - walk $F6 list until type==A (or end).
 * Guest: CMP type / BEQ RTS; JSR $23A1 / BCS RTS; loop.
 * Prior host used `while(!(A<=type))` which exited on the first type>A
 * (dock: $A9) — never reached t$01, then FUN_0f53 freed the player.
 */
// FUN_23b6
void FUN_23b6(byte param_1)

{
	ushort cur;

	DAT_00bf = param_1;
	for(;;) {
		cur = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
		if(cur == 0)
			return;
		if(g_ram[(ushort)(cur + 2)] == DAT_00bf)
			return;
		if(FUN_23a1() != 0)
			return;
	}
}



// WARNING: Globals starting with '_' overlap smaller symbols at the same address

/*
 * FUN_23ba - guest $23BA. Walk forward from ($3D) next until type==A.
 * Returns 0=CLC found ($F6 on match), 1=SEC not found / empty.
 */
// FUN_23ba
byte FUN_23ba(byte param_1)
{
	ushort cur;

	DAT_00bf = param_1;
	FUN_2385();
	if(DAT_00f7 == 0)
		return 1;
	for(;;) {
		cur = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
		if(cur == 0)
			return 1;
		if(g_ram[(ushort)(cur + 2)] == DAT_00bf)
			return 0;
		if(FUN_23a1() != 0)
			return 1;
	}
}

/*
 * FUN_23ee - guest $23EE. Find type A walking back-links from ($3D).
 * $2391 then loop: match → CLC; type $07 → $239D continue; else SEC.
 * Returns 0=CLC found ($F6 on match), 1=SEC miss. Used by t$5E → head.
 */
// FUN_23ee
byte FUN_23ee(byte param_1)
{
	ushort cur;
	byte t;
	int guard;

	DAT_00bf = param_1;
	goz_2391();
	if(DAT_00f7 == 0)
		return 1;

	for(guard = 0; guard < 64; guard++) {
		cur = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
		if(cur == 0 || cur < GOZ_POOL_BASE || cur >= GOZ_POOL_END)
			return 1;
		t = g_ram[(ushort)(cur + 2)];
		if(t == DAT_00bf)
			return 0;
		if(t != 0x07)
			return 1;
		if(FUN_239d() != 0)
			return 1;
	}
	return 1;
}

/*
 * FUN_23d4 - guest $23D4. Like $23EE but keep walking back-links until
 * type A matches (does not abort on non-$07). t$36 body - mouth.
 * Returns 0=CLC found, 1=SEC miss.
 */
// FUN_23d4
byte FUN_23d4(byte param_1)
{
	ushort cur;
	int guard;

	DAT_00bf = param_1;
	goz_2391();
	if(DAT_00f7 == 0)
		return 1;

	for(guard = 0; guard < 64; guard++) {
		cur = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
		if(cur == 0 || cur < GOZ_POOL_BASE || cur >= GOZ_POOL_END)
			return 1;
		if(g_ram[(ushort)(cur + 2)] == DAT_00bf)
			return 0;
		if(FUN_239d() != 0)
			return 1;
	}
	return 1;
}

/*
 * FUN_1bf5 - guest $1BF5. flags1 (+$01) |= $04 (mouth vulnerable latch FX).
 */
static void FUN_1bf5(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	obj[1] = (byte)(obj[1] | 4);
}

/*
 * FUN_1bfe - guest $1BFE. A=score, Y=hp field. RNG>=$C8 skip (CLC).
 * If HP==0: SEC (already dead). Else DEC HP, score, optional $3058 sparks.
 * Returns 1=SEC (kill), 0=CLC (still alive / skipped).
 */
// FUN_1bfe
byte FUN_1bfe(byte score, byte hp_off)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte hp;

	if(FUN_1fa0() >= 0xc8)
		return 0;
	hp = obj[hp_off];
	if(hp == 0)
		return 1;
	obj[hp_off] = (byte)(hp - 1);
	FUN_2269(score);
	if(FUN_3058() != 0)
		return 0;
	/* Spark offsets on explosion child ($F6) */
	FUN_1b19((byte)((FUN_1fa0() & 0x31) - 0x10));
	FUN_1b1d((byte)((FUN_1fa0() & 0x31) - 0x10));
	return 0;
}

/*
 * ai_frog_36 - guest t$36 @$8722 (BRAN cannon frog; cart file $37).
 * Dual sprite: body (+$1F=1) + mouth (+$1F=2) at (0,+7).
 * Mouth path sets +$20; laser while +$20==1 latches +$20=$08 (open kill).
 * Body only chips HP (+$21) via $1BFE while mouth latched; fires t$5F when
 * path $6E==$10. Closed mouth: bump only.
 */
void ai_frog_36(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte st = obj[0x1f];

	if(st == 0) {
		obj[0x1f] = 1;
		if(FUN_1b42(0x36, 0, 7) != 0) {
			FUN_35f7();
			return;
		}
		_DAT_00f6[0x1f] = 2;
		_DAT_00f6[0x1c] = 0x0a;
		_DAT_00f6[0x1d] = 0x11;
		obj[0x11] = 0x48;
		obj[0x12] = 0x9a;
		/* fall through as body */
	} else {
		st = (byte)(st - 1);
		if(st != 0)
			goto frog_mouth;
	}

	/* body (+$1F==1) */
	FUN_1c55(5, 7);
	if(FUN_23d4(0x36) != 0)
		return;

	if(_DAT_00f6[0x20] == 0x08) {
		(void)FUN_1fff();
		if(FUN_1bfe(0x10, 0x21) == 0)
			return;
		if(FUN_23d4(0x36) != 0)
			return;
		FUN_362a();
		FUN_2269(0x50);
		(void)FUN_3031();
		FUN_1f93();
		return;
	}

	FUN_262f(0x33);
	(void)FUN_1fff();
	FUN_2289();
	if(FUN_23d4(0x36) != 0)
		return;
	FUN_1bad();
	FUN_1b19(7);
	if(g_ram[0x6e] != 0x10)
		return;
	FUN_1cad(0x0c);
	(void)FUN_1b42(0x5f, 4, 0x1e);
	return;

frog_mouth:
	/* mouth (+$1F==2) */
	if(obj[0x20] == 0x08)
		return;
	FUN_262f(0x0b);
	if(g_ram[0x6e] != 0)
		obj[0x20] = g_ram[0x6e];
	if(obj[0x20] != 1)
		return;
	if(FUN_1fff() == 0)
		return;
	obj[0x20] = 0x08;
	(void)FUN_3031();
	FUN_1bf5();
}

/*
 * ai_station_774d - guest t$5C @$774D (BRAN space station).
 * +$20!=0: FUN_1be0(count, $5B) once. Park $0A=#7 when Xlo==$78.
 * While parked and no brain pulsed $BD: chip +$1F via $1BFE → explode.
 * Side t$45 bolts every 64fr; palette shimmer; bump.
 */
void ai_station_774d(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;

	n = obj[0x20];
	if(n != 0) {
		obj[0x20] = 0;
		(void)FUN_1be0(n, 0x5b);
	}

	(void)FUN_1fff();

	if(DAT_000a != 0 && DAT_00bd == 0) {
		if(FUN_1bfe(0x20, 0x1f) == 0)
			return;
		DAT_000a = 0;
		g_ram[0x0a] = 0;
		(void)FUN_3031();
		FUN_1f93();
		return;
	}

	if(obj[7] == 0x78) {
		DAT_000a = 7;
		g_ram[0x0a] = 7;
	}

	if((DAT_0008 & 3) == 0) {
		FUN_1c55(0x0d, 0x0f);
		FUN_1c55(4, 7);
	}

	if((DAT_0008 & 0x3f) == 0) {
		if((DAT_0008 & 0x40) == 0) {
			if(FUN_1b42(0x45, 0xe3, 1) == 0)
				_DAT_00f6[0x1f] = 0xfc;
		} else {
			if(FUN_1b42(0x45, 0x1d, 1) == 0)
				_DAT_00f6[0x1f] = 4;
		}
	}

	FUN_2289();
}

/*
 * ai_plant_76a8 - guest t$61 (YARB @$76A8; other stages may @$8CD7).
 * +$20 bit7 clear: every other frame spawn stacked t$61 at (-5,-19) while
 * +$1F>0; child +$1F=parent-1, parent |=$80 done; child +$20=1 or 3.
 * +$20 bit7 set + bit0: once, spawn t$62 omelet at (-9,-7) unless bit1.
 * Stack builds upward from the base — missing AI left a lone bottom sprite.
 * Not on BROT: t$61/$62 slots stay invalid. Never bind bare case 0x76a8→
 * plant (BROT t$56 crystal relocates to that PC).
 */
void ai_plant_76a8(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte flags = obj[0x20];

	if((flags & 0x80) == 0) {
		if(obj[0x1f] == 0)
			return;
		if((DAT_0008 & 1) != 0)
			return;
		if(FUN_1b42(0x61, 0xfb, 0xed) != 0)
			return;
		if((FUN_1fa0() & 4) == 0)
			_DAT_00f6[0] = (byte)(_DAT_00f6[0] | 0x20);
		if((obj[0] & 0x20) != 0)
			FUN_1b1d(0x0b);
		if((obj[0x20] & 4) == 0)
			FUN_276e(0x16, 2);
		FUN_2784(0xbb, 1);
		_DAT_00f6[0x1f] = (byte)(obj[0x1f] - 1);
		obj[0x20] = (byte)(obj[0x20] | 0x80);
		{
			byte child_st = 1;

			if(FUN_1fa0() < obj[0x21])
				child_st = 3;
			_DAT_00f6[0x20] = child_st;
		}
		return;
	}

	if((flags & 1) == 0)
		return;
	if((flags & 2) != 0)
		return;
	if(FUN_1b34(0x62, 0xf7, 0xf9) != 0)
		return;
	FUN_3170(0x10, 0);
	if((obj[0] & 0x20) != 0) {
		_DAT_00f6[0] = (byte)(_DAT_00f6[0] | 0x20);
		FUN_1b1d(0x13);
	}
	obj[0x20] = (byte)(obj[0x20] | 2);
}

/*
 * omelet_wreck - guest $79E1. Explode FX, wreck image, +$20=3 corpse.
 */
static void omelet_wreck(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	(void)FUN_3058();
	FUN_276e(0x7f, 4);
	obj[0x20] = 3;
	obj[0x1d] = 0x0a;
	obj[0x1e] = 0x0e;
}

/*
 * ai_omelet_7999 - guest t$62 (YARB @$7999 / BROT @$8F8C).
 * +$20==0 grow on plant (scale via +$21); laser kill +$30 → wreck.
 * At grow $10: spawn chase sibling (+$20=2), self → burst shell (+$20=1).
 * +$20==1: bump + laser → wreck (no score).
 * +$20==2 chase: $31FC(+$22) breathe; $2442 toward player; $1FFF ignored
 * (unkillable by default weapons); leave via scroll cull / wreck debris.
 */
void ai_omelet_7999(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte st = obj[0x20];
	byte g;
	byte e;

	if(st != 0) {
		if(st != 1) {
			if(st != 2)
				return;
			/* ---- chase (+$20==2) @$7933 ---- */
			FUN_31fc(0x22);
			if(FUN_2349() != 0) {
				if((FUN_1fa0() & 0x0f) == 0)
					(void)FUN_1cad(0x0a);
				goz_2442();
				g = (byte)(obj[0x21] + 1);
				obj[0x21] = g;
				if(g >= 0x0a)
					FUN_22dc();
			} else {
				obj[0x21] = 0;
				if((DAT_0008 & 1) == 0 && FUN_1fa0() >= 0x28)
					goz_2442();
				(void)FUN_1fff(); /* hit discarded — invulnerable */
			}
			if((DAT_0008 & 3) == 0) {
				obj[0] = (byte)((obj[0] & 0xcf) | (FUN_1fa0() & 0x30));
			}
			return;
		}
		/* ---- burst shell (+$20==1) ---- */
		FUN_2289();
		if(FUN_1fff() != 0)
			omelet_wreck();
		return;
	}

	/* ---- grow on plant (+$20==0) ---- */
	if(obj[7] < 0x96 && (DAT_0008 & 3) == 0) {
		g = (byte)(obj[0x21] + 1);
		if(g >= 0x10) {
			if(FUN_1b42(0x62, 0xee, 0x16) != 0)
				goto grow_contact;
			(void)FUN_1cad(4);
			FUN_2784(0x10, 5);
			_DAT_00f6[0x20] = 2;
			obj[0x20] = 1;
			if((obj[0] & 0x20) != 0)
				FUN_1b1d(0x25);
			FUN_315e(0, 1);
			FUN_276e(0x25, 3);
			obj[0x1d] = 0x14;
			obj[0x1e] = 0x14;
			FUN_2289();
			if(FUN_1fff() != 0)
				omelet_wreck();
			return;
		}
		obj[0x21] = g;
		obj[0x1d] = g;
		e = (byte)((g >> 2) + (g >> 1));
		obj[0x1e] = e;
		FUN_315e((byte)(g << 4), 0);
	}

grow_contact:
	FUN_2289();
	if(FUN_1fff() != 0) {
		FUN_2269(0x30);
		omelet_wreck();
	}
}

/*
 * ai_zeta_8b - guest t$8B @$7549 (ZETA side platform / generator).
 * Anti-cull. When $0C (boss-dead latch): DEC +$25 HP; at 0 score $99,
 * triple explode debris, JMP $1F93.
 * Alive: palette; when Xhi==0 and Xlo<$A0 write $0A=$07 (scroll stop for
 * t$8E). Dual $284C+$1FE9 solids. Fire timers spawn t$50 / t$60; CTL0
 * VFLIP phase also tries t$8F (type often unloaded until cart fill).
 */
void ai_zeta_8b(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;

	DAT_0065 = (char)(DAT_0065 + 1);
	g_ram[0x65] = (byte)DAT_0065;

	if(g_ram[0x0c] != 0) {
		n = (byte)(obj[0x25] - 1);
		obj[0x25] = n;
		if(n != 0)
			return;
		FUN_2269(0x99);
		if(FUN_3031() == 0) {
			FUN_1b1d(0xc4);
			if(FUN_3031() == 0) {
				FUN_1b1d(0xc4);
				if(FUN_3031() == 0)
					FUN_1b1d(0x88);
			}
		}
		FUN_1f93();
		return;
	}

	FUN_1c55(4, 6);
	if((DAT_0008 & 1) == 0)
		FUN_1c55(0x0d, 0x0f);

	if(obj[8] == 0 && obj[7] < 0xa0) {
		DAT_000a = 7;
		g_ram[0x0a] = 7;
	}

	goz_284c(0x1b);
	FUN_1fe9();
	goz_284c(0x1f);
	FUN_1fe9();

	if((obj[0] & 0x10) != 0) {
		/* VFLIP bank: t$50 + optional t$8F */
		n = (byte)(obj[0x1f] - 1);
		obj[0x1f] = n;
		if(n == 0) {
			obj[0x1f] = obj[0x20];
			if(FUN_1b42(0x50, 0xe9, 0x31) == 0) {
				_DAT_00f6[0x1f] = 2;
				_DAT_00f6[0] = (byte)(_DAT_00f6[0] ^ 0x30);
			}
		}
		n = (byte)(obj[0x23] - 1);
		obj[0x23] = n;
		if(n == 0) {
			obj[0x23] = obj[0x24];
			(void)FUN_1b42(0x8f, 0x90, 0x13);
		}
		return;
	}

	/* upright bank: t$50 + dual t$60 */
	n = (byte)(obj[0x1f] - 1);
	obj[0x1f] = n;
	if(n == 0) {
		obj[0x1f] = obj[0x20];
		if(FUN_1b42(0x50, 0xe9, 0xcf) == 0) {
			_DAT_00f6[0x1f] = 2;
			_DAT_00f6[0] = (byte)(_DAT_00f6[0] ^ 0x20);
		}
	}
	n = (byte)(obj[0x21] - 1);
	obj[0x21] = n;
	if(n == 0) {
		obj[0x21] = obj[0x22];
		if(FUN_1b42(0x60, 0x90, 0xed) == 0)
			_DAT_00f6[0x1f] = 0xfd;
	}
	n = (byte)(obj[0x23] - 1);
	obj[0x23] = n;
	if(n == 0) {
		obj[0x23] = obj[0x24];
		if(FUN_1b42(0x60, 0x9c, 0xed) == 0) {
			_DAT_00f6[0x1f] = 0xfe;
			FUN_1b1d(0xd9);
		}
	}
}

/*
 * ai_zeta_8c - guest t$8C @$7CAF (ZETA track turret).
 * Anti-cull. $0C: DEC +$22; at 0 score $99 + explode + $1F93.
 * Alive: path @$0F ($6E→+$21); laser + bump; fire timer → t$45 with
 * Y-off from CTL0 VFLIP ($E9 vs $15), child +$1F=$FD.
 */
void ai_zeta_8c(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;
	byte yoff;

	DAT_0065 = (char)(DAT_0065 + 1);
	g_ram[0x65] = (byte)DAT_0065;

	if(g_ram[0x0c] != 0) {
		n = (byte)(obj[0x22] - 1);
		obj[0x22] = n;
		if(n != 0)
			return;
		FUN_2269(0x99);
		(void)FUN_3031();
		FUN_1f93();
		return;
	}

	FUN_262f(0x0f);
	if(g_ram[0x6e] != 0)
		obj[0x21] = g_ram[0x6e];

	(void)FUN_1fff();
	FUN_2289();

	n = (byte)(obj[0x1f] - 1);
	obj[0x1f] = n;
	if(n != 0)
		return;
	obj[0x1f] = obj[0x20];

	yoff = 0xe9;
	if((obj[0] & 0x10) != 0)
		yoff = 0x15;
	if(FUN_1b42(0x45, 0xe9, yoff) != 0)
		return;
	(void)FUN_1cad(0);
	if((obj[0] & 0x10) == 0) {
		_DAT_00f6[0x23] = 0xd0;
		_DAT_00f6[0x1f] = 0xfd;
	} else {
		_DAT_00f6[0x23] = 0x30;
		_DAT_00f6[0x1f] = 0xfd;
	}
	if(obj[0x21] == 2)
		FUN_1b1d(4);
}

/*
 * ai_zeta_8d - guest t$8D @$8DBE (ZETA companion platform).
 * Anti-cull; free when boss latch $0C set. Otherwise idle (scenery).
 */
void ai_zeta_8d(void)
{
	DAT_0065 = (char)(DAT_0065 + 1);
	g_ram[0x65] = (byte)DAT_0065;
	if(g_ram[0x0c] != 0)
		FUN_35f7();
}

/*
 * ai_zeta_8e - guest t$8E @$7EFD (ZETA shielded-eye boss).
 * Scroll: idle RTS while $0A==0 (armed by t$8B writing $0A=$07).
 * Path @$0D; $6E 1..2 → +$1F phase; $6E>=3 spawn helper from tmpl+$47.
 * Vulnerable when +$1F==2: $284C #$43 + laser → flash, DEC +$20 HP.
 * At HP 0: $0C=$1D=1, SKIP, score. Death coda: DEC +$21, STZ $0A at $28,
 * at 0 fade + $2F=$39 (post-boss stream) + clear pickups + free.
 */
void ai_zeta_8e(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;
	byte m6e;
	byte typ;
	byte yoff;

	DAT_0065 = (char)(DAT_0065 + 1);
	g_ram[0x65] = (byte)DAT_0065;

	if(g_ram[0x0c] != 0) {
		n = (byte)(obj[0x21] - 1);
		obj[0x21] = n;
		if(n == 0) {
			DAT_0013 = 0x12;
			g_ram[0x13] = 0x12;
			DAT_00ad = 0xb0;
			g_ram[0xad] = 0xb0;
			DAT_002f = 0x39;
			g_ram[0x2f] = 0x39;
			FUN_07bb();
			FUN_35f7();
			return;
		}
		if(n == 0x28) {
			DAT_000a = 0;
			g_ram[0x0a] = 0;
		}
		FUN_2269(5);
		if(FUN_3031() == 0) {
			byte r = FUN_1fa0();

			_DAT_00f6[7] = (byte)((r & 0x7f) + 0x10);
			r = FUN_1fa0();
			{
				byte sum = (byte)(r + 0x9d);

				_DAT_00f6[9] = sum;
				_DAT_00f6[10] = CARRY1(r, 0x9d);
			}
		}
		return;
	}

	if(DAT_000a == 0)
		return;

	FUN_1c55(4, 6);
	FUN_262f(0x0d);

	m6e = g_ram[0x6e];
	if(m6e != 0) {
		if(m6e < 3) {
			obj[0x1f] = m6e;
		} else {
			yoff = (m6e == 3) ? (byte)0xc9 : (byte)0x32;
			FUN_2762(0x47);
			typ = g_ram[(ushort)(CONCAT11((byte)DAT_00f7, DAT_00f6) +
				(FUN_1fa0() & 7))];
			if(FUN_1b42(typ, 0x0a, yoff) == 0 && DAT_000a == 0)
				_DAT_00f6[7] = 0xc7;
		}
	}

	if(obj[0x1f] == 2) {
		goz_284c(0x43);
		if(FUN_1fff() != 0) {
			obj[0x1f] = 1;
			(void)FUN_1cad(0x0d);
			(void)FUN_3031();
			FUN_2269(0x80);
			n = (byte)(obj[0x20] - 1);
			obj[0x20] = n;
			if(n == 0) {
				FUN_2269(0x99);
				g_ram[0x0c] = 1;
				DAT_001d = 1;
				g_ram[0x1d] = 1;
				obj[1] = (byte)(obj[1] | 4);
				return;
			}
		}
	}

	goz_284c(0x3f);
	(void)FUN_1fff();
	FUN_2289();

	if((DAT_0008 & 0x1f) != 0)
		return;
	(void)FUN_1cad(0);
	if((DAT_0008 & 0x20) == 0)
		(void)FUN_1b42(0x35, 0xf4, 0x0b);
	else
		(void)FUN_1b42(0x35, 0xf4, 0xf5);
}

/* Guest $247A / $2482 — octant step for t$8F chase (after $24A8). */
static const byte s_cloud_dx[8] = {
	0x00, 0x01, 0x01, 0x01, 0x00, 0xff, 0xff, 0xff
};
static const byte s_cloud_dy[8] = {
	0xff, 0xff, 0x00, 0x01, 0x01, 0x01, 0x00, 0xff
};

static byte cloud_step(ushort base, byte idx, const byte *fb)
{
	byte v = g_ram[(ushort)(base + idx)];

	/* Loaded table has $01 at +1/+2; cold dump is zeros. */
	if(g_ram[0x247b] == 0 && g_ram[0x247c] == 0)
		return fb[idx & 7];
	return v;
}

/*
 * ai_zeta_8f - guest t$8F @$910A (ZETA grey grow/shrink chaser cloud).
 * Each frame: Y += +$20; +$1F += 2 (phase). Scale H/VSIZ lo from |phase|
 * (two ASLs, clamp $FF); copy hi-nibble into +$1B..+$1E extents. When
 * scale nibble hits 0 → free (pop). Flicker CTL0 bits $30. On player
 * touch: $2193 knock. Else $24A8 aim + step toward ship ($247A/$2482).
 * Spawned by t$8B (VFLIP bank); cart-loaded type — absent until first spawn.
 */
void ai_zeta_8f(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte phase;
	byte scale;
	byte nib;
	byte idx;
	byte i;

	FUN_1afe(obj[0x20]);

	phase = (byte)(obj[0x1f] + 2);
	obj[0x1f] = phase;
	if((char)phase < 0)
		phase = (byte)((phase ^ 0xff) & 0x7f);

	scale = (byte)(phase << 1);
	if((char)scale < 0)
		scale = 0xff;
	scale = (byte)(scale << 1);

	obj[0x0d] = scale;
	obj[0x0b] = scale;

	nib = (byte)(scale >> 4);
	if(nib == 0) {
		FUN_35f7();
		return;
	}
	for(i = 0; i < 4; i++)
		obj[(byte)(0x1b + i)] = nib;

	obj[0] = (byte)(obj[0] ^ (byte)(FUN_1fa0() & 0x30));

	if(FUN_2349() != 0) {
		FUN_2193();
		return;
	}

	(void)goz_24a8();
	idx = g_ram[0xc4] & 7;
	FUN_1b02(cloud_step(0x247a, idx, s_cloud_dx));
	FUN_1afe(cloud_step(0x2482, idx, s_cloud_dy));
}

/*
 * goz_32d4 - guest $32D4. Suzy MATH: size word $B5:$B6 × A → A = mid byte
 * (product >> 8). Used by NEAR heart for hitbox fill / blood spawn offsets.
 */
static byte goz_32d4(byte factor)
{
	ushort size = (ushort)(g_ram[0xb5] | ((ushort)g_ram[0xb6] << 8));

	return (byte)(((unsigned long)size * (unsigned long)factor) >> 8);
}

/*
 * goz_1cc2 - guest $1CC2: LDX $F7 / LDA $F6 / JSR $36E4 (Y = pri).
 * Cart stream at $F6/$F7 (often FUN_2762 type+off); not FUN_1cad table.
 */
// FUN_1cc2
static void goz_1cc2(byte pri)
{
	(void)audio_voice(DAT_00f6, (byte)DAT_00f7, pri);
}

/*
 * ai_near_87 - guest t$87 @$793D (NEAR beating heart boss).
 * $0A=$05 park scroll; anti-cull; path @$5C. Pulse H/VSIZ from HSIZ>>4
 * with +$21 beat timer / +$20 direction (SFX stubs). Fill +$1B..+$1E from
 * $32D4(#$14). Laser: score $01, HSIZ/VSIZ -= 3. Die when VSIZ < $3C
 * (or hi neg): explode, score $99×5, STZ $0A, free. While HSIZ>=$5A
 * every 4 frames spawn t$88 blood (offsets via $32D4). JMP $2289 bump.
 */
void ai_near_87(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;
	byte i;
	byte yoff;
	byte xoff;
	ushort hs;
	ushort delta;

	DAT_000a = 5;
	g_ram[0x0a] = 5;
	DAT_0065 = (char)(DAT_0065 + 1);
	g_ram[0x65] = (byte)DAT_0065;

	FUN_262f(0x5c);

	/* size step = HSIZ >> 4 → $B5:$B6 */
	hs = (ushort)(obj[0x0b] | ((ushort)obj[0x0c] << 8));
	delta = (ushort)(hs >> 4);
	g_ram[0xb5] = (byte)delta;
	g_ram[0xb6] = (byte)(delta >> 8);

	n = (byte)(obj[0x21] - 1);
	obj[0x21] = n;
	if((char)n < 0) {
		obj[0x21] = 0x0a;
		obj[0x20] = (byte)(obj[0x20] ^ 0xff);
		if((char)obj[0x20] >= 0) {
			for(i = 0; i < 4; i++) {
				FUN_2762(0x14);
				goz_1cc2(0xfb); /* guest LDY #$FB */
			}
			obj[0x21] = (byte)(obj[0x21] + 2);
		} else {
			for(i = 0; i < 4; i++) {
				FUN_2762(0x38);
				goz_1cc2(0xf9); /* guest LDY #$F9 */
			}
		}
	}

	/* +$20 negative → contract (negate delta) */
	if((char)obj[0x20] < 0) {
		delta = (ushort)(0 - (ushort)(g_ram[0xb5] | ((ushort)g_ram[0xb6] << 8)));
		g_ram[0xb5] = (byte)delta;
		g_ram[0xb6] = (byte)(delta >> 8);
	}

	hs = (ushort)(obj[0x0b] | ((ushort)obj[0x0c] << 8));
	hs = (ushort)(hs +
		(ushort)(g_ram[0xb5] | ((ushort)g_ram[0xb6] << 8)));
	obj[0x0b] = (byte)hs;
	obj[0x0c] = (byte)(hs >> 8);
	g_ram[0xb5] = (byte)hs;
	g_ram[0xb6] = (byte)(hs >> 8);
	obj[0x0d] = (byte)hs;
	obj[0x0e] = (byte)(hs >> 8);

	n = goz_32d4(0x14);
	for(i = 0; i < 4; i++)
		obj[(byte)(0x1b + i)] = n;

	if(FUN_1fff() != 0) {
		FUN_2269(1);
		hs = (ushort)(obj[0x0b] | ((ushort)obj[0x0c] << 8));
		hs = (ushort)(hs - 3);
		obj[0x0b] = (byte)hs;
		obj[0x0c] = (byte)(hs >> 8);
		g_ram[0xb5] = (byte)hs;
		g_ram[0xb6] = (byte)(hs >> 8);
		obj[0x0d] = (byte)hs;
		obj[0x0e] = (byte)(hs >> 8);
	}

	/* die: VSIZ hi==0 && lo<$3C, or VSIZ hi negative */
	if(obj[0x0e] == 0) {
		if(obj[0x0d] < 0x3c)
			goto heart_die;
	} else if((char)obj[0x0e] < 0) {
		goto heart_die;
	}

	if(g_ram[0xb6] != 0 || g_ram[0xb5] >= 0x5a) {
		if((DAT_0008 & 3) == 0) {
			if((DAT_0008 & 4) == 0) {
				yoff = (byte)(-(int)goz_32d4(0x12));
				xoff = (byte)(-(int)goz_32d4(0x0a));
				(void)FUN_1b42(0x88, xoff, yoff);
			} else {
				yoff = goz_32d4(0x0d);
				xoff = (byte)(-(int)goz_32d4(0x12));
				if(FUN_1b42(0x88, xoff, yoff) == 0)
					_DAT_00f6[0x1f] = 2;
			}
		}
	}
	FUN_2289();
	return;

heart_die:
	(void)FUN_3031();
	FUN_2269(0x99);
	FUN_2269(0x99);
	FUN_2269(0x99);
	FUN_2269(0x99);
	FUN_2269(0x99);
	DAT_000a = 0;
	g_ram[0x0a] = 0;
	FUN_35f7();
}

/*
 * ai_near_88 - guest t$88 @$7CB3 (NEAR heart blood drop).
 * Y += +$1F; X -= 1; bump; $1FC9 #$10 (killable projectile).
 */
void ai_near_88(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	FUN_1afe(obj[0x1f]);
	FUN_1b02(0xff);
	FUN_2289();
	FUN_1fc9(0x10);
}

/*
 * ai_near_89 - guest t$89 @$83B8 (NEAR giant vertical teeth).
 * +$1F delay then +$20 countdown: every other frame Y += +$21.
 * VFLIP if +$21 neg. Dual $284C #$0F/#$13 laser (ignore hit) + bump.
 * Indestructible solid.
 */
void ai_near_89(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;

	n = obj[0x1f];
	if(n != 0) {
		obj[0x1f] = (byte)(n - 1);
	} else {
		n = obj[0x20];
		if(n != 0) {
			obj[0x20] = (byte)(n - 1);
			if((DAT_0008 & 1) == 0)
				FUN_1afe(obj[0x21]);
		}
	}

	if((char)obj[0x21] < 0)
		obj[0] = (byte)(obj[0] | 0x10);

	goz_284c(0x0f);
	if(FUN_1fff() == 0) {
		goz_284c(0x13);
		(void)FUN_1fff();
	}
	goz_284c(0x0f);
	if(FUN_2289() == 0) {
		goz_284c(0x13);
		(void)FUN_2289();
	}
}

/*
 * ai_near_8a - guest t$8A @$8669 (NEAR sliding claw).
 * +$21!=0 death/debris: DEC; free at 0; every $20 frames spawn twin
 * $8A (copy CTL0) via $1B34; X+=1.
 * Idle: once seed +$1F from RNG; sine-ish X from (+$1F++)&7 (sign-extend
 * bit2); laser (discard) + bump.
 */
void ai_near_8a(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;
	byte dx;

	n = obj[0x21];
	if(n != 0) {
		n = (byte)(n - 1);
		if(n == 0) {
			FUN_35f7();
			return;
		}
		obj[0x21] = n;
		if((n & 0x1f) == 0) {
			if(FUN_1b34(0x8a, 0, 0) == 0)
				_DAT_00f6[0] = obj[0];
		}
		FUN_1b02(1);
		return;
	}

	if(obj[0x20] == 0) {
		obj[0x20] = 1;
		obj[0x1f] = (byte)(FUN_1fa0() & 7);
	}

	n = (byte)(obj[0x1f] + 1);
	obj[0x1f] = n;
	dx = (byte)(n & 7);
	if((dx & 4) != 0)
		dx = (byte)(dx | 0xfc);
	FUN_1b02(dx);
	(void)FUN_1fff();
	FUN_2289();
}

/*
 * ai_near_90 - guest t$90 @$8815 (NEAR jaw body / mirrored head).
 * Anti-cull while Xhi==0. Laser discarded + bump — indestructible.
 */
void ai_near_90(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	if(obj[8] == 0) {
		DAT_0065 = (char)(DAT_0065 + 1);
		g_ram[0x65] = (byte)DAT_0065;
	}
	(void)FUN_1fff();
	FUN_2289();
}

/*
 * ai_botz_91 - guest t$91 @$763C (BOTZ probe droid head).
 * Palette; open/close cycle via tmpl+$17 → +$1D/+21. When $1B==0 (not
 * grabbed): small hitbox laser → find t$92, DEC head HP +$20; at 0 mark
 * body +$1F=1, score $90, explode, $1F93. Chip: score $20 + $3058.
 * Then fat hitbox laser (discard) + bump; restore extents #$13.
 */
void ai_botz_91(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;
	byte v;

	FUN_1c55(4, 6);
	goz_284c(0x0f);
	FUN_2762(0x17);

	n = (byte)(obj[0x1f] + 1);
	obj[0x1f] = n;
	v = g_ram[(ushort)(CONCAT11((byte)DAT_00f7, DAT_00f6) + n)];
	if(v == 0xff) {
		obj[0x1f] = 0;
		v = 0;
	}
	obj[0x1d] = v;
	obj[0x21] = v;

	if(DAT_001b == 0) {
		if(FUN_1fff() != 0) {
			if(goz_240c(0x92) == 0) {
				n = (byte)(obj[0x20] - 1);
				obj[0x20] = n;
				if(n == 0) {
					_DAT_00f6[0x1f] = 1;
					FUN_2269(0x90);
					(void)FUN_3031();
					FUN_1f93();
					return;
				}
				FUN_2269(0x20);
				(void)FUN_3058();
			}
		}
	}

	goz_284c(0x0b);
	(void)FUN_1fff();
	FUN_2289();
	goz_284c(0x13);
}

/*
 * ai_botz_92 - guest t$92 @$7824 (BOTZ probe droid body).
 * +$1F!=0 (head dead): mark both t$93 +$23, score, explode, $1F93.
 * Else retreat if grabbed / $1B|$0F; chase+grab on touch (needs both
 * arms). Snap head to body (−head+$21 Y); place arms; laser + bump.
 */
void ai_botz_92(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte *pl;
	ushort pl_addr;
	byte yoff;
	int do_sync = 1;

	FUN_1c55(4, 6);

	if((DAT_0008 & 0x0f) == 0)
		obj[0x0f] = (byte)(obj[0x0f] ^ 0x0c);

	if(obj[0x1f] != 0) {
		if(goz_240c(0x93) == 0) {
			_DAT_00f6[0x23] = 1;
			if(FUN_23a1() == 0 && goz_2411() == 0)
				_DAT_00f6[0x23] = 1;
		}
		FUN_2269(0x90);
		(void)FUN_3058();
		FUN_1afe(0x0f);
		(void)FUN_3058();
		FUN_1afe(0xf1);
		FUN_1f93();
		return;
	}

	if(obj[0x22] != 0) {
		FUN_1b02(0xff);
		if((char)obj[8] < 0 && obj[7] < 0xe0)
			goz_22e8();
	} else if(DAT_001b != 0 || g_ram[0x0f] != 0) {
		FUN_1b02(0xff);
	} else {
		if(obj[7] < 0x8c)
			FUN_1b02(1);
		if((DAT_0008 & 1) == 0) {
			FUN_1afe(0x21);
			goz_2458();
			goz_284c(0x11);
			if(FUN_2349() != 0) {
				/* Grab requires arm1 + arm2; else skip to extents. */
				if(goz_240c(0x93) != 0) {
					do_sync = 0;
				} else {
					_DAT_00f6[0x22] = 1;
					if(FUN_23a1() != 0 || goz_2411() != 0) {
						do_sync = 0;
					} else {
						_DAT_00f6[0x22] = 1;
						obj[0x22] = 1;
						pl_addr = (ushort)CONCAT11((byte)DAT_0040,
							DAT_003f);
						if(pl_addr >= GOZ_POOL_BASE &&
							pl_addr < GOZ_POOL_END) {
							pl = GUEST_PTR(pl_addr);
							pl[0x1f] = 1;
							pl[1] = (byte)(pl[1] | 4);
						}
						if(goz_32b6(1) == 0) {
							(void)FUN_1cad(6);
							_DAT_00f6[0x20] = 1;
							if(pl_addr >= GOZ_POOL_BASE &&
								pl_addr < GOZ_POOL_END) {
								pl = GUEST_PTR(pl_addr);
								_DAT_00f6[5] = pl[5];
								_DAT_00f6[6] = pl[6];
							}
							FUN_1b1d(0xf7);
							FUN_2326();
						}
						FUN_1afe(0xdf);
					}
				}
			} else {
				FUN_1afe(0xdf);
			}
		}
	}

	if(do_sync) {
		if(FUN_23ee(0x91) == 0) {
			yoff = _DAT_00f6[0x21];
			FUN_1bad();
			FUN_1b19((byte)(-(int)yoff));
		}

		goz_284c(0x09);
		(void)FUN_1fff();
		FUN_2289();

		if(goz_240c(0x93) == 0) {
			FUN_1bad();
			FUN_1b19(0x0c);
			FUN_1b1d(0xfa);
			if(goz_240c(0x93) == 0) {
				if(FUN_23a1() == 0 && goz_2411() == 0) {
					FUN_1bad();
					FUN_1b19(0x0c);
					FUN_1b1d(0x06);
				}
			}
		}
	}
	goz_284c(0x0d);
}

/*
 * ai_botz_93 - guest t$93 @$7A86 (BOTZ probe arm).
 * +$23: die $1F93. +$22 (grab): fixed sprimage. Else aim $24A8 and
 * pick arm-pose word from tmpl+$0C (HFLIP adds 8 to octant index).
 */
void ai_botz_93(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte idx;
	byte lo;
	byte hi;

	if(obj[0x23] != 0) {
		FUN_1f93();
		return;
	}
	if(obj[0x22] != 0) {
		FUN_276e(0x11, 0x03);
		return;
	}

	(void)goz_24a8();
	idx = g_ram[0xc4];
	g_ram[0x46] = idx;
	if((obj[0] & 0x20) != 0)
		idx = (byte)(idx | 8);
	idx = (byte)(idx << 1);
	FUN_2762(0x0c);
	lo = g_ram[(ushort)(CONCAT11((byte)DAT_00f7, DAT_00f6) + idx)];
	hi = g_ram[(ushort)(CONCAT11((byte)DAT_00f7, DAT_00f6) + idx + 1)];
	FUN_276e(lo, hi);
}

/*
 * ai_final_96 - guest t$96 @$7508 (final twin-brain boss, stage $39).
 * Anti-cull + $0A=$07. +$1F!=0: stub (DEC A; at 0 FUN_2326 — bypasses
 * godmode). Death +$21: debris; at 0 fade $13/$AD, $2F=$05, free twin + self.
 * Alive: path @$13 → +$22; Y<$BB arms chase (+$23); twin sync X+1;
 * even frames spawn cart-loaded t$2D chain balls; HP +$20 laser (exhaust
 * throttled); bump; if $10&&!$82 write ending $7C..$7F.
 */
void ai_final_96(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;
	byte r;
	ushort saved;

	DAT_0065 = (char)(DAT_0065 + 1);
	g_ram[0x65] = (byte)DAT_0065;
	DAT_000a = 7;
	g_ram[0x0a] = 7;

	n = obj[0x1f];
	if(n != 0) {
		/* Guest: DEC A / BNE RTS / JSR $2326 — does not STA back. */
		n = (byte)(n - 1);
		if(n == 0)
			FUN_2326();
		return;
	}

	n = obj[0x21];
	if(n != 0) {
		n = (byte)(n - 1);
		obj[0x21] = n;
		if(n == 0) {
			DAT_0013 = 0x12;
			g_ram[0x13] = 0x12;
			DAT_00ad = 0xb0;
			g_ram[0xad] = 0xb0;
			DAT_002f = 5;
			g_ram[0x2f] = 5;
			if(FUN_23d4(0x96) == 0)
				FUN_362a();
			FUN_35f7();
			return;
		}
		if(FUN_3031() == 0) {
			FUN_1b19((byte)((FUN_1fa0() & 0x1f) ^ 0xff));
			r = (byte)(FUN_1fa0() & 0x3f);
			/* guest SEC before SBC #$20 */
			FUN_1b1d((byte)(r - 0x20));
		}
		FUN_2269(0x99);
		/* fall through — guest continues after score */
	}

	if(obj[0x23] != 0) {
		(void)FUN_1cad(0x0d);
		goz_2458();
	} else {
		FUN_262f(0x13);
		if(g_ram[0x6e] != 0)
			obj[0x22] = g_ram[0x6e];
	}

	if(obj[9] < 0xbb)
		obj[0x23] = 1;

	(void)FUN_23d4(0x96);
	FUN_1bad();
	FUN_1b1d(1);

	if(obj[0x22] != 0 && obj[0x23] == 0 && (DAT_0008 & 1) == 0) {
		ushort child;

		saved = DAT_003d;
		DAT_003d = (ushort)CONCAT11((byte)DAT_0040, DAT_003f);
		FUN_3420(0x2d);
		DAT_003d = saved;
		child = (ushort)CONCAT11((byte)DAT_00f7, DAT_00f6);
		/* FUN_3420 leaves $F7=tmpl on alloc fail — require live t$2D slot. */
		if(child >= GOZ_POOL_BASE && child < GOZ_POOL_END &&
			g_ram[(ushort)(child + 2)] == 0x2d &&
			g_ram[(ushort)(child + 4)] != 0xff) {
			_DAT_00f6 = GUEST_PTR(child);
			FUN_1bad();
			r = (byte)(FUN_1fa0() & 0x1f);
			FUN_1b1d((byte)(r - 0x10));
			FUN_1b19(0xfb);
			_DAT_00f6[0x24] = 1;
			(void)FUN_23d4(0x96);
			do {
				r = (byte)(FUN_1fa0() & 0x0f);
			} while(r == 0);
			r = (byte)(r | 0x60);
			obj[0x12] = r;
			_DAT_00f6[0x12] = r;
		}
	}

	goz_284c(0x0b);
	if(DAT_0010 == 0 && FUN_1fff() != 0) {
		if(DAT_006a != 2 || (DAT_0008 & 7) == 0) {
			FUN_2269(0x99);
			(void)FUN_3031();
			(void)FUN_1cad(0x0a);
			n = (byte)(obj[0x20] - 1);
			obj[0x20] = n;
			if(n == 0)
				obj[0x21] = 0x1e;
		}
	}

	goz_284c(0x0f);
	(void)FUN_1fff();
	FUN_2289();

	if(DAT_0010 != 0 && DAT_0082 == 0) {
		g_ram[0x7f] = 0x0a;
		g_ram[0x7e] = 0x02;
		g_ram[0x7d] = 0x07;
		DAT_007c = 0;
		g_ram[0x7c] = 0;
	}
}

/*
 * goz_3128 - guest $3128. A → HSIZ/VSIZ words as (A<<4) at +$0B/+0D.
 */
static void goz_3128(byte a)
{
	byte *obj = GUEST_PTR(DAT_003d);
	ushort w = (ushort)((ushort)a << 4);

	obj[0x0b] = (byte)w;
	obj[0x0c] = (byte)(w >> 8);
	obj[0x0d] = (byte)w;
	obj[0x0e] = (byte)(w >> 8);
}

/*
 * goz_31fc - guest $31FC. INC +Y & $0F; HSIZ/VSIZ lo from $3213/$321B.
 */
static void goz_31fc(byte y_off)
{
	static const byte tab_hsiz[16] = {
		0x00, 0x0a, 0x0f, 0x1e, 0x32, 0x46, 0x5a, 0x64,
		0x64, 0x5a, 0x46, 0x32, 0x1e, 0x0f, 0x0a, 0x00
	};
	static const byte tab_vsiz[16] = {
		0x64, 0x5a, 0x46, 0x32, 0x1e, 0x0f, 0x0a, 0x00,
		0x00, 0x0a, 0x0f, 0x1e, 0x32, 0x46, 0x5a, 0x64
	};
	byte *obj = GUEST_PTR(DAT_003d);
	byte n = (byte)((obj[y_off] + 1) & 0x0f);

	obj[y_off] = n;
	obj[0x0b] = tab_hsiz[n];
	obj[0x0d] = tab_vsiz[n];
}

/*
 * goz_3182 - guest $3182. Walk from player to t$49 lake, spawn t$7B after
 * it; copy xy, set child +$1F=A and +$0F=Y; place Y between lake and $CF.
 */
static void goz_3182(byte a_e3, byte y_e4)
{
	byte *obj;
	byte *child;
	ushort saved;
	ushort y;
	ushort mid;
	byte i;

	g_ram[0xe3] = a_e3;
	g_ram[0xe4] = y_e4;
	saved = DAT_003d;
	DAT_003d = (ushort)CONCAT11((byte)DAT_0040, DAT_003f);
	g_ram[0x3d] = (byte)DAT_003d;
	g_ram[0x3e] = (byte)(DAT_003d >> 8);

	for(i = 0; i < 0x40; i++) {
		obj = GUEST_PTR(DAT_003d);
		if(obj[2] == 0x49)
			break;
		FUN_366b();
	}
	if(GUEST_PTR(DAT_003d)[2] != 0x49) {
		DAT_003d = saved;
		g_ram[0x3d] = (byte)saved;
		g_ram[0x3e] = (byte)(saved >> 8);
		return;
	}

	FUN_3420(0x7b);
	if(DAT_00f7 == 0 || a_e3 == 0) {
		if(DAT_00f7 != 0) {
			child = GUEST_PTR(CONCAT11((byte)DAT_00f7, DAT_00f6));
			child[9] = 0xf7;
		}
		DAT_003d = saved;
		g_ram[0x3d] = (byte)saved;
		g_ram[0x3e] = (byte)(saved >> 8);
		return;
	}

	DAT_003d = saved;
	g_ram[0x3d] = (byte)saved;
	g_ram[0x3e] = (byte)(saved >> 8);
	_DAT_00f6 = GUEST_PTR(CONCAT11((byte)DAT_00f7, DAT_00f6));
	FUN_1bad();
	child = _DAT_00f6;
	child[0x1f] = a_e3;

	obj = GUEST_PTR(DAT_003d);
	y = (ushort)(obj[9] | ((ushort)obj[10] << 8));
	/* guest: $CF - Y, ASR, + $CF → child Y (floor dy to 5 if neg) */
	{
		int dy = (int)0xcf - (int)y;

		if(dy < 0)
			dy = 5;
		mid = (ushort)(0xcf + (dy >> 1));
		child[9] = (byte)mid;
		child[10] = (byte)(mid >> 8);
	}
	child[0x0f] = y_e4;
}

/*
 * ai_ending_27 - guest t$27 @$760A (ending ship rear half).
 * First frame: $1D, FUN_2326, $0A=$07. Shrink H/VSIZ + path @$0C until
 * +$20 arms coda: welcome t$28 at +$21=$1E, fireworks t$7E while >=$3C.
 */
void ai_ending_27(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;

	if(DAT_001d == 0) {
		DAT_001d = 1;
		g_ram[0x1d] = 1;
		FUN_2326();
		DAT_000a = 7;
		g_ram[0x0a] = 7;
	}
	FUN_1c55(4, 6);

	if(obj[0x20] != 0) {
		/* guest $75B4 */
		if(DAT_009b != 0) {
			FUN_35f7();
			return;
		}
		n = (byte)(obj[0x21] + 1);
		obj[0x21] = n;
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
		_DAT_00f6[0x21] = (byte)((FUN_1fa0() & 3) ^ 0xff);
		_DAT_00f6[0x20] = (byte)((FUN_1fa0() & 3) - 2);
		_DAT_00f6[0x0f] = (byte)(FUN_1fa0() & 0x0f);
		_DAT_00f6[0x22] = (byte)((FUN_1fa0() & 0x0f) + 0x1e);
		return;
	}

	g_ram[0x7c] = 0;
	g_ram[0x7d] = 0;
	g_ram[0x7e] = 0;
	g_ram[0x7f] = 0;
	DAT_007c = 0;

	n = (byte)(obj[0x0b] - 1);
	obj[0x0b] = n;
	obj[0x0d] = n;
	if(n != 0) {
		FUN_262f(0x0c);
		return;
	}
	if((obj[0] & 0x20) != 0)
		FUN_35f7();
	else
		obj[0x20] = 1;
}

/*
 * ai_ending_28 - guest t$28 (welcome-home text; cart-loaded).
 * Pen cycle +$1F breathe; even frames spawn sparkles and rise Y-1.
 */
void ai_ending_28(void)
{
	FUN_1c55(1, 3);
	goz_31fc(0x1f);
	if((DAT_0008 & 1) != 0)
		return;
	goz_3182(0x0a, 6);
	FUN_1afe(0xff);
}

/*
 * ai_ending_79 - guest t$79 @$82A7 (planet rising in sky).
 * Every 8 frames Y-1; X+12 then X-12 (net 0) with pen pulse.
 */
void ai_ending_79(void)
{
	if((DAT_0008 & 7) == 0)
		FUN_1afe(0xff);
	FUN_1b02(0x0c);
	goz_3182(0x11, 0x0f);
	FUN_1b02(0xf4);
}

/*
 * ai_ending_7b - guest t$7B @$8228 (lake sparkle).
 * +$1F countdown wander via $246A/$2472; at 0 re-roll X/Y in lake band.
 */
void ai_ending_7b(void)
{
	static const char tab_dx[8] = { 0, 2, 3, 2, 0, -2, -3, -2 };
	static const char tab_dy[8] = { -3, -2, 0, 2, 3, 2, 0, -2 };
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;
	byte idx;
	byte base;
	byte r;

	n = obj[0x1f];
	if(n != 0) {
		n = (byte)(n - 1);
		if(n == 0) {
			FUN_35f7();
			return;
		}
		obj[0x1f] = n;
		idx = (byte)(FUN_1fa0() & 7);
		FUN_1b02((byte)(tab_dx[idx] << 1));
		FUN_1afe((byte)tab_dy[idx]);
		/* CLC; SBC #$CF; BCC free — leave lake */
		if(obj[9] < 0xcf) {
			FUN_35f7();
			return;
		}
		base = (byte)(obj[9] - 0xcf);
	} else {
		if((FUN_1fa0() & 1) != 0)
			return;
		obj[7] = (byte)((FUN_1faf() & 0x7f) + 0x10);
		do {
			base = (byte)(FUN_1fa0() & 0x3f);
		} while(base >= 0x31);
		obj[9] = (byte)(base + 0xcf);
		obj[10] = 0;
	}
	/* guest $827B: HSIZ = (base<<1) + (rand&$1F)+$0A */
	r = (byte)((FUN_1faf() & 0x1f) + 0x0a);
	obj[0x0b] = (byte)((base << 1) + r);
}

/*
 * ai_ending_7e - guest t$7E (fireworks; cart-loaded).
 * Drift by +$20/+21; grow H/VSIZ; spray sparkles; free at +$1F>=$32.
 */
void ai_ending_7e(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;
	ushort hs;

	FUN_1c55(1, 3);
	obj[0] = (byte)((obj[0] & 0xcf) | (FUN_1fa0() & 0x30));
	n = (byte)(obj[0x1f] + 1);
	obj[0x1f] = n;
	if(n < 0x0a) {
		FUN_1b02(obj[0x20]);
		FUN_1afe(obj[0x21]);
		return;
	}
	if(n == 0x0a) {
		FUN_2762(0x0f);
		goz_1cc2(0x64); /* guest LDY #$64 */
	}
	if(n < 0x14) {
		hs = (ushort)(obj[0x0b] | ((ushort)obj[0x0c] << 8));
		hs = (ushort)(hs + obj[0x22]);
		obj[0x0b] = (byte)hs;
		obj[0x0c] = (byte)(hs >> 8);
		obj[0x0d] = (byte)hs;
		obj[0x0e] = (byte)(hs >> 8);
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
		obj[0x0f] = 0;
	hs = (ushort)(obj[0x0d] | ((ushort)obj[0x0e] << 8));
	hs = (ushort)(hs + 0x0a);
	obj[0x0d] = (byte)hs;
	obj[0x0e] = (byte)(hs >> 8);
	FUN_1afe(1);
}

/*
 * ai_ending_80 - guest t$80 @$7DF5 / portal tmpl @$7543 (color panel).
 * +$20 countdown: pal_up, free at 0; below $28 mask pen. Else grow +$1F
 * scale via $3128 and dual pal shimmer. First grow: $1D + $0A=7 park.
 */
void ai_ending_80(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;

	n = obj[0x20];
	if(n != 0) {
		n = (byte)(n - 1);
		obj[0x20] = n;
		if(n == 0) {
			FUN_35f7();
			return;
		}
		if(n < 0x28 && (DAT_0008 & 7) == 0)
			obj[0x11] = (byte)(obj[0x11] & 0x0f);
		FUN_1c37(4, 7);
		return;
	}

	if(DAT_001d == 0) {
		DAT_001d = 1;
		g_ram[0x1d] = 1;
		FUN_2326();
		DAT_000a = 7;
		g_ram[0x0a] = 7;
		(void)FUN_1cad(0x0c);
	}
	FUN_1c55(4, 7);
	FUN_1c37(0x0d, 0x0f);
	n = (byte)(obj[0x1f] + 2);
	obj[0x1f] = n;
	goz_3128(n);
}

/*
 * ai_suit_77a4 - guest t$7F @$77A4 (spacesuit falling into portal).
 * First tick (+$20==0): arm +$20=1, FUN_2762 + $1CC2 cart streams
 * (type+8 pri $FB, type+$2B pri $F9) -- shrink bed; end FUN_1cad($0B).
 * Every tick: FUN_1c55; DEC +$1F; goz_3128(+$1F) shrink; at 0 free.
 * Spawn +$1F large (~$3C); HSIZ/VSIZ = +$1F<<4.
 */
// FUN_77a4
void ai_suit_77a4(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;

	if(obj[0x20] == 0) {
		obj[0x20] = 1;
		FUN_2762(0x08);
		goz_1cc2(0xfb); /* guest LDY #$FB */
		FUN_2762(0x2b);
		goz_1cc2(0xf9); /* guest LDY #$F9 */
	}
	FUN_1c55(4, 6);
	n = obj[0x1f];
	if(n == 0) {
		(void)FUN_1cad(0x0b);
		FUN_35f7();
		return;
	}
	n = (byte)(n - 1);
	obj[0x1f] = n;
	if(n == 0) {
		(void)FUN_1cad(0x0b);
		FUN_35f7();
		return;
	}
	goz_3128(n);
}

/*
 * ai_ending_81 - guest t$81 @$83AF (giant sun quadrant).
 * +$1F ramp to $3C, then rise; +$20 coda sprays sparkles / sets $9B.
 */
void ai_ending_81(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte n;
	byte i;

	n = obj[0x1f];
	if(n != 0x3c) {
		if((DAT_0008 & 7) == 0)
			obj[0x1f] = (byte)(n + 1);
		return;
	}
	n = obj[0x20];
	if(n == 0) {
		if((DAT_0008 & 7) == 0)
			FUN_1afe(0xff);
		return;
	}
	if(n != 2) {
		obj[0x20] = 2;
		FUN_0968(9);
		DAT_009b = 0;
		g_ram[0x9b] = 0;
		return;
	}
	for(i = 0; i < 10; i++)
		goz_3182(0x14, 6);
	if((DAT_0008 & 7) != 0) {
		DAT_009b = 0;
		g_ram[0x9b] = 0;
		return;
	}
	goz_3182(0, 6);
	FUN_1afe(0xff);
	if((DAT_0008 & 0x1f) == 0) {
		DAT_009b = 1;
		g_ram[0x9b] = 1;
		return;
	}
	DAT_009b = 0;
	g_ram[0x9b] = 0;
}

/*
 * Stage/menu song arm trampoline at DAT_002d:
 *   A9 0D A0 xx 4C 86 32  = LDA #$0D / LDY #fd18 / JMP $3286
 * Song banks live in RAM after the stub (e.g. NEAR @$931D). Not a cart
 * AI overlay like enemies -- tiny stub + pattern data; type table points
 * here (NEAR t$9B -> rec $9310 AI $9316, Y=$45).
 */
static int goz_ai_is_song_arm_stub(ushort pc)
{
	return g_ram[pc] == 0xa9 &&
		g_ram[(ushort)(pc + 1)] == 0x0d &&
		g_ram[(ushort)(pc + 2)] == 0xa0 &&
		g_ram[(ushort)(pc + 4)] == 0x4c &&
		g_ram[(ushort)(pc + 5)] == 0x86 &&
		g_ram[(ushort)(pc + 6)] == 0x32;
}

// FUN_9316 (and other cart song stubs)
static void ai_song_arm_stub(void)
{
	byte fd18 = g_ram[(ushort)(DAT_002d + 3)];

	goz_music_arm(0x0d, fd18);
}

/*
 * ai_ending_9d - guest t$9D @$7A60. LDA #$0D / LDY #$40 / JMP $3286.
 * Also menu t$98. Arms song via FUN_2762+$3A71 (goz_music_arm).
 */
void ai_ending_9d(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	obj[7] = 0x28;
	goz_music_arm(0x0d, 0x40);
}

/*
 * ai_coil_7fc6 - guest t$65 coil (YARB @$7FC6 / ZEBA overlay @$7824).
 * If $0A: X-2. Path @$0C drives coil open/spin ($6E -> +$1F). X-1.
 * +$1F==5 (tight): $1FFF ignored, JMP $2314 contact shove -- invulnerable.
 * Else (open): optional SFX if $6E==2; fat +$1E bump then restore;
 * JMP $1FC9 #$34 killable. ZEBA shares PC $7824 with BOTZ t$92 -- see
 * FUN_165f case $7824 type dispatch.
 */
// FUN_7fc6 / ZEBA AI $7824
void ai_coil_7fc6(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	if(DAT_000a != 0)
		FUN_1b02(0xfe);
	FUN_262f(0x0c);
	FUN_1b02(0xff);

	if(g_ram[0x6e] != 0)
		obj[0x1f] = g_ram[0x6e];

	if(obj[0x1f] == 5) {
		(void)FUN_1fff();
		FUN_2314();
		return;
	}

	if(g_ram[0x6e] == 2)
		(void)FUN_1cad(0x0d);
	obj[0x1e] = 0x19;
	FUN_2289();
	obj[0x1e] = 8;
	FUN_1fc9(0x34);
}

/*
 * ai_eyes_89d4 - guest t$68 @$89D4 (YARB twin eyes on green tube).
 * +$1F==0 (paired): path @$09 (step/walk), bump, laser → score $10,
 * spawn sibling t$68 at (0,+8) as flying eye (+$1F=1, +$1D=6, SPRIMAGE
 * tmpl+$02D4), convert self to other flying eye (+$1F=$FF, same image).
 * +$1F!=0 (split eye): Y+=(+$1F) so +1 or -1, X+=$FB, $1FC9 #$40, bump.
 */
void ai_eyes_89d4(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	if(obj[0x1f] == 0) {
		FUN_262f(0x09);
		FUN_2289();
		if(FUN_1fff() == 0)
			return;
		FUN_2269(0x10);
		if(FUN_1b42(0x68, 0, 8) == 0) {
			_DAT_00f6[0x1f] = 1;
			_DAT_00f6[0x1d] = 6;
			FUN_2784(0xd4, 2);
		}
		obj[0x1f] = 0xff;
		obj[0x1d] = 6;
		FUN_276e(0xd4, 2);
		return;
	}

	FUN_1afe(obj[0x1f]);
	FUN_1b02(0xfb);
	FUN_1fc9(0x40);
	FUN_2289();
}

/*
 * ai_tent_85 - guest t$85 @$75CE (NEST floor tentacle).
 * Indestructible: bump + $1FFF (no kill). Occasional HFLIP when
 * rng < +$1F. Proximity: widen extents via $284C #$14, $2349 touch →
 * $2193 knock, then restore #$10. Balls (t$84) are level-placed near
 * it (finite set; no runtime respawn in this AI).
 */
void ai_tent_85(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte hit;

	if(FUN_1fa0() < obj[0x1f])
		obj[0] = (byte)(obj[0] ^ 0x20);

	FUN_2289();
	(void)FUN_1fff();

	goz_284c(0x14);
	hit = FUN_2349();
	goz_284c(0x10);
	if(hit != 0)
		FUN_2193();
}

/*
 * ai_fuzz_84 - guest t$84 @$781C (NEST bouncing blue fuzz).
 * VFLIP from +$23 sign; $288F(+$1F) gravity bounce (return ignored —
 * guest BEQ *+0). Bump; laser kill unless $6A==2: score $20 + $3058 +
 * $1F93. Finite population from stage data.
 */
void ai_fuzz_84(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	if((char)obj[0x23] < 0)
		obj[0] = (byte)(obj[0] & 0xef);
	else
		obj[0] = (byte)(obj[0] | 0x10);

	(void)FUN_288f(obj[0x1f]);
	FUN_2289();
	if(FUN_1fff() == 0)
		return;
	if(DAT_006a == 2)
		return;
	FUN_2269(0x20);
	(void)FUN_3058();
	FUN_1f93();
}

/*
 * ai_bee_7b56 - guest t$2E @$7B56 (ROXX pixel bee).
 * Laser $1FFF: DEC +$1F; on wrap explode+$10+free; else JSR $307F (RTS stub
 * in dumps). Alive: pen churn $1C55(1,2), then $28ED spring toward player
 * with jitter — X=(rand&$1F)+$1E, Y=(rand&$1F)-$10 (ADC leaves C clear so
 * SBC #$0F acts as -$10). No FUN_2289.
 */
void ai_bee_7b56(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte dx;
	byte dy;
	byte hp;

	if(FUN_1fff() != 0) {
		hp = (byte)(obj[0x1f] - 1);
		obj[0x1f] = hp;
		if((char)hp < 0) {
			(void)FUN_3058();
			FUN_2269(0x10);
			FUN_35f7();
			return;
		}
		/* Guest JSR $307F — entry is RTS in every dump we have. */
	}

	FUN_1c55(1, 2);
	/* ADC #$1E of (rand&$1F) never sets C → SBC #$0F == minus $10. */
	dx = (byte)((FUN_1fa0() & 0x1f) + 0x1e);
	dy = (byte)((FUN_1fa0() & 0x1f) - 0x10);
	goz_28ed(dx, dy);
}

/*
 * ai_rock_7537 - guest t$2A @$7537 (ROXX rock).
 * Script arm +$22: clear, pick Yvel from $339F[rand&3], Xvel=(rand&1)-1
 * (0=still, $FF=float left). Hit via $1FFF: gen +$1F==4 → explode+$50+free;
 * else spawn sibling t$2A, perturb ±vels, INC gen both, shrink H/VSIZ +
 * extents ($33BF/$33C3/$33C8), flip CTL0 bits, score $25, optional t$07 FX.
 * Alive: bump + apply +$20/+ $21.
 */
void ai_rock_7537(void)
{
	static const byte s_rock_yvel[4] = { 0xff, 0x00, 0x00, 0x01 };
	static const byte s_rock_hsiz_lo[5] = { 0xfe, 0xcc, 0x99, 0x80, 0x66 };
	static const byte s_rock_hsiz_hi[5] = { 0x66, 0x00, 0x00, 0x00, 0x00 };
	static const byte s_rock_ext[5] = { 0x0b, 0x08, 0x07, 0x05, 0x02 };
	byte *obj = GUEST_PTR(DAT_003d);
	byte *child;
	byte gen;
	byte i;
	byte d;
	byte a;

	if(obj[0x22] != 0) {
		obj[0x22] = 0;
		obj[0x21] = s_rock_yvel[FUN_1fa0() & 3];
		obj[0x20] = (byte)((FUN_1fa0() & 1) - 1);
	}

	if(FUN_1fff() != 0) {
		if(obj[0x1f] == 4) {
			(void)FUN_3058();
			FUN_2269(0x50);
			FUN_35f7();
			return;
		}

		if(FUN_1b34(0x2a, 0, 0) != 0) {
			DAT_00f6 = (byte)DAT_003d;
			DAT_00f7 = (char)(DAT_003d >> 8);
			_DAT_00f6 = GUEST_PTR(DAT_003d);
			g_ram[0xf6] = DAT_00f6;
			g_ram[0xf7] = (byte)DAT_00f7;
		}
		child = _DAT_00f6;

		d = (byte)((FUN_1fa0() & 7) - 3);
		DAT_0046 = d;
		g_ram[0x46] = d;
		a = obj[0x20];
		obj[0x20] = (byte)(a + d);
		child[0x20] = (byte)(a - d);

		d = (byte)((FUN_1fa0() & 7) - 3);
		DAT_0046 = d;
		g_ram[0x46] = d;
		a = obj[0x21];
		obj[0x21] = (byte)(a + d);
		child[0x21] = (byte)(a - d);

		gen = (byte)(obj[0x1f] + 1);
		obj[0x1f] = gen;
		child[0x1f] = gen;
		if(gen > 4)
			gen = 4;

		a = s_rock_hsiz_lo[gen];
		obj[0x0b] = a;
		child[0x0b] = a;
		obj[0x0d] = a;
		child[0x0d] = a;
		a = s_rock_hsiz_hi[gen];
		obj[0x0c] = a;
		child[0x0c] = a;
		obj[0x0e] = a;
		child[0x0e] = a;

		a = s_rock_ext[gen];
		for(i = 0; i < 4; i++) {
			obj[(ushort)(0x1b + i)] = a;
			child[(ushort)(0x1b + i)] = a;
		}

		obj[0] = (byte)(obj[0] ^ (byte)((FUN_1fa0() << 2) & 0x30));
		child[0] = (byte)(child[0] ^ (byte)((FUN_1fa0() << 2) & 0x30));

		(void)FUN_1cad(0);
		FUN_2269(0x25);

		FUN_3420(7);
		if(DAT_00f7 != 0) {
			FUN_1bad();
			_DAT_00f6[0x20] = 1;
		}
	}

	FUN_2289();
	FUN_1b02(obj[0x20]);
	FUN_1afe(obj[0x21]);
}

/*
 * ai_drip_rock_7876 - guest t$82 @$7876 (STYX floating drip rock).
 * Active scenery: palette shimmer every 4 frames; INC +$20 drip timer;
 * when +$20 >= +$1F reset and spawn t$83 at (0,0) via $1B34, copying
 * parent +$21 → child +$24 (floor base for $288F). Solid bump; $1FFF
 * only (no kill) — indestructible.
 */
void ai_drip_rock_7876(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte ctr;

	if((DAT_0008 & 3) == 0)
		FUN_1c55(0x0d, 0x0f);

	ctr = (byte)(obj[0x20] + 1);
	obj[0x20] = ctr;
	if(ctr >= obj[0x1f]) {
		obj[0x20] = 0;
		if(FUN_1b34(0x83, 0, 0) == 0)
			_DAT_00f6[0x24] = obj[0x21];
	}

	FUN_2289();
	(void)FUN_1fff();
}

/*
 * ai_acid_782d - guest t$83 @$782D (STYX acid/water drop).
 * FUN_288f(+$24) gravity fall; on floor bounce free. Else bump (damages
 * ship) + $1FFF (no kill) — indestructible hazard.
 */
void ai_acid_782d(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	if(FUN_288f(obj[0x24]) != 0) {
		FUN_35f7();
		return;
	}
	FUN_2289();
	(void)FUN_1fff();
}

/*
 * ai_brain_7633 - guest t$5B @$7633 (BRAN brain).
 * Pulses $BD=#1 (station explode waits until clear). Idle if $0A==0.
 * Path @$0E; +$1F from $6E markers; bit0 → $1FC9 #$50 else $1FFF;
 * bit1 → clear + 8-way t$39 burst (child +$1F=dir, +$20=$FF).
 */
void ai_brain_7633(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte st;
	signed char x;

	DAT_0065 = (char)(DAT_0065 + 1);
	DAT_00bd = 1;
	g_ram[0xbd] = 1;

	if(DAT_000a == 0)
		return;

	FUN_262f(0x0e);
	FUN_2289();

	if(g_ram[0x6e] != 0)
		obj[0x1f] = g_ram[0x6e];

	st = obj[0x1f];
	if((st & 1) != 0)
		FUN_1fc9(0x50);
	else
		(void)FUN_1fff();

	st = obj[0x1f];
	if((st & 2) == 0)
		return;
	obj[0x1f] = (byte)(st & 0xfd);
	FUN_1cad(4);

	for(x = 7; x >= 0; x--) {
		if(FUN_1b42(0x39, 5, 2) != 0)
			return;
		_DAT_00f6[0x1f] = (byte)x;
		_DAT_00f6[0x20] = 0xff;
	}
}



/*
 * FUN_2dc1 - player tilt / joy apply (guest $2DC1..~$2E68 X clamps).
 * Reads $FCB0 (unless $14!=0), indexes $2FE4->$CD, sets tilt row $B1,
 * calls apply_joy_step ($2FC5) ($CC+1) times, ramps $23 (saturate;
 * clear only on idle/skip), applies knock $1E/$1F, $68=(FCB0^$FF)&3,
 * edge bits into $B3/$B4, level X clamp @$2E3F, camera @$2E69, fire @$2EED.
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

	DAT_00b1 = 0;
	DAT_00b2 = 0;
	DAT_00cc = (byte)(DAT_0023 >> 2);

	if(DAT_0014 == 0) {
		joy = DAT_fcb0;
		y = (byte)((joy >> 4) & 0x0F);
		if(DAT_001c != 0)
			y = 2;
		cd = tab_2fe4[y & 0x0F];
		if(cd != 0xFF) {
			DAT_00cd = cd;
			step = tab_2fdc[cd & 7];
			if(step != 0) {
				if(step < 0)
					DAT_00b1 = (byte)(DAT_00b1 + 1);
				DAT_00b1 = (byte)(DAT_00b1 + 1);
			}
			DAT_00b2 = DAT_00b1;
			/* ($CC+1) steps; CC=0 -> one call */
			for(;;) {
				FUN_2fc5(DAT_00cd);
				DAT_00cc = (byte)(DAT_00cc - 1);
				if((char)DAT_00cc < 0)
					break;
			}
			/* Guest: INA INA; CMP #$1E; BCS skip store - saturate, no wrap */
			{
				byte n23 = (byte)(DAT_0023 + 2);
				if(n23 < 0x1E)
					DAT_0023 = n23;
			}
		}
		else {
			DAT_0023 = 0; /* idle / invalid nibble -> $2E0D */
		}
	}
	else {
		DAT_0023 = 0; /* $14!=0 -> $2E0D */
	}

	/* Knock impulses once */
	if(DAT_001e != 0)
		FUN_1b02((byte)DAT_001e);
	if(DAT_001f != 0)
		FUN_1afe((byte)DAT_001f);
	DAT_001e = 0;
	DAT_001f = 0;

	DAT_0068 = 0xFF;
	joy = DAT_fcb0;
	inv = (byte)(joy ^ 0xFF);
	DAT_0068 = (byte)(inv & 3);
	DAT_0046 = (undefined1)inv;
	/* $B3/$B4 edge detect from inverted joy (guest $2E34..) */
	{
		byte prev = (byte)DAT_00b3;
		DAT_00b3 = (undefined1)inv;
		DAT_00b4 = (undefined1)(((inv ^ prev) ^ 0xFF) | inv);
	}

	/* Guest $2E3F..$2E68 X clamps; $2E69..$2EEC camera; $2EED fire arm. */
	player_level_clamp_x_2e3f();
	player_camera_follow_2e69();
}

/*
 * player_apply_tilt_mode_word - SPRIMAGE +5/+6 from tilt row $B1.
 * Guest overlay: 0->$294D idle/L/R, 1->$2A3A up, 2->$29BE down.
 */
static void player_apply_tilt_mode_word(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	ushort mode = 0x294D;

	if(DAT_00b1 == 1)
		mode = 0x2A3A;
	else if(DAT_00b1 == 2)
		mode = 0x29BE;
	obj[5] = (byte)mode;
	obj[6] = (byte)(mode >> 8);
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
	if(DAT_0011 != 0)
		return 1;
	if(DAT_0012 != 0) {
		DAT_0012 = (byte)(DAT_0012 - 1);
		if(DAT_0012 != 0)
			return 0;
	}
	if((((byte)DAT_00b4 & 2) != 0) || (DAT_0013 != 0) || (DAT_0062 != 0))
		return 0;
	DAT_0012 = 8;
	DAT_0011 = 1;
	return 1;
}

/*
 * part_shield_skip_71a4 - guest $71A4: $93=$10, STZ $BE, CTL1 |= SKIP.
 * Entered from $719A after AE+2, or from active path when $67!=0.
 */
static void part_shield_skip_71a4(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	DAT_0093 = 0x10;
	DAT_00be = 0;
	obj[1] = (byte)(obj[1] | 4);
}

/*
 * part_shield_recharge_719a - guest $719A on current part ($3D):
 * +2 $AE toward $F0, then $71A4.
 */
static void part_shield_recharge_719a(void)
{
	if(DAT_00ae < 0xF0)
		DAT_00ae = (byte)(DAT_00ae + 2);
	part_shield_skip_71a4();
}

/*
 * ai_part_7376 - guest t$03 @$7376 (invisible rear kill volume).
 * Not a pickup weapon: load_stage always spawns it; $2D7E keeps it glued
 * to the player at X-4. CTL1 SKIP — not drawn; flame is in t$01 art.
 * INC $65; if $1B==0 JSR $2F84 -> hit list for FUN_1fff.
 */
void ai_part_7376(void)
{
	DAT_0065 = (char)(DAT_0065 + 1);
	if(DAT_001b == 0)
		(void)FUN_2f84();
}

/*
 * ai_part_6f3d - guest t$06 @$6F3D (hold-laser impact tip).
 * INC $65 anti-cull; FUN_1c55(8,$0F) animates tip pens. Position / SKIP
 * come from FUN_2203 ($6B hit X from FUN_1fff).
 */
// FUN_6f3d
void ai_part_6f3d(void)
{
	DAT_0065 = (char)(DAT_0065 + 1);
	FUN_1c55(8, 0x0f);
}

/*
 * ai_shield_71b3 - guest t$04 part AI @$71B3.
 * Single sprite IMG $724C; "grow/envelope" is HSIZ/VSIZ lo pulse from
 * $21EA[$93] while recharge timer $93 counts $10->0, then $FF steady.
 * FUN_1c37(1,5) pen churn every active tick. A-only ($68==2) drains $AE;
 * edge ($B4==2) also -$14. Abort -> $719A. $67!=0 after size -> $71A4.
 */
// FUN_71b3
void ai_shield_71b3(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte *via_3f;
	byte size;
	byte diff;
	byte mask;

	DAT_0065 = (char)(DAT_0065 + 1);
	via_3f = GUEST_PTR(CONCAT11(DAT_0040, DAT_003f));
	if((DAT_0062 != 0) || (DAT_0013 != 0) || (via_3f[0x1F] != 0) ||
		(DAT_0067 != 0)) {
		part_shield_recharge_719a();
		return;
	}
	/* Guest runs pen churn before the A-only gate. */
	FUN_1c37(1, 5);
	if((DAT_0068 & 3) != 2) {
		part_shield_recharge_719a();
		return;
	}
	/* A-only @$71D0 — $B4==2 is A-edge (extra -$14). */
	if(((byte)DAT_00b4 & 3) == 2) {
		if(DAT_00ae < 0x14) {
			DAT_00ae = 0;
			part_shield_recharge_719a();
			return;
		}
		DAT_00ae = (byte)(DAT_00ae - 0x14);
	}
	if(DAT_00ae < 0x1E) {
		part_shield_recharge_719a();
		return;
	}
	DAT_00ae = (byte)(DAT_00ae - 1);
	if((byte)DAT_0093 != 0) {
		if((byte)DAT_0093 >= 2)
			DAT_0093 = (undefined1)((byte)DAT_0093 - 2);
		else
			DAT_0093 = 0;
	}

	/*
	 * Size @$71F9: if AE>$2C -> grow via $21EA[$93] while $93!=0, else
	 * $FF + optional SFX #$08; if AE<=$2C index $21EA[$2C-AE] (or $93).
	 */
	if(DAT_00ae > 0x2c) {
		if((byte)DAT_0093 != 0) {
			DAT_00ae = (byte)(DAT_00ae + 1);
			size = g_ram[(ushort)(0x21ea + (byte)DAT_0093)];
		} else {
			mask = (DAT_0063 != 0) ? (byte)7 : (byte)3;
			if(DAT_00ae < 0x64)
				mask = (byte)((mask << 1) | 1);
			if(((byte)DAT_0008 & mask) == 0)
				FUN_1cad(8);
			size = 0xff;
		}
	} else {
		diff = (byte)(0x2c - DAT_00ae);
		if(diff < (byte)DAT_0093) {
			DAT_00ae = (byte)(DAT_00ae + 1);
			size = g_ram[(ushort)(0x21ea + (byte)DAT_0093)];
		} else {
			size = g_ram[(ushort)(0x21ea + diff)];
		}
	}
	obj[0x0b] = size;
	obj[0x0d] = size;

	if(DAT_0067 != 0) {
		part_shield_skip_71a4();
		return;
	}
	obj[1] = (byte)(obj[1] & 0xFB);
	DAT_00be = 1;
	(void)FUN_2f84();
}

/*
 * ai_weapon_738a - guest t$02 part AI @$738A (B-hold laser cue).
 * Off (dock/$13/$1B / not B-only / $67==2): CTL1 |= SKIP.
 * On: clear SKIP, SFX #$07 every 4 frames, color-cycle pen1 via
 * FUN_1fa0: (+$0F & $F0) | ((rand&3)+4) -- guest @$73B3..$73C5.
 * Beam length is HSIZ hi (+$0C) from FUN_2203; tip is t$06.
 */
// FUN_738a
void ai_weapon_738a(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte pen;

	DAT_0065 = (char)(DAT_0065 + 1);
	if((DAT_0062 != 0) || (DAT_0013 != 0) || (DAT_001b != 0) ||
		((DAT_0068 & 3) != 1) || (DAT_0067 == 2)) {
		obj[1] = (byte)(obj[1] | 4);
		return;
	}
	if((DAT_0008 & 3) == 0)
		FUN_1cad(7);
	obj[1] = (byte)(obj[1] & 0xFB);
	/* Guest: LDY #$0F / JSR $1FA0 / AND #3 / CLC ADC #4 / ORA into +$0F */
	pen = (byte)((FUN_1fa0() & 3) + 4);
	obj[0x0f] = (byte)((obj[0x0f] & 0xf0) | pen);
}

/*
 * player_level_clamp_x_2e3f - guest $2E3F..$2E68.
 * STZ $11; if Xhi!=0 force X=0 then min; if $62==0 clamp Xlo<=$8C;
 * always clamp Xlo>=$06.
 */
static void player_level_clamp_x_2e3f(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte xlo;

	g_ram[0x11] = 0; /* STZ $11 - clear prior fire-arm */
	DAT_0011 = 0;

	if(obj[8] != 0) {
		/* X outside low page - clear word, then min-clamp to $06 */
		obj[8] = 0;
		obj[7] = 0;
	}
	else if(DAT_0062 == 0) {
		/* Level only: max X lo = $8C (Left = +X wall) */
		if(obj[7] >= 0x8C)
			obj[7] = 0x8C;
	}
	xlo = obj[7];
	if(xlo < 0x06)
		obj[7] = 0x06;
}

/*
 * player_camera_follow_2e69 - guest $2E69..$2EEC (continues $2DC1).
 * Snapshot $C8->$CA; Y caps; relative follow deadzone [$2A,$3D);
 * floor cam $9D / ceiling $FF; dock forces $C8=$9D. Then JSR $21AA.
 */
static void player_camera_follow_2e69(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte ylo;
	byte yhi;
	byte yrel;

	g_ram[0xca] = DAT_00c8;
	g_ram[0xcb] = (byte)DAT_00c9;

	yhi = obj[10];
	if(yhi != 0) {
		ylo = obj[9];
		if(ylo >= 0x5D) {
			ylo = 0x5D;
			obj[9] = 0x5D;
		}
		if(ylo >= 0x3D) {
			/* High page / near top: snap camera ceiling */
			if(DAT_00c8 != 0xFF) {
				DAT_00c8 = 0xFF;
				DAT_00c9 = 0;
			}
			goto cam_dock;
		}
	}
	else {
		ylo = obj[9];
		if(ylo < 0xA2) {
			ylo = 0xA2;
			obj[9] = 0xA2;
		}
		ylo = obj[9];
		if(ylo < 0xC7) {
			/* Low page below $C7: snap camera floor */
			if(DAT_00c8 != 0x9D) {
				DAT_00c8 = 0x9D;
				DAT_00c9 = 0;
			}
			goto cam_dock;
		}
	}

	/* Relative follow: CLC; SBC $C8 => (Ylo - C8 - 1) */
	ylo = obj[9];
	yhi = obj[10];
	DAT_0046 = ylo;
	DAT_0047 = yhi;
	yrel = (byte)(ylo - DAT_00c8 - 1);
	if(yrel < 0x2A) {
		/* Follow "down" (keep ship from top of view): C8 = Y - $2A */
		{
			ushort cam = (ushort)(((ushort)yhi << 8) | ylo) - 0x2A;
			DAT_00c8 = (byte)cam;
			DAT_00c9 = (char)(cam >> 8);
		}
	}
	else if(yrel >= 0x3D) {
		/* Follow "up": C8 = Y - $3D */
		{
			ushort cam = (ushort)(((ushort)yhi << 8) | ylo) - 0x3D;
			DAT_00c8 = (byte)cam;
			DAT_00c9 = (char)(cam >> 8);
		}
	}

cam_dock:
	if(DAT_0062 != 0) {
		DAT_00c8 = 0x9D;
		DAT_00c9 = 0;
	}
	g_ram[0xc8] = DAT_00c8;
	g_ram[0xc9] = (byte)DAT_00c9;

	/* Guest $2EED */
	if(FUN_21aa() != 0) {
		/* Armed: spawn unless A held (shield mutex). */
		if((DAT_fcb0 & 1) == 0) {
			byte yoff = (DAT_00b2 != 0) ? 8 : 6;
			/* Guest $2EF2: JSR $2F48 then SFX $1CAD(3) only — no $3058. */
			if(FUN_2f48(0, 0x0E, yoff) == 0)
				FUN_1cad(3);
		}
	}
}

/*
 * player_dock_clamps_747c - guest $747C..$74AB when $62!=0.
 * Y in [$8A,$89]; Xlo >= $8B; if Xlo>=$8C set exit flags $85/$1C.
 */
static void player_dock_clamps_747c(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte ylo;
	byte xlo;

	if(DAT_0062 == 0)
		return;

	ylo = obj[9];
	if(ylo >= (byte)DAT_0089)
		obj[9] = (byte)DAT_0089;
	ylo = obj[9];
	if(ylo < (byte)DAT_008a)
		obj[9] = (byte)DAT_008a;

	xlo = obj[7];
	if(xlo < (byte)DAT_008b) {
		obj[7] = (byte)DAT_008b;
		xlo = obj[7];
	}
	if(xlo >= 0x8C) {
		DAT_0085 = 1;
		DAT_001c = 1;
	}
}

/*
 * Guest $1FEF — lock player pen/hitbox words (ending / +$1F freeze).
 * Keeps blank SPRIMAGE $14D8 from being replaced by tilt mode words.
 */
static void player_lock_sprite_1fef(void)
{
	byte *obj = GUEST_PTR(DAT_003d);

	obj[0x15] = 0xc0;
	obj[0x16] = 0;
	obj[0x10] = 0;
}

/*
 * ai_player_7402 - guest $7402 (minimal): keep-alive $65, undo auto
 * scroll -1 from update_objects, then tilt FSM when $13/$9A clear.
 * Level X clamps run inside FUN_2dc1 ($2E3F); dock clamps @$747C here.
 * Mode word +5/+6 from $B1; camera+$21AA inside FUN_2dc1.
 * Guest $7412..$743A: seed exhaust pens if +$16==0, then even-frame
 * FUN_1c55($0D,$0F)+($02,$03) pen shimmer (flame in t$01 art).
 * Guest tails JMP $2D7E to glue t$02/$03/$04 to the ship (exhaust box).
 * Shield/laser logic: part AIs $71B3 / $738A.
 *
 * Guest $10 coda (dock $88 wait / death arm): when $10!=0 skip $2DC1.
 *   $10==$12: $1B=1, $35F6=2, JSR $3130, JMP $2D7E
 *   $10==$0D: SPRIMAGE=$14D8, JMP $2D7E
 *   else: JMP $2D7E only (frozen). Host: FUN_3026+SFX stands in for $3130
 *   (dock blast); combat $2294 already uses $3026 the same way.
 *
 * Ending dump: player +$1F=1 and SPRIMAGE=$14D8 (blank). Guest branches
 * @$740E → $73E8 (no FUN_2dc1 / no tilt art) — ship stays invisible and
 * uncontrollable. PC stub previously ignored +$1F and restored ship art.
 */
void ai_player_7402(void)
{
	byte *obj = GUEST_PTR(DAT_003d);
	byte t10;

	DAT_0065 = (char)(DAT_0065 + 1); /* INC $65 - skip cull when set */

	/* Guest $7404: +$20 != 0 → X-1 only */
	if(obj[0x20] != 0) {
		FUN_1b02(0xff);
		return;
	}
	/* Guest $740A: +$1F != 0 → $73E8 ending/death lock */
	if(obj[0x1f] != 0) {
		if((DAT_0062 == 0) && ((DAT_000a & 4) == 0))
			FUN_1b02(1);
		player_lock_sprite_1fef();
		player_attach_parts_2d7e();
		return;
	}

	/* Same gate as update_objects' -1 scroll: net 0 for player */
	if((DAT_0062 == 0) && ((DAT_000a & 4) == 0))
		FUN_1b02(1);

	/*
	 * Guest: LDA $10 / BEQ normal; CMP #$12 blast; CMP #$0D blank;
	 * else JMP $2D7E (no tilt). Dock zap publishes settle as $10.
	 */
	t10 = (byte)DAT_0010;
	if(t10 != 0) {
		if(t10 == 0x12) {
			DAT_001b = 1;
			g_ram[0x1b] = 1;
			DAT_35f6 = 2;
			g_ram[0x35f6] = 2;
			/* Guest JSR $3130 — player-damage blast stand-in. */
			(void)FUN_3026();
			FUN_36c6();
			FUN_1cad(0x0e);
			FUN_1cad(0x0e);
			FUN_1cad(0x0e);
		} else if(t10 == 0x0d) {
			obj[5] = 0xd8;
			obj[6] = 0x14;
		}
		player_attach_parts_2d7e();
		return;
	}

	/*
	 * Guest $7471: skip tilt when $13|$9A. During FUN_0954 fade $13 is
	 * still 0 so $1C keeps forcing +X off-screen. Host black-hold phase
	 * (s_dock_exit_fade==2) stands in for guest $13=1 after fade.
	 */
	if(DAT_0013 == 0 && DAT_009a == 0 && s_dock_exit_fade != 2)
		FUN_2dc1();
	player_dock_clamps_747c();
	player_apply_tilt_mode_word();
	/* Guest $2F20: FUN_11a3 + $E8..$EC -> $0368..$036C (clears inhibit). */
	player_refresh_hitbox_2f20();
	/*
	 * Guest $7412..$743A (in type-$01 AI at $7402): exhaust / hull pen
	 * shimmer. If +$16==0, seed +$16=$56, +$15=$C4, +$10=$45 (dump dock
	 * ships often land with +$16=0 and pens D..F clear -- no flame art).
	 * Even frames ($08&1)==0: FUN_1c55($0D,$0F) then ($02,$03). Without
	 * this, dock dump shows static flame and post-exit ship loses exhaust
	 * pixels (t$03 hit box still works).
	 */
	if(obj[0x16] == 0) {
		obj[0x16] = 0x56;
		obj[0x15] = 0xc4;
		obj[0x10] = 0x45;
	}
	if((DAT_0008 & 1) == 0) {
		FUN_1c55(0x0d, 0x0f);
		FUN_1c55(2, 3);
	}
	/* Guest JMP $2D7E — without this, rear t$03 never follows the ship. */
	player_attach_parts_2d7e();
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
	ushort saved = DAT_003d;
	byte nose;

	/* Guest: no $3F retarget — $3D is the ship when player AI JMP's here. */
	if(saved < GOZ_POOL_BASE || saved >= GOZ_POOL_END)
		return;
	if(g_ram[(ushort)(saved + 2)] != 0x01) {
		/* Safety if ever called off player AI: resolve ship, don't use
		 * a clobbered $3F aimer. */
		ushort pl = goz_find_player();
		if(pl == 0)
			return;
		DAT_003d = pl;
	}

	if(DAT_0058 >= GOZ_POOL_BASE && DAT_0058 < GOZ_POOL_END) {
		DAT_00f6 = (byte)DAT_0058;
		DAT_00f7 = (char)(DAT_0058 >> 8);
		_DAT_00f6 = GUEST_PTR(DAT_0058);
		g_ram[0xf6] = DAT_00f6;
		g_ram[0xf7] = (byte)DAT_00f7;
		FUN_1bad();
		FUN_1b1d(0xFC); /* X-4 */
	}
	if(DAT_0052 >= GOZ_POOL_BASE && DAT_0052 < GOZ_POOL_END) {
		DAT_00f6 = (byte)DAT_0052;
		DAT_00f7 = (char)(DAT_0052 >> 8);
		_DAT_00f6 = GUEST_PTR(DAT_0052);
		g_ram[0xf6] = DAT_00f6;
		g_ram[0xf7] = (byte)DAT_00f7;
		FUN_1bad();
		nose = 0x17;
		if((DAT_000a & 4) != 0)
			nose = 0x16;
		FUN_1b1d(nose);
	}
	if(DAT_0056 >= GOZ_POOL_BASE && DAT_0056 < GOZ_POOL_END) {
		DAT_00f6 = (byte)DAT_0056;
		DAT_00f7 = (char)(DAT_0056 >> 8);
		_DAT_00f6 = GUEST_PTR(DAT_0056);
		g_ram[0xf6] = DAT_00f6;
		g_ram[0xf7] = (byte)DAT_00f7;
		FUN_1bad();
		FUN_1b1d(0xFF); /* X-1 */
		/* Guest: LDA #$FB / LDX $B2 / BEQ / LDA #$FC / JMP $1B19 */
		FUN_1b19(DAT_00b2 != 0 ? (byte)0xFC : (byte)0xFB);
	}

	DAT_003d = saved;
	DAT_00f6 = (byte)saved;
	DAT_00f7 = (char)(saved >> 8);
	_DAT_00f6 = GUEST_PTR(saved);
	g_ram[0xf6] = DAT_00f6;
	g_ram[0xf7] = (byte)DAT_00f7;
}

/*
 * player_refresh_hitbox_2f20 - guest tail of $2DC1 (@$2F20).
 * FUN_11a3 on player ($3F), then LDX#4 copy $E8,X -> $0368,X (includes
 * $036C <- $EC). load_stage sets $036C=1; without this copy FUN_2349
 * always misses (= permanent godmode on PC).
 */
static void player_refresh_hitbox_2f20(void)
{
	ushort pl = (ushort)CONCAT11(DAT_0040, DAT_003f);

	if(pl < GOZ_POOL_BASE || pl >= GOZ_POOL_END)
		pl = goz_find_player();
	if(pl == 0)
		return;
	DAT_0041 = pl;
	FUN_11a3();
	DAT_0368 = DAT_00e8;
	DAT_0369 = DAT_00e9;
	DAT_036a = DAT_00ea;
	DAT_036b = DAT_00eb;
	DAT_036c = DAT_00ec;
	g_ram[0x368] = DAT_0368;
	g_ram[0x369] = DAT_0369;
	g_ram[0x36a] = DAT_036a;
	g_ram[0x36b] = DAT_036b;
	g_ram[0x36c] = DAT_036c;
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
// FUN_2fc5
void FUN_2fc5(byte index)

{
	static const char dx_tab[8] = {0, 1, 1, 1, 0, -1, -1, -1};
	static const char dy_tab[8] = {-1, -1, 0, 1, 1, 1, 0, -1};

	index = index & 7;
	FUN_1b02((byte)dx_tab[index]);
	FUN_1afe((byte)dy_tab[index]);
	return;
}



void FUN_2ff4(void)

{
	DAT_003d = 0x4450; /* LDX #$50 / LDY #$44 */
	return;
}



/*
 * FUN_33d8 - reset object pool.
 *
 * Guest $33d8. Marks slots free (byte +4 = $FF), sets DAT_0036 free count,
 * points DAT_003d / DAT_0037 / $F6 at GOZ_POOL_BASE ($4450), stride $27.
 * Confirmed in Gearlynx: post_pool_init logs show $3D=$4450 (pool).
 */
// FUN_33d8
void FUN_33d8(void)

{
	ushort uVar1;
	byte bVar2;
	byte bVar3;
	undefined1 uVar4;
	byte bVar5;
	char cVar6;
	byte bVar7;
	bool bVar8;
	byte *obj;
	byte *src;

	cVar6 = -0x38; /* 0xC8 */
	DAT_0036 = -0x38;
	DAT_0037 = 0x4450;
	do {
		obj = GUEST_PTR(DAT_0037);
		if((byte)DAT_0037 == (byte)0xeb) {
			DAT_0036 = DAT_0036 + -1;
			uVar4 = 0x46;
		}
		else {
			uVar4 = 0xff;
		}
		obj[4] = uVar4;
		DAT_0037 = DAT_0037 + 0x27; /* CLC / ADC #$27 */
		cVar6 = cVar6 + -1;
	} while(cVar6 != 0);
	DAT_003d = 0x4450;
	DAT_0037 = 0x4450;
	DAT_00f6 = 0xd0;
	DAT_00f7 = 0x33;
	_DAT_00f6 = GUEST_PTR(CONCAT11(DAT_00f7, DAT_00f6));
	src = GUEST_PTR(CONCAT11(DAT_00f7, DAT_00f6));
	DAT_35c9 = 0;
	obj = GUEST_PTR(DAT_0037);
	bVar7 = 0x26;
	do {
		obj[bVar7] = g_ram[(ushort)(bVar7 + 0x35ca)];
		bVar7 = bVar7 - 1;
	} while(-1 < (char)bVar7);
	obj[5] = src[0];
	obj[6] = src[1];
	obj[2] = DAT_35c9;
	DAT_0046 = 5;
	if(src[4] != 0xff) {
		obj[0x1b] = src[4];
		obj[0x1c] = src[5];
		obj[0x1d] = src[6];
		obj[0x1e] = src[7];
		DAT_0046 = 8;
	}
	do {
		while(true) {
			bVar3 = DAT_0046;
			bVar2 = DAT_0046 + 1;
			DAT_0046 = bVar2;
			bVar7 = src[bVar3];
			if(bVar7 == 0xff) {
				_DAT_00f6 = GUEST_PTR(DAT_0037);
				DAT_0036 = DAT_0036 + -1;
				return;
			}
			bVar5 = bVar7 & 0xf0;
			if(bVar5 != 0xf0) break;
			bVar7 = bVar7 & 0xf | 0x80;
			cVar6 = 3;
LAB_3572:
			obj = GUEST_PTR(DAT_0037);
			obj[0] = bVar7;
			bVar7 = 0xf;
			do {
				uVar1 = (ushort)DAT_0046;
				DAT_0046 = DAT_0046 + 1;
				obj[bVar7] = src[uVar1];
				bVar7 = bVar7 + 1;
				cVar6 = cVar6 + -1;
			} while(-1 < cVar6);
		}
		if(bVar5 == 0xe0) {
			bVar7 = bVar7 & 0xf | 0x40;
			cVar6 = 1;
			goto LAB_3572;
		}
		if(bVar5 == 0xd0) {
			bVar7 = bVar7 & 0xf;
			cVar6 = 0;
			goto LAB_3572;
		}
		obj = GUEST_PTR(DAT_0037);
		if((bVar7 & 0x80) == 0) {
			DAT_0046 = bVar3 + 2;
			obj[bVar7] = src[bVar2];
		}
		else {
			bVar7 = bVar7 & 0x7f;
			DAT_0047 = src[bVar2];
			DAT_0046 = bVar3 + 3;
			obj[(byte)(bVar7 + 1)] = src[(byte)(bVar3 + 2)];
			obj[bVar7] = DAT_0047;
			if(bVar7 == 0x19) {
				bVar8 = CARRY1(obj[0x19], DAT_00f6);
				obj[0x19] = obj[0x19] + DAT_00f6;
				obj[0x1a] = (obj[0x1a] + DAT_00f7 + bVar8) - 1;
			}
		}
	} while(true);
}



// WARNING: Globals starting with '_' overlap smaller symbols at the same address

/*
 * FUN_3420 - alloc type Y and insert AFTER current $3D (guest $3420).
 *   JSR $345D / $34B1; BCS fail
 *   new.next = old current.next; current.next = new
 *   new.back = current
 *   if oldnext!=0: oldnext.back = new
 */
void FUN_3420(undefined1 param_1)

{
	byte *cur;
	byte *neu;
	ushort old_next;

	FUN_345d(param_1);
	if(DAT_00f7 == 0)
		return; /* template missing after $345D/$1A45 */
	if(FUN_34b1() != 0)
		return; /* SEC — alloc fail */

	cur = GUEST_PTR(DAT_003d);
	neu = _DAT_00f6; /* $F6 = new slot from $34B1 */

	/* Y=$03: splice next word */
	old_next = (ushort)(cur[3] | (cur[4] << 8));
	neu[3] = (byte)old_next;
	neu[4] = (byte)(old_next >> 8);
	DAT_0039 = old_next; /* guest $39/$3A */
	cur[3] = DAT_00f6;
	cur[4] = DAT_00f7;

	/* new.back = current */
	neu[0x17] = (byte)DAT_003d;
	neu[0x18] = (byte)(DAT_003d >> 8);

	/* if oldnext != 0: oldnext.back = new */
	if(old_next != 0) {
		GUEST_PTR(old_next)[0x17] = DAT_00f6;
		GUEST_PTR(old_next)[0x18] = DAT_00f7;
	}
	return;
}



// WARNING: Globals starting with '_' overlap smaller symbols at the same address

/*
 * FUN_345d - resolve type Y template ptr into $F6/$F7 (guest $345D).
 * STY $35C9 / JSR $15B5 / LDA ($4C) -> $F6/$F7. If hi==0: JSR $1A45
 * (force cart load) / LDY $35C9 / BRA retry. Callers treat $F7==0 as fail.
 */
// FUN_345d
void FUN_345d(undefined1 param_1)

{
	ushort table;

	for(;;) {
		DAT_35c9 = param_1;
		FUN_15b5(DAT_35c9);
		table = (ushort)CONCAT11(DAT_004d, DAT_004c);
		_DAT_004c = GUEST_PTR(table);
		DAT_00f6 = g_ram[table];
		DAT_00f7 = g_ram[(ushort)(table + 1)];
		if(DAT_00f7 != 0) {
			g_ram[0xf6] = DAT_00f6;
			g_ram[0xf7] = (byte)DAT_00f7;
			_DAT_00f6 = GUEST_PTR(CONCAT11(DAT_00f7, DAT_00f6));
			return;
		}
		/* Guest $3470: LDA $35C9 / JSR $1A45 / LDY $35C9 / BRA $345D */
		FUN_1a45(DAT_35c9);
		/*
		 * Guest retries forever. PC: if cart load still left hi==0, fail
		 * out so FUN_3420/347d can BCS-style return instead of soft-lock.
		 */
		table = (ushort)(0x4314 + ((ushort)DAT_35c9 << 1));
		if(g_ram[(ushort)(table + 1)] == 0) {
			DAT_00f6 = 0;
			DAT_00f7 = 0;
			g_ram[0xf6] = 0;
			g_ram[0xf7] = 0;
			_DAT_00f6 = GUEST_PTR(0);
			return;
		}
		param_1 = DAT_35c9;
	}
}



// WARNING: Globals starting with '_' overlap smaller symbols at the same address

/*
 * FUN_347d - alloc type Y and insert BEFORE current $3D (guest $347D).
 *   JSR $345D / $34B1; BCS fail
 *   new.back = old current.back; current.back = new
 *   new.next = current
 *   always: oldback.next = new  (guest STA ($39) even if back==0 -> ZP)
 */
void FUN_347d(undefined1 param_1)

{
	byte *cur;
	byte *neu;
	ushort old_back;

	FUN_345d(param_1);
	if(DAT_00f7 == 0)
		return; /* template missing after $345D/$1A45 */
	if(FUN_34b1() != 0)
		return;

	cur = GUEST_PTR(DAT_003d);
	neu = _DAT_00f6;

	/* Y=$17: splice back word */
	old_back = (ushort)(cur[0x17] | (cur[0x18] << 8));
	neu[0x17] = (byte)old_back;
	neu[0x18] = (byte)(old_back >> 8);
	DAT_0039 = old_back; /* guest $39/$3A */
	cur[0x17] = DAT_00f6;
	cur[0x18] = DAT_00f7;

	/* Y=$03: new.next = current; oldback.next = new */
	neu[3] = (byte)DAT_003d;
	neu[4] = (byte)(DAT_003d >> 8);
	GUEST_PTR(old_back)[3] = DAT_00f6;
	GUEST_PTR(old_back)[4] = DAT_00f7;
	return;
}



/*
 * FUN_34b1 - alloc free pool slot into $F6 (guest $34B1).
 * Returns 6502 C: 1=SEC fail (STZ $F7), 0=CLC ok ($F6=slot, DEC $36).
 *
 *   LDA $36 / LDY $35F6 / CMP $35F1,Y / BCC -> fail
 *   scan $37 += $27 (wrap $62C8 -> $4450); free iff (+4)==$FF
 *     (guest: LDA (+4) / INC A / BNE scan — only $FF falls through)
 *   fill slot from $35CA defaults; copy template ($F6) mode/type/extents
 *   decode template bytes until $FF (F0/E0/D0 CTL blocks; bit7=word; else byte)
 *   on word at +$19: word += $F6 then DEC hi (guest $3A)
 */
byte FUN_34b1(void)

{
	ushort tmpl;
	ushort cand;
	ushort walk;
	byte op;
	byte hi;
	byte n;
	byte y;
	byte *obj;
	byte *src;
	int scans;
	int decode;
	int guard;

	/* Guest: CMP $35F1,Y with Y=$35F6 — need free_count >= threshold. */
	n = g_ram[(ushort)(0x35f1 + DAT_35f6)];
	if(DAT_0036 < n) {
		DAT_00f7 = 0;
		_DAT_00f6 = GUEST_PTR(CONCAT11(DAT_00f7, DAT_00f6));
		return 1;
	}

	scans = 0;
	for(;;) {
		DAT_0037 = (ushort)(DAT_0037 + 0x27);
		if(((byte)DAT_0037 == 0xc8) && ((DAT_0037 >> 8) == 0x62))
			DAT_0037 = 0x4450;
		if(++scans > 256) {
			DAT_00f7 = 0;
			_DAT_00f6 = GUEST_PTR(0);
			return 1;
		}
		cand = DAT_0037;
		/* INC A / BNE: only +4=$FF is free */
		if((byte)(g_ram[(ushort)(cand + 4)] + 1) != 0)
			continue;

		/*
		 * Phase 0 integrity: a still-linked "free" slot (stale next into
		 * +4=$FF) must not be recycled — insert would overwrite +3/+4 and
		 * orphan the old tail (player freeze). Skip and keep scanning.
		 */
		walk = GOZ_POOL_BASE;
		for(guard = 0; guard < 256; guard++) {
			byte t;
			ushort nxt;

			if(walk < GOZ_POOL_BASE || walk >= GOZ_POOL_END)
				break;
			t = g_ram[(ushort)(walk + 2)];
			if(t == 0xff)
				break;
			nxt = (ushort)(g_ram[(ushort)(walk + 3)] |
				(g_ram[(ushort)(walk + 4)] << 8));
			if(nxt == cand) {
				cand = 0;
				break;
			}
			if((byte)(nxt >> 8) == 0)
				break;
			if(nxt < GOZ_POOL_BASE || nxt >= GOZ_POOL_END)
				break;
			walk = nxt;
		}
		if(cand == 0)
			continue;
		break;
	}

	obj = GUEST_PTR(DAT_0037);
	tmpl = CONCAT11(DAT_00f7, DAT_00f6);
	src = GUEST_PTR(tmpl);

	/* defaults $35CA.. */
	y = 0x26;
	do {
		obj[y] = g_ram[(ushort)(0x35ca + y)];
		y = (byte)(y - 1);
	} while((char)y >= 0);

	obj[5] = src[0];
	obj[6] = src[1];
	obj[2] = DAT_35c9;
	DAT_0046 = 5;
	if(src[4] != 0xff) {
		obj[0x1b] = src[4];
		obj[0x1c] = src[5];
		obj[0x1d] = src[6];
		obj[0x1e] = src[7];
		DAT_0046 = 8;
	}

	decode = 0;
	for(;;) {
		if(++decode > 256) {
			obj[4] = 0xff;
			DAT_00f7 = 0;
			_DAT_00f6 = GUEST_PTR(0);
			return 1;
		}
		y = DAT_0046;
		DAT_0046 = (byte)(DAT_0046 + 1);
		op = src[y];
		if(op == 0xff) {
			_DAT_00f6 = GUEST_PTR(DAT_0037);
			DAT_00f6 = (byte)DAT_0037;
			DAT_00f7 = (byte)(DAT_0037 >> 8);
			DAT_0036 = (byte)(DAT_0036 - 1);
			return 0;
		}
		hi = (byte)(op & 0xf0);
		if(hi == 0xf0) {
			/* CTL0 = (op&$0F)|$80; copy 4 bytes to +$0F.. */
			obj[0] = (byte)((op & 0x0f) | 0x80);
			n = 3;
			y = 0x0f;
			do {
				obj[y] = src[DAT_0046];
				DAT_0046 = (byte)(DAT_0046 + 1);
				y = (byte)(y + 1);
				n = (byte)(n - 1);
			} while((char)n >= 0);
			continue;
		}
		if(hi == 0xe0) {
			obj[0] = (byte)((op & 0x0f) | 0x40);
			n = 1;
			y = 0x0f;
			do {
				obj[y] = src[DAT_0046];
				DAT_0046 = (byte)(DAT_0046 + 1);
				y = (byte)(y + 1);
				n = (byte)(n - 1);
			} while((char)n >= 0);
			continue;
		}
		if(hi == 0xd0) {
			obj[0] = (byte)(op & 0x0f);
			n = 0;
			y = 0x0f;
			do {
				obj[y] = src[DAT_0046];
				DAT_0046 = (byte)(DAT_0046 + 1);
				y = (byte)(y + 1);
				n = (byte)(n - 1);
			} while((char)n >= 0);
			continue;
		}
		if((op & 0x80) != 0) {
			/* word store at (op&$7F): lo,hi from template; +$19 reloc */
			y = (byte)(op & 0x7f);
			DAT_0047 = src[DAT_0046];
			DAT_0046 = (byte)(DAT_0046 + 1);
			obj[(byte)(y + 1)] = src[DAT_0046];
			DAT_0046 = (byte)(DAT_0046 + 1);
			obj[y] = DAT_0047;
			if(y == 0x19) {
				ushort w = (ushort)(obj[0x19] | (obj[0x1a] << 8));
				w = (ushort)(w + tmpl);
				w = (ushort)(w - 0x100); /* guest ADC hi; DEC A */
				obj[0x19] = (byte)w;
				obj[0x1a] = (byte)(w >> 8);
			}
			continue;
		}
		/* byte store: dest offset = opcode, value = next template byte */
		obj[op] = src[DAT_0046];
		DAT_0046 = (byte)(DAT_0046 + 1);
	}
}



/*
 * FUN_35f7 - free current object at $3D (guest $35F7).
 * If $3D == $21/$22, clear that pair and $6B=$C8.
 * STA $BA=1; PHA next(+3/+4); $F6/$F7=$3D; JSR $362A; PLA -> $3D=next.
 * Host: also sync _DAT_00f6 (C has a separate host ptr; guest only has ZP).
 */
void FUN_35f7(void)

{
	undefined1 uVar1;
	undefined1 uStack0000;

	if(((char)DAT_003d == DAT_0021) && ((char)(DAT_003d >> 8) == DAT_0022)) {
		DAT_0021 = 0;
		DAT_0022 = 0;
		DAT_006b = 200;
	}
	DAT_00ba = 1;
	uStack0000 = g_ram[(ushort)(DAT_003d + 3)];
	uVar1 = g_ram[(ushort)(DAT_003d + 4)];
	DAT_00f6 = (char)DAT_003d;
	DAT_00f7 = (char)(DAT_003d >> 8);
	_DAT_00f6 = GUEST_PTR(DAT_003d);
	FUN_362a();
	DAT_003d = CONCAT11(uVar1, uStack0000);
	return;
}



// WARNING: Globals starting with '_' overlap smaller symbols at the same address

/*
 * FUN_362a - unlink object at ($F6) (guest $362A).
 *   back=$39/$3A <- +$17/+18; next=$3B/$3C <- +3/+4
 *   if next!=0: next[+17/+18]=back
 *   always: back[+3/+4]=next   (guest writes ($39) even if back==0 -> ZP!)
 *   (+4)=$FF free mark only — does NOT clear +3
 *   INC $36; $F6/$F7 <- back (even if 0)
 */
void FUN_362a(void)

{
	byte *obj;
	ushort back;
	ushort next;

	_DAT_00f6 = GUEST_PTR(CONCAT11(DAT_00f7, DAT_00f6));
	obj = _DAT_00f6;

	back = (ushort)(obj[0x17] | (obj[0x18] << 8));
	next = (ushort)(obj[3] | (obj[4] << 8));
	DAT_0039 = back;
	DAT_003b = next;
	DAT_003c = (undefined1)(next >> 8);

	/* Guest: ORA next hi/lo; BEQ skips only the next.back write. */
	if(next != 0) {
		GUEST_PTR(next)[0x17] = (byte)back;
		GUEST_PTR(next)[0x18] = (byte)(back >> 8);
	}
	/* Guest always STA ($39),Y — match, including back==0 -> g_ram[3..4]. */
	GUEST_PTR(back)[3] = (byte)next;
	GUEST_PTR(back)[4] = (byte)(next >> 8);

	/* Free mark: Y=$04 / LDA #$FF / STA ($F6),Y — +3 left intact. */
	obj[4] = 0xff;
	DAT_0036 = (byte)(DAT_0036 + 1);

	_DAT_00f6 = GUEST_PTR(back);
	DAT_00f6 = (byte)back;
	DAT_00f7 = (byte)(back >> 8);
	return;
}



/*
 * FUN_366b - advance $3D to next (guest $366B).
 *   next = (+3/+4); if hi==0: SEC RTS (no advance); else $3D=next, CLC RTS.
 *
 * Guest follows ANY hi!=0 next — including the score SCB chain @$14F2
 * (play-list tail; FUN_12cb walks 10 glyphs). Do NOT treat <$4450 as
 * stale (that spammed "stuck @14F2 next=150B" every frame).
 *
 * Phase 0 heal only when next is an in-pool freed slot (+4=$FF):
 *   1) live with back==current
 *   2) live with back==freed next
 * Pool = [$4450,$62C8).
 */
static ushort goz_pool_live_with_back(ushort want_back)
{
	ushort b;
	ushort back;

	for(b = GOZ_POOL_BASE; (ushort)(b + GOZ_OBJ_SIZE) <= GOZ_POOL_END;
		b = (ushort)(b + GOZ_OBJ_SIZE)) {
		if(g_ram[(ushort)(b + 4)] == 0xff)
			continue; /* free mark on unused slot */
		if(g_ram[(ushort)(b + 2)] == 0xff)
			continue;
		back = (ushort)(g_ram[(ushort)(b + 0x17)] |
			(g_ram[(ushort)(b + 0x18)] << 8));
		if(back == want_back)
			return b;
	}
	return 0;
}

void FUN_366b(void)

{
	byte *obj = GUEST_PTR(DAT_003d);
	byte lo = obj[3];
	byte hi = obj[4];
	ushort n;
	ushort fix;

	DAT_3688 = lo;
	DAT_3689 = hi;
	/* Guest: BEQ on next hi -> SEC / RTS (no advance). */
	if(hi == 0)
		return;

	n = (ushort)(lo | (hi << 8));

	/* Freed pool slot still named as next — repair or stop (don't enter). */
	if(n >= GOZ_POOL_BASE && n < GOZ_POOL_END &&
		g_ram[(ushort)(n + 4)] == 0xff) {
		fix = goz_pool_live_with_back(DAT_003d);
		if(fix == 0)
			fix = goz_pool_live_with_back(n);
		if(fix != 0) {
			obj[3] = (byte)fix;
			obj[4] = (byte)(fix >> 8);
			GUEST_PTR(fix)[0x17] = (byte)DAT_003d;
			GUEST_PTR(fix)[0x18] = (byte)(DAT_003d >> 8);
			DAT_3688 = (byte)fix;
			DAT_3689 = (byte)(fix >> 8);
			DAT_003d = fix;
			g_ram[0x3d] = (byte)fix;
			g_ram[0x3e] = (byte)(fix >> 8);
			return;
		}
		return;
	}

	DAT_003d = n;
	g_ram[0x3d] = (byte)n;
	g_ram[0x3e] = (byte)(n >> 8);
	return;
}



/*
 * FUN_368a - advance $3D to back (guest $368A).
 *   back=(+$17/+18); if back==0: SEC RTS; else $3D=back, CLC RTS.
 */
void FUN_368a(void)

{
	byte lo = g_ram[(ushort)(DAT_003d + 0x17)];
	byte hi = g_ram[(ushort)(DAT_003d + 0x18)];

	DAT_3688 = lo;
	DAT_3689 = hi;
	if((byte)(lo | hi) == 0)
		return; /* SEC */
	DAT_003d = CONCAT11(hi, lo);
	g_ram[0x3d] = (byte)DAT_003d;
	g_ram[0x3e] = (byte)(DAT_003d >> 8);
	return;
}



/* goz_aud_read/write/write_block: audio.c (MikeyCh WriteAudio/ReadAudio). */

void FUN_36b5(void)

{
	byte bVar1;

	/* Hardware channel offsets into $FD20 block (VOL at +5). */
	(&DAT_39b5)[0] = 0x00;
	(&DAT_39b5)[1] = 0x08;
	(&DAT_39b5)[2] = 0x10;
	(&DAT_39b5)[3] = 0x18;

	DAT_fd19 = DAT_3a56 | 0x98;
	DAT_fd18 = DAT_3a57;
	bVar1 = 3;
	do {
		(&DAT_39b9)[bVar1] = 0;
		(&DAT_3a52)[bVar1] = 0;
		bVar1 = bVar1 - 1;
	} while(-1 < (char)bVar1);
	goz_aud_write(0xfd25, 0);
	goz_aud_write(0xfd2d, 0);
	goz_aud_write(0xfd35, 0);
	goz_aud_write(0xfd3d, 0);
	DAT_39b4 = 0;
	return;
}



void FUN_36c6(void)

{
	byte bVar1;

	bVar1 = 3;
	do {
		(&DAT_39b9)[bVar1] = 0;
		(&DAT_3a52)[bVar1] = 0;
		bVar1 = bVar1 - 1;
	} while(-1 < (char)bVar1);
	goz_aud_write(0xfd25, 0);
	goz_aud_write(0xfd2d, 0);
	goz_aud_write(0xfd35, 0);
	goz_aud_write(0xfd3d, 0);
	DAT_39b4 = 0;
	return;
}



/*
 * goz_audio_flush_arm - soft regs -> $FDxx + arm $3A52 channels.
 * Guest FUN_377e ($377E): one soft->$FD pass @$3780, then arm @$37ce
 * (SEI..CLI), then slide/FUN_3947 @$37ed, RTS @$382B -- no 2nd flush.
 * FUN_3947 touches soft only (no $FDxx).
 */
static void goz_audio_flush_arm(void)
{
	int x;
	byte y;

	for(x = 3; x >= 0; x--) {
		if((&DAT_39b9)[x] == 0)
			continue;
		y = (&DAT_39b5)[x];
		goz_aud_write((ushort)(0xfd20 + y), (&DAT_39da)[x]);
		goz_aud_write((ushort)(0xfd24 + y), (&DAT_3a3a)[x]);
		goz_aud_write((ushort)(0xfd21 + y), (&DAT_3a3e)[x]);
		if(((&DAT_39fe)[x] & 4) == 0) {
			byte v = (&DAT_3a2e)[x];
			(&DAT_3a2e)[x] = (byte)(v << 1);
			if((v & 0x80) == 0)
				goto flush_ctl;
		}
		goz_aud_write((ushort)(0xfd27 + y),
			(byte)((goz_aud_read((ushort)(0xfd27 + y)) & 0x0f) |
				(&DAT_3a42)[x]));
		goz_aud_write((ushort)(0xfd23 + y), (&DAT_39c6)[x]);
	flush_ctl:
		goz_aud_write((ushort)(0xfd25 + y),
			(byte)((goz_aud_read((ushort)(0xfd25 + y)) & 0x58) |
				(&DAT_3a36)[x]));
	}

	for(x = 3; x >= 0; x--) {
		if((&DAT_3a52)[x] == 0)
			continue;
		y = (&DAT_39b5)[x];
		goz_aud_write((ushort)(0xfd26 + y),
			goz_aud_read((ushort)(0xfd24 + y)));
		goz_aud_write((ushort)(0xfd25 + y),
			(byte)(goz_aud_read((ushort)(0xfd25 + y)) | 0x18));
		(&DAT_3a52)[x] = 0;
	}
}

// FUN_377e
void goz_audio_tick(void)
{
	int x;
	int off;

	/* Guest @$3780 flush + @$37ce arm (once). */
	goz_audio_flush_arm();

	for(x = 3; x >= 0; x--) {
		if((&DAT_39b9)[x] == 0)
			continue;
		if(((&DAT_3a0e)[x] == (&DAT_3a06)[x]) &&
			((&DAT_3a12)[x] == (&DAT_3a0a)[x])) {
			FUN_382c((byte)x);
		} else {
			off = x;
			do {
				{
					ushort sum = (ushort)((&DAT_39be)[off] +
						(&DAT_39de)[off]);
					(&DAT_39be)[off] = (byte)sum;
					(&DAT_39c2)[off] = (byte)((&DAT_39c2)[off] +
						(&DAT_39e2)[off] + (byte)(sum >> 8));
				}
				off += 8;
			} while(off < 0x1c);
		}
		FUN_3947((byte)x);
	}
	/* Guest RTS @$382B -- no 2nd soft->$FD flush after FUN_3947. */
}

/*
 * Music pattern VM (guest @$3C40 note / @$3D10 meta; tick from @$3B36):
 *   bit7=0 note: lo-nibble->($FA) period pair; bits6-4->($FC) env/vol;
 *   bit7=1 meta: op+arg, then opcode bits $02/$04/$08 eat payload
 *   (program list / reload table bases). Arg bits do loop/jump.
 * L1 banks ~$82BA/$85FA/$83E2/$84BC. Streams $4077/$4041/$400B/$3FD5
 * share FUN_382c hdr with SFX; claim via audio_voice (pri $CC/$CA/$32/$28).
 *
 * audio_voice - claim a voice slot and start a sound stream.
 *
 * Guest: FUN_36e4 ($36e4). A/X = stream ptr ($F8/$F9), Y = priority.
 * FUN_3763 picks lowest-priority slot; if new priority wins, clear state,
 * then FUN_382c / FUN_3947 program the channel. PHP/SEI/PLP = IRQ mask.
 * Guest does not flush here -- only STA $3A52 #$80; $377E flush arms Mikey.
 * Host: SDL Mikey synth in goz_pc.c.
 */
// FUN_36e4
byte audio_voice(undefined1 param_1, byte param_2, undefined1 param_3)

{
	byte slot;
	byte bVar2;
	ushort addr;
	byte old_pri;

	/* A/X -> stream ptr; Y = priority for FUN_3763. */
	addr = CONCAT11(param_2, param_1);
	DAT_00f8 = GUEST_PTR(addr);
	slot = FUN_3763(param_3);
	old_pri = (&DAT_39b9)[slot];
	/* Guest: CMP new pri vs slot; BCC abort (new < current). */
	if(param_3 < old_pri) {
		/* Guest still leaves X = candidate slot (music STA $3F38,X). */
		return slot;
	}
	(&DAT_39b9)[slot] = param_3;
	(&DAT_3a4a)[slot] = (byte)addr;
	(&DAT_3a4e)[slot] = (byte)(addr >> 8);
	/* Clear voice column: $39BE+(slot+$38), -$04 ... while index > 3. */
	bVar2 = slot + 0x38;
	do {
		(&DAT_39be)[bVar2] = 0;
		bVar2 = bVar2 - 4;
	} while(3 < bVar2);
	FUN_382c(slot);
	FUN_3947(slot);
	/* Guest: LDA #$80 / STA $3A52,X then RTS -- no VOL floor, no $FD flush. */
	(&DAT_3a52)[slot] = 0x80;
	return slot;
}



/*
 * FUN_371f - kill voice by priority (guest $371F).
 * Guest CMP is 8-bit ($F7==$F7). Host must take byte -- char 0xF7 is -9
 * and never matches pri $F7 (elev SFX $09), so the hum never stopped.
 */
// FUN_371f
void FUN_371f(byte param_1)

{
	byte bVar1;

	bVar1 = 3;
	do {
		if(param_1 == (byte)(&DAT_39b9)[bVar1]) {
			if(bVar1 < 4) {
				goz_aud_write(
					(ushort)(0xfd25 + (&DAT_39b5)[bVar1]), 0);
				(&DAT_39b9)[bVar1] = 0;
			}
			return;
		}
		bVar1 = bVar1 - 1;
	} while(-1 < (char)bVar1);
	return;
}

/*
 * FUN_372f - clear soft pri + Mikey CTL for slot X.
 * Guest: FUN_372f ($372f). Used by music tick when reclaiming voices.
 */
// FUN_372f
static void FUN_372f(byte slot)
{
	byte y;

	if(slot >= 4)
		return;
	y = (&DAT_39b5)[slot];
	goz_aud_write((ushort)(0xfd25 + y), 0);
	(&DAT_39b9)[slot] = 0;
}

/*
 * goz_music_voice_arm - guest $3AE2: relocate pattern ptr + mark busy.
 */
static void goz_music_voice_arm(byte x)
{
	ushort sum;

	sum = (ushort)(g_ram[0x3fc6] + g_ram[(ushort)(0x3f6d + x)]);
	g_ram[(ushort)(0x3f6d + x)] = (byte)sum;
	g_ram[(ushort)(0x3f71 + x)] =
		(byte)(g_ram[0x3fc7] + g_ram[(ushort)(0x3f71 + x)] +
			(byte)(sum >> 8));
	g_ram[(ushort)(0x3f34 + x)] =
		(byte)(g_ram[(ushort)(0x3f34 + x)] + 1);
	g_ram[(ushort)(0x3f7d + x)] = 0;
	g_ram[(ushort)(0x3f81 + x)] = 0;
	g_ram[(ushort)(0x3f75 + x)] = 0xff;
	g_ram[(ushort)(0x3f79 + x)] = 0xff;
	g_ram[(ushort)(0x3f3d + x)] = g_ram[0x3f3c];
	g_ram[0x3f3c] = (byte)(g_ram[0x3f3c] + 1);
	g_ram[(ushort)(0x3fae + x)] = 0;
	g_ram[(ushort)(0x3fba + x)] = 0;
}

/*
 * goz_music_song_load - guest $3A71 / $3AA6.
 * A/X = song descriptor ptr. Seeds $3F6D/$3F71 pattern banks and $3F34 busy.
 */
// FUN_3a71
static void goz_music_song_load(byte alo, byte ahi)
{
	ushort song;
	ushort tab;
	byte x;
	byte y;
	byte n;
	byte v;

	song = (ushort)CONCAT11(ahi, alo);
	g_ram[0xf8] = alo;
	g_ram[0xf9] = ahi;
	tab = (ushort)(song + 9);
	g_ram[0xfe] = (byte)tab;
	g_ram[0xff] = (byte)(tab >> 8);

	/* Zero first 8 bytes of song hdr copy area ($F8)..+7 */
	for(y = 0; y < 8; y++)
		g_ram[(ushort)(song + y)] = 0;

	/* Copy (n*2) bytes from song+9 into song+0.. based on song[8] */
	n = g_ram[(ushort)(song + 8)];
	if(n >= 5)
		n = 4;
	if(n != 0) {
		y = (byte)((n << 1) - 1);
		for(;;) {
			g_ram[(ushort)(song + y)] = g_ram[(ushort)(tab + y)];
			if(y == 0)
				break;
			y = (byte)(y - 1);
		}
	}

	/* $3AA6 entry: base = song */
	g_ram[0xf8] = alo;
	g_ram[0x3fc6] = alo;
	g_ram[0xf9] = ahi;
	g_ram[0x3fc7] = ahi;
	tab = (ushort)(song + 9);
	g_ram[0xfe] = (byte)tab;
	g_ram[0xff] = (byte)(tab >> 8);
	g_ram[0x3f3c] = 0;

	y = 0;
	for(x = 3; ; x = (byte)(x - 1)) {
		g_ram[(ushort)(0x3f34 + x)] = 0;
		v = g_ram[(ushort)(song + y)];
		y = (byte)(y + 1);
		g_ram[(ushort)(0x3f6d + x)] = v;
		v = g_ram[(ushort)(song + y)];
		y = (byte)(y + 1);
		g_ram[(ushort)(0x3f71 + x)] = v;
		if((byte)(g_ram[(ushort)(0x3f6d + x)] |
			g_ram[(ushort)(0x3f71 + x)]) != 0)
			goz_music_voice_arm(x);
		if((char)x <= 0)
			break;
	}
	/* Guest returns X = $3F3C-1; unused on host. */
}

/*
 * goz_music_arm - guest $3286.
 * One-shot: FUN_2762(song_off) + $3A71, then $FD18 = fd18.
 * If $DE!=0: optional FUN_3b16 stop when $0D was set.
 */
// FUN_3286
void goz_music_arm(byte song_off, byte fd18)
{
	g_ram[0xd1] = fd18;
	g_ram[0xd0] = song_off;
	if(g_ram[0xde] != 0) {
		if(g_ram[0x0d] != 0) {
			g_ram[0x0d] = 0;
			FUN_3b16();
		}
		return;
	}
	if(g_ram[0x0d] != 0)
		return;
	g_ram[0x0d] = 1;
	FUN_2762(song_off);
	goz_music_song_load(g_ram[0xf6], g_ram[0xf7]);
	g_ram[0xfd18] = fd18;
	DAT_fd18 = fd18;
}

/*
 * goz_music_tick / FUN_3bf4 -- guest music IRQ @$3B36 + pattern step.
 * From level1_memory.c (FUN_3b36 call sites fixed vs asm). Ends with
 * goz_audio_tick ($377E). Host: present path (wall), not logic throttle.
 */
#include "goz_music_vm.h"



undefined1 FUN_3763(undefined1 param_1)

{
	byte bVar1;
	byte bVar2;

	DAT_3a35 = param_1;
	bVar1 = 3;
	bVar2 = 2;
	do {
		if((byte)(&DAT_39b9)[bVar2] <= (byte)(&DAT_39b9)[bVar1]) {
			bVar1 = bVar2;
		}
		bVar2 = bVar2 - 1;
	} while(-1 < (char)bVar2);
	/* Guest leaves slot index in X */
	return bVar1;
}



/*
 * FUN_382c - stream segment reload / column write. Guest $382C.
 * Rewritten from level1_memory.asm (not Ghidra C).
 * Column pairs at X=0,8,...,$38; soft VOL @$39DA = hi at X=$18.
 * Slide in $377E also updates X=$18 (loop X<$1C includes $18).
 * End markers: TYA/ADC $F8 -> $3A4A/4E; LDA ($F8),Y -> $3A06/$3A0A
 * (asm $392D..$3946) -- next-hdr duration target for reload compare.
 * Portal ch1 $7781: first fe=$90 (no integrate); next hdr `$09 00 B8 86`
 * so ~8 IRQs then fe=$B8 / a46 bit5. Not a PC bug -- Gear frame snaps
 * simply miss that short window.
 */
// FUN_382c
void FUN_382c(byte param_1)
{
	ushort fp;
	byte y;
	byte t;
	byte a;
	byte i;
	byte mask;
	byte xcol;
	byte a33_in;
	byte a34_in;

	fp = CONCAT11((&DAT_3a4e)[param_1], (&DAT_3a4a)[param_1]);
	a33_in = DAT_3a33;
	a34_in = DAT_3a34;

LAB_3836:
	g_ram[0xf8] = (byte)fp;
	g_ram[0xf9] = (byte)(fp >> 8);
	DAT_00f8 = GUEST_PTR(fp);
	y = 0;
	(&DAT_3a0e)[param_1] = g_ram[(ushort)(fp + y)];
	y = (byte)(y + 1);
	(&DAT_3a12)[param_1] = g_ram[(ushort)(fp + y)];
	y = (byte)(y + 1);
	(&DAT_39fe)[param_1] = g_ram[(ushort)(fp + y)];
	y = (byte)(y + 1);
	(&DAT_3a02)[param_1] = g_ram[(ushort)(fp + y)];
	y = (byte)(y + 1);

	/* ASL $3A33 -- C set => skip loop-counter (just restarted). */
	t = DAT_3a33;
	DAT_3a33 = (byte)(t << 1);
	if((t & 0x80) != 0)
		goto LAB_388e;

	if(((&DAT_3a02)[param_1] & 0x40) != 0) {
		if((&DAT_3a16)[param_1] == 0)
			goto LAB_3866;
		(&DAT_3a16)[param_1] = (byte)((&DAT_3a16)[param_1] - 1);
		if((&DAT_3a16)[param_1] != 0)
			goto LAB_3866;
		/* DEC hit 0 -> LAB_3878 */
	}

	/* LAB_3878 */
	if(((&DAT_3a02)[param_1] & 0x80) != 0) {
		(&DAT_3a1a)[param_1] = (byte)fp;
		(&DAT_3a1e)[param_1] = (byte)(fp >> 8);
		(&DAT_3a16)[param_1] = g_ram[(ushort)(fp + y)];
		goto LAB_388e;
	}
	goto LAB_388f;

LAB_3866:
	fp = CONCAT11((&DAT_3a1e)[param_1], (&DAT_3a1a)[param_1]);
	DAT_3a33 = 0x80;
	goto LAB_3836;

LAB_388e:
	y = (byte)(y + 1);
LAB_388f:
	t = DAT_3a34;
	DAT_3a34 = (byte)(t << 1);
	if((t & 0x80) != 0)
		goto LAB_38cd;

	if(((&DAT_3a02)[param_1] & 0x10) != 0) {
		if((&DAT_3a22)[param_1] == 0)
			goto LAB_38a5;
		(&DAT_3a22)[param_1] = (byte)((&DAT_3a22)[param_1] - 1);
		if((&DAT_3a22)[param_1] != 0)
			goto LAB_38a5;
		/* DEC hit 0 -> LAB_38b7 */
	}

	/* LAB_38b7 */
	if(((&DAT_3a02)[param_1] & 0x20) != 0) {
		(&DAT_3a26)[param_1] = (byte)fp;
		(&DAT_3a2a)[param_1] = (byte)(fp >> 8);
		(&DAT_3a22)[param_1] = g_ram[(ushort)(fp + y)];
		goto LAB_38cd;
	}
	goto LAB_38ce;

LAB_38a5:
	fp = CONCAT11((&DAT_3a2a)[param_1], (&DAT_3a26)[param_1]);
	DAT_3a34 = 0x80;
	goto LAB_3836;

LAB_38cd:
	y = (byte)(y + 1);
LAB_38ce:
	/* Merge $3A02 with top nibble of $39FE into $3A32 (4x ASL/ROL). */
	mask = (&DAT_3a02)[param_1];
	a = (&DAT_39fe)[param_1];
	for(i = 0; i < 4; i++) {
		byte c = (byte)(a >> 7);
		a = (byte)(a << 1);
		mask = (byte)((mask << 1) | c);
	}
	DAT_3a32 = mask;

	xcol = param_1;
	do {
		t = DAT_3a32;
		DAT_3a32 = (byte)(t << 1);
		if((t & 0x80) != 0) {
			(&DAT_39be)[xcol] = g_ram[(ushort)(fp + y)];
			y = (byte)(y + 1);
			(&DAT_39c2)[xcol] = g_ram[(ushort)(fp + y)];
			y = (byte)(y + 1);
		}
		xcol = (byte)(xcol + 8);
	} while(xcol < 0x40);

	(&DAT_3a2e)[param_1] = 0;
	if(((&DAT_3a02)[param_1] & 4) != 0)
		(&DAT_3a2e)[param_1] = 0x80;
	(&DAT_3a46)[param_1] = (byte)(((&DAT_39fe)[param_1] & 8) << 2);

	if(((&DAT_39fe)[param_1] & 1) != 0) {
		byte yi = (&DAT_39b5)[param_1];
		(&DAT_39b9)[param_1] = 0;
		goz_aud_write((ushort)(0xfd25 + yi),
			(byte)(goz_aud_read((ushort)(0xfd25 + yi)) & 0xe7));
		/* mute RTS @$392C -- Y not consumed for end markers */
		return;
	}

	{
		ushort np = (ushort)(fp + y);
		(&DAT_3a4a)[param_1] = (byte)np;
		(&DAT_3a4e)[param_1] = (byte)(np >> 8);
		(&DAT_3a06)[param_1] = g_ram[(ushort)(fp + y)];
		(&DAT_3a0a)[param_1] = g_ram[(ushort)(fp + (byte)(y + 1))];
	}
	/* success RTS @$3946 -- before caller FUN_3947 */
}



/*
 * FUN_3947 - derive soft BAK/FB/CTL from stream columns. Guest $3947.
 * Rewritten from level1_memory.asm (Ghidra FB path missed AND #$3F after
 * the 39CE/39D2 rotate, so soft FB/CTL taps drifted vs Gear).
 */
// FUN_3947
void FUN_3947(byte param_1)
{
	byte y;
	byte a;
	byte t;

	y = 6;
	(&DAT_3a3e)[param_1] = (&DAT_39be)[param_1];
	a = (&DAT_39c2)[param_1];
	if((char)a >= 0) {
		for(;;) {
			t = (&DAT_3a3e)[param_1];
			(&DAT_3a3e)[param_1] = (byte)(t << 1);
			a = (byte)((a << 1) | (t >> 7));
			if((char)a < 0)
				break;
			y = (byte)(y - 1);
			if(y == 0) {
				y = 1;
				break;
			}
		}
		y = (byte)(y - 1);
	}
	(&DAT_3a3a)[param_1] = a;
	(&DAT_3a36)[param_1] = y;
	(&DAT_3a42)[param_1] = (byte)((&DAT_39ca)[param_1] << 4);

	(&DAT_3a3e)[param_1] = (&DAT_39ce)[param_1];
	a = (&DAT_39d2)[param_1];
	t = (&DAT_3a3e)[param_1];
	(&DAT_3a3e)[param_1] = (byte)(t << 1);
	a = (byte)((a << 1) | (t >> 7));
	t = (&DAT_3a3e)[param_1];
	(&DAT_3a3e)[param_1] = (byte)(t << 1);
	a = (byte)((a << 1) | (t >> 7));
	t = (&DAT_3a3e)[param_1];
	(&DAT_3a3e)[param_1] = (byte)(t << 1);
	a = (byte)((a << 1) | (t >> 7));
	t = (&DAT_3a3e)[param_1];
	(&DAT_3a3e)[param_1] = (byte)(t << 1);
	a = (byte)((a << 1) | (t >> 7));
	/* Asm @$3989: AND #$3F after rotate (was missing in decomp). */
	(&DAT_3a3e)[param_1] = (byte)(a & 0x3f);
	(&DAT_3a3e)[param_1] = (byte)(((&DAT_39d2)[param_1] & 0xc0) |
		(&DAT_3a3e)[param_1]);

	a = (byte)(((&DAT_39d2)[param_1] & 8) << 4);
	a = (byte)(a | (&DAT_3a46)[param_1] | (&DAT_3a36)[param_1]);
	(&DAT_3a36)[param_1] = a;

	t = (&DAT_3a0e)[param_1];
	(&DAT_3a0e)[param_1] = (byte)(t + 1);
	if((byte)(t + 1) == 0)
		(&DAT_3a12)[param_1] = (byte)((&DAT_3a12)[param_1] + 1);
}



void FUN_3a58(void)

{
	byte bVar1;

	FUN_36b5();
	DAT_037e = 0x36;
	DAT_037f = 0x3b;
	bVar1 = 3;
	do {
		(&DAT_3f34)[bVar1] = 0;
		bVar1 = bVar1 - 1;
	} while(-1 < (char)bVar1);
	return;
}



void FUN_3b16(void)

{
	byte bVar1;

	/* Guest: PHP / SEI ... PLP - IRQ mask save; no-op on PC */
	bVar1 = 3;
	do {
		if((&DAT_3f34)[bVar1] != 0) {
			/* X = channel index */
			FUN_3b29(bVar1);
		}
		bVar1 = bVar1 - 1;
	} while(-1 < (char)bVar1);
	return;
}



void FUN_3b29(byte param_1)

{
	(&DAT_3f34)[param_1] = 0;
	FUN_371f((&DAT_3fd3)[(byte)(&DAT_40ab)[param_1]]);
	return;
}



void FUN_40ca(byte param_1)

{
	ushort target;

	// WARNING: Could not recover jumptable at 0x40ca. Too many branches
	/* Guest: JMP (DAT_0372,X) - word vector table at $0372 */
	target = *(ushort *)((byte *)&DAT_0372 + param_1);
	switch(target) {
	default:
		/* TODO: case 0x0612: ...; case 0x40e8: ...; case 0x3b36: ...; */
		break;
	}
	return;
}



void FUN_40ce(void)

{
	DAT_4151 = DAT_0376;
	DAT_4152 = DAT_0377;
	DAT_0376 = 0xe8;
	DAT_0377 = 0x40;
	return;
}



/*
 * FUN_4161 - cart seek + load 8-byte chunk header @ $4159 (guest $4161).
 * Entry A/X/Y from FUN_42c9 (seek lo / page / seek hi). After header load,
 * falls into FUN_4182 with page/seek from hdr[0..2] (payload primed).
 */
void FUN_4161(byte param_1, undefined1 param_2, byte param_3)

{
	FUN_4182(param_1, param_2, param_3);
	/* ones' complement of 8 → read exactly 8 FCB2 bytes into $4159 */
	DAT_4157 = (char)0xf7;
	DAT_4158 = (char)0xff;
	g_ram[0x4157] = 0xf7;
	g_ram[0x4158] = 0xff;
	DAT_0000 = 0x59;
	DAT_0001 = 0x41;
	FUN_41fe();
	DAT_4159 = g_ram[0x4159];
	DAT_415a = g_ram[0x415a];
	DAT_415b = g_ram[0x415b];
	/* fall into $4182: X=page A=seeklo Y=seekhi from header */
	FUN_4182(DAT_415a, DAT_4159, DAT_415b);
}



/*
 * FUN_4182 - select cart page + skip A/Y bytes via $FCB2 (guest $4182).
 * Entry: A=seek lo, X=page, Y=seek hi. Ghidra missed LDX $FCB2 discard.
 */
void FUN_4182(byte param_1, undefined1 param_2, byte param_3)

{
	ushort skip;
	ushort i;

	DAT_4154 = param_1;
	DAT_4155 = param_3;
	DAT_4156 = (char)param_2;
	g_ram[0x4154] = DAT_4154;
	g_ram[0x4155] = DAT_4155;
	g_ram[0x4156] = (byte)DAT_4156;

	FUN_428d(param_2);

	/* cart OE / AUDIN read mode */
	DAT_36aa = (byte)((DAT_36aa | 0x10) & 0xfd);
	DAT_fd8b = DAT_36aa;
	DAT_36ab = (byte)(DAT_36ab | 0x12);
	DAT_fd8a = DAT_36ab;

	skip = (ushort)CONCAT11(DAT_4155, DAT_4154);
	for(i = 0; i < skip; i++)
		(void)goz_cart_read();

	DAT_36aa = (byte)(DAT_36aa | 2);
	DAT_fd8b = DAT_36aa;
	DAT_36ab = (byte)(DAT_36ab | 2);
	DAT_fd8a = DAT_36ab;
	return;
}



/*
 * FUN_41d3 - fill dest from cart using length in hdr@$4159+6 (guest $41D3).
 * A!=0: dest = X/Y. A==0: dest = hdr[+4/+5]. Falls into FUN_41fe.
 */
void FUN_41d3(char param_1, undefined1 param_2, undefined1 param_3)

{
	byte v;

	/* Invert hdr[+6/+7] (length) into $4157/$4158 as INC counters */
	v = (byte)(g_ram[0x4160] ^ 0xff); /* +7 */
	g_ram[0x4158] = v;
	DAT_4158 = (char)v;
	v = (byte)(g_ram[0x415f] ^ 0xff); /* +6 */
	g_ram[0x4157] = v;
	DAT_4157 = (char)v;

	if(param_1 == 0) {
		param_2 = g_ram[0x415d];
		param_3 = g_ram[0x415e];
	}
	DAT_0000 = (char)param_2;
	DAT_0001 = (char)param_3;
	FUN_41fe();
	return;
}



/*
 * FUN_41fe - stream $FCB2 → ($00) until $4157/$4158 INC-wrap (guest $41FE).
 * $428B/$428C track bytes left in page; on wrap INC page + FUN_428d.
 * Count: ones' complement length in $4157/$4158 (set by $4161 or $41D3).
 */
void FUN_41fe(void)

{
	byte t;

	DAT_36aa = (byte)((DAT_36aa | 0x10) & 0xfd);
	DAT_fd8b = DAT_36aa;
	DAT_36ab = (byte)(DAT_36ab | 0x12);
	DAT_fd8a = DAT_36ab;

	/*
	 * LDA #$FF / SEC / SBC $4154 / EOR #$FF → $428B = $4154
	 * LDA #$01 / SBC $4155 / EOR #$FF → page-remainder INC seed
	 * (after seek off into page: $10000-(seed) = bytes left in 512B page)
	 */
	DAT_428b = DAT_4154;
	t = (byte)(0x01 - DAT_4155); /* prior C=1 from SBC $4154<=$FF */
	DAT_428c = (byte)(t ^ 0xff);
	g_ram[0x428b] = DAT_428b;
	g_ram[0x428c] = DAT_428c;

	for(;;) {
		DAT_4157 = (char)((byte)DAT_4157 + 1);
		g_ram[0x4157] = (byte)DAT_4157;
		if((byte)DAT_4157 != 0)
			goto do_read;
		DAT_4158 = (char)((byte)DAT_4158 + 1);
		g_ram[0x4158] = (byte)DAT_4158;
		if((byte)DAT_4158 != 0)
			goto do_read;
		break;
	do_read:
		{
			ushort dst = (ushort)CONCAT11(DAT_0001, DAT_0000);
			g_ram[dst] = goz_cart_read();
			DAT_0000 = (char)((byte)DAT_0000 + 1);
			if((byte)DAT_0000 == 0)
				DAT_0001 = (char)((byte)DAT_0001 + 1);
			DAT_428b = (byte)(DAT_428b + 1);
			if(DAT_428b == 0) {
				DAT_428c = (byte)(DAT_428c + 1);
				if(DAT_428c == 0) {
					DAT_4156 = (char)((byte)DAT_4156 + 1);
					g_ram[0x4156] = (byte)DAT_4156;
					FUN_428d((byte)DAT_4156);
					DAT_428b = 0;
					DAT_428c = 0xfe;
				}
			}
			g_ram[0x428b] = DAT_428b;
			g_ram[0x428c] = DAT_428c;
		}
	}

	DAT_4154 = DAT_428b;
	DAT_4155 = (byte)(DAT_428c + 2);
	g_ram[0x4154] = DAT_4154;
	g_ram[0x4155] = DAT_4155;
	DAT_36aa = (byte)(DAT_36aa | 2);
	DAT_fd8b = DAT_36aa;
	DAT_36ab = (byte)(DAT_36ab | 2);
	DAT_fd8a = DAT_36ab;
	return;
}



/*
 * FUN_428d - select cart page via Mikey AUDIN bit-bang (guest $428D).
 *
 * Guest: page in X; shift page bits out on $FD8B bit1 with $FD87 clocks.
 * Host: set g_cart_page / g_cart_off=0 so goz_cart_read() streams that page.
 * MMIO mirrors updated for dump parity; no real shift delay on PC.
 *
 * Page size from LNX (gates: 512). Absolute byte = page * pagesz + off.
 */
void FUN_428d(byte param_1)

{
	byte a;
	byte c;

	DAT_fd87 = 2;
	DAT_fd8a = DAT_36ab | 2;
	DAT_42c7 = DAT_36aa | 2;
	DAT_42c8 = DAT_36aa & 0xfd;

	/* SEC / ROL A: A=(page<<1)|1, C=page bit7; then ASL until A=0 */
	a = (byte)((param_1 << 1) | 1);
	c = (byte)(param_1 >> 7);
	for(;;) {
		DAT_fd8b = c ? DAT_42c7 : DAT_42c8;
		DAT_fd87 = 3;
		DAT_fd87 = 2; /* pulse */
		c = (byte)(a >> 7);
		a = (byte)(a << 1);
		if(a == 0)
			break;
	}

	g_cart_page = param_1;
	g_cart_off = 0;
	DAT_4156 = (char)param_1;
	g_ram[0x4156] = param_1;
	g_ram[0x42c7] = DAT_42c7;
	g_ram[0x42c8] = DAT_42c8;
	return;
}



/*
 * FUN_42c9 - cart page-table index math (guest $42C9).
 *
 * Input A = index (load_stage: $2F-$61; $1A4C: type_id+1).
 * Output: X = cart page bank count start (1..); A/Y = $4312/$4313 =
 *   (index * 8) folded into $0000..$01FF by subtracting $0200 per wrap,
 *   INX each wrap. Callers pass A/X/Y into FUN_4161 as cart seek seed.
 *
 * Pure math — no MMIO. Verified vs Gear Nexa $17 load vectors.
 */
/* returns X; A/Y left in DAT_4312 / DAT_4313 for FUN_4161 */
byte FUN_42c9(byte param_1)

{
	byte y;
	byte x;
	ushort w;

	/* TAY / INY — loop count = A+1, first DEY leaves A iterations */
	y = (byte)(param_1 + 1);
	x = 1;
	w = 0;
	for(;;) {
		y--;
		if(y == 0)
			break;
		w = (ushort)(w + 8);
		/* CMP $4312 / SBC $4313 vs $01FF: BCS keep, else SBC #$0200 / INX */
		if(w > 0x01ff) {
			w = (ushort)(w - 0x200);
			x++;
		}
	}
	DAT_4312 = (byte)w;
	DAT_4313 = (byte)(w >> 8);
	g_ram[0x4312] = DAT_4312;
	g_ram[0x4313] = DAT_4313;
	return x;
}

/*
 * Next FCB2 byte from current cart page/offset. Advances; wraps page at
 * pagesz (guest also re-JSRs $428D from $41FE on its own counters).
 */
byte goz_cart_read(void)

{
	unsigned abs_off;
	byte v;

	if(g_rom_size == 0 || g_rom_pagesz == 0) {
		DAT_fcb2 = 0xff;
		return 0xff;
	}
	abs_off = (unsigned)g_cart_page * g_rom_pagesz + g_cart_off;
	v = (abs_off < g_rom_size) ? g_rom[abs_off] : (byte)0xff;
	g_cart_off++;
	if(g_cart_off >= g_rom_pagesz) {
		g_cart_off = 0;
		g_cart_page++;
	}
	DAT_fcb2 = v;
	return v;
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
		fprintf(stderr, "goz_load_rom: cannot open %s\r\n", path);
		return 0;
	}
	n = fread(hdr, 1, GOZ_LNX_HDR, f);
	if(n != GOZ_LNX_HDR ||
		hdr[0] != 'L' || hdr[1] != 'Y' || hdr[2] != 'N' || hdr[3] != 'X') {
		fclose(f);
		fprintf(stderr, "goz_load_rom: bad LNX header in %s\r\n", path);
		return 0;
	}
	pagesz = (unsigned)hdr[4] | ((unsigned)hdr[5] << 8);
	if(pagesz == 0 || pagesz > 0x1000) {
		fclose(f);
		fprintf(stderr, "goz_load_rom: bad page size %u\r\n", pagesz);
		return 0;
	}
	memset(g_rom, 0, sizeof g_rom);
	n = fread(g_rom, 1, GOZ_ROM_MAX, f);
	fclose(f);
	if(n < pagesz) {
		fprintf(stderr, "goz_load_rom: short cart %u from %s\r\n",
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
 * goz_dock_exit_to_stage - host stand-in for guest dock $85-wait wake.
 *
 * Guest after X>=$8C: SFX #$0B, JSR $0954 (fade to black @$0968 idx0),
 * STZ $20, $13=1, $0F94 #$10 (16 black frames), then $2F/$84<-$87,
 * $62=0; caller load_stage.
 *
 * Host cannot nest FUN_0954 under SDL Present -- arm fade, let main_loop
 * FUN_0b7f + suzy_wait_blit advance $9B, hold black 16 frames, then
 * epilogue + load_stage.
 */
void goz_dock_exit_to_stage(void)

{
	/* Phase 1: wait nibble lerp to black. */
	if(s_dock_exit_fade == 1) {
		if(DAT_009b != 0)
			return;
		DAT_0020 = 0;
		g_ram[0x20] = 0;
		/* Guest $0F43: $0F94 #$10 — 16 black frames (nested FUN_0f9d).
		 * Do not STA $13 here: host main_loop would DEC it and re-enter
		 * the $052B portal/death path; guest only sets $13 under nested
		 * exit then load_stage clears ZP. */
		s_dock_exit_settle = 16;
		s_dock_exit_fade = 2;
		return;
	}

	/* Phase 2: black hold (objects still tick like nested FUN_0f9d). */
	if(s_dock_exit_fade == 2) {
		if(s_dock_exit_settle != 0) {
			s_dock_exit_settle = (byte)(s_dock_exit_settle - 1);
			return;
		}
		s_dock_exit_fade = 0;

		DAT_002f = DAT_0087;
		DAT_0084 = (char)DAT_0087;
		DAT_001b = 0;
		DAT_0062 = 0;
		DAT_0085 = 0;
		DAT_001c = 0;
		DAT_000e = 0;
		g_ram[0x2f] = DAT_002f;
		g_ram[0x84] = (byte)DAT_0084;
		g_ram[0x62] = 0;
		g_ram[0x85] = 0;
		g_ram[0x1c] = 0;
		g_ram[0x0e] = 0;

		load_stage();
		(void)goz_verify_load_stage_fill();
		return;
	}

	if(DAT_0062 == 0)
		return;
	/* Guest $0F30 / $74A2: exit only when $85 (Xlo>=$8C). $1C alone is the
	 * land auto-fly steer flag (FUN_2dc1 forces Left) and must not exit. */
	if(DAT_0085 == 0)
		return;

	/* Guest $0F37..$0F3C: SFX then start fade (do not nest FUN_0954). */
	FUN_1cad(0x0b);
	DAT_0007 = 0;
	DAT_0020 = 1;
	g_ram[0x07] = 0;
	g_ram[0x20] = 1;
	FUN_0968(0);
	s_dock_exit_fade = 1;
	s_dock_exit_settle = 0;
	/*
	 * Eat $85 so we do not re-arm every frame. Keep $1C -- guest leaves
	 * it set so FUN_2dc1 forces Left/+X and the ship coasts off-screen
	 * during the visible fade (no max-X clamp in dock). Do NOT snap
	 * back to bay hover (old host "polish" contradicted retail).
	 */
	DAT_0085 = 0;
	g_ram[0x85] = 0;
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

	heap_end = (ushort)CONCAT11(DAT_004f, DAT_004e);

	if(DAT_002f != 0x04)
		return 0;

	for(i = 0; i < sizeof base_script_head; i++) {
		if(g_ram[(ushort)(0x74af + i)] != base_script_head[i]) {
			fail = 1;
			break;
		}
	}
	if(heap_end != 0x7bbc)
		fail = 1;
	for(i = 0; i < sizeof base_types / sizeof base_types[0]; i++) {
		slot = (ushort)(0x4314 + ((ushort)base_types[i].type << 1));
		{
			ushort got = (ushort)(g_ram[slot] | ((ushort)g_ram[(ushort)(slot + 1)] << 8));
			if(got != base_types[i].addr)
				fail = 1;
		}
	}
	return fail;
}

/*
 * Phase 0: dump-backed guest RAM helpers.
 * C DAT_00xx globals are still separate from g_ram[]; sync around frames.
 */

static byte goz_rd16_lo(ushort a) { return g_ram[a]; }
static byte goz_rd16_hi(ushort a) { return g_ram[(ushort)(a + 1)]; }

/*
 * goz_load_dump - load 64KB RAM image. Returns 1 on success, 0 on failure.
 */
int goz_load_dump(const char *path)
{
	FILE *f;
	size_t n;

	f = fopen(path, "rb");
	if(!f) {
		fprintf(stderr, "goz_load_dump: cannot open %s\r\n", path);
		return 0;
	}
	memset(g_ram, 0, sizeof g_ram);
	n = fread(g_ram, 1, sizeof g_ram, f);
	fclose(f);
	if(n < 0x1000) {
		fprintf(stderr, "goz_load_dump: short read %u from %s\r\n",
			(unsigned)n, path);
		return 0;
	}
	goz_sync_from_ram();
	/* Seed host MikeyCh from dump $FD20..$FD3F (g_ram already filled). */
	goz_aud_load_channels_from_ram();
	/* Mid-run dump: gameplay frames, not title/menu attract. */
	s_attract_phase = GOZ_ATTRACT_OFF;
	s_attract_timer = 0;
	return 1;
}

void goz_sync_from_ram(void)
{
	/* ZP bytes used by the frame tick / object walk */
	DAT_0008 = g_ram[0x08];
	DAT_000a = g_ram[0x0a];
	DAT_000b = (char)g_ram[0x0b];
	DAT_000e = (char)g_ram[0x0e];
	DAT_0010 = g_ram[0x10];
	DAT_0011 = g_ram[0x11];
	DAT_0012 = g_ram[0x12];
	DAT_0013 = g_ram[0x13];
	DAT_0014 = g_ram[0x14];
	DAT_0015 = (char)g_ram[0x15];
	DAT_0016 = g_ram[0x16];
	DAT_0017 = (char)g_ram[0x17];
	DAT_0019 = g_ram[0x19];
	DAT_001a = (char)g_ram[0x1a];
	DAT_001b = g_ram[0x1b];
	DAT_001c = (char)g_ram[0x1c];
	DAT_001d = g_ram[0x1d];
	DAT_001e = (char)g_ram[0x1e];
	DAT_001f = (char)g_ram[0x1f];
	DAT_0023 = g_ram[0x23];
	DAT_002f = g_ram[0x2f];
	DAT_0028 = g_ram[0x28];
	DAT_0036 = g_ram[0x36];
	DAT_0043 = (char)g_ram[0x43];
	DAT_00a3 = g_ram[0xa3];
	DAT_005a = (char)g_ram[0x5a];
	DAT_0061 = (char)g_ram[0x61];
	DAT_0062 = (char)g_ram[0x62];
	DAT_0063 = g_ram[0x63];
	DAT_0064 = (char)g_ram[0x64];
	DAT_0065 = (char)g_ram[0x65];
	DAT_0067 = (char)g_ram[0x67];
	DAT_0068 = g_ram[0x68];
	DAT_0082 = (char)g_ram[0x82];
	DAT_0083 = (char)g_ram[0x83];
	DAT_0084 = (char)g_ram[0x84];
	DAT_0085 = (char)g_ram[0x85];
	DAT_0087 = g_ram[0x87];
	DAT_0088 = (char)g_ram[0x88];
	DAT_0089 = g_ram[0x89];
	DAT_008a = g_ram[0x8a];
	DAT_008b = g_ram[0x8b];
	DAT_008c = g_ram[0x8c];
	DAT_009a = (char)g_ram[0x9a];
	DAT_009b = (char)g_ram[0x9b];
	DAT_009c = g_ram[0x9c];
	DAT_00e5 = (char)g_ram[0xe5];
	/* Do NOT sync $92: cart_script_vm owns g_ram[$8E+ch]; pushing a stale
	 * DAT_0092 each frame re-arms the channel and re-runs FD/FF (level skip). */
	DAT_0006 = g_ram[0x06];
	DAT_0007 = g_ram[0x07];
	DAT_00ad = g_ram[0xad];
	DAT_00ae = g_ram[0xae];
	DAT_00be = g_ram[0xbe];
	DAT_0093 = g_ram[0x93];
	DAT_00b1 = g_ram[0xb1];
	DAT_00b2 = g_ram[0xb2];
	DAT_00b3 = g_ram[0xb3];
	DAT_00b4 = g_ram[0xb4];
	DAT_00bd = g_ram[0xbd];
	DAT_00c8 = g_ram[0xc8];
	DAT_00c9 = (char)g_ram[0xc9];
	DAT_00f6 = g_ram[0xf6];
	DAT_00f7 = (char)g_ram[0xf7];
	DAT_fc92 = g_ram[0xfc92];
	DAT_fcb0 = g_ram[0xfcb0];
	DAT_fcb1 = g_ram[0xfcb1];

	DAT_004e = g_ram[0x4e];
	DAT_004f = g_ram[0x4f];
	DAT_0050 = g_ram[0x50];
	DAT_0051 = g_ram[0x51];

	DAT_0030 = (ushort)(goz_rd16_lo(0x30) | (goz_rd16_hi(0x30) << 8));
	DAT_0037 = (ushort)(goz_rd16_lo(0x37) | (goz_rd16_hi(0x37) << 8));
	DAT_003f = g_ram[0x3f];
	DAT_0040 = g_ram[0x40];
	DAT_0044 = (ushort)(goz_rd16_lo(0x44) | (goz_rd16_hi(0x44) << 8));
	DAT_003d = (ushort)(goz_rd16_lo(0x3d) | (goz_rd16_hi(0x3d) << 8));
	DAT_0041 = (ushort)(goz_rd16_lo(0x41) | (goz_rd16_hi(0x41) << 8));
	DAT_0052 = (ushort)(goz_rd16_lo(0x52) | (goz_rd16_hi(0x52) << 8));
	DAT_0054 = (ushort)(goz_rd16_lo(0x54) | (goz_rd16_hi(0x54) << 8));
	DAT_0056 = (ushort)(goz_rd16_lo(0x56) | (goz_rd16_hi(0x56) << 8));
	DAT_0058 = (ushort)(goz_rd16_lo(0x58) | (goz_rd16_hi(0x58) << 8));
	DAT_0021 = (char)g_ram[0x21];
	DAT_0022 = (char)g_ram[0x22];
	DAT_006b = g_ram[0x6b];

	_DAT_00f6 = GUEST_PTR(CONCAT11(DAT_00f7, DAT_00f6));
	/* Guest $3F/$40 is the player — never alias to $F6 (last child). */
	_DAT_003f = GUEST_PTR(CONCAT11((byte)DAT_0040, DAT_003f));
	DAT_004c = g_ram[0x4c];
	DAT_004d = (char)g_ram[0x4d];
	_DAT_004c = GUEST_PTR(CONCAT11(DAT_004d, DAT_004c));
}

void goz_sync_to_ram(void)
{
	g_ram[0x08] = DAT_0008;
	g_ram[0x0a] = DAT_000a;
	g_ram[0x0b] = (byte)DAT_000b;
	g_ram[0x0e] = (byte)DAT_000e;
	g_ram[0x10] = DAT_0010;
	g_ram[0x11] = DAT_0011;
	g_ram[0x12] = DAT_0012;
	g_ram[0x13] = DAT_0013;
	g_ram[0x14] = DAT_0014;
	g_ram[0x15] = (byte)DAT_0015;
	g_ram[0x16] = DAT_0016;
	g_ram[0x17] = (byte)DAT_0017;
	g_ram[0x19] = DAT_0019;
	g_ram[0x1a] = (byte)DAT_001a;
	g_ram[0x1b] = (byte)DAT_001b;
	g_ram[0x1c] = (byte)DAT_001c;
	g_ram[0x1d] = (byte)DAT_001d;
	g_ram[0x1e] = (byte)DAT_001e;
	g_ram[0x1f] = (byte)DAT_001f;
	g_ram[0x23] = DAT_0023;
	g_ram[0x28] = DAT_0028;
	g_ram[0x2f] = DAT_002f;
	g_ram[0x36] = DAT_0036;
	g_ram[0x43] = (byte)DAT_0043;
	g_ram[0x5a] = (byte)DAT_005a;
	g_ram[0x61] = (byte)DAT_0061;
	g_ram[0x62] = (byte)DAT_0062;
	g_ram[0x63] = DAT_0063;
	g_ram[0x64] = (byte)DAT_0064;
	g_ram[0x65] = (byte)DAT_0065;
	g_ram[0x67] = (byte)DAT_0067;
	g_ram[0x68] = DAT_0068;
	g_ram[0x82] = (byte)DAT_0082;
	g_ram[0x83] = (byte)DAT_0083;
	g_ram[0x84] = (byte)DAT_0084;
	g_ram[0x85] = (byte)DAT_0085;
	g_ram[0x87] = DAT_0087;
	g_ram[0x88] = (byte)DAT_0088;
	g_ram[0x89] = (byte)DAT_0089;
	g_ram[0x8a] = (byte)DAT_008a;
	g_ram[0x8b] = (byte)DAT_008b;
	g_ram[0x8c] = (byte)DAT_008c;
	g_ram[0x9a] = (byte)DAT_009a;
	g_ram[0x9b] = (byte)DAT_009b;
	g_ram[0x9c] = (byte)DAT_009c;
	g_ram[0xe5] = (byte)DAT_00e5;
	g_ram[0x06] = (byte)DAT_0006;
	g_ram[0x07] = (byte)DAT_0007;
	g_ram[0xa3] = DAT_00a3;
	g_ram[0xad] = DAT_00ad;
	g_ram[0xae] = (byte)DAT_00ae;
	g_ram[0xbe] = DAT_00be;
	g_ram[0x93] = (byte)DAT_0093;
	g_ram[0xb1] = DAT_00b1;
	g_ram[0xb2] = DAT_00b2;
	g_ram[0xb3] = (byte)DAT_00b3;
	g_ram[0xb4] = (byte)DAT_00b4;
	g_ram[0xbd] = DAT_00bd;
	g_ram[0xc8] = DAT_00c8;
	g_ram[0xc9] = (byte)DAT_00c9;
	g_ram[0xf6] = DAT_00f6;
	g_ram[0xf7] = (byte)DAT_00f7;
	g_ram[0x4e] = DAT_004e;
	g_ram[0x4f] = DAT_004f;
	g_ram[0x50] = DAT_0050;
	g_ram[0x51] = DAT_0051;
	g_ram[0xfc92] = DAT_fc92;
	g_ram[0xfcb0] = DAT_fcb0;
	g_ram[0xfcb1] = DAT_fcb1;

	g_ram[0x3d] = (byte)DAT_003d;
	g_ram[0x3e] = (byte)(DAT_003d >> 8);
	g_ram[0x30] = (byte)DAT_0030;
	g_ram[0x31] = (byte)(DAT_0030 >> 8);
	g_ram[0x37] = (byte)DAT_0037;
	g_ram[0x38] = (byte)(DAT_0037 >> 8);
	g_ram[0x3f] = (byte)DAT_003f;
	g_ram[0x40] = (byte)DAT_0040;
	g_ram[0x44] = (byte)DAT_0044;
	g_ram[0x45] = (byte)(DAT_0044 >> 8);
	g_ram[0x41] = (byte)DAT_0041;
	g_ram[0x42] = (byte)(DAT_0041 >> 8);
	g_ram[0x52] = (byte)DAT_0052;
	g_ram[0x53] = (byte)(DAT_0052 >> 8);
	g_ram[0x54] = (byte)DAT_0054;
	g_ram[0x55] = (byte)(DAT_0054 >> 8);
	g_ram[0x56] = (byte)DAT_0056;
	g_ram[0x57] = (byte)(DAT_0056 >> 8);
	g_ram[0x58] = (byte)DAT_0058;
	g_ram[0x59] = (byte)(DAT_0058 >> 8);
	g_ram[0x21] = (byte)DAT_0021;
	g_ram[0x22] = (byte)DAT_0022;
	g_ram[0x6b] = DAT_006b;
	g_ram[0x4c] = DAT_004c;
	g_ram[0x4d] = (byte)DAT_004d;
}

ushort goz_find_player(void)
{
	ushort b;
	int i;

	for(i = 0; i < 256; i++) {
		b = (ushort)(GOZ_POOL_BASE + i * GOZ_OBJ_SIZE);
		if(b + GOZ_OBJ_SIZE > GOZ_POOL_END)
			break;
		if(g_ram[(ushort)(b + 4)] == 0xff)
			continue;
		if(g_ram[(ushort)(b + 2)] == 0x01)
			return b;
	}
	return 0;
}

