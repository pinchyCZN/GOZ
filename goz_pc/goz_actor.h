/* OURS. The actor pool: Actor, its storage g_actor_pool, and the
 * guest-address helpers that reach it. */
#ifndef GOZ_ACTOR_H
#define GOZ_ACTOR_H

#include "goz_types.h"

/*
 * Actor - one object-pool slot: player, parts, shots, enemies, FX,
 * pickups, scenery, HUD digits. g_actor_pool owns the slots; g_ram
 * keeps a packed copy (goz_map.h).
 *
 * Pool: GOZ_POOL_BASE ($4450), ACTOR_MAX slots of GOZ_OBJ_SIZE ($27).
 * Cursor $3D, free count $36, scan $37. Links: +3/+4 next, +$17/+$18 back.
 * Type $01: dock (stage $00) @$481F; level (stage $04) @$44C5.
 * Dock loop ~$05E9/$05EC/$05EE (not $0515 until after pool re-init).
 *
 * Suzy SCB overlay: each actor *is* a collideable SCB.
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
 * Exhaust kill (not painted - SKIP part, flame is in t$01 art):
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
#define ACTOR_MAX       200

/*
 * ActorRef - an actor link or pointer: ACTOR_NONE (the guest's null),
 * slot + 1 for a slot's first byte, else the guest address unchanged
 * (the $14F2 glyph SCBs, the list end, a free slot's $FFxx). Addresses
 * 1..ACTOR_MAX trade places with the slot starts, so every u16 round-
 * trips. Two bytes, because guest_ptr needs Actor in the guest layout.
 */
typedef u16 ActorRef;
#define ACTOR_NONE 0
ActorRef actor_ref(u16 addr);
u16 actor_ref_addr(ActorRef r);

