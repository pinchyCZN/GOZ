/*
 * goz_actors.c - the actor library the AIs, the script VM and the ship
 * stand on: spawn and free ($33D8-$368A), signed moves ($1AFE-$1BAD),
 * spawn-and-place ($1B34, $1B42), PRNG ($1FA0), score ($2269) and list
 * search ($23BA); functions/actors.txt. goz.c includes it; the object
 * walk that dispatches the AIs stays in goz.c.
 */

/*
 * FUN_15b5 - type id -> template table slot ptr in $4C/$4D (guest $15B5).
 * slot = type*2 + $4314.
 */
void FUN_15b5(char param_1)

{
	ushort p;

	p = (ushort)(((ushort)(byte)param_1 << 1) + 0x4314);
	g_game.actor_sys.type_slot = p;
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

	base = f6_addr();
	lo = RAM(base + param_1);
	hi = RAM(base + param_1 + 1);
	carry = CARRY1(lo, f6_lo());
	nlo = (byte)(lo + f6_lo());
	hi = (byte)(hi + f6_hi() + carry - 1);
	RAM(base + param_1) = nlo;
	RAM(base + param_1 + 1) = hi;
	return;
}

/*
 * FUN_1a58 - cart-load type body into $4E/$4F and relocate (guest $1A58).
 * 42c9(type+1) / 4161 seek / store dest into ($4C) + $F6 / 41d3 fill;
 * $4E/$4F := the fill's end ($00/$01).
 * Then relocate words at +0/+2 via FUN_1aaa (or stub $14D8 if +0 is 0).
 * Guest JMP $0501 if fill end >= $C034 -- port logs and returns.
 */
void FUN_1a58(void)

{
	byte x;

	x = FUN_42c9((byte)(g_game.cart.load_type + 1));
	FUN_4161((byte)g_game.cart.index, x, (byte)(g_game.cart.index >> 8));

	RAM(g_game.actor_sys.type_slot) = (byte)g_game.cart.fill;
	RAM(g_game.actor_sys.type_slot + 1) = (byte)(g_game.cart.fill >> 8);
	set_f6_addr(g_game.cart.fill);

	FUN_41d3(1, (byte)g_game.cart.fill, (byte)(g_game.cart.fill >> 8));

	g_game.cart.fill = g_game.cart.dst;

	if(g_game.cart.fill >= 0xc034)
		return;

	if(f6_ptr()[0] == 0 && f6_ptr()[1] == 0) {
		f6_ptr()[0] = 0xd8;
		f6_ptr()[1] = 0x14;
		FUN_1aaa(2);
		return;
	}
	FUN_1aaa(0);
	FUN_1aaa(2);
	return;
}

/*
 * FUN_1a45 - force-load type template from cart (guest $1A45).
 * STA $E2 / JSR $15B5 / BRA $1A58 (no "already loaded" check).
 */
void FUN_1a45(u8 param_1)

{
	g_game.cart.load_type = (char)param_1;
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
	g_game.cart.load_type = param_1;
	FUN_15b5(param_1);
	if(RAM(g_game.actor_sys.type_slot + 1) != 0)
		return;
	FUN_1a58();
	return;
}

/*
 * FUN_1afe - add signed 8-bit delta to the actor's Y word (+9/+10).
 *
 * Guest $1AFE: LDY #9 / BRA $1B04 into shared body with FUN_1b02
 * ($1B02: LDY #7 then same ADC ($3D),Y word). Ghidra often shows these
 * as separate full copies; one leaf, Y selects axis.
 */
void FUN_1afe(byte param_1)

{
	g_game.scratch.sign = 0;
	if((char)param_1 < 0) {
		g_game.scratch.sign = -1;
	}
	cur_actor()->y += (s8)param_1;
}

/*
 * FUN_1b02 - add signed 8-bit delta to the actor's X word (+7/+8).
 *
 * Guest $1B02. Sign-extends param into $A8, ADC into obj at ($3D)+7/+8.
 * Called from apply_joy_step ($2FC5) with delta = $2FD4[index]. Returns
 * the carry out of the high add.
 */
byte FUN_1b02(byte param_1)

{
	Actor *a = cur_actor();
	u32 sum;

	g_game.scratch.sign = 0;
	if((char)param_1 < 0) {
		g_game.scratch.sign = -1;
	}
	sum = (u32)a->x + (u16)(s8)param_1;
	a->x = (u16)sum;
	return (u8)(sum >> 16);
}

