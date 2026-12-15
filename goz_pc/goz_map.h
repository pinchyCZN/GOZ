/*
 * OURS. The state map (port_plan D2/D3): each piece of game state, its
 * guest bytes, and the field of g_game that owns it. One list per
 * subsystem makes the struct and the map table, so they cannot drift.
 *   N(field, type, addr)          one value
 *   A(field, type, addr, count)   an array
 * OWNED_STORAGE is owned state kept outside g_game; IMAGE_REGIONS is
 * named state that still lives in g_ram. Words are little-endian, as in
 * the guest. game_pack writes the owned state into a guest image (dumps,
 * the agent, goz_sync); game_unpack reads one back.
 */
#ifndef GOZ_MAP_H
#define GOZ_MAP_H

#include "goz_types.h"
#include "goz_actor.h"

#define SESSION_FIELDS(N, A) \
	N(stage,           u8,  0x002f)    /* stage id; $00 dock, $04 BASE */ \
	N(object_song,     u8,  0x000d)    /* an object's song plays (goz_music_arm) */ \
	N(pause_pad,       u8,  0x0069)    /* FUN_06ff's last pad, for its new presses */ \
	N(spare,           u8,  0x00b9)    /* $FF from load_stage ($07D4); nothing reads it */ \
	N(preroll,         s8,  0x0099)    /* the stage header's pre-roll ticks (FUN_0906) */ \
	N(music_off,       u8,  0x00de)    /* nonzero: no music; Opt2 alone toggles bit 7 */ \
	N(opt_pad,         u8,  0x00e1)    /* FUN_0715's last $FCB1, for its new presses */ \
	N(paused,          u8,  0x00f5)    /* 1 while paused */ \
	N(song_off,        u8,  0x00d0)    /* goz_music_arm's song, from $3286's caller */ \
	N(song_fd18,       u8,  0x00d1)    /* and its $FD18 value */ \
	N(boss_dead,       u8,  0x000c)    /* ZETA's t$8E died: its platforms free themselves */ \
	N(portal_seen,     u8,  0x000f)    /* a portal sign ran: t$92 drifts left, stops hunting */ \
	N(restarted,       u8,  0x008c)    /* 1 at game start and after a lost life; nothing reads it */ \
	N(saved_stage,     s8,  0x0084)    /* restored to $2F on a life-loss reload */ \
	N(next_stage,      u8,  0x0087)    /* stage the dock flies out to */ \
	N(lives,           s8,  0x0082)    /* init 4; DEC @$0560; dock LDX @$801F -> glyph */ \
	A(score,           u8,  0x0032, 4) /* BCD, $32 lowest */ \
	N(score_lock,      u8,  0x006f)    /* bit 7 blocks the score adds */ \
	N(kill_points,     u8,  0x00bb)    /* pending score (FUN_1FC9) */ \
	N(damage,          s8,  0x0067)    /* damage stage 0/1/2; INC @$22CD on hit */ \
	N(dock_crashed,    s8,  0x0088)    /* zap t$47 or a landing off the pad; FUN_0de7 DEC lives */ \
	N(exit_armed,      s8,  0x001b)    /* $13 ends in the dock unless $AD bit 5 */ \
	N(coda_timer,      s8,  0x0010)    /* countdown to the life-loss coda $0551 */ \
	N(xfer_timer,      s8,  0x0013)    /* stage-transition countdown */ \
	A(idle_timer,      u8,  0x002a, 3) /* idle power-off (VBL IRQ $40E8) */ \
	N(pickups_off,     u8,  0x001d)    /* nonzero: weapon pickups free themselves (boss, ending, dock) */ \
	N(difficulty,      u8,  0x0063)    /* 0 easy (A), 1 hard (B) @$0C92; docs/functions/frame.txt 6 */ \
	N(scripted,        s8,  0x009a)    /* FUN_0906 running frames itself: SFX muted, FUN_2349 misses */ \
	N(dock_flags,      u8,  0x00ad)    /* the touched portal's +$22: DOCK_* bits */ \
	N(warn_pending,    u8,  0x00af)    /* 1 from a new game until the t$7D warning; a password clears it */ \
	N(warn_arm,        u8,  0x00b0)    /* $AF copied at a dock entry; t$7D frees itself while 0 */ \
	N(bombs_off,       s8,  0x00e5)    /* nonzero: t$05 bombs free themselves (INC @$0DC2) */