#pragma pack(push, 1)
typedef struct Actor {
	u8  sprctl0;      /* +0  SPRCTL0 (Suzy); seen $4B/$C5/$61/$71 */
	u8  sprctl1;      /* +1  SPRCTL1; often $10; death arm |=4 */
	u8  type;         /* +2  SPRCOLL + game type: $01 player; $02-$04 parts;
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
	                     = t$6A/$6B buildings only (no floor actor). Live
	                     floor-approach $22CD = t$6A dome.
	                     t$76 mode $8C07 AI $8BD0 - VSIZ breathe ($312F) +
	                     HFLIP flicker; +$20+=+$21 triangle; +$1B=A<<1.
	                     t$6E mode $7F99 AI $7F96->$279A->$1FE9 - script
	                     @$181C->FUN_3420 (scroll VM $1784 / ret $1774);
	                     1xspawn -> 4-slot Y-column delta$11 (lethal). Pipe-top
	                     $22CD was t$6E. Not static $72 pipe.
	                     $63 stage; $11 chain $8648 */
	/* STAR L07: t$21 eyeball AI $8439; t$0C twin $6681 -> weapon on $21
	 * death ($70 latch); t$2D chain AI $75E2 (vertical path vs BASE). */
	ActorRef next;    /* +3  SCBNEXT: the next actor */
	u16 image;        /* +5  SPRIMAGE - mode/anim / sprite data ptr;
	                     player idle/L/R=$294D; Up=$2A3A; Down=$29BE */
	u16 x;            /* +7  HPOS - +X = screen-right; Left stick adds */
	u16 y;            /* +9  VPOS - +Y = screen-down; Down stick adds */
	/* CTL1=$10 -> reload_depth=1 + palette on: Suzy reads +$0B..+$16 */
	u16 hsize;        /* +$0B  SPRHSIZ; player $0100 (scale 1.0) */
	u16 vsize;        /* +$0D  SPRVSIZ; player $0100 */
	u8  pal[8];       /* +$0F..+$16 Suzy pens (nibbles); FUN_1c55/1c6f anim */
	ActorRef prev;    /* +$17 the previous actor */
	u8  priv_19[2];   /* +$19..+$1A - player unused. t$2D: +$19 phase/
	                     counter (steps/wraps); +$1A param (often <-$6C) */
	u8  ext[4];       /* +$1B..+$1E extents / half-sizes (FUN_1662); player
	                     03 0A 04 05 - unchanged on stage-up hits */
	union {           /* +$1F..+$26 per type; 00 on the player even through
	                     $67=2; +$24 written on some spawns ($2F7x <- $C7) */
		u8 raw[8];
		struct { u8 pad_1f; u16 frac_y; u16 vel_y; } bounce;
		struct { u8 claimed; } pickup;
		struct { u8 scale; } scale_latch;
		struct { u8 locked; u8 drift_left; } t01_player;
		struct { u8 beam_len; u16 frac_y; u16 vel_y; u8 stage; } t05_shot;
		struct { u8 timer; u8 kind; } t07_scale;
		struct { u8 child_type; u8 count; u8 period; u8 timer; u8 total;
			u8 flags; u8 child_val; u8 rand_base; } t08_spawner;
		struct { u8 state; u8 dest_stage; u8 park; u8 dock_flags; } t09_sign;
		struct { u8 countdown; } t0b_death;
		struct { u8 pad_1f; u16 target; u8 hovering; u8 hunt_timer; } t0f_hunter;
		struct { u8 countdown; } t22_hold;
		struct { u8 pad_1f; u8 coda; u8 coda_timer; } t27_ship_half;
		struct { u8 inert; } t29_floor;
		struct { u8 gen; u8 vel_x; u8 vel_y; u8 arm; } t2a_rock;
		struct { u8 pad_1f; u8 vel_y; u8 age; } t2b_missile;
		struct { u8 pad_1f; u8 pad_20; u8 age; } t2c_shooter;
		struct { u8 pad_1f; u8 pad_20; u8 pad_21; u8 pad_22; u8 pad_23; u8 variant;
			u8 floor_y; } t2d_hostile;
		struct { u8 hp; } t2e_bee;
		struct { u8 spawn_count; u8 path_pos; u8 path_end; u8 path_loop; u8 hp;
			u8 any_hit; } t2f_dragon;
		struct { u8 state; } t30_tail;
		struct { u8 drift_x; u8 drift_y; } t32_ship;
		struct { u8 eye_dead; u8 spawned; } t34_dish;
		struct { u8 part; u8 mouth; u8 hp; } t36_frog;
		struct { u8 dir; u8 life; } t39_shot;
		struct { u8 dir; } t3a_star;
		struct { u8 spawn_count; u8 on_path; } t3b_eye;
		struct { u8 hp; u8 anim_frame; } t3d_wasp;
		struct { u8 phase; u8 whip_phase; u8 spawn_state; u8 seg_count; u8 whip_step;
			u8 phase_offset; } t41_tentacle;
		struct { u8 pad_1f; u8 fuse; } t42_gun;
		struct { u8 bob_phase; u8 fire_timer; } t44_eye;
		struct { u8 vel_x; u8 pad_20; u8 pad_21; u8 pad_22; u8 face_y; } t45_shot;
		struct { u8 clock; } t47_electric;
		struct { u8 slot; u8 scroll_dx; } t4d_dock_hud;
		struct { u8 state; u8 vel_x; u8 reroll; u8 fire; } t4f_tank;
		struct { u8 mode; } t50_shell;
		struct { u8 state; u8 vel_x; } t51_howitzer;
		struct { u8 state; u8 phase; } t53_shroom;
		struct { u8 width; } t55_block;
		struct { u8 phase; u8 orient; u8 mature; u8 param_22; } t56_crystal;
		struct { u8 size; } t58_crystal;
		struct { u8 vel_y; u8 hp; } t59_spinner;
		struct { u8 role; u8 cell; u8 gate; u8 gens; u8 seeded; u8 seed_lo; }
			t5a_fractal;
		struct { u8 state; } t5b_brain;
		struct { u8 hp; u8 spawn_count; } t5c_station;
		struct { u8 spawn_legs; u8 death_timer; u8 fire_latch; } t5d_robot_head;
		struct { u8 vel_x; } t5f_hostile;
		struct { u8 vel_y; } t60_vmissile;
		struct { u8 stack_left; u8 flags; u8 tall_chance; } t61_plant;
		struct { u8 pad_1f; u8 state; u8 counter; u8 breathe; } t62_omelet;
		struct { u8 speed; } t63_blast;
		struct { u8 state; } t65_coil;
		struct { u8 pad_1f; u8 frame; u8 y_limit; } t66_hostile;
		struct { u8 split_dy; } t68_eyes;
		struct { u8 state; u8 phase; u8 step; } t69_jelly;
		struct { u8 scale; } t6b_scenery;
		struct { u8 scale; u8 wrecked; } t6c_break;
		struct { u8 stack_count; } t6e_column;
		struct { u8 wrecked; } t6f_break;
		struct { u8 vsize_hi; } t70_pipe;
		struct { u8 wrecked; } t71_break;
		struct { u8 pad_1f; u8 phase; u8 phase_step; } t76_flame;
		struct { u8 hp; } t77_box;
		struct { u8 countdown; } t7b_sparkle;
		struct { u8 armed; } t7d_warn;
		struct { u8 age; u8 vel_x; u8 vel_y; u8 grow; } t7e_firework;
		struct { u8 scale; u8 armed; } t7f_suit;
		struct { u8 scale; u8 fade_timer; } t80_panel;
		struct { u8 ramp; u8 coda; } t81_sun;
		struct { u8 period; u8 timer; u8 child_floor; } t82_drip_rock;
		struct { u8 pad_1f; u8 pad_20; u8 pad_21; u8 pad_22; u8 pad_23;
			u8 floor; } t83_acid;
		struct { u8 floor; u8 pad_20; u8 pad_21; u16 vel_y; } t84_fuzz;
		struct { u8 flip_chance; } t85_tent;
		struct { u8 state; u8 vel_x; u8 stun; u8 fire; } t86_truck;
		struct { u8 pad_1f; u8 pulse_dir; u8 beat_timer; } t87_near;
		struct { u8 vel_y; } t88_near;
		struct { u8 delay; u8 move_count; u8 vel_y; } t89_near;
		struct { u8 wave; u8 seeded; u8 death_timer; } t8a_near;
		struct { u8 shot_timer; u8 shot_period; u8 pod_timer; u8 pod_period;
			u8 aux_timer; u8 aux_period; u8 hp; } t8b_zeta;
		struct { u8 shot_timer; u8 shot_period; u8 path_mode; u8 hp; } t8c_zeta;
		struct { u8 phase; u8 hp; u8 death_timer; } t8e_zeta;
		struct { u8 phase; u8 vel_y; } t8f_zeta;
		struct { u8 anim_idx; u8 hp; u8 jaw; } t91_botz;
		struct { u8 head_dead; u8 pad_20; u8 pad_21; u8 grabbing; } t92_botz;
		struct { u8 pad_1f; u8 pad_20; u8 pad_21; u8 grabbing; u8 dying; } t93_botz;
		struct { u8 vel_y; u8 period; u8 timer; u8 pad_22; u8 fixed; } t94_bar;
		struct { u8 countdown; } t95_digi;
		struct { u8 stub_count; u8 hp; u8 death_timer; u8 path_mode;
			u8 chasing; } t96_final;
		struct { u8 pad_1f; u8 pad_20; u8 pad_21; u8 pad_22; u8 pad_23; u8 path_sel;
			u8 floor_y; } t97_face;
	} u;
} Actor;
#pragma pack(pop)
typedef char actor_size_check[sizeof(Actor) == GOZ_OBJ_SIZE ? 1 : -1];