/*
 * FUN_1b19 - add signed 8-bit delta to child Y ($F6+9). Guest $1B19.
 */
byte FUN_1b19(byte delta)
{
	byte *dst = f6_ptr();
	byte lo;
	ushort hi;

	g_game.scratch.sign = 0;
	if((char)delta < 0)
		g_game.scratch.sign = -1;
	lo = dst[9];
	dst[9] = (byte)(lo + delta);
	hi = (ushort)(dst[10] + (byte)g_game.scratch.sign + CARRY1(delta, lo));
	dst[10] = (byte)hi;
	return (byte)(hi >> 8);
}

/*
 * FUN_1b1d - add signed 8-bit delta to child X ($F6+7). Guest $1B1D.
 */
void FUN_1b1d(byte delta)
{
	byte *dst = f6_ptr();
	byte lo;

	g_game.scratch.sign = 0;
	if((char)delta < 0)
		g_game.scratch.sign = -1;
	lo = dst[7];
	dst[7] = (byte)(lo + delta);
	dst[8] = (byte)(dst[8] + (byte)g_game.scratch.sign + CARRY1(delta, lo));
}

/*
 * goz_1b78 - guest $1B78: FUN_11a3 on ($3D), then the box centre into
 * $F3/$F4 = mid(top,bot) + $9D and $F1/$F2 = mid(left,right), 0. Returns
 * 1 (SEC) when the box is off-screen; the centre is then left as it was.
 */
