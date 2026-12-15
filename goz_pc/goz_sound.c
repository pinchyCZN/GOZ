/*
 * goz_sound.c - the game's sound engine: voice claim by priority
 * ($36E4), sound effects ($1CAD, $1CC2), stream reload ($382C, $3947),
 * the music pattern VM run from Mikey timer 6 ($3B36, $3BF4) and the soft
 * voice state at $39B4-$3A57 and $3F34-$40AB, flushed to Mikey through
 * goz_aud_write (audio.c). functions/audio.txt says how it fits together.
 *
 * Not compiled on its own: goz.c #includes it after its declarations, so
 * it shares goz.c's statics and its /Gh. Each function comes after the
 * functions it calls.
 */
#include "goz_aud.h"

/*
 * FUN_36c6 - guest $36C6: silence all four voices. Priorities $39B9 and
 * arm flags $3A52 cleared, each channel's CTL ($FD25 + 8n) := 0, $39B4 := 0.
 */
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
 * FUN_36b5 - guest $36B5, sound init: timer 6's control and reload from
 * $3A56/$3A57, then it falls into FUN_36c6.
 * Divergence: the port also writes each voice's offset in Mikey's $FD20
 * block ($39B5: 0, 8, $10, $18), the values the cart image already holds.
 */
void FUN_36b5(void)
{
	(&DAT_39b5)[0] = 0x00;
	(&DAT_39b5)[1] = 0x08;
	(&DAT_39b5)[2] = 0x10;
	(&DAT_39b5)[3] = 0x18;
	DAT_fd19 = DAT_3a56 | 0x98;
	DAT_fd18 = DAT_3a57;
	FUN_36c6();
}


/*
 * FUN_371f - kill voice by priority (guest $371F).
 * Guest CMP is 8-bit ($F7==$F7). Host must take byte -- char 0xF7 is -9
 * and never matches pri $F7 (elev SFX $09), so the hum never stopped.
 */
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
 * FUN_3763 - guest $3763: $3A35 := the request's priority; returns the
 * voice playing the lowest priority, the lower slot on a tie (the
 * guest's X).
 */
u8 FUN_3763(u8 param_1)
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
	return bVar1;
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


/*
 * FUN_382c - stream segment reload / column write. Guest $382C.
 * $3A33/$3A34 bit 7 means the segment was just restarted by its loop, so
 * that loop's counter is not counted again.
 * A segment with $39FE bit 0 mutes the voice and returns before the
 * next-segment pointer and end markers are written.
 * Column pairs at X=0,8,...,$38; soft VOL @$39DA = hi at X=$18.
 * Slide in $377E also updates X=$18 (loop X<$1C includes $18).
 * End markers: TYA/ADC $F8 -> $3A4A/4E; LDA ($F8),Y -> $3A06/$3A0A
 * (asm $392D..$3946) -- next-hdr duration target for reload compare.
 */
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
	g_game.music.ptr = fp;
	y = 0;
	(&DAT_3a0e)[param_1] = RAM(fp + y);
	y = (byte)(y + 1);
	(&DAT_3a12)[param_1] = RAM(fp + y);
	y = (byte)(y + 1);
	(&DAT_39fe)[param_1] = RAM(fp + y);
	y = (byte)(y + 1);
	(&DAT_3a02)[param_1] = RAM(fp + y);
	y = (byte)(y + 1);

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
	}

	if(((&DAT_3a02)[param_1] & 0x80) != 0) {
		(&DAT_3a1a)[param_1] = (byte)fp;
		(&DAT_3a1e)[param_1] = (byte)(fp >> 8);
		(&DAT_3a16)[param_1] = RAM(fp + y);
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
	}

	if(((&DAT_3a02)[param_1] & 0x20) != 0) {
		(&DAT_3a26)[param_1] = (byte)fp;
		(&DAT_3a2a)[param_1] = (byte)(fp >> 8);
		(&DAT_3a22)[param_1] = RAM(fp + y);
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
			(&DAT_39be)[xcol] = RAM(fp + y);
			y = (byte)(y + 1);
			(&DAT_39c2)[xcol] = RAM(fp + y);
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
		return;
	}

	{
		ushort np = (ushort)(fp + y);
		(&DAT_3a4a)[param_1] = (byte)np;
		(&DAT_3a4e)[param_1] = (byte)(np >> 8);
		(&DAT_3a06)[param_1] = RAM(fp + y);
		(&DAT_3a0a)[param_1] = RAM(fp + (byte)(y + 1));
	}
}