/* session.dock_flags bits, read by the dock (docs/functions/dock.txt 5). */
#define DOCK_NO_ZAP 0x80
#define DOCK_NO_PAD 0x40
#define DOCK_SKIP   0x20

#define SHIP_FIELDS(N, A) \
	N(tilt_phase,      u8,  0x0023)    /* tilt accel phase (+=2, wrap >=$1E) */ \
	N(tilt_row,        u8,  0x00b1)    /* tilt row 0/1/2 from FSM $2DC1 */ \
	N(tilt_row_prev,   u8,  0x00b2)    /* copy of $B1 */ \
	N(step_count,      u8,  0x00cc)    /* apply_joy_step loop count ($23>>2) */ \
	N(joy_dir,         u8,  0x00cd)    /* joy direction 0..7 from $2FE4 */ \
	N(knock_x,         s8,  0x001e)    /* knock impulse X; apply @$2E15 */ \
	N(knock_y,         s8,  0x001f)    /* knock impulse Y; apply @$2E1C */ \
	N(fire_armed,      u8,  0x0011)    /* STZ @$2E3F; set @$21C6 */ \
	N(fire_cooldown,   u8,  0x0012)    /* ROF, 8->0 @$21AA */ \
	N(buttons,         u8,  0x0068)    /* (FCB0^$FF)&3: 3 none 2 A 1 B 0 A+B */ \
	N(shield_energy,   u8,  0x00ae)    /* init $F0; A alone -$14/-1 a frame; +2 else */ \
	N(shield_on,       u8,  0x00be)    /* 1 while A alone sustains */ \
	N(shield_pulse,    u8,  0x0093)    /* set $10 on recharge */ \
	A(hit_box,         u8,  0x0368, 4) /* the player's $E8..$EB, copied @$2F2B */ \
	N(hit_box_off,     u8,  0x036c)    /* its $EC; nonzero: FUN_2349 misses */ \
	N(laser_next,      u16, 0x0021)    /* nearest actor in the beam; FUN_2203 moves it to $E6 */ \
	N(laser_x,         u8,  0x006b)    /* the beam's end: that actor's left edge; 200 none */ \
	N(start_y,         u8,  0x0098)    /* the stage header's ship Y - $9D; 0 keeps $9D */ \
	N(laser_target,    u16, 0x00e6)    /* this tick's laser target, from laser_next; $0101 none */ \
	N(pad_prev,        u8,  0x00b3)    /* last tick's pad, inverted ($2E3B) */ \
	N(pad_new,         u8,  0x00b4)    /* this tick's new presses, as 0 bits */ \
	A(weapons,         u8,  0x0070, 4) /* owned: t$0C twin eye, t$0D sonic, t$0E vertical, t$0F hunter */

#define CAMERA_FIELDS(N, A) \
	N(frame,           u8,  0x0008)    /* frame counter */ \
	N(phase3,          s8,  0x005a)    /* 2, 1, 0, a step a tick ($0517) */ \
	N(tile_wait,       u8,  0x0043)    /* ticks to the next tile pair; $50 each */ \
	N(y,               u16, 0x00c8)    /* scroll camera word */ \
	N(y_prev,          u16, 0x00ca)    /* $C8 before the follow ($2E69) */ \
	N(scroll_gate,     u8,  0x000a) \
	N(docked,          s8,  0x0062)    /* nonzero: dock clamps @$747C */ \
	N(script_ptr,      u16, 0x0030)    /* stage script stream */ \
	N(crawl_phase,     u8,  0x0382)    /* INC @$190E; bit 0 halves the crawl @$1750 */

#define DOCK_FIELDS(N, A) \
	N(auto_park,       u8,  0x0014)    /* t$4A; skips joy->tilt in $2DC1 */ \
	N(land_arm,        s8,  0x0015)    /* land cutscene (t$4A arrive) */ \
	N(elev_dy,         u8,  0x0016)    /* elevator Y delta (t$46) */ \
	N(elev_timer,      s8,  0x0017)    /* elevator timer (t$46) */ \
	N(pilot_dx,        u8,  0x0019)    /* pilot X delta (t$48) */ \
	N(pilot_timer,     s8,  0x001a)    /* pilot timer (t$48) */ \
	N(auto_fly,        s8,  0x001c)    /* nonzero: the ship flies itself right; set @$74AA at X>=$8C */ \
	N(blink,           s8,  0x0083)    /* !=0 skips bind when ($08&8)==0 */ \
	N(y_max,           u8,  0x0089)    /* FUN_0d6c $E6 / FUN_0d79 $C0 */ \
	N(y_min,           u8,  0x008a)    /* FUN_0d6c $D4 / FUN_0d79 $75 */ \
	N(x_min,           u8,  0x008b)    /* screen-left wall; $39 / $1C */ \
	N(bonus_countup,   u8,  0x00df)    /* bonus-life count-up; the lives digit shows $82-1 while set */ \
	N(gate_passed,     s8,  0x0085)    /* the ship crossed X>=$8C @$74AA; the dock fades out */