static byte goz_1b78(void)
{
	byte mid;
	ushort wy;

	FUN_11a3(cur_addr());
	if(g_game.box.off != 0)
		return 1;
	mid = (byte)(g_game.box.top + ((byte)(g_game.box.bottom - g_game.box.top) >> 1));
	wy = (ushort)(mid + 0x9d);
	g_game.box.mid_y = wy;
	g_game.box.mid_x = (byte)(g_game.box.left + ((byte)(g_game.box.right - g_game.box.left) >> 1));
	return 0;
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
void FUN_1bad(void)
{
	actor_copy_xy((Actor *)f6_ptr(), cur_actor());
}

/*
 * FUN_1b59 - guest $1B59. Place child ($F6) at parent ($3D) AABB center:
 * $1B78's centre, or FUN_1BAD when the box is off-screen. Fixes t$36 frog
 * death sparks (and other large-body $3058/$3031 callers) that Phase 0 put
 * at origin+(10,-6).
 */
void FUN_1b59(void)
{
	byte *child = f6_ptr();

	if(goz_1b78() != 0) {
		FUN_1bad();
		return;
	}
	child[9] = (u8)g_game.box.mid_y;
	child[10] = (u8)(g_game.box.mid_y >> 8);
	child[7] = (u8)g_game.box.mid_x;
	child[8] = (u8)(g_game.box.mid_x >> 8);
}

/*
 * FUN_1fa0 - guest $1FA0 PRNG. LDA $1FA0,Y / EOR $15CC,Y / EOR $09 / INC $09.
 */
byte FUN_1fa0(void)
{
	byte y = g_game.rng.index;
	byte a = (byte)(g_ram[(ushort)(0x1FA0 + y)] ^ g_ram[(ushort)(0x15CC + y)] ^ y);
	g_game.rng.index = (byte)(y + 1);
	return a;
}

/*
 * FUN_2269 - combat BCD add (guest $2269).
 * BIT $6F / BMI RTS; SED; CLC; ADC $32; ADC #$00 -> $33..$35; CLD;
 * JMP FUN_1265.
 */
void FUN_2269(byte param_1)
{
	score_add(0, param_1);
}

/*
 * FUN_23ba - guest $23BA. Walk forward from ($3D) next until type==A.
 * Returns 0=CLC found ($F6 on match), 1=SEC not found / empty.
 */
byte FUN_23ba(byte param_1)
{
	ushort cur;

	g_game.scratch.find_type = param_1;
	FUN_2385();
	if(f6_hi() == 0)
		return 1;
	for(;;) {
		cur = f6_addr();
		if(cur == 0)
			return 1;
		if(RAM(cur + 2) == g_game.scratch.find_type)
			return 0;
		if(FUN_23a1() != 0)
			return 1;
	}
}

/*
 * goz_24a8 - guest $24A8: the octant from ($3D) toward ($3F) -> $C4.
 * ($3F) is the player for turrets; t$0F's $242A swaps in its hunt target.
 * Landmine: read ($3F) as the guest does, with no free-slot check and no
 * goz_find_player fallback - a hunter's stale lock on a freed enemy must
 * not home onto the ship. ($3D)'s centre ($1B78/$11A3) goes to $F1-$F4;
 * $C1 = 5 when aim x < centre x, $C0 = 3 when centre y < aim y, $C2/$C3
 * the distances' low bytes, unclamped. $C4 starts at 1: -1 when dy/2 >=
 * dx, else +1 when dx/2 >= dy; then $251C[$C4+$C0]+$C1 -> $2512 -> $C4.
 * Off-screen ($EC != 0) or no ($3F): $C4 = 0 and returns 1 (SEC); else 0.
 */
static byte goz_24a8(void)
{
	ushort from = cur_addr();
	ushort aim;
	ushort ax, ay;
	ushort fx, fy;
	byte c0, c1, c2, c3, c4;
	byte abs_dx, abs_dy;
	byte y;

	aim = player_addr();
	if(aim == 0 || from < GOZ_POOL_BASE || from >= GOZ_POOL_END) {
		g_game.aim.dir = 0;
		return 1;
	}

	if(goz_1b78() != 0) {
		g_game.aim.dir = 0;
		return 1;
	}
	fy = g_game.box.mid_y;
	fx = g_game.box.mid_x;

	ax = (ushort)(RAM(aim + 7) |
		((ushort)RAM(aim + 8) << 8));
	ay = (ushort)(RAM(aim + 9) |
		((ushort)RAM(aim + 10) << 8));

	c0 = 0;
	c1 = 0;
	c4 = 1;

	if(ax >= fx) {
		abs_dx = (byte)(ax - fx);
	} else {
		c1 = 5;
		abs_dx = (byte)(fx - ax);
	}
	c2 = abs_dx;

	if(fy >= ay) {
		abs_dy = (byte)(fy - ay);
	} else {
		c0 = 3;
		abs_dy = (byte)(ay - fy);
	}
	c3 = abs_dy;
	g_game.aim.y_side = c0;
	g_game.aim.x_side = c1;
	g_game.aim.dx = c2;
	g_game.aim.dy = c3;

	if((byte)(c3 >> 1) >= c2)
		c4 = (byte)(c4 - 1);
	else if((byte)(c2 >> 1) >= c3)
		c4 = (byte)(c4 + 1);

	y = (byte)(c4 + c0);
	y = (byte)(g_ram[(ushort)(0x251c + y)] + c1);
	g_game.aim.dir = g_ram[(ushort)(0x2512 + y)];
	return 0;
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
	dir = (byte)(g_game.aim.dir & 7);
	FUN_1b02(s_dx[dir]);
	FUN_1afe(s_dy[dir]);
}

/*
 * FUN_2772 - guest $2772, where $276E falls through: the addend is
 * already in $48/$49. t$56 crystals and the path VM ($2679) enter here.
 */
void FUN_2772(void)
{
	Actor *a = cur_actor();
	u16 r = (u16)((u16)g_game.actor_sys.type_rec + CONCAT11(g_game.scratch.image[1], g_game.scratch.image[0]) - 0x100);

	a->image = r;
}

/*
 * FUN_33d8 - reset object pool.
 *
 * Guest $33d8. Marks slots free (byte +4 = $FF), sets DAT_0036 free count,
 * points DAT_003d / DAT_0037 / $F6 at GOZ_POOL_BASE ($4450), stride $27.
 * Slot $54EB gets +4=$46, not $FF, and counts as used, so it is never
 * allocated; every emulator dump shows it so.
 * Confirmed in Gearlynx: post_pool_init logs show $3D=$4450 (pool).
 */
void FUN_33d8(void)

{
	ushort uVar1;
	byte bVar2;
	byte bVar3;
	u8 uVar4;
	byte bVar5;
	char cVar6;
	byte bVar7;
	bool bVar8;
	byte *obj;
	byte *src;

	cVar6 = -0x38; /* 0xC8 */
	g_game.actor_sys.free_slots = -0x38;
	g_game.actor_sys.pool_scan = 0x4450;
	do {
		obj = GUEST_PTR(g_game.actor_sys.pool_scan);
		if((byte)g_game.actor_sys.pool_scan == (byte)0xeb) {
			g_game.actor_sys.free_slots = g_game.actor_sys.free_slots + -1;
			uVar4 = 0x46;
		}
		else {
			uVar4 = 0xff;
		}
		actor_poke((u16)(g_game.actor_sys.pool_scan + 4), uVar4);
		g_game.actor_sys.pool_scan = g_game.actor_sys.pool_scan + 0x27;
		cVar6 = cVar6 + -1;
	} while(cVar6 != 0);
	set_cur_addr(0x4450);
	g_game.actor_sys.pool_scan = 0x4450;
	set_f6_addr(0x33d0);
	src = f6_ptr();
	DAT_35c9 = 0;
	obj = GUEST_PTR(g_game.actor_sys.pool_scan);
	bVar7 = 0x26;
	do {
		actor_poke((u16)(g_game.actor_sys.pool_scan + bVar7), g_ram[(ushort)(bVar7 + 0x35ca)]);
		bVar7 = bVar7 - 1;
	} while(-1 < (char)bVar7);
	obj[5] = src[0];
	obj[6] = src[1];
	obj[2] = DAT_35c9;
	g_game.scratch.tmp[0] = 5;
	if(src[4] != 0xff) {
		obj[0x1b] = src[4];
		obj[0x1c] = src[5];
		obj[0x1d] = src[6];
		obj[0x1e] = src[7];
		g_game.scratch.tmp[0] = 8;
	}
	do {
		while(true) {
			bVar3 = g_game.scratch.tmp[0];
			bVar2 = g_game.scratch.tmp[0] + 1;
			g_game.scratch.tmp[0] = bVar2;
			bVar7 = src[bVar3];
			if(bVar7 == 0xff) {
				set_f6_addr(g_game.actor_sys.pool_scan);
				g_game.actor_sys.free_slots = g_game.actor_sys.free_slots + -1;
				return;
			}
			bVar5 = bVar7 & 0xf0;
			if(bVar5 != 0xf0) break;
			bVar7 = bVar7 & 0xf | 0x80;
			cVar6 = 3;
LAB_3572:
			obj = GUEST_PTR(g_game.actor_sys.pool_scan);
			obj[0] = bVar7;
			bVar7 = 0xf;
			do {
				uVar1 = (ushort)g_game.scratch.tmp[0];
				g_game.scratch.tmp[0] = g_game.scratch.tmp[0] + 1;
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
		obj = GUEST_PTR(g_game.actor_sys.pool_scan);
		if((bVar7 & 0x80) == 0) {
			g_game.scratch.tmp[0] = bVar3 + 2;
			actor_poke((u16)(g_game.actor_sys.pool_scan + bVar7), src[bVar2]);
		}
		else {
			bVar7 = bVar7 & 0x7f;
			g_game.scratch.tmp[1] = src[bVar2];
			g_game.scratch.tmp[0] = bVar3 + 3;
			actor_poke((u16)(g_game.actor_sys.pool_scan + (byte)(bVar7 + 1)), src[(byte)(bVar3 + 2)]);
			actor_poke((u16)(g_game.actor_sys.pool_scan + bVar7), g_game.scratch.tmp[1]);
			if(bVar7 == 0x19) {
				bVar8 = CARRY1(obj[0x19], f6_lo());
				obj[0x19] = obj[0x19] + f6_lo();
				obj[0x1a] = (obj[0x1a] + f6_hi() + bVar8) - 1;
			}
		}
	} while(true);
}

/*
 * FUN_345d - resolve type Y template ptr into $F6/$F7 (guest $345D).
 * STY $35C9 / JSR $15B5 / LDA ($4C) -> $F6/$F7. If hi==0: JSR $1A45
 * (force cart load) / LDY $35C9 / BRA retry. Callers treat $F7==0 as fail.
 * The guest retries forever; the port fails out ($F6/$F7=0) when the cart
 * load still leaves hi==0, instead of soft-locking.
 */
void FUN_345d(u8 param_1)

{
	ushort table;

	DAT_35c9 = param_1;
	FUN_15b5(DAT_35c9);
	table = g_game.actor_sys.type_slot;
	set_f6_addr(CONCAT11(RAM(table + 1), RAM(table)));
	if(f6_hi() != 0) {
		return;
	}
	FUN_1a45(DAT_35c9);
	table = (ushort)(0x4314 + ((ushort)DAT_35c9 << 1));
	if(RAM(table + 1) == 0) {
		set_f6_addr(0x0000);
		return;
	}
	FUN_345d(DAT_35c9);
}

/*
 * FUN_34b1 - guest $34B1: allocate a pool slot into $F6. Fails (returns 1,
 * SEC, $F7 = 0) while the free count $36 is below $35F1[$35F6]. Scans $37
 * by $27, wrapping $62C8 -> $4450; a slot is free when +4 == $FF. Fills it
 * from $35CA, copies the template's mode, type and extents, then decodes
 * template ops to $FF: $Fx CTL0 = x|$80 + 4 pens, $Ex x|$40 + 2, $Dx x + 1;
 * bit 7 a word at op&$7F (+$19 relocated: += $F6, hi - 1); else a byte at
 * op. Returns 0 (CLC), $36 - 1.
 * Divergence: a free slot still linked into the list is skipped; reusing
 * it would orphan the list's tail and freeze the player.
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

	n = g_ram[(ushort)(0x35f1 + DAT_35f6)];
	if(g_game.actor_sys.free_slots < n) {
		set_f6_hi(0);
		return 1;
	}

	scans = 0;
	for(;;) {
		g_game.actor_sys.pool_scan = (ushort)(g_game.actor_sys.pool_scan + 0x27);
		if(((byte)g_game.actor_sys.pool_scan == 0xc8) && ((g_game.actor_sys.pool_scan >> 8) == 0x62))
			g_game.actor_sys.pool_scan = 0x4450;
		if(++scans > 256) {
			set_f6_hi(0);
			return 1;
		}
		cand = g_game.actor_sys.pool_scan;
		if(!actor_is_free(cand))
			continue;

		walk = GOZ_POOL_BASE;
		for(guard = 0; guard < 256; guard++) {
			byte t;
			ushort nxt;

			if(walk < GOZ_POOL_BASE || walk >= GOZ_POOL_END)
				break;
			t = RAM(walk + 2);
			if(t == 0xff)
				break;
			nxt = actor_next(walk);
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

	obj = GUEST_PTR(g_game.actor_sys.pool_scan);
	tmpl = f6_addr();
	src = GUEST_PTR(tmpl);

	y = 0x26;
	do {
		actor_poke((u16)(g_game.actor_sys.pool_scan + y), g_ram[(ushort)(0x35ca + y)]);
		y = (byte)(y - 1);
	} while((char)y >= 0);

	obj[5] = src[0];
	obj[6] = src[1];
	obj[2] = DAT_35c9;
	g_game.scratch.tmp[0] = 5;
	if(src[4] != 0xff) {
		obj[0x1b] = src[4];
		obj[0x1c] = src[5];
		obj[0x1d] = src[6];
		obj[0x1e] = src[7];
		g_game.scratch.tmp[0] = 8;
	}

	decode = 0;
	for(;;) {
		if(++decode > 256) {
			actor_poke((u16)(g_game.actor_sys.pool_scan + 4), 0xff);
			set_f6_hi(0);
			return 1;
		}
		y = g_game.scratch.tmp[0];
		g_game.scratch.tmp[0] = (byte)(g_game.scratch.tmp[0] + 1);
		op = src[y];
		if(op == 0xff) {
			set_f6_addr(g_game.actor_sys.pool_scan);
			g_game.actor_sys.free_slots = (byte)(g_game.actor_sys.free_slots - 1);
			return 0;
		}
		hi = (byte)(op & 0xf0);
		if(hi == 0xf0) {
			obj[0] = (byte)((op & 0x0f) | 0x80);
			n = 3;
			y = 0x0f;
			do {
				obj[y] = src[g_game.scratch.tmp[0]];
				g_game.scratch.tmp[0] = (byte)(g_game.scratch.tmp[0] + 1);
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
				obj[y] = src[g_game.scratch.tmp[0]];
				g_game.scratch.tmp[0] = (byte)(g_game.scratch.tmp[0] + 1);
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
				obj[y] = src[g_game.scratch.tmp[0]];
				g_game.scratch.tmp[0] = (byte)(g_game.scratch.tmp[0] + 1);
				y = (byte)(y + 1);
				n = (byte)(n - 1);
			} while((char)n >= 0);
			continue;
		}
		if((op & 0x80) != 0) {
			y = (byte)(op & 0x7f);
			g_game.scratch.tmp[1] = src[g_game.scratch.tmp[0]];
			g_game.scratch.tmp[0] = (byte)(g_game.scratch.tmp[0] + 1);
			actor_poke((u16)(g_game.actor_sys.pool_scan + (byte)(y + 1)), src[g_game.scratch.tmp[0]]);
			g_game.scratch.tmp[0] = (byte)(g_game.scratch.tmp[0] + 1);
			actor_poke((u16)(g_game.actor_sys.pool_scan + y), g_game.scratch.tmp[1]);
			if(y == 0x19) {
				ushort w = (ushort)(obj[0x19] | (obj[0x1a] << 8));
				w = (ushort)(w + tmpl);
				w = (ushort)(w - 0x100); /* guest ADC hi; DEC A */
				obj[0x19] = (byte)w;
				obj[0x1a] = (byte)(w >> 8);
			}
			continue;
		}
		actor_poke((u16)(g_game.actor_sys.pool_scan + op), src[g_game.scratch.tmp[0]]);
		g_game.scratch.tmp[0] = (byte)(g_game.scratch.tmp[0] + 1);
	}
}