extern Actor g_actor_pool[ACTOR_MAX];

/* Guest $62C8..$63C3: the hit list (docs/data.txt 1).
 * The guest's actor lo and hi arrays are one ActorRef array here, the
 * same 72 bytes, so the box arrays keep their guest offsets. */
#define HIT_BASE 0x62c8
#define HIT_MAX 0x24
typedef struct HitList {
	ActorRef actor[HIT_MAX];
	u8 top[HIT_MAX];
	u8 right[HIT_MAX];
	u8 bottom[HIT_MAX];
	u8 left[HIT_MAX];
	u8 offscreen[HIT_MAX];
} HitList;
typedef char hit_list_size_check[sizeof(HitList) == 7 * HIT_MAX ? 1 : -1];
extern HitList g_hit_list;

int actor_is_slot(u16 addr);
u16 actor_next(u16 addr);
void actor_set_next(u16 addr, u16 next);
u16 actor_prev(u16 addr);
void actor_set_prev(u16 addr, u16 prev);
int actor_is_free(u16 addr);
void actor_poke(u16 addr, u8 v);

u8 *guest_ptr(u16 addr);
u16 guest_addr(const void *p);
Actor *actor_at(u16 addr);
u16 cur_addr(void);
void set_cur_addr(u16 addr);
u16 player_addr(void);
void set_player_addr(u16 addr);
u16 shield_part_addr(void);
void set_shield_part_addr(u16 addr);
u16 nose_part_addr(void);
void set_nose_part_addr(u16 addr);
u16 tip_part_addr(void);
void set_tip_part_addr(u16 addr);
u16 exhaust_part_addr(void);
void set_exhaust_part_addr(u16 addr);
u16 hit_actor(u8 x);
void hit_set_actor(u8 x, u16 addr);
int hit_live(u8 x);
void hit_drop(u8 x);
u16 f6_addr(void);
void set_f6_addr(u16 addr);
u8 f6_lo(void);
u8 f6_hi(void);
void set_f6_lo(u8 v);
void set_f6_hi(u8 v);
u8 *f6_ptr(void);
u8 *player_ptr(void);
Actor *cur_actor(void);

#endif /* GOZ_ACTOR_H */