#define ACTOR_SYS_FIELDS(N, A) \
	N(free_slots,      u8,  0x0036)    /* free slots (init $C8); free: +4=$FF */ \
	N(brain_ran,       u8,  0x00bd)    /* the BRAIN's AI ran this tick; the walk clears it */ \
	N(pool_scan,       u16, 0x0037)    /* allocator scan, stride $27 */ \
	N(cur,             ActorRef, 0x003d) /* actor whose AI runs */ \
	N(player,          ActorRef, 0x003f) /* the player actor */ \
	N(shield_part,     ActorRef, 0x0056) /* t$04 shield part */ \
	N(exhaust_part,    ActorRef, 0x0058) /* t$03 rear hit part */ \
	N(work,            ActorRef, 0x00f6) /* working pointer: new actor, link, table */ \
	N(hit_count,       s8,  0x0061)    /* hit list entries */ \
	N(cull_skip,       s8,  0x0065) \
	N(redispatch,      s8,  0x00ba)    /* AI asks to run again */ \
	N(ai_vector,       u16, 0x002d)    /* AI entry of the type */ \
	N(type_rec,        s16, 0x004a)    /* type record */ \
	N(type_slot,       u16, 0x004c)    /* type table entry */ \
	N(link,            u16, 0x3688)    /* next or back word from $366B/$368A */ \
	N(nose_part,       ActorRef, 0x0052) /* t$02 laser nose part */ \
	N(tip_part,        ActorRef, 0x0054) /* t$06 laser impact tip */

#define HUD_FIELDS(N, A) \
	N(anim_busy,       s8,  0x009b)    /* $1F on $300 template load @$0968 */ \
	N(digits_on,       s8,  0x00dc)    /* FUN_1265: a digit drawn, so zeros stop being blank */

#define PALETTE_FIELDS(N, A) \
	N(stage,           u8,  0x0006)    /* the stage's template, from its header */ \
	N(fade,            u8,  0x0007)    /* the last $F1 byte; bit 7: fade every 8th frame */ \
	N(dirty,           u8,  0x009c)    /* $0320 changed: the flip pushes it to $FDA0 */ \
	N(blackout,        u8,  0x0020)    /* FUN_0954's fade to black runs */ \
	N(no_flash,        u8,  0x0018)    /* a t$56 crystal stops goz_0bed's flashes */

#define VIDEO_FIELDS(N, A) \
	N(sprsys,          u8,  0x36a8)    /* shadow of SPRSYS $FC92 */ \
	N(dispctl,         u8,  0x36a9)    /* shadow of DISPCTL $FD92 */ \
	N(draw_base,       u16, 0x36ac)    /* buffer Suzy draws into */ \
	N(shown_base,      u16, 0x36ae)    /* the buffer before it */ \
	A(buf_lo,          u8,  0x36b0, 2) /* the two buffers, low bytes */ \
	A(buf_hi,          u8,  0x36b2, 2) /* and high bytes */ \
	N(flip,            u8,  0x36b4)    /* bit 7 buffer index; bit 5 frame done */

#define CART_FIELDS(N, A) \
	N(iodat,           u8,  0x36aa)    /* shadow of IODAT $FD8B */ \
	N(iodir,           u8,  0x36ab)    /* shadow of IODIR $FD8A */ \
	N(seek,            u16, 0x4154)    /* bytes into the page */ \
	N(page,            u8,  0x4156) \
	N(count,           u16, 0x4157)    /* ones' complement of bytes to read */ \
	N(page_left,       u16, 0x428b)    /* counts up to the page's end */ \
	N(pin_hi,          u8,  0x42c7)    /* IODAT with the data bit set ($428D) */ \
	N(pin_lo,          u8,  0x42c8)    /* and clear */ \
	N(index,           u16, 0x4312)    /* $42C9's offset into the page table */ \
	N(dst,             u16, 0x0000)    /* FUN_41fe's store pointer, left at the end; palette copies borrow it */ \
	N(fill,            u16, 0x004e)    /* where the next load goes in the stage pack */ \
	N(heap,            u16, 0x0050)    /* the heap's start, past the common types; load_stage refills from it */ \
	N(load_type,       u8,  0x00e2)    /* the type FUN_1a58 loads */