/*
 * FUN_3420 - alloc type Y and insert AFTER current $3D (guest $3420).
 *   JSR $345D / $34B1; BCS fail
 *   new.next = old current.next; current.next = new
 *   new.back = current
 *   if oldnext!=0: oldnext.back = new
 */
void FUN_3420(u8 param_1)

{
	u16 cur;
	u16 neu;
	ushort old_next;

	FUN_345d(param_1);
	if(f6_hi() == 0)
		return; /* template missing after $345D/$1A45 */
	if(FUN_34b1() != 0)
		return; /* SEC: alloc fail */

	cur = cur_addr();
	neu = f6_addr();

	old_next = actor_next(cur);
	actor_set_next(neu, old_next);
	g_game.scratch.ptr = old_next;
	actor_set_next(cur, f6_addr());
	actor_set_prev(neu, cur);
	if(old_next != 0)
		actor_set_prev(old_next, f6_addr());
	return;
}

/*
 * FUN_347d - alloc type Y and insert BEFORE current $3D (guest $347D).
 *   JSR $345D / $34B1; BCS fail
 *   new.back = old current.back; current.back = new
 *   new.next = current
 *   always: oldback.next = new  (guest STA ($39) even if back==0 -> ZP)
 */
void FUN_347d(u8 param_1)