/*
 * FUN_3947 - derive soft BAK/FB/CTL from stream columns. Guest $3947.
 * Landmine: the $39CE/$39D2 rotate into $3A3E ends with AND #$3F ($3989);
 * without it the soft FB/CTL taps drift from Gearlynx's.
 */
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


/*
 * audio_voice - claim a voice slot and start a sound stream.
 *
 * Guest: FUN_36e4 ($36e4). A/X = stream ptr ($F8/$F9), Y = priority.
 * FUN_3763 picks lowest-priority slot; if new priority wins, clear state,
 * then FUN_382c / FUN_3947 program the channel. PHP/SEI/PLP = IRQ mask.
 * A lower priority than the slot's is refused (carry set), and the slot
 * is still returned: the music tick stores it ($3F38,X).
 * Guest does not flush here -- only STA $3A52 #$80; $377E flush arms Mikey.
 */
byte audio_voice(u8 param_1, byte param_2, u8 param_3)

{
	byte slot;
	byte bVar2;
	ushort addr;
	byte old_pri;

	addr = CONCAT11(param_2, param_1);
	g_game.music.ptr = (u16)(addr);
	slot = FUN_3763(param_3);
	old_pri = (&DAT_39b9)[slot];
	if(param_3 < old_pri) {
		s_36e4_carry = 1;
		return slot;
	}
	s_36e4_carry = 0;
	(&DAT_39b9)[slot] = param_3;
	(&DAT_3a4a)[slot] = (byte)addr;
	(&DAT_3a4e)[slot] = (byte)(addr >> 8);
	bVar2 = slot + 0x38;
	do {
		(&DAT_39be)[bVar2] = 0;
		bVar2 = bVar2 - 4;
	} while(3 < bVar2);
	FUN_382c(slot);
	FUN_3947(slot);
	(&DAT_3a52)[slot] = 0x80;
	return slot;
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
 * Returns the index: callers that DEC A afterwards expect it.
 */
byte FUN_1cad(byte param_1)

{
	u8 uStack0000;

	s_1cad_carry = 0xff;
	if(g_game.session.scripted == 0) {
		uStack0000 = (&DAT_1ce8)[param_1];
		audio_voice((&DAT_1cd9)[param_1], uStack0000, (&DAT_1cca)[param_1]);
		s_1cad_carry = s_36e4_carry;
	}
	if(g_feed_1cad)
		s_1cad_carry = g_feed_1cad(s_1cad_carry);
	return param_1;
}


/*
 * goz_1cc2 - guest $1CC2: LDX $F7 / LDA $F6 / JSR $36E4 (Y = pri).
 * Cart stream at $F6/$F7 (often FUN_2762 type+off); not FUN_1cad table.
 */
static void goz_1cc2(byte pri)
{
	(void)audio_voice(f6_lo(), f6_hi(), pri);
}


/*
 * goz_audio_tick - soft voice flush/arm + SFX slide / stream reload.
 * Guest: FUN_377e ($377E).
 */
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


void FUN_3a58(void)

{
	byte bVar1;

	FUN_36b5();
	g_game.irq.vector[6] = 0x3b36;
	bVar1 = 3;
	do {
		(&DAT_3f34)[bVar1] = 0;
		bVar1 = bVar1 - 1;
	} while(-1 < (char)bVar1);
	return;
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
 * The guest's X out ($3F3C - 1) has no reader.
 */
static void goz_music_song_load(byte alo, byte ahi)
{
	ushort song;
	ushort tab;
	byte x;
	byte y;
	byte n;
	byte v;

	song = (ushort)CONCAT11(ahi, alo);
	g_game.music.ptr = song;
	tab = (ushort)(song + 9);
	g_game.music.tab = tab;

	/* Zero first 8 bytes of song hdr copy area ($F8)..+7 */
	for(y = 0; y < 8; y++)
		RAM(song + y) = 0;

	/* Copy (n*2) bytes from song+9 into song+0.. based on song[8] */
	n = RAM(song + 8);
	if(n >= 5)
		n = 4;
	if(n != 0) {
		y = (byte)((n << 1) - 1);
		for(;;) {
			RAM(song + y) = RAM(tab + y);
			if(y == 0)
				break;
			y = (byte)(y - 1);
		}
	}

	/* $3AA6 entry: base = song */
	g_game.music.ptr = song;
	g_ram[0x3fc6] = alo;
	g_ram[0x3fc7] = ahi;
	tab = (ushort)(song + 9);
	g_game.music.tab = tab;
	g_ram[0x3f3c] = 0;

	y = 0;
	for(x = 3; ; x = (byte)(x - 1)) {
		g_ram[(ushort)(0x3f34 + x)] = 0;
		v = RAM(song + y);
		y = (byte)(y + 1);
		g_ram[(ushort)(0x3f6d + x)] = v;
		v = RAM(song + y);
		y = (byte)(y + 1);
		g_ram[(ushort)(0x3f71 + x)] = v;
		if((byte)(g_ram[(ushort)(0x3f6d + x)] |
			g_ram[(ushort)(0x3f71 + x)]) != 0)
			goz_music_voice_arm(x);
		if((char)x <= 0)
			break;
	}
}


void FUN_3b29(byte param_1)

{
	(&DAT_3f34)[param_1] = 0;
	FUN_371f((&DAT_3fd3)[(byte)(&DAT_40ab)[param_1]]);
	return;
}


void FUN_3b16(void)

{
	byte bVar1;

	bVar1 = 3;
	do {
		if((&DAT_3f34)[bVar1] != 0) {
			FUN_3b29(bVar1);
		}
		bVar1 = bVar1 - 1;
	} while(-1 < (char)bVar1);
	return;
}


/*
 * FUN_3bf4 - guest $3BF4: one pattern step for song voice param_1, run by
 * goz_music_tick. The bytecode (note @$3C40, command @$3D10) is in
 * functions/audio.txt 4. Streams $4077/$4041/$400B/$3FD5 share FUN_382c's
 * header with SFX; claim via audio_voice (pri $CC/$CA/$32/$28).
 * Note path ($3C8F-$3CFF), per stream ($40AB): target ($3FFC:$3FFB) :=
 * ($3F81:$3F7D) - ($3F69:$3F65), or ($3F69:$3F65) if $3F87 bit 0. If
 * ($3FF2:$3FF1) >= target: $3F41 := $80, ($3FF2:$3FF1) := target - 1, and
 * ($3FE8:$3FE7) is held below that.
 * Landmine: Ghidra's borrow there leaves $3FFC = $FF and skips the $3FF1
 * restore (stream $4093 when $40AB = $A2); this path follows the asm.
 */
static void FUN_3bf4(byte param_1)
{
  char cVar1;
  byte bVar2;
  u8 uVar4;
  byte bVar5;
  byte bVar6;
  u8 uVar7;
  bool bVar8;
  byte bStack0000;
  
  cVar1 = (&DAT_3f41)[param_1];
  (&DAT_3f41)[param_1] = cVar1 << 1;
  if (cVar1 < '\0') {
	bVar6 = (&DAT_40ab)[param_1];
	(&DAT_3fe7)[bVar6] = (&DAT_3f45)[param_1];
	(&DAT_3fe8)[bVar6] = (&DAT_3f49)[param_1];
	(&DAT_3ff1)[bVar6] = (&DAT_3f4d)[param_1];
	(&DAT_3ff2)[bVar6] = (&DAT_3f51)[param_1];
  }
  DAT_3f94 = '\0';
  DAT_3f93 = '\0';
  DAT_3f95 = 0;
  if (((&DAT_3fd3)[(byte)(&DAT_40ab)[param_1]] == '\0') &&
	 (cVar1 = (&DAT_3f8f)[param_1], cVar1 != '\0')) {
	(&DAT_3fd3)[(byte)(&DAT_40ab)[param_1]] = cVar1;
	bStack0000 = param_1;
	FUN_371f(cVar1);
	(&DAT_3f8f)[bStack0000] = 0;
	param_1 = bStack0000;
  }
  do {
	while( true ) {
	  uVar4 = (&DAT_3f6d)[param_1];
	  g_game.music.ptr = (u16)(CONCAT11((&DAT_3f71)[param_1], uVar4));
	  bVar6 = RAM(g_game.music.ptr);
	  if (-1 < (char)bVar6) {
		bVar5 = (bVar6 & 0xf) * '\x02';
		g_game.music.periods = CONCAT11((&DAT_3f59)[param_1], (&DAT_3f55)[param_1]);
		g_game.music.envelopes = CONCAT11((&DAT_3f61)[param_1], (&DAT_3f5d)[param_1]);
		bVar6 = (&DAT_40ab)[param_1];
		(&DAT_3fd9)[bVar6] = RAM(g_game.music.periods + bVar5);
		(&DAT_3fda)[bVar6] = RAM(g_game.music.periods + (byte)(bVar5 + 1));
		bVar5 = (byte)((RAM(g_game.music.ptr) >> 3) & 0x0e);
		(&DAT_4005)[bVar6] = RAM(g_game.music.envelopes + bVar5);
		uVar4 = RAM(g_game.music.envelopes + (byte)(bVar5 + 1));
		(&DAT_4006)[bVar6] = uVar4;
		(&DAT_3f81)[param_1] = uVar4;
		(&DAT_3f7d)[param_1] = RAM(g_game.music.envelopes + bVar5);
		bVar6 = (&DAT_40ab)[param_1];
		if(((&DAT_3f87)[param_1] & 1) == 0) {
		  ushort cur = (ushort)((&DAT_3f7d)[param_1] |
			((ushort)(&DAT_3f81)[param_1] << 8));
		  ushort sub = (ushort)((&DAT_3f65)[param_1] |
			((ushort)(&DAT_3f69)[param_1] << 8));
		  ushort diff = (ushort)(cur - sub);
		  (&DAT_3ffb)[bVar6] = (byte)diff;
		  g_ram[(ushort)(bVar6 + 0x3ffc)] = (byte)(diff >> 8);
		} else {
		  (&DAT_3ffb)[bVar6] = (&DAT_3f65)[param_1];
		  g_ram[(ushort)(bVar6 + 0x3ffc)] = (&DAT_3f69)[param_1];
		}
		{
		  byte nlo = (&DAT_3ffb)[bVar6];
		  byte nhi = g_ram[(ushort)(bVar6 + 0x3ffc)];
		  byte clo = (&DAT_3ff1)[bVar6];
		  byte chi = (&DAT_3ff2)[bVar6];
		  int ge = (chi > nhi) || (chi == nhi && clo >= nlo);
		  if(ge) {
			ushort next;
			(&DAT_3f41)[param_1] = 0x80;
			next = (ushort)((ushort)(nlo | ((ushort)nhi << 8)) - 1);
			(&DAT_3ff1)[bVar6] = (byte)next;
			(&DAT_3ff2)[bVar6] = (byte)(next >> 8);
			{
			  byte elo = (&DAT_3fe7)[bVar6];
			  byte ehi = (&DAT_3fe8)[bVar6];
			  byte tlo = (&DAT_3ff1)[bVar6];
			  byte thi = (&DAT_3ff2)[bVar6];
			  if((ehi > thi) || (ehi == thi && elo >= tlo)) {
				ushort e2 = (ushort)((ushort)(tlo | ((ushort)thi << 8)) - 1);
				(&DAT_3fe7)[bVar6] = (byte)e2;
				(&DAT_3fe8)[bVar6] = (byte)(e2 >> 8);
			  }
			}
		  }
		}
		(&DAT_3f8b)[param_1] = 0x80;
		cVar1 = (&DAT_3f6d)[param_1] + '\x01';
		(&DAT_3f6d)[param_1] = cVar1;
		if (cVar1 == '\0') {
		  (&DAT_3f71)[param_1] = (&DAT_3f71)[param_1] + '\x01';
		}
		return;
	  }
	  DAT_3f86 = RAM(g_game.music.ptr + 1);
	  bVar5 = 2;
	  DAT_3f85 = bVar6;
	  if ((DAT_3f86 & 8) != 0) break;
LAB_3d66:
	  if (((DAT_3f94 == '\0' && DAT_3f93 == '\0') && ((DAT_3f86 & 0x10) != 0)) &&
		 (((&DAT_3fa2)[param_1] == '\0' ||
		  (cVar1 = (&DAT_3fa2)[param_1] + -1, (&DAT_3fa2)[param_1] = cVar1, cVar1 != '\0')))) {
		(&DAT_3f6d)[param_1] = (&DAT_3fa6)[param_1];
		(&DAT_3f71)[param_1] = (&DAT_3faa)[param_1];
		DAT_3f94 = DAT_3f94 + '\x01';
	  }
	  else if (((DAT_3f94 == '\0' && DAT_3f93 == '\0') && ((DAT_3f86 & 0x40) != 0)) &&
			  (((&DAT_3f96)[param_1] == '\0' ||
			   (cVar1 = (&DAT_3f96)[param_1] + -1, (&DAT_3f96)[param_1] = cVar1, cVar1 != '\0')))) {
		(&DAT_3f6d)[param_1] = (&DAT_3f9a)[param_1];
		(&DAT_3f71)[param_1] = (&DAT_3f9e)[param_1];
		DAT_3f93 = DAT_3f93 + '\x01';
	  }
	  else {
		if ((DAT_3f86 & 0x80) != 0) {
		  if (DAT_3f94 == '\0' && DAT_3f93 == '\0') {
			(&DAT_3f9a)[param_1] = (byte)g_game.music.ptr;
			(&DAT_3f9e)[param_1] = (byte)(g_game.music.ptr >> 8);
			(&DAT_3f96)[param_1] = RAM(g_game.music.ptr + bVar5);
		  }
		  bVar5 = bVar5 + 1;
		}
		if ((DAT_3f86 & 0x20) != 0) {
		  if (DAT_3f94 == '\0') {
			(&DAT_3fa6)[param_1] = (byte)g_game.music.ptr;
			(&DAT_3faa)[param_1] = (byte)(g_game.music.ptr >> 8);
			(&DAT_3fa2)[param_1] = RAM(g_game.music.ptr + bVar5);
		  }
		  bVar5 = bVar5 + 1;
		}
		if ((DAT_3f86 & 3) != 0) {
		  (&DAT_3f87)[param_1] = DAT_3f86 & 3;
		  (&DAT_3f65)[param_1] = RAM(g_game.music.ptr + bVar5);
		  (&DAT_3f69)[param_1] = RAM(g_game.music.ptr + (byte)(bVar5 + 1));
		  bVar5 = bVar5 + 2;
		}
		if ((DAT_3f85 & 0x20) != 0) {
		  DAT_3a32 = (&DAT_3fd3)[(byte)(&DAT_40ab)[param_1]];
		  (&DAT_3f8f)[param_1] = DAT_3a32;
		  (&DAT_3fd3)[(byte)(&DAT_40ab)[param_1]] = 0;
		  bVar6 = g_ram[(ushort)(g_game.music.tab + (byte)(RAM(g_game.music.ptr + bVar5) * '\x02'))];
		  bStack0000 = param_1;
		  audio_voice(bVar6 + DAT_3fc6,
				   (char)g_ram[(ushort)(g_game.music.tab + (byte)(RAM(g_game.music.ptr + bVar5) * '\x02' + 1))] + DAT_3fc7 +
				   CARRY1(bVar6,DAT_3fc6),DAT_3a32);
		  bVar5 = bVar5 + 1;
		  g_game.music.ptr = (u16)(CONCAT11((&DAT_3f71)[bStack0000], (&DAT_3f6d)[bStack0000]));
		  param_1 = bStack0000;
		}
		if ((DAT_3f85 & 0x10) != 0) {
		  bVar5 = bVar5 + 1;
		}
		if ((DAT_3f85 & 8) != 0) {
		  bVar8 = CARRY1(RAM(g_game.music.ptr + bVar5),DAT_3fc6);
		  (&DAT_3f5d)[param_1] = RAM(g_game.music.ptr + bVar5) + DAT_3fc6;
		  (&DAT_3f61)[param_1] = RAM(g_game.music.ptr + (byte)(bVar5 + 1)) + DAT_3fc7 + bVar8;
		  bVar5 = bVar5 + 2;
		}
		if ((DAT_3f85 & 4) != 0) {
		  bVar8 = CARRY1(RAM(g_game.music.ptr + bVar5),DAT_3fc6);
		  (&DAT_3f55)[param_1] = RAM(g_game.music.ptr + bVar5) + DAT_3fc6;
		  (&DAT_3f59)[param_1] = RAM(g_game.music.ptr + (byte)(bVar5 + 1)) + DAT_3fc7 + bVar8;
		  bVar5 = bVar5 + 2;
		}
		if ((DAT_3f85 & 2) != 0) {
		  DAT_3a32 = (&DAT_40ab)[param_1];
		  if (RAM(g_game.music.ptr + bVar5) == 0xff) {
			bVar6 = 10;
			do {
			  bVar2 = (char)g_ram[(ushort)(bVar6 + 0x3fc8)] + DAT_3a32;
			  (&DAT_3fd3)[bVar2] = 0;
			  (&DAT_3fd4)[bVar2] = 0;
			  bVar6 = bVar6 - 1;
			} while (-1 < (char)bVar6);
			bVar5 = bVar5 + 1;
		  }
		  for (; (bVar6 = RAM(g_game.music.ptr + bVar5), bVar2 = bVar5, (char)bVar6 < '\0' &&
				 (bVar2 = bVar5 + 1, bVar6 != 0xff)); bVar5 = bVar5 + 3) {
			bVar6 = (bVar6 & 0x7f) + DAT_3a32;
			(&DAT_3fd3)[bVar6] = RAM(g_game.music.ptr + (byte)(bVar5 + 1));
			(&DAT_3fd4)[bVar6] = RAM(g_game.music.ptr + (byte)(bVar5 + 2));
		  }
		  bVar5 = bVar2;
		  bVar6 = (&DAT_40ab)[param_1];
		  (&DAT_3f45)[param_1] = (&DAT_3fe7)[bVar6];
		  (&DAT_3f49)[param_1] = (&DAT_3fe8)[bVar6];
		  (&DAT_3f4d)[param_1] = (&DAT_3ff1)[bVar6];
		  (&DAT_3f51)[param_1] = (&DAT_3ff2)[bVar6];
		}
		bVar8 = CARRY1(bVar5,(byte)g_game.music.ptr);
		(&DAT_3f6d)[param_1] = bVar5 + (byte)g_game.music.ptr;
		(&DAT_3f71)[param_1] = (byte)(g_game.music.ptr >> 8) + bVar8;
		if ((DAT_3f85 & 1) != 0) {
		  bVar6 = (&DAT_3fba)[param_1];
		  (&DAT_3fba)[param_1] = bVar6 << 1;
		  if ((bool)(bVar6 >> 7)) {
			uVar4 = (&DAT_3fbe)[param_1];
			uVar7 = (&DAT_3fc2)[param_1];
		  }
		  else {
			bVar6 = (&DAT_3fae)[param_1];
			(&DAT_3fae)[param_1] = bVar6 << 1;
			if (!(bool)(bVar6 >> 7)) {
			  (&DAT_3f34)[param_1] = 0;
			  return;
			}
			uVar4 = (&DAT_3fb2)[param_1];
			uVar7 = (&DAT_3fb6)[param_1];
		  }
		  (&DAT_3f6d)[param_1] = uVar4;
		  (&DAT_3f71)[param_1] = uVar7;
		  DAT_3f95 = 0x80;
		}
	  }
	}
	bVar8 = (bool)(DAT_3f95 >> 7);
	DAT_3f95 = DAT_3f95 << 1;
	if (bVar8) {
	  bVar5 = 3;
	  goto LAB_3d66;
	}
	if ((&DAT_3fae)[param_1] == '\0') {
	  (&DAT_3fb2)[param_1] = uVar4;
	  (&DAT_3fb6)[param_1] = (byte)(g_game.music.ptr >> 8);
	  (&DAT_3fae)[param_1] = 0x80;
	}
	else {
	  (&DAT_3fbe)[param_1] = uVar4;
	  (&DAT_3fc2)[param_1] = (byte)(g_game.music.ptr >> 8);
	  (&DAT_3fba)[param_1] = 0x80;
	}
	bVar6 = RAM(g_game.music.ptr + 2);
	bVar5 = RAM(g_game.music.tab + (byte)(bVar6 * '\x02'));
	bVar8 = CARRY1(bVar5,DAT_3fc6);
	(&DAT_3f6d)[param_1] = bVar5 + DAT_3fc6;
	(&DAT_3f71)[param_1] =
		 (char)RAM(g_game.music.tab + (byte)(bVar6 * '\x02' + 1)) + DAT_3fc7 + bVar8;
  } while( true );
}


/*
 * FUN_3b36 - music IRQ tick. Guest $3B36.
 */
// FUN_3b36
void goz_music_tick(void)
{
	byte x;
	byte y;
	byte slot;
	byte vol;
	byte alo;
	byte ahi;
	byte pri;
	byte c;

	if(DAT_39b4 != 0)
		return;
	DAT_39b4 = 1;

	x = 3;
	do {
		if((&DAT_3f34)[x] != 0) {
			c = (byte)((&DAT_3f75)[x] + 1);
			(&DAT_3f75)[x] = c;
			if(c == 0)
				(&DAT_3f79)[x] = (byte)((&DAT_3f79)[x] + 1);
			if(((&DAT_3f75)[x] == (&DAT_3f7d)[x]) &&
				((&DAT_3f79)[x] == (&DAT_3f81)[x])) {
				FUN_3bf4(x);
				(&DAT_3f75)[x] = 0;
				(&DAT_3f79)[x] = 0;
				y = (&DAT_40ab)[x];
				slot = (&DAT_3f38)[x];
				if((&DAT_3fd3)[y] == (&DAT_39b9)[slot])
					FUN_372f(slot);
			} else {
				y = (&DAT_40ab)[x];
				if((byte)(&DAT_3ffc)[y] <= (&DAT_3f79)[x] &&
					((&DAT_3f79)[x] != (&DAT_3ffc)[y] ||
					 (byte)(&DAT_3ffb)[y] <= (&DAT_3f75)[x])) {
					slot = (&DAT_3f38)[x];
					if((&DAT_3fd3)[y] == (&DAT_39b9)[slot]) {
						vol = (&DAT_39da)[slot];
						if(vol == 0)
							FUN_372f(slot);
						else if(vol == (&DAT_4004)[y]) {
							if((&DAT_4003)[y] <= (&DAT_39d6)[slot])
								FUN_372f(slot);
						} else if((&DAT_4004)[y] <= vol) {
							FUN_372f(slot);
						}
					}
				}
			}
		}
		if((char)x <= 0)
			break;
		x = (byte)(x - 1);
	} while(1);

	x = 3;
	do {
		c = (&DAT_3f8b)[x];
		(&DAT_3f8b)[x] = (byte)(c << 1);
		if((char)c < 0) {
			y = (&DAT_40ab)[x];
			pri = (&DAT_3fd3)[y];
			{
				ushort sum = (ushort)(y + 0xd5);
				alo = (byte)sum;
				ahi = (byte)(0x3f + (byte)(sum >> 8));
			}
			slot = audio_voice(alo, ahi, pri);
			(&DAT_3f38)[x] = slot;
		}
		if((char)x <= 0)
			break;
		x = (byte)(x - 1);
	} while(1);

	goz_audio_tick();
	DAT_39b4 = 0;
}