#define IRQ_FIELDS(N, A) \
	A(vector,          u16, 0x0372, 8) /* JMP ($0372,X) @$40CA; init $0612 */ \
	N(chain,           u16, 0x4151)    /* JMP operand @$4150: the VBL handler $40CE displaced */

#define SCRIPT_FIELDS(N, A) \
	N(in_list,         u8,  0x000b)    /* $FC: next spawn goes after the $10..$1D run */ \
	N(ended,           u8,  0x000e)    /* $FF on lane 4: the stage script is over */ \
	A(active,          u8,  0x0024, 4) /* lanes 0..3 running ($F4..$F7 start one) */ \
	N(queue_at,        u8,  0x0028)    /* next $0340 entry FUN_1935 spawns */ \
	N(poke_target,     u16, 0x0044)    /* actor the last spawn made; $FB writes into it */ \
	N(lane,            s8,  0x0064)    /* lane running: 4 the stage script, 0..3 page $0200 */ \
	N(cull_left,       u8,  0x008d)    /* $FE: FUN_191c calls left */ \
	A(wait,            u8,  0x008e, 5) /* ticks until each lane runs again */ \
	A(read,            u8,  0x0094, 4) /* each lane's index into page $0200 */ \
	N(queue_side,      u8,  0x00a3)    /* FUN_1935 placement table half: 0 or 4 */ \
	N(copy_left,       u8,  0x00a4)    /* $F3: bytes left to copy into page $0200 */

#define PASSWORD_FIELDS(N, A) \
	N(opened,          u8,  0x0029)    /* INC @$1064; nonzero: the letter under the cursor blinks */ \
	A(shown,           u8,  0x0074, 4) /* the code on screen, letter indexes; [0] is rightmost */ \
	A(trial,           u8,  0x0078, 4) /* FUN_103c's unpacked code */ \
	A(saved,           u8,  0x007c, 4) /* the code accepted or reached; $0B blank */ \
	N(stage,           u8,  0x0080)    /* set with $2F @$0781, @$1129; no routine reads it */ \
	N(pad_last,        u8,  0x0081)    /* FUN_1156's last pad, for its new presses */ \
	N(cursor,          s8,  0x0086)    /* the letter being edited, 0..3 */ \
	N(repeat,          u8,  0x005d)    /* ticks to the next step while up/down is held */

#define PATH_FIELDS(N, A) \
	N(base,            u16, 0x005b)    /* the script: $25FF, or the type record + A */ \
	N(pc,              u8,  0x006c)    /* index of the next byte; +$1A between ticks */ \
	N(op,              u8,  0x006d)    /* the opcode being run */ \
	N(event,           u8,  0x006e)    /* a goto with condition $1E sets it, for the AI; 0 each run */ \
	N(pick,            u8,  0x00b7)    /* FUN_262b's X: 2 takes every conditional goto, other nonzero none */

#define AIM_FIELDS(N, A) \
	N(y_side,          u8,  0x00c0)    /* $24A8: 3 when the aim is below, else 0 */ \
	N(x_side,          u8,  0x00c1)    /* 5 when the aim is left, else 0 */ \
	N(dx,              u8,  0x00c2)    /* |aim X - $F1|, low byte */ \
	N(dy,              u8,  0x00c3)    /* |$F3 - aim Y|, low byte */ \
	N(dir,             u8,  0x00c4)    /* the heading, 0-15: $24A8 from $2512, $256B from $259D */ \
	N(spring_dx,       u8,  0x00c5)    /* $28F5's offset from the target */ \
	N(spring_dy,       u8,  0x00c6)

#define MUSIC_FIELDS(N, A) \
	N(ptr,             u16, 0x00f8)    /* a sound stream ($36E4) or a pattern ($3C39) */ \
	N(periods,         u16, 0x00fa)    /* the voice's period table ($3C4F) */ \
	N(envelopes,       u16, 0x00fc)    /* its envelope table ($3C59) */ \
	N(tab,             u16, 0x00fe)    /* the song's table, its descriptor + 9 ($3A71) */