{
	u16 cur;
	u16 neu;
	ushort old_back;

	FUN_345d(param_1);
	if(f6_hi() == 0)
		return; /* template missing after $345D/$1A45 */
	if(FUN_34b1() != 0)
		return;

	cur = cur_addr();
	neu = f6_addr();

	old_back = actor_prev(cur);
	actor_set_prev(neu, old_back);
	g_game.scratch.ptr = old_back;
	actor_set_prev(cur, f6_addr());
	actor_set_next(neu, cur);
	actor_set_next(old_back, f6_addr());
	return;
}

/*
 * FUN_362a - guest $362A: unlink the actor at ($F6). Its prev and next go
 * to $39/$3A and $3B/$3C; next's prev := prev when next != 0, and prev's
 * next := next always - with prev 0 the guest writes zero page $03/$04,
 * and so does the port. +4 := $FF marks it free (+3 is kept), $36 + 1,
 * and $F6 := prev, even when 0.
 */
void FUN_362a(void)

{
	ushort self;
	ushort back;
	ushort next;

	self = f6_addr();

	back = actor_prev(self);
	next = actor_next(self);
	g_game.scratch.ptr = back;
	g_game.scratch.ptr2 = next;

	if(next != 0)
		actor_set_prev(next, back);
	actor_set_next(back, next);

	actor_poke((u16)(self + 4), 0xff);
	g_game.actor_sys.free_slots = (byte)(g_game.actor_sys.free_slots + 1);

	set_f6_addr(back);
	return;
}

/*
 * FUN_35f7 - free current object at $3D (guest $35F7).
 * If $3D == $21/$22, clear that pair and $6B=$C8.
 * STA $BA=1; PHA next(+3/+4); $F6/$F7=$3D; JSR $362A; PLA -> $3D=next.
 * Host: also sync f6_ptr() (C has a separate host ptr; guest only has ZP).
 */
void FUN_35f7(void)

{
	u8 uVar1;
	u8 uStack0000;

	if(cur_addr() == g_game.ship.laser_next) {
		g_game.ship.laser_next = 0;
		g_game.ship.laser_x = 200;
	}
	g_game.actor_sys.redispatch = 1;
	uStack0000 = (u8)actor_next(cur_addr());
	uVar1 = (u8)(actor_next(cur_addr()) >> 8);
	set_f6_addr(cur_addr());
	FUN_362a();
	set_cur_addr(CONCAT11(uVar1, uStack0000));
	return;
}

/*
 * FUN_368a - advance $3D to back (guest $368A).
 *   back=(+$17/+18); if back==0: SEC RTS; else $3D=back, CLC RTS.
 */
void FUN_368a(void)

{
	u16 prev = actor_prev(cur_addr());
	byte lo = (u8)prev;
	byte hi = (u8)(prev >> 8);

	g_game.actor_sys.link = (u16)(lo | hi << 8);
	if((byte)(lo | hi) == 0)
		return; /* SEC */
	set_cur_addr(CONCAT11(hi, lo));
	return;
}