#define BOX_FIELDS(N, A) \
	N(actor,           u16, 0x0041)    /* FUN_11a3's actor */ \
	N(hit_type,        u8,  0x006a)    /* FUN_1fff's hit: 0 none, 2 the laser, else the shot's type */ \
	N(kill_alt,        u8,  0x00bc)    /* FUN_1fc1's kill: FUN_3031, not FUN_3058 */ \
	N(hit_kind,        u8,  0x0066)    /* FUN_1fff: the hit t$05's +$24 */ \
	N(top,             u8,  0x00e8)    /* its box, screen space */ \
	N(right,           u8,  0x00e9) \
	N(bottom,          u8,  0x00ea) \
	N(left,            u8,  0x00eb) \
	N(off,             u8,  0x00ec)    /* nonzero: off screen, the box is partial */ \
	N(edge,            u16, 0x00da)    /* FUN_11a3's last edge tested against the screen */ \
	N(mid_x,           u16, 0x00f1)    /* $1B78: the box's centre X, high byte 0 */ \
	N(mid_y,           u16, 0x00f3)    /* and centre Y + $9D */

#define SCRATCH_FIELDS(N, A) \
	A(tmp,             u8,  0x0046, 2) /* the temp word of every routine; $05E2 parks the VBL count */ \
	N(page,            u8,  0x005e)    /* t$5A's board page, the high byte of its ($5D) */ \
	N(add_sign,        u8,  0x00a5)    /* FUN_1aba: the delta's high byte */ \
	N(add_frac,        u8,  0x00a6)    /* FUN_1aba: the fraction's offset */ \
	N(add_vel,         u8,  0x00a7)    /* FUN_1aba: the velocity's offset */ \
	N(sign,            s8,  0x00a8)    /* FUN_1afe..1b1d: a delta's high byte; FUN_1aba its old nibble */ \
	N(pen,             u8,  0x00a9)    /* FUN_1c6f's nibble, in place */ \
	N(pen_first,       u8,  0x00aa)    /* FUN_1c37/1c55's pen range */ \
	N(pen_last,        u8,  0x00ab) \
	N(pen_saved,       u8,  0x00ac)    /* the pen the rotation carries round */ \
	N(ptr,             u16, 0x0039)    /* a neighbour actor, a digit glyph, a face table */ \
	N(ptr2,            u16, 0x003b)    /* FUN_362a: the freed actor's next */ \
	N(find_type,       u8,  0x00bf)    /* the type FUN_23b6 walks to */ \
	N(shot_kind,       u8,  0x00c7)    /* FUN_2f48's A: the new t$05's +$24 */ \
	N(seg_x,           u16, 0x009d)    /* the t$41 whip's last segment X */ \
	N(seg_y,           u16, 0x009f)    /* and Y */ \
	N(size,            u16, 0x00b5)    /* t$87's size word, $32D4's multiplicand */ \
	N(seg,             u8,  0x00b8)    /* t$2F's segment counter */ \
	N(jitter_mask,     u8,  0x00ce)    /* $30DD's A: $310E draws (rng & mask) - half */ \
	N(jitter_half,     u8,  0x00cf)    /* (mask + 1) >> 1 */ \
	N(cell,            u8,  0x00d2)    /* t$5A's board cell being scanned */ \
	N(born,            u8,  0x00d3)    /* t$5A: a cell was born this generation */ \
	N(bounced,         u8,  0x00d4)    /* FUN_288f's result: $FF when it bounced, else 0 */ \
	N(floor,           u16, 0x00d5)    /* FUN_288f's floor, A + $9D; one less after a bounce */ \
	N(eye_x,           u8,  0x00d7)    /* t$3B's X low byte, where its t$3C arms start */ \
	N(eye_y,           u16, 0x00d8)    /* and its Y */ \
	N(retarget,        u8,  0x00dd)    /* t$0F: it took the ship as target this tick */ \
	N(child_1f,        u8,  0x00e3)    /* goz_3182's A: the t$7B's +$1F */ \
	N(child_0f,        u8,  0x00e4)    /* goz_3182's Y: its +$0F */ \
	A(ext_base,        u8,  0x00ed, 4) /* FUN_27e2's copy of +$1B..+$1E; t$6E's $ED step */ \
	A(image,           u8,  0x0048, 2) /* FUN_2772's SPRIMAGE offset, lo first */

#define RNG_FIELDS(N, A) \
	N(index,           u8,  0x0009)    /* FUN_1fa0 */ \
	N(walk_lo,         u8,  0x005f)    /* FUN_1faf walk */ \
	N(walk_hi,         u8,  0x0060)

/* subsystem list: X(Type, member, FIELDS) */
#define GAME_SUBSYSTEMS(X) \
	X(Session,  session,   SESSION_FIELDS) \
	X(Ship,     ship,      SHIP_FIELDS) \
	X(Camera,   camera,    CAMERA_FIELDS) \
	X(Dock,     dock,      DOCK_FIELDS) \
	X(ActorSys, actor_sys, ACTOR_SYS_FIELDS) \
	X(Hud,      hud,       HUD_FIELDS) \
	X(Rng,      rng,       RNG_FIELDS) \
	X(Palette,  palette,   PALETTE_FIELDS) \
	X(Video,    video,     VIDEO_FIELDS) \
	X(Cart,     cart,      CART_FIELDS) \
	X(Irq,      irq,       IRQ_FIELDS) \
	X(Script,   script,    SCRIPT_FIELDS) \
	X(Path,     path,      PATH_FIELDS) \
	X(Aim,      aim,       AIM_FIELDS) \
	X(Music,    music,     MUSIC_FIELDS) \
	X(Password, password,  PASSWORD_FIELDS) \
	X(Box,      box,       BOX_FIELDS) \
	X(Scratch,  scratch,   SCRATCH_FIELDS)

/* Guest $63C4..$C033: the stage pack load_stage fills from the cart -
 * the common AI, then the stage heap from $74AF (script, AI, templates,
 * songs). Raw bytes until phase F types it; $C034 is a frame buffer. */
#define STAGE_BASE 0x63c4
#define STAGE_END  0xc034
typedef struct StagePack {
	u8 image[STAGE_END - STAGE_BASE];
} StagePack;
extern StagePack g_stage;

/* O(name, addr, storage, bytes) */
#define OWNED_STORAGE(O) \
	O("actor_sys.pool",          0x4450, g_actor_pool, ACTOR_MAX * GOZ_OBJ_SIZE) \
	O("actor_sys.hit_list",      HIT_BASE, &g_hit_list, sizeof(HitList)) \
	O("stage.pack",              STAGE_BASE, &g_stage,  sizeof(StagePack))

/* Guest $0729: Y of the pause sprite's SCB at $0720. $1576: next of the
 * SCB at $1573, $0720 while paused. Suzy reads SCBs from RAM. */
#define PAUSE_Y    0x0729
#define PAUSE_LINK 0x1576

/* R(name, addr, bytes) */
#define IMAGE_REGIONS(R) \
	R("hud.digit_bank",          0x0300, 0x40) \
	R("hud.pause_y",             PAUSE_Y, 2) \
	R("hud.pause_link",          PAUSE_LINK, 2) \
	R("cart.header",             0x4159, 8) \
	R("audio.sfx_voices",        0x39b4, 0xa4) \
	R("audio.music_voices",      0x3f34, 0x178)

#define MAP_N_FIELD(field, type, addr) type field;
#define MAP_A_FIELD(field, type, addr, count) type field[count];
#define MAP_STRUCT(Type, member, FIELDS) \
	typedef struct Type { FIELDS(MAP_N_FIELD, MAP_A_FIELD) } Type;
GAME_SUBSYSTEMS(MAP_STRUCT)

#define MAP_MEMBER(Type, member, FIELDS) Type member;
typedef struct Game {
	GAME_SUBSYSTEMS(MAP_MEMBER)
} Game;

typedef struct MapEntry {
	const char *name;      /* "ship.knock_x" */
	u16         addr;      /* guest address of the first byte */
	u8          width;     /* bytes per element: 1 or 2 */
	u8          is_signed;
	u16         count;     /* elements */
	u8         *host;      /* the owning storage; NULL for IMAGE_REGIONS */
} MapEntry;

extern Game g_game;
extern const MapEntry g_game_map[];
extern const int g_game_map_count;

void game_unpack(const u8 *image);
void game_pack(u8 *image);
void game_unpack_range(const u8 *image, u16 lo, u16 hi);
u8 game_peek(u16 addr);
void game_store(u16 addr, u8 v);
int goz_map_main(int argc, char **argv);

#endif /* GOZ_MAP_H */