/*
 * goz_pool_live_with_back - OURS. The first live pool slot whose prev is
 * want_back, or 0: FUN_366b's repair of a link into a freed slot.
 */
static ushort goz_pool_live_with_back(ushort want_back)
{
	ushort b;
	ushort back;

	for(b = GOZ_POOL_BASE; (ushort)(b + GOZ_OBJ_SIZE) <= GOZ_POOL_END;
		b = (ushort)(b + GOZ_OBJ_SIZE)) {
		if(actor_is_free(b))
			continue; /* free mark on unused slot */
		if(RAM(b + 2) == 0xff)
			continue;
		back = actor_prev(b);
		if(back == want_back)
			return b;
	}
	return 0;
}

/*
 * FUN_366b - guest $366B: $3D := its next (+3/+4); no move (SEC) when the
 * next's high byte is 0. Any other next is followed, including the score
 * SCB chain at $14F2 that ends the play list (FUN_12cb's ten glyphs), so
 * an address below $4450 is not stale.
 * Divergence: when next is a freed pool slot (+4 = $FF), the link is
 * repaired to the live slot whose prev is $3D, else whose prev is next.
 */
void FUN_366b(void)

{
	u16 link = actor_next(cur_addr());
	u8 lo = (u8)link;
	u8 hi = (u8)(link >> 8);
	u16 n;
	u16 fix;

	g_game.actor_sys.link = (u16)(lo | hi << 8);
	if(hi == 0)
		return;

	n = (u16)(lo | (hi << 8));

	if(n >= GOZ_POOL_BASE && n < GOZ_POOL_END &&
		actor_is_free(n)) {
		fix = goz_pool_live_with_back(cur_addr());
		if(fix == 0)
			fix = goz_pool_live_with_back(n);
		if(fix != 0) {
			actor_set_next(cur_addr(), fix);
			actor_set_prev(fix, cur_addr());
			g_game.actor_sys.link = fix;
			set_cur_addr(fix);
			return;
		}
		return;
	}

	set_cur_addr(n);
	return;
}

/*
 * spawn_place - guest: the tail FUN_1b34 and FUN_1b42 share. On an
 * allocation ($F7 != 0) put the child at the parent's xy + (x_off, y_off).
 * 1 = SEC fail.
 */
static byte spawn_place(byte x_off, byte y_off)
{
	if(f6_hi() == 0)
		return 1;
	FUN_1bad();
	FUN_1b19(y_off);
	FUN_1b1d(x_off);
	return 0;
}

/*
 * FUN_1b34 - typed spawn API (guest $1B34).
 * A=type, X/Y = place deltas. JSR $3420; on CC: FUN_1bad + FUN_1b19(Y) +
 * FUN_1b1d(X). Returns 1=SEC fail, 0=CLC ok. Spawner passes X=Y=0.
 */
byte FUN_1b34(byte type, byte x_off, byte y_off)
{
	FUN_3420(type);
	return spawn_place(x_off, y_off);
}

/*
 * FUN_1b42 - guest $1B42. Like $1B34 but FUN_347d (insert before) + place.
 * Dragon head spawns t$30 segments with X/Y deltas (usually 0,0).
 */
byte FUN_1b42(byte type, byte x_off, byte y_off)
{
	FUN_347d(type);
	return spawn_place(x_off, y_off);
}
