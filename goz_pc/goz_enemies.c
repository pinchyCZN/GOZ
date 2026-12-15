/* goz_enemies.c - the enemy, boss and hazard AIs FUN_165f dispatches, with the
 * helpers and tables only they use (functions/hostiles.txt). goz.c includes it. */

/* t$44 Y-bob table (guest $3387). */
static const char s_eye44_bob[16] = {
	5, 3, 2, 1, 0, -1, -2, -3, -5, -3, -2, -1, 0, 1, 2, 3
};

/* t$53 / t$58 init tables (guest $3309 / $32FF / $32F5; NERB/BROT overlay).
 * At least 10 entries used (t$58 +$1F=$0A -> idx 9 -> +$1D=$93, vs=$0300). */
static const byte s_shroom_0d[8] = {
	0x34, 0x58, 0x6d, 0xb1, 0x00, 0x39, 0x72, 0xa1
};
static const byte s_shroom_0e[8] = {
	0x00, 0x00, 0x00, 0x00, 0x01, 0x01, 0x01, 0x01
};
static const byte s_shroom_1d[8] = {
	0x0a, 0x11, 0x15, 0x22, 0x31, 0x3c, 0x47, 0x50
};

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

/* Guest $247A / $2482  -  octant step for t$8F chase (after $24A8). */
static const byte s_cloud_dx[8] = {
	0x00, 0x01, 0x01, 0x01, 0x00, 0xff, 0xff, 0xff
};
static const byte s_cloud_dy[8] = {
	0xff, 0xff, 0x00, 0x01, 0x01, 0x01, 0x00, 0xff
};

/*
 * FUN_117f - guest $117F. Compare Y of ($3D) vs ($F6).
 * Returns 1=SEC if |dY| < 6 (hi==0 && lo<6, or hi==$FF && lo>=$FA),
 * else 0=CLC. Used by t$59 to bounce off peer/path markers.
 */
byte FUN_117f(void)
{
	Actor *cur = cur_actor();
	Actor *peer = actor_at(f6_addr());
	u16 diff;
	u8 hi;

	diff = (u16)(cur->y - peer->y);
	g_game.scratch.tmp[0] = (u8)diff;
	hi = (u8)(diff >> 8);
	if(hi == 0) {
		if(g_game.scratch.tmp[0] >= 6)
			return 0;
		return 1;
	}
	if(hi != 0xff)
		return 0;
	if(g_game.scratch.tmp[0] < 0xfa)
		return 0;
	return 1;
}

/*
 * goz_1710 - guest $1710 (A = left cull lo). $65=1; free if X is in the
 * negative page with Xlo < A - far off the left, not just past the edge
 * ($171F CMP $46 / BCS keep). Returns 1 if FUN_35f7 ran (guest does
 * PLA PLA / JMP $35F7 and never returns into the AI).
 */
static u8 goz_1710(u8 xmin_lo)
{
	Actor *a = cur_actor();

	g_game.scratch.tmp[0] = xmin_lo;
	g_game.actor_sys.cull_skip = 1;
	if((a->x & 0x8000) != 0 && (u8)a->x < xmin_lo) {
		FUN_35f7();
		return 1;
	}
	return 0;
}

/*
 * FUN_1bbe - guest $1BBE. Copy HPOS/VPOS from ($F6) onto ($3D).
 * Dragon segments use this to trail the next $2F/$30 in the chain.
 */
void FUN_1bbe(void)
{
	actor_copy_xy(cur_actor(), (Actor *)f6_ptr());
}

/*
 * FUN_1be0 - guest $1BE0. Spawn `count` objects of `type` at current ($3D)
 * xy via FUN_347d + FUN_1bad. Used by t$3B to birth t$3C tentacles.
 * Returns 1=SEC (stopped on alloc fail), 0=CLC all spawned.
 */
byte FUN_1be0(byte count, byte type)
{
	FUN_347d(type);
	if(f6_hi() == 0)
		return 1;
	FUN_1bad();
	count = (byte)(count - 1);
	if(count != 0)
		return FUN_1be0(count, type);
	return 0;
}

/*
 * FUN_1bf5 - guest $1BF5. flags1 (+$01) |= $04 (mouth vulnerable latch FX).
 */
static void FUN_1bf5(void)
{
	Actor *a = cur_actor();

	a->sprctl1 = (u8)(a->sprctl1 | 4);
}

/*
 * FUN_1bfe - guest $1BFE. A=score, Y=hp field. RNG>=$C8 skip (CLC).
 * If HP==0: SEC (already dead). Else DEC HP, score, optional $3058 sparks.
 * The spark offsets are SBC #$10 with no SEC: the y one always borrows (it
 * follows BCC), the x one borrows unless $1B19's high add carried.
 * Returns 1=SEC (kill), 0=CLC (still alive / skipped).
 */
byte FUN_1bfe(byte score, byte hp_off)
{
	byte *obj = GUEST_PTR(cur_addr());
	byte hp;
	byte carry;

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
	carry = FUN_1b19((byte)((FUN_1fa0() & 0x31) - 0x11));
	FUN_1b1d((byte)((FUN_1fa0() & 0x31) - 0x11 + carry));
	return 0;
}

/*
 * FUN_1faf - guest $1FAF PRNG (ANEX tentacle jitter).
 * INC $5F; on wrap INC $60&$7F; A = ($5F) EOR $5F EOR $60.
 * Landmine: the "table" is all of RAM $0000-$7FFF, one byte a call, so it
 * reads through game_peek: zero page that g_ram only copies must come from
 * g_game. While the pointer crosses the stack page ($0100-$01FF) the port
 * draws other numbers than the guest; no port can match the 6502 stack.
 */
byte FUN_1faf(void)
{
	ushort p;
	byte v;

	g_game.rng.walk_lo = (byte)(g_game.rng.walk_lo + 1);
	if(g_game.rng.walk_lo == 0)
		g_game.rng.walk_hi = (byte)((g_game.rng.walk_hi + 1) & 0x7f);
	p = (ushort)(g_game.rng.walk_lo | ((ushort)g_game.rng.walk_hi << 8));
	v = (byte)(game_peek(p) ^ g_game.rng.walk_lo ^ g_game.rng.walk_hi);
	return g_feed_1faf ? g_feed_1faf(v) : v;
}

/*
 * ai_pipe_1fe9 - guest t$73/$74 JMP $1FE9; t$70 @$81E0 -> $2831 (VSIZ latch
 * from +$1F then $1FE9). Lethal solid / flame hazard  -  not breakable.
 */
void ai_pipe_1fe9(void)
{
	Actor *a = cur_actor();
	u8 n;

	/* $2837 body when entered via $2831 (t$70) */
	if(a->type == 0x70) {
		n = a->u.t70_pipe.vsize_hi;
		if(n != 0) {
			a->u.t70_pipe.vsize_hi = 0;
			a->vsize = (u16)((a->vsize & 0x00ff) | (n << 8));
			a->ext[2] = n;
		}
	}
	FUN_1fe9();
}

/*
 * FUN_2253 - guest $2253: FUN_2269(a), x times.
 */
static void FUN_2253(byte a, byte x)
{
	FUN_2269(a);
	if(--x != 0)
		FUN_2253(a, x);
}

/*
 * FUN_2289 - guest $2289. RNG gate when $63==0, then $2294 bump.
 */
byte FUN_2289(void)
{
	if(g_game.session.difficulty == 0) {
		if(FUN_1fa0() >= 0x28)
			return 0;
	}
	return goz_player_bump_2294();
}

/* Guest $22E8 - kill player (grab/off-screen): $67=$10=2, SKIP, $1B=1. */
static void goz_22e8(void)
{
	ushort pl = player_addr();

	g_game.session.damage = 2;
	g_game.session.coda_timer = 2;
	if(pl < GOZ_POOL_BASE || pl >= GOZ_POOL_END)
		pl = goz_find_player();
	if(pl != 0) {
		RAM(pl + 0x1f) = 1;
		RAM(pl + 1) = (byte)(RAM(pl + 1) | 4);
	}
	g_game.session.exit_armed = 1;
}

/*
 * FUN_22dc - guest $22DC. Harsh sucker bite: FUN_1CAD #$06 x3, then
 * falls into $22E8, the instant kill.
 */
static void FUN_22dc(void)
{
	int i;

	for(i = 0; i < 3; i++)
		FUN_1cad(6);
	goz_22e8();
}

/*
 * FUN_2314 - guest $2314. If FUN_2349 hit: FUN_1CAD #0 + FUN_217C x2.
 */
static void FUN_2314(void)
{
	if(FUN_2349() == 0)
		return;
	FUN_1cad(0);
	FUN_217c();
	FUN_217c();
}

/*
 * ai_seafloor_2311 - guest @$2311 (YARB t$64 via template $7E84 JMP).
 * Not $1750 scroll-cancel -- floor scrolls with the world.
 *   JSR $1FFF (laser vs solid), then falls into $2314: on a $2349 hit,
 *   SFX #$00 and a soft shove x2 (lighter than $2294 damage)
 * Stagger is spawn X/Y only; all live tiles CTL0=$85 (no H/VFLIP mix).
 */
void ai_seafloor_2311(void)
{
	(void)FUN_1fff();
	FUN_2314();
}

/* Guest $2391: $F6 = ($3D)+$17/$18 back link. */
static void goz_2391(void)
{
	u16 back = actor_prev(cur_addr());

	set_f6_addr(back);
}

/*
 * FUN_239d - guest $239D. Like $23A1 but follows back link +$17/+18.
 */
byte FUN_239d(void)
{
	ushort cur = f6_addr();
	ushort back = actor_prev(cur);

	set_f6_addr(back);
	return (byte)(back == 0);
}

/*
 * FUN_23d4 - guest $23D4. Like $23EE but keep walking back-links until
 * type A matches (does not abort on non-$07). t$36 body - mouth.
 * Returns 0=CLC found, 1=SEC miss.
 */
byte FUN_23d4(byte param_1)
{
	ushort cur;
	int guard;

	g_game.scratch.find_type = param_1;
	goz_2391();
	if(f6_hi() == 0)
		return 1;

	for(guard = 0; guard < 64; guard++) {
		cur = f6_addr();
		if(cur == 0 || cur < GOZ_POOL_BASE || cur >= GOZ_POOL_END)
			return 1;
		if(RAM(cur + 2) == g_game.scratch.find_type)
			return 0;
		if(FUN_239d() != 0)
			return 1;
	}
	return 1;
}

/*
 * FUN_23ee - guest $23EE. Find type A walking back-links from ($3D).
 * $2391 then loop: match -> CLC; type $07 -> $239D continue; else SEC.
 * Returns 0=CLC found ($F6 on match), 1=SEC miss. Used by t$5E -> head.
 */
byte FUN_23ee(byte param_1)
{
	ushort cur;
	byte t;
	int guard;

	g_game.scratch.find_type = param_1;
	goz_2391();
	if(f6_hi() == 0)
		return 1;

	for(guard = 0; guard < 64; guard++) {
		cur = f6_addr();
		if(cur == 0 || cur < GOZ_POOL_BASE || cur >= GOZ_POOL_END)
			return 1;
		t = RAM(cur + 2);
		if(t == g_game.scratch.find_type)
			return 0;
		if(t != 0x07)
			return 1;
		if(FUN_239d() != 0)
			return 1;
	}
	return 1;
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
		if(f6_hi() == 0)
			return 1;
		cur = f6_addr();
		if(cur == 0)
			return 1;
		t = RAM(cur + 2);
		if(t == g_game.scratch.find_type)
			return 0;
		if(t != 0x07)
			return 1;
		if(FUN_23a1() != 0)
			return 1;
	}
}

static byte goz_240c(byte type)
{
	g_game.scratch.find_type = type;
	FUN_2385();
	return goz_2411();
}

/*
 * goz_2442 - guest $2442. Octant aim then 2x LUT step toward player.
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
	dir = (byte)(g_game.aim.dir & 7);
	FUN_1b02((byte)(s_dx[dir] << 1));
	FUN_1afe((byte)(s_dy[dir] << 1));
}

/*
 * goz_248a - guest $248A: $24A8 aim ($3D toward ($3F)), then ($39) =
 * +$19/+$1A face table, $49/$48 = word [$C4*2] (hi first), JMP $2772.
 * The table index is not clamped; ($39) stays set for the guest's readers.
 */
static void goz_248a(void)
{
	Actor *a = cur_actor();
	u8 idx;

	(void)goz_24a8();
	g_game.scratch.ptr = (u16)(a->priv_19[0] | (u16)a->priv_19[1] << 8);
	idx = (u8)(g_game.aim.dir << 1);
	g_game.scratch.image[1] = RAM(g_game.scratch.ptr + idx);
	g_game.scratch.image[0] = RAM(g_game.scratch.ptr + (u8)(idx + 1));
	FUN_2772();
}

/*
 * goz_256b - guest $256B. Fold signed X/Y (ASR until both in
 * {-4..3}) into 6-bit index; $C4 = $259D[idx]. Used by $2522. Each fold
 * re-enters $256B (BRA at $2587).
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
	byte xa = (byte)(x & 0xfc);
	byte ya = (byte)(y & 0xfc);
	byte idx;

	if(!((xa == 0 || xa == 0xfc) && (ya == 0 || ya == 0xfc))) {
		goz_256b((byte)((char)x >> 1), (byte)((char)y >> 1));
		return;
	}
	idx = (byte)(((x << 3) | (y & 7)) & 0x3f);
	g_game.aim.dir = s_259d[idx];
}

/*
 * goz_2522 - guest $2522. Face/mode for t$45 (and peers).
 * X/Y in: caller passes vel (+$1F) and (+$23 ASR 4). $256B -> $C4;
 * $39/$3A = (+$19) always; if $C4==$10 RTS (keep SPRIMAGE). Else (+$19) face-table[$2557,$C4]
 * -> $2772 SPRIMAGE, and CTL0 = (CTL0&$CF)|$2567[$C4>>2].
 *
 * Template mode is $14D8 (empty). Without this, soft-Suzy fails and
 * PC falls back to a purple debug rect (gears_t45 img $7C2C).
 */
static void goz_2522(u8 x_vel, u8 y_fold)
{
	static const u8 s_2557[16] = {
		0x00, 0x02, 0x04, 0x06, 0x08, 0x06, 0x04, 0x02,
		0x00, 0x02, 0x04, 0x06, 0x08, 0x06, 0x04, 0x02
	};
	static const u8 s_2567[4] = { 0x00, 0x10, 0x30, 0x20 };
	Actor *a = cur_actor();
	u16 tab;
	u8 c4, off, ctl_i;

	goz_256b(x_vel, y_fold);
	tab = (u16)(a->priv_19[0] | ((u16)a->priv_19[1] << 8));
	g_game.scratch.ptr = tab;
	c4 = g_game.aim.dir;
	if(c4 == 0x10)
		return;
	if(c4 > 0x0f)
		c4 = 0x0f;

	if(tab < 0x6000 || tab >= 0xa000)
		return;

	off = s_2557[c4];
	g_game.scratch.image[1] = RAM(tab + off);
	g_game.scratch.image[0] = RAM(tab + off + 1);
	FUN_2772();

	ctl_i = (u8)(c4 >> 2);
	if(ctl_i > 3)
		ctl_i = 3;
	a->sprctl0 = (u8)((a->sprctl0 & 0xcf) | s_2567[ctl_i]);
}

/* Guest $25DD: +$1F dir 0..7 -> $25EF dx / $25F7 dy via $1B02/$1AFE. */
static void goz_25dd(void)
{
	u8 dir = (u8)(cur_actor()->u.t39_shot.dir & 7);

	FUN_1b02(g_ram[(ushort)(0x25ef + dir)]);
	FUN_1afe(g_ram[(ushort)(0x25f7 + dir)]);
}

/*
 * FUN_2762 - guest $2762. $F6/$F7 = type record ($4A) + A.
 */
void FUN_2762(byte a_off)
{
	ushort p = (ushort)((ushort)g_game.actor_sys.type_rec + a_off);

	set_f6_addr(p);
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
static void FUN_27e2(void)
{
	Actor *a = cur_actor();
	u8 n;
	u8 i;
	u8 base[4];

	n = a->u.scale_latch.scale;
	if(n == 0)
		return;
	a->u.scale_latch.scale = 0;
	a->hsize = (u16)((a->hsize & 0x00ff) | ((u16)n << 8)); /* HSIZ hi */
	a->vsize = (u16)((a->vsize & 0x00ff) | ((u16)n << 8)); /* VSIZ hi */

	for(i = 0; i < 4; i++) {
		base[i] = ((u8 *)a)[(u8)(0x1b + i)];
		g_game.scratch.ext_base[i] = base[i];
	}

	while(n > 1) {
		n = (u8)(n - 1);
		for(i = 0; i < 4; i++)
			((u8 *)a)[(u8)(0x1b + i)] =
				(u8)(((u8 *)a)[(u8)(0x1b + i)] + base[i]);
	}
}

/*
 * FUN_27dc - guest $27DC, the AI of t$6D (ZORT @$7EE5 JMPs here): a
 * lethal solid sized by its spawn parameter.
 */
void FUN_27dc(void)
{
	FUN_27e2();
	FUN_1fe9();
}

/*
 * goz_284c - guest $284C. Copy type_rec[A..A+3] -> object +$1B..+$1E.
 */
static void goz_284c(byte a_off)
{
	byte *obj = GUEST_PTR(cur_addr());
	ushort src = (ushort)((ushort)g_game.actor_sys.type_rec + a_off);
	byte i;

	for(i = 0; i < 4; i++)
		obj[(byte)(0x1b + i)] = RAM(src + i);
}

/*
 * goz_2913 - guest $2913. A = signed step of (player[pos]+off - obj[pos])/4
 * when close (hi 0/$FF), else clamp +/-$40. Used by $28ED spring float.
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
 * goz_28f5 - guest $28F5. Spring ($3D) toward ($F6)+ (dx,dy) via $2913.
 * Target X hi bit7 (off the left): X-10 instead ($28E8 JMP $1B02 #$F6).
 * Used by t$0F to track container t$1E.
 */
static void goz_28f5(byte dx, byte dy)
{
	ushort base = f6_addr();
	byte *target;
	byte *obj;

	g_game.aim.spring_dx = dx;
	g_game.aim.spring_dy = dy;
	if(base < GOZ_POOL_BASE || base >= GOZ_POOL_END || f6_hi() == 0)
		return;
	if((RAM(base + 8) & 0x80) != 0) {
		FUN_1b02(0xf6);
		return;
	}
	target = GUEST_PTR(base);
	obj = GUEST_PTR(cur_addr());
	FUN_1b02(goz_2913(target, obj, dx, 7));
	FUN_1afe(goz_2913(target, obj, dy, 9));
}

/*
 * goz_28ed - guest $28ED. Spring current ($3D) toward player ($3F)+ (X,Y):
 * ($F6) = player, then falls into $28F5.
 * Pickup weapons call twice per frame (stronger pull / wall jam).
 */
static void goz_28ed(byte dx, byte dy)
{
	ushort pl;

	pl = player_addr();
	if(pl < GOZ_POOL_BASE || pl >= GOZ_POOL_END)
		pl = goz_find_player();
	if(pl == 0)
		return;
	set_f6_addr(pl);
	goz_28f5(dx, dy);
}

/*
 * FUN_310e - guest $310E. (rng & $CE) - $CF, then if N: INC.
 * With A=3 -> $CE=3 $CF=2: returns about -1..+1.
 */
static byte goz_310e(void)
{
	byte a = (byte)(FUN_1fa0() & g_game.scratch.jitter_mask);

	a = (byte)(a - g_game.scratch.jitter_half); /* guest SEC SBC */
	if((char)a < 0)
		a = (byte)(a + 1);
	return a;
}

/*
 * FUN_30dd - guest $30DD. A=amp mask, X=rng gate.
 * Rarely nudge +$1F/+$20 via $310E; always Y+=+$20, X+=+$1F (tail $1B02).
 */
static void goz_30dd(u8 a_mask, u8 x_mask)
{
	Actor *a = cur_actor();

	g_game.scratch.tmp[0] = x_mask;
	g_game.scratch.jitter_mask = a_mask;
	g_game.scratch.jitter_half = (u8)((u8)(a_mask + 1) >> 1);
	if((FUN_1fa0() & x_mask) == 0) {
		a->u.t32_ship.drift_x = (u8)(a->u.t32_ship.drift_x + goz_310e());
		a->u.t32_ship.drift_y = (u8)(a->u.t32_ship.drift_y + goz_310e());
	}
	FUN_1afe(a->u.t32_ship.drift_y);
	FUN_1b02(a->u.t32_ship.drift_x);
}

/*
 * FUN_311A - guest $311A. Back-link parent; Z if type==$07 (explosion).
 * Port: also $0B (laser death FX) and freed so tentacles fade after head
 * $1FC9->$1F93 (guest CMP #$07 alone would miss type=$0B).
 * Returns 1 if parent is dead (fade), 0 if still alive.
 */
static byte FUN_311a(void)
{
	ushort back;
	byte t;

	goz_2391();
	back = f6_addr();
	if(back < GOZ_POOL_BASE || back >= GOZ_POOL_END)
		return 1;
	if(actor_is_free(back))
		return 1;
	t = f6_ptr()[2];
	return (byte)(t == 0x07 || t == 0x0b);
}

/*
 * goz_313c - guest $313C. A <<= 4 into lo + $46 hi (Suzy scale word).
 */
static u16 goz_313c(byte a)
{
	u16 w = (u16)((u16)a << 4);

	g_game.scratch.tmp[0] = (byte)(w >> 8);
	return w;
}

/*
 * FUN_3124 - guest $3124. Write HSIZ word (+$0B/+0C) from A via $313C.
 * Tentacle fade: thin HSIZ each countdown tick.
 */
static void FUN_3124(u8 a)
{
	cur_actor()->hsize = goz_313c(a);
}

/*
 * FUN_312F - guest $312F. Write VSIZ word (+$0D/+0E) from A via $313C.
 * Tentacle breathe: vertical grow/shrink only.
 */
static void FUN_312f(u8 a)
{
	cur_actor()->vsize = goz_313c(a);
}

/* Guest $315E: A=H/VSIZ lo, X=hi -> obj +$0B..+$0E. */
static void FUN_315e(u8 lo, u8 hi)
{
	Actor *a = cur_actor();

	a->hsize = (u16)(lo | (hi << 8));
	a->vsize = (u16)(lo | (hi << 8));
}

/* Guest $3170: like $315E but write child ($F6). */
static void FUN_3170(byte lo, byte hi)
{
	byte *child = f6_ptr();

	child[0x0b] = lo;
	child[0x0d] = lo;
	child[0x0c] = hi;
	child[0x0e] = hi;
}

/*
 * FUN_31fc - guest $31FC. Y = phase field; INC & $0F -> phase; HSIZ/VSIZ lo
 * from $3213/$321B (16-entry breathe tables). Blobs use +$1F; t$62 chase +$22.
 */
void FUN_31fc(u8 phase_off)
{
	static const u8 s_hsiz_lo[16] = {
		0, 10, 15, 30, 50, 70, 90, 100, 100, 90, 70, 50, 30, 15, 10, 0
	};
	static const u8 s_vsiz_lo[16] = {
		100, 90, 70, 50, 30, 15, 10, 0, 0, 10, 15, 30, 50, 70, 90, 100
	};
	Actor *a = cur_actor();
	u8 phase = (u8)((((u8 *)a)[phase_off] + 1) & 0x0f);

	((u8 *)a)[phase_off] = phase;
	a->hsize = (u16)((a->hsize & 0xff00) | s_hsiz_lo[phase]);
	a->vsize = (u16)((a->vsize & 0xff00) | s_vsiz_lo[phase]);
}

/*
 * goz_32b6 - guest $32B6. Spawn type A inserted before player ($3F as $3D),
 * then restore $3D and FUN_1bad (parent xy -> child). 0=CLC ok, 1=SEC fail.
 */
static byte goz_32b6(byte type)
{
	ushort saved = cur_addr();

	set_cur_addr(player_addr());
	FUN_347d(type);
	set_cur_addr(saved);
	if(f6_hi() == 0)
		return 1;
	FUN_1bad();
	return 0;
}

/*
 * goz_32d4 - guest $32D4. Suzy MATH: size word $B5:$B6 x A -> A = mid byte
 * (product >> 8). Used by NEAR heart for hitbox fill / blood spawn offsets.
 */
static byte goz_32d4(byte factor)
{
	ushort size = g_game.scratch.size;

	return (byte)(((unsigned long)size * (unsigned long)factor) >> 8);
}

/*
 * ai_death_6744 - guest t$0B @$6744. DEC +$1F; free via FUN_35f7 at 0.
 */
void ai_death_6744(void)
{
	Actor *a = cur_actor();
	u8 t = a->u.t0b_death.countdown;

	if(t == 0)
		return;
	t = (u8)(t - 1);
	a->u.t0b_death.countdown = t;
	if(t == 0)
		FUN_35f7();
}

/*
 * ai_t0a_6761 - guest t$0A @$6761, installed on every stage: killable
 * for 0 points, contact damage, X-8 per tick. Never seen spawned.
 */
void ai_t0a_6761(void)
{
	if(FUN_1fc9(0))
		return;
	FUN_2289();
	FUN_1b02(0xf8);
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
	Actor *a = cur_actor();
	u8 flags;
	u8 slot;
	u8 child_val;

	if((g_game.camera.scroll_gate & 2) != 0) {
		FUN_35f7();
		return;
	}
	FUN_261f();

	if(a->u.t08_spawner.timer != 0) {
		a->u.t08_spawner.timer = (u8)(a->u.t08_spawner.timer - 1);
		return;
	}

	a->u.t08_spawner.timer = a->u.t08_spawner.period;
	flags = a->u.t08_spawner.flags;
	if((flags & 0x80) != 0) {
		u8 r = FUN_1fa0();
		r = (u8)(r & a->u.t08_spawner.period);
		a->u.t08_spawner.timer = (u8)(r + a->u.t08_spawner.rand_base);
	}
	if((flags & 0x40) != 0)
		DAT_35f6 = 1;

	if(FUN_1b34(a->u.t08_spawner.child_type, 0, 0) != 0) {
		DAT_35f6 = 0;
		goto post_emit;
	}
	DAT_35f6 = 0;

	slot = (u8)(flags & 0x3F);
	if(slot != 0x3F) {
		child_val = a->u.t08_spawner.child_val;
		f6_ptr()[slot] = child_val;
	}

post_emit:
	if(a->u.t08_spawner.total == a->u.t08_spawner.count) {
		FUN_35f7();
		return;
	}
	a->u.t08_spawner.count = (u8)(a->u.t08_spawner.count + 1);
}

/*
 * ai_scale_6cc8 - guest t$00 AI @$6CC8 (was mislabeled as bomb).
 * DEC +$1F; while >=0 write HSIZ/VSIZ lo from LUTs $2FFD/$3003/$3006+$300F
 * by +$20; $FF..$FD clear a pen; else FUN_35f7. Scale pulse only.
 */
void ai_scale_6cc8(void)
{
	Actor *a = cur_actor();
	u8 t;
	u8 x;
	u8 v;
	u8 kind;

	t = a->u.t07_scale.timer - 1;
	a->u.t07_scale.timer = t;
	if((s8)t >= 0) {
		x = t;
		kind = a->u.t07_scale.kind;
		if(kind == 0) {
			v = g_ram[(u16)(0x2FFD + x)];
			a->hsize = (u16)((a->hsize & 0xff00) | v);
			a->vsize = (u16)((a->vsize & 0xff00) | v);
		}
		else if(kind == 1) {
			v = g_ram[(u16)(0x3003 + x)];
			a->hsize = (u16)((a->hsize & 0xff00) | v);
			a->vsize = (u16)((a->vsize & 0xff00) | v);
		}
		else {
			v = g_ram[(u16)(0x3006 + x)];
			a->hsize = (u16)((a->hsize & 0xff00) | v);
			a->vsize = (u16)((a->vsize & 0xff00) | v);
			v = g_ram[(u16)(0x300F + x)];
			a->vsize = (u16)((a->vsize & 0x00ff) | (v << 8));
			a->hsize = (u16)((a->hsize & 0x00ff) | (v << 8));
		}
		return;
	}
	if(t >= 0xFD) {
		x = (u8)(t - 0xFD + 0x0F);
		((u8 *)a)[x] = 0;
		return;
	}
	FUN_35f7();
}

/*
 * ai_final_96 - guest t$96 @$7508 (final twin-brain boss, stage $39).
 * Anti-cull + $0A=$07. +$1F!=0: stub (DEC A; at 0 FUN_2326  -  bypasses
 * godmode). Death +$21: debris; at 0 fade $13/$AD, $2F=$05, free twin + self.
 * Alive: path @$13 -> +$22; Y<$BB arms chase (+$23); twin sync X+1;
 * even frames spawn cart-loaded t$2D chain balls; HP +$20 laser (exhaust
 * throttled); bump; if $10&&!$82 write ending $7C..$7F.
 */
void ai_final_96(void)
{
	Actor *a = cur_actor();
	u8 n;
	u8 r;
	u16 saved;

	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);
	g_game.camera.scroll_gate = 7;

	n = a->u.t96_final.stub_count;
	if(n != 0) {
		/* Guest: DEC A / BNE RTS / JSR $2326 - does not STA back. */
		n = (u8)(n - 1);
		if(n == 0)
			FUN_2326();
		return;
	}

	n = a->u.t96_final.death_timer;
	if(n != 0) {
		n = (u8)(n - 1);
		a->u.t96_final.death_timer = n;
		if(n == 0) {
			g_game.session.xfer_timer = 0x12;
			g_game.session.dock_flags = 0xb0;
			g_game.session.stage = 5;
			if(FUN_23d4(0x96) == 0)
				FUN_362a();
			FUN_35f7();
			return;
		}
		if(FUN_3031() == 0) {
			FUN_1b19((u8)((FUN_1fa0() & 0x1f) ^ 0xff));
			r = (u8)(FUN_1fa0() & 0x3f);
			/* guest SEC before SBC #$20 */
			FUN_1b1d((u8)(r - 0x20));
		}
		FUN_2269(0x99);
		/* fall through - guest continues after score */
	}

	if(a->u.t96_final.chasing != 0) {
		(void)FUN_1cad(0x0d);
		goz_2458();
	} else {
		FUN_262f(0x13);
		if(g_game.path.event != 0)
			a->u.t96_final.path_mode = g_game.path.event;
	}

	if((u8)a->y < 0xbb)
		a->u.t96_final.chasing = 1;

	(void)FUN_23d4(0x96);
	FUN_1bad();
	FUN_1b1d(1);

	if(a->u.t96_final.path_mode != 0 && a->u.t96_final.chasing == 0 &&
		(g_game.camera.frame & 1) == 0) {
		u16 child;

		saved = cur_addr();
		set_cur_addr(player_addr());
		FUN_3420(0x2d);
		set_cur_addr(saved);
		child = (u16)f6_addr();
		/* FUN_3420 leaves $F7=tmpl on alloc fail - require live t$2D slot. */
		if(child >= GOZ_POOL_BASE && child < GOZ_POOL_END &&
			RAM(child + 2) == 0x2d &&
			!actor_is_free(child)) {
			FUN_1bad();
			r = (u8)(FUN_1fa0() & 0x1f);
			FUN_1b1d((u8)(r - 0x10));
			FUN_1b19(0xfb);
			f6_ptr()[0x24] = 1;
			(void)FUN_23d4(0x96);
			do {
				r = (u8)(FUN_1fa0() & 0x0f);
			} while(r == 0);
			r = (u8)(r | 0x60);
			a->pal[3] = r;
			f6_ptr()[0x12] = r;
		}
	}

	goz_284c(0x0b);
	if(g_game.session.coda_timer == 0 && FUN_1fff() != 0) {
		if(g_game.box.hit_type != 2 || (g_game.camera.frame & 7) == 0) {
			FUN_2269(0x99);
			(void)FUN_3031();
			(void)FUN_1cad(0x0a);
			n = (u8)(a->u.t96_final.hp - 1);
			a->u.t96_final.hp = n;
			if(n == 0)
				a->u.t96_final.death_timer = 0x1e;
		}
	}

	goz_284c(0x0f);
	(void)FUN_1fff();
	FUN_2289();

	if(g_game.session.coda_timer != 0 && g_game.session.lives == 0) {
		g_game.password.saved[3] = 0x0a;
		g_game.password.saved[2] = 0x02;
		g_game.password.saved[1] = 0x07;
		g_game.password.saved[0] = 0;
	}
}

/*
 * ai_rock_7537 - guest t$2A @$7537 (ROXX rock).
 * Script arm +$22: clear, pick Yvel from $339F[rand&3], Xvel=(rand&1)-1
 * (0=still, $FF=float left). Hit via $1FFF: gen +$1F==4 -> explode+$50+free;
 * else spawn sibling t$2A, perturb +/-vels, INC gen both, shrink H/VSIZ +
 * extents ($33BF/$33C3/$33C8), flip CTL0 bits, score $25, optional t$07 FX.
 * Alive: bump + apply +$20/+ $21.
 */
void ai_rock_7537(void)
{
	static const u8 s_rock_yvel[4] = { 0xff, 0x00, 0x00, 0x01 };
	static const u8 s_rock_hsiz_lo[5] = { 0xfe, 0xcc, 0x99, 0x80, 0x66 };
	static const u8 s_rock_hsiz_hi[5] = { 0x66, 0x00, 0x00, 0x00, 0x00 };
	static const u8 s_rock_ext[5] = { 0x0b, 0x08, 0x07, 0x05, 0x02 };
	Actor *a = cur_actor();
	u8 *child;
	u8 gen;
	u8 i;
	u8 d;
	u8 val;

	if(a->u.t2a_rock.arm != 0) {
		a->u.t2a_rock.arm = 0;
		a->u.t2a_rock.vel_y = s_rock_yvel[FUN_1fa0() & 3];
		a->u.t2a_rock.vel_x = (u8)((FUN_1fa0() & 1) - 1);
	}

	if(FUN_1fff() != 0) {
		if(a->u.t2a_rock.gen == 4) {
			(void)FUN_3058();
			FUN_2269(0x50);
			FUN_35f7();
			return;
		}

		if(FUN_1b34(0x2a, 0, 0) != 0) {
			set_f6_addr(cur_addr());
		}
		child = f6_ptr();

		d = (u8)((FUN_1fa0() & 7) - 3);
		g_game.scratch.tmp[0] = d;
		val = a->u.t2a_rock.vel_x;
		a->u.t2a_rock.vel_x = (u8)(val + d);
		child[0x20] = (u8)(val - d);

		d = (u8)((FUN_1fa0() & 7) - 3);
		g_game.scratch.tmp[0] = d;
		val = a->u.t2a_rock.vel_y;
		a->u.t2a_rock.vel_y = (u8)(val + d);
		child[0x21] = (u8)(val - d);

		gen = (u8)(a->u.t2a_rock.gen + 1);
		a->u.t2a_rock.gen = gen;
		child[0x1f] = gen;
		if(gen > 4)
			gen = 4;

		val = s_rock_hsiz_lo[gen];
		a->hsize = (u16)((a->hsize & 0xff00) | val);
		child[0x0b] = val;
		a->vsize = (u16)((a->vsize & 0xff00) | val);
		child[0x0d] = val;
		val = s_rock_hsiz_hi[gen];
		a->hsize = (u16)((a->hsize & 0x00ff) | (val << 8));
		child[0x0c] = val;
		a->vsize = (u16)((a->vsize & 0x00ff) | (val << 8));
		child[0x0e] = val;

		val = s_rock_ext[gen];
		for(i = 0; i < 4; i++) {
			((u8 *)a)[(u16)(0x1b + i)] = val;
			child[(u16)(0x1b + i)] = val;
		}

		a->sprctl0 = (u8)(a->sprctl0 ^ (u8)((FUN_1fa0() << 2) & 0x30));
		child[0] = (u8)(child[0] ^ (u8)((FUN_1fa0() << 2) & 0x30));

		(void)FUN_1cad(0);
		FUN_2269(0x25);

		FUN_3420(7);
		if(f6_hi() != 0) {
			FUN_1bad();
			f6_ptr()[0x20] = 1;
		}
	}

	FUN_2289();
	FUN_1b02(a->u.t2a_rock.vel_x);
	FUN_1afe(a->u.t2a_rock.vel_y);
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
 * ai_zeta_8b - guest t$8B @$7549 (ZETA side platform / generator).
 * Anti-cull. When $0C (boss-dead latch): DEC +$25 HP; at 0 score $99,
 * triple explode debris, JMP $1F93.
 * Alive: palette; when Xhi==0 and Xlo<$A0 write $0A=$07 (scroll stop for
 * t$8E). Dual $284C+$1FE9 solids. Fire timers spawn t$50 / t$60; CTL0
 * VFLIP phase also tries t$8F (type often unloaded until cart fill).
 */
void ai_zeta_8b(void)
{
	Actor *a = cur_actor();
	u8 n;

	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);

	if(g_game.session.boss_dead != 0) {
		n = (u8)(a->u.t8b_zeta.hp - 1);
		a->u.t8b_zeta.hp = n;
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
	if((g_game.camera.frame & 1) == 0)
		FUN_1c55(0x0d, 0x0f);

	if((u8)(a->x >> 8) == 0 && (u8)a->x < 0xa0) {
		g_game.camera.scroll_gate = 7;
	}

	goz_284c(0x1b);
	FUN_1fe9();
	goz_284c(0x1f);
	FUN_1fe9();

	if((a->sprctl0 & 0x10) != 0) {
		/* VFLIP bank: t$50 + optional t$8F */
		n = (u8)(a->u.t8b_zeta.shot_timer - 1);
		a->u.t8b_zeta.shot_timer = n;
		if(n == 0) {
			a->u.t8b_zeta.shot_timer = a->u.t8b_zeta.shot_period;
			if(FUN_1b42(0x50, 0xe9, 0x31) == 0) {
				f6_ptr()[0x1f] = 2;
				f6_ptr()[0] = (u8)(f6_ptr()[0] ^ 0x30);
			}
		}
		n = (u8)(a->u.t8b_zeta.aux_timer - 1);
		a->u.t8b_zeta.aux_timer = n;
		if(n == 0) {
			a->u.t8b_zeta.aux_timer = a->u.t8b_zeta.aux_period;
			(void)FUN_1b42(0x8f, 0x90, 0x13);
		}
		return;
	}

	/* upright bank: t$50 + dual t$60 */
	n = (u8)(a->u.t8b_zeta.shot_timer - 1);
	a->u.t8b_zeta.shot_timer = n;
	if(n == 0) {
		a->u.t8b_zeta.shot_timer = a->u.t8b_zeta.shot_period;
		if(FUN_1b42(0x50, 0xe9, 0xcf) == 0) {
			f6_ptr()[0x1f] = 2;
			f6_ptr()[0] = (u8)(f6_ptr()[0] ^ 0x20);
		}
	}
	n = (u8)(a->u.t8b_zeta.pod_timer - 1);
	a->u.t8b_zeta.pod_timer = n;
	if(n == 0) {
		a->u.t8b_zeta.pod_timer = a->u.t8b_zeta.pod_period;
		if(FUN_1b42(0x60, 0x90, 0xed) == 0)
			f6_ptr()[0x1f] = 0xfd;
	}
	n = (u8)(a->u.t8b_zeta.aux_timer - 1);
	a->u.t8b_zeta.aux_timer = n;
	if(n == 0) {
		a->u.t8b_zeta.aux_timer = a->u.t8b_zeta.aux_period;
		if(FUN_1b42(0x60, 0x9c, 0xed) == 0) {
			f6_ptr()[0x1f] = 0xfe;
			FUN_1b1d(0xd9);
		}
	}
}

/*
 * ai_floor_755d - guest t$29 (EBYX @$755D / TRAX @$75A5).
 * Mid-screen path divider. Palette $1C55(5,7). If +$1F!=0: inert RTS.
 * Else: $2294 x3 (no RNG gate  -  stacks knock/$67 to kill in one touch)
 * then JMP $1FE9. Explains retail "no bounce, instant death" into the
 * floor strip. Cart body identical; AI PC relocates per stage.
 */
void ai_floor_755d(void)
{
	Actor *a = cur_actor();

	FUN_1c55(5, 7);
	if(a->u.t29_floor.inert != 0)
		return;
	(void)goz_player_bump_2294();
	(void)goz_player_bump_2294();
	(void)goz_player_bump_2294();
	FUN_1fe9();
}

/*
 * ai_spike_759b - guest t$3F @$759B (STAB urchin spike).
 * INC $65; Y-band cull; step diagonal from SPRCTL0:
 *   bit5 HFLIP -> X ?5 else +5; bit4 VFLIP -> Y +5 else ?5
 * (urchin only toggles HFLIP, so spikes fly up-left / up-right from
 * the spiked shell side). Bump; $1FC9 #$07.
 */
void ai_spike_759b(void)
{
	Actor *a = cur_actor();
	u8 flags;
	u8 step;

	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);

	if((a->y >> 8) == 0) {
		if((u8)a->y < 0x8e) {
			FUN_35f7();
			return;
		}
	} else if((u8)a->y >= 0x71) {
		FUN_35f7();
		return;
	}

	flags = a->sprctl0;
	step = 5;
	if((flags & 0x20) != 0)
		step = 0xfb;
	FUN_1b02(step);
	step = 5;
	if((flags & 0x10) == 0)
		step = 0xfb;
	FUN_1afe(step);
	FUN_2289();
	s_walk_abort = FUN_1fc9(7);
}

/*
 * ai_eye_75bd - guest t$3B @$75BD (ANEX boss eye).
 * Every frame: STA $0A=#5 (bit0+bit2  -  stops script + listwalk scroll).
 * Publish xy to $D7/$D8/$D9 for arms. If +$1F!=0: spawn that many t$3C
 * via $1BE0 then RTS. Else drift/path; FUN_1FFF kill clears $0A.
 */
void ai_eye_75bd(void)
{
	Actor *a = cur_actor();
	u8 n;
	u8 bits;

	bits = (u8)((FUN_1fa0() << 2) & 0x30);
	a->sprctl0 = (u8)(a->sprctl0 ^ bits);

	g_game.camera.scroll_gate = 5;

	g_game.scratch.eye_x = (u8)a->x;
	g_game.scratch.eye_y = a->y;

	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);

	n = a->u.t3b_eye.spawn_count;
	if(n != 0) {
		a->u.t3b_eye.spawn_count = 0;
		(void)FUN_1be0(n, 0x3c);
		return;
	}

	if(a->u.t3b_eye.on_path != 0)
		FUN_262f(0x10);
	else {
		FUN_1b02(0xfe);
		if((u8)a->x < 0x50)
			a->u.t3b_eye.on_path = 1;
	}

	if(FUN_1fff() != 0) {
		/* Guest: bomb ($6A==5 && $66==2) does not kill */
		if(!(g_game.box.hit_type == 5 && g_game.box.hit_kind == 2)) {
			FUN_2269(0x90);
			FUN_2269(0x90);
			(void)FUN_3031();
			g_game.camera.scroll_gate = 0;
			FUN_1f93();
			return;
		}
	}
	FUN_2289();
}

/*
 * ai_tent_85 - guest t$85 @$75CE (NEST floor tentacle).
 * Indestructible: bump + $1FFF (no kill). Occasional HFLIP when
 * rng < +$1F. Proximity: widen extents via $284C #$14, $2349 touch ->
 * $2193 knock, then restore #$10. Balls (t$84) are level-placed near
 * it (finite set; no runtime respawn in this AI).
 */
void ai_tent_85(void)
{
	Actor *a = cur_actor();
	u8 hit;

	if(FUN_1fa0() < a->u.t85_tent.flip_chance)
		a->sprctl0 = (u8)(a->sprctl0 ^ 0x20);

	FUN_2289();
	(void)FUN_1fff();

	goz_284c(0x14);
	hit = FUN_2349();
	goz_284c(0x10);
	if(hit != 0)
		FUN_2193();
}

/*
 * ai_dragon_75d8 - guest t$2F @$75D8 (BARE dragon head).
 * STA $0A=#5 (park scroll). If +$1F!=0 spawn that many t$30 via $1B42
 * with growing HSIZ. Path via tmpl+$C1 bit table + FUN_262B($15).
 * Multi-hit HP +$23; on death STZ $0A, stamp segment +$1F cascade, $1F93.
 */
void ai_dragon_75d8(void)
{
	Actor *a = cur_actor();
	u8 n;
	u8 b8;
	u8 bit;
	u8 acc;
	u8 *tab;

	g_game.camera.scroll_gate = 5;
	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);

	n = a->u.t2f_dragon.spawn_count;
	if(n != 0) {
		a->u.t2f_dragon.spawn_count = 0;
		DAT_35f6 = 1;
		g_ram[0x35f6] = 1;
		b8 = 0x2d;
		g_game.scratch.seg = b8;
		while(n != 0) {
			if(FUN_1b42(0x30, 0, 0) != 0)
				break;
			f6_ptr()[0x0b] = b8;
			f6_ptr()[0x0d] = b8;
			acc = (u8)(b8 >> 5);
			f6_ptr()[0x1b] = acc;
			f6_ptr()[0x1c] = acc;
			f6_ptr()[0x1d] = acc;
			f6_ptr()[0x1e] = acc;
			b8 = (u8)(b8 + 6);
			g_game.scratch.seg = b8;
			n = (u8)(n - 1);
		}
	}

	FUN_2762(0xc1);
	tab = f6_ptr();
	/* tmpl+$C1 bit table: pick path branch $B7 = 1 or 2 from +$20 */
	{
		u8 v = tab[(u8)(a->u.t2f_dragon.path_pos >> 3)];
		s8 i = (s8)(a->u.t2f_dragon.path_pos & 7);
		u8 c = 0;
		do {
			c = (u8)((v >> 7) & 1);
			v = (u8)(v << 1);
			i = (s8)(i - 1);
		} while(i >= 0);
		bit = (u8)(c + 1); /* guest ROL/AND#1/INC */
	}
	FUN_262b(0x15, bit);

	if(g_game.path.event != 0) {
		u8 lim = a->u.t2f_dragon.path_end;
		acc = (u8)(a->u.t2f_dragon.path_pos + 1);
		if(acc == lim)
			acc = a->u.t2f_dragon.path_loop;
		a->u.t2f_dragon.path_pos = acc;
	}

	FUN_2289();
	if(FUN_1fff() == 0)
		return;

	/* Hit gates: +$24 or (laser $6A==5 && $66==0) or $6A==3 */
	if(a->u.t2f_dragon.any_hit == 0) {
		if(g_game.box.hit_type == 3) {
			/* ok */
		} else if(g_game.box.hit_type == 5 && g_game.box.hit_kind == 0) {
			/* ok */
		} else {
			return;
		}
	}

	acc = (u8)(a->u.t2f_dragon.hp - 1);
	a->u.t2f_dragon.hp = acc;
	if(acc != 0) {
		FUN_1cad(0x0d);
		FUN_2269(0x30);
		return;
	}

	g_game.camera.scroll_gate = 0;
	FUN_2269(0x99);
	(void)FUN_3031();

	set_f6_addr(cur_addr());
	b8 = 1;
	g_game.scratch.seg = b8;
	for(;;) {
		if(FUN_239d() != 0)
			break;
		acc = f6_ptr()[2];
		if(acc == 7)
			continue;
		if(acc != 0x30)
			break;
		f6_ptr()[0x1f] = b8;
		b8 = (u8)(b8 + 1);
		g_game.scratch.seg = b8;
	}
	FUN_1f93();
}

/*
 * ai_face_75f5 - guest t$97 @$75F5 (secret level developer faces).
 * Shared SPRIMAGE $761F; five path scripts at type_rec+$10
 * (offs $15/$25/$2F/$39/$40). +$24==0: FUN_288f(+$25) bounce + SFX $04
 * on floor (staggered +$21/+23 phases). +$24=1..5: path VM only (no bounce).
 * Bump + JMP $1FC9 #$99 (a kill ends the walk). Not AI $761F (BASE t$5F).
 */
void ai_face_75f5(void)
{
	Actor *a = cur_actor();
	u8 sel = a->u.t97_face.path_sel;
	u16 tab;
	u8 off;

	FUN_2762(0x10);
	if(sel != 0) {
		tab = (u16)f6_addr();
		off = RAM(tab + (u8)(sel - 1));
		FUN_262f(off);
	} else if(FUN_288f(a->u.t97_face.floor_y) != 0) {
		(void)FUN_1cad(0x04);
	}
	FUN_2289();
	s_walk_abort = FUN_1fc9(0x99);
}

/*
 * ai_urchin_7619 - guest t$40 @$7619 (STAB sea urchin).
 * INC $65; X jitter (rng&3)-2; free if X page-neg and Xlo<$28.
 * ~40%: toggle SPRCTL0 HFLIP ($20). Bump; $1FC9 #$30.
 * ~40%: spawn t$3F via $1B42 at X=+/-(rng&$0F) (sign from HFLIP), Y=0;
 * copy parent SPRCTL0 onto spike so diagonal matches spike-side; SFX #4.
 */
void ai_urchin_7619(void)
{
	Actor *a = cur_actor();
	u8 flags;
	u8 xoff;

	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);

	FUN_1b02((u8)((FUN_1fa0() & 3) - 2));
	if(((a->x >> 8) & 0x80) != 0 && (u8)a->x < 0x28) {
		FUN_35f7();
		return;
	}

	if(FUN_1fa0() < 0x64)
		a->sprctl0 = (u8)(a->sprctl0 ^ (u8)(FUN_1fa0() & 0x20));

	FUN_2289();
	if(FUN_1fc9(0x30))
		return;

	if(FUN_1fa0() >= 0x64)
		return;

	flags = a->sprctl0;
	xoff = (u8)(FUN_1fa0() & 0x0f);
	if((flags & 0x20) != 0)
		xoff = (u8)(0 - xoff);

	if(FUN_1b42(0x3f, xoff, 0) != 0)
		return;
	f6_ptr()[0] = flags;
	(void)FUN_1cad(4);
}

/*
 * ai_hostile_761f - guest t$5F @$761F (BASE stream type; was frozen blue).
 * X step via $1B02, palette blend, bump, JSR $1FC9 #$10.
 * NEXA relocates same body to @$7C8E.
 */
void ai_hostile_761f(void)
{
	Actor *a = cur_actor();
	u8 st = a->u.t5f_hostile.vel_x;

	a->ext[1] = 0x12;
	FUN_1b02(st);
	if((s8)st >= 0)
		a->sprctl0 = (u8)(a->sprctl0 | 0x20);
	FUN_1b02(0xFC);
	FUN_1c55(3, 6);
	FUN_2289();
	if(FUN_1fc9(0x10))
		return;
	a->ext[1] = 0x30;
}

/*
 * ai_brain_7633 - guest t$5B @$7633 (BRAN brain).
 * Pulses $BD=#1 (station explode waits until clear). Idle if $0A==0.
 * Path @$0E; +$1F from $6E markers; bit0 -> $1FC9 #$50 else $1FFF;
 * bit1 -> clear + 8-way t$39 burst (child +$1F=dir, +$20=$FF).
 */
void ai_brain_7633(void)
{
	Actor *a = cur_actor();
	u8 st;
	s8 x;

	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);
	g_game.actor_sys.brain_ran = 1;

	if(g_game.camera.scroll_gate == 0)
		return;

	FUN_262f(0x0e);
	FUN_2289();

	if(g_game.path.event != 0)
		a->u.t5b_brain.state = g_game.path.event;

	st = a->u.t5b_brain.state;
	if((st & 1) != 0) {
		if(FUN_1fc9(0x50))
			return;
	} else
		(void)FUN_1fff();

	st = a->u.t5b_brain.state;
	if((st & 2) == 0)
		return;
	a->u.t5b_brain.state = (u8)(st & 0xfd);
	FUN_1cad(4);

	for(x = 7; x >= 0; x--) {
		if(FUN_1b42(0x39, 5, 2) != 0)
			return;
		f6_ptr()[0x1f] = (u8)x;
		f6_ptr()[0x20] = 0xff;
	}
}

/*
 * ai_botz_91 - guest t$91 @$763C (BOTZ probe droid head).
 * Palette; open/close cycle via tmpl+$17 -> +$1D/+21. When $1B==0 (not
 * grabbed): small hitbox laser -> find t$92, DEC head HP +$20; at 0 mark
 * body +$1F=1, score $90, explode, $1F93. Chip: score $20 + $3058.
 * Then fat hitbox laser (discard) + bump; restore extents #$13.
 */
void ai_botz_91(void)
{
	Actor *a = cur_actor();
	u8 n;
	u8 v;

	FUN_1c55(4, 6);
	goz_284c(0x0f);
	FUN_2762(0x17);

	n = (u8)(a->u.t91_botz.anim_idx + 1);
	a->u.t91_botz.anim_idx = n;
	v = RAM(f6_addr() + n);
	if(v == 0xff) {
		a->u.t91_botz.anim_idx = 0;
		v = 0;
	}
	a->ext[2] = v;
	a->u.t91_botz.jaw = v;

	if(g_game.session.exit_armed == 0) {
		if(FUN_1fff() != 0) {
			if(goz_240c(0x92) == 0) {
				n = (u8)(a->u.t91_botz.hp - 1);
				a->u.t91_botz.hp = n;
				if(n == 0) {
					f6_ptr()[0x1f] = 1;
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
 * ai_plant_76a8 - guest t$61 (YARB @$76A8; other stages may @$8CD7).
 * +$20 bit7 clear: every other frame spawn stacked t$61 at (-5,-19) while
 * +$1F>0; child +$1F=parent-1, parent |=$80 done; child +$20=1 or 3.
 * +$20 bit7 set + bit0: once, spawn t$62 omelet at (-9,-7) unless bit1.
 * Stack builds upward from the base  -  missing AI left a lone bottom sprite.
 * Not on BROT: t$61/$62 slots stay invalid. Never bind bare case 0x76a8->
 * plant (BROT t$56 crystal relocates to that PC).
 */
void ai_plant_76a8(void)
{
	Actor *a = cur_actor();
	u8 flags = a->u.t61_plant.flags;

	if((flags & 0x80) == 0) {
		if(a->u.t61_plant.stack_left == 0)
			return;
		if((g_game.camera.frame & 1) != 0)
			return;
		if(FUN_1b42(0x61, 0xfb, 0xed) != 0)
			return;
		if((FUN_1fa0() & 4) == 0)
			f6_ptr()[0] = (u8)(f6_ptr()[0] | 0x20);
		if((a->sprctl0 & 0x20) != 0)
			FUN_1b1d(0x0b);
		if((a->u.t61_plant.flags & 4) == 0)
			FUN_276e(0x16, 2);
		FUN_2784(0xbb, 1);
		f6_ptr()[0x1f] = (u8)(a->u.t61_plant.stack_left - 1);
		a->u.t61_plant.flags = (u8)(a->u.t61_plant.flags | 0x80);
		{
			u8 child_st = 1;

			if(FUN_1fa0() < a->u.t61_plant.tall_chance)
				child_st = 3;
			f6_ptr()[0x20] = child_st;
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
	if((a->sprctl0 & 0x20) != 0) {
		f6_ptr()[0] = (u8)(f6_ptr()[0] | 0x20);
		FUN_1b1d(0x13);
	}
	a->u.t61_plant.flags = (u8)(a->u.t61_plant.flags | 2);
}

/*
 * ai_hostile_7716 - guest t$66 @$7716 (BASE solo / shootable +27).
 * Anim +$10, path VM tmpl+$18, optional Y nudge, bump, JMP $1FC9 #$27.
 */
void ai_hostile_7716(void)
{
	Actor *a = cur_actor();
	u8 frame;
	u8 ylo;
	u8 yhi;
	u8 *anim;

	a->pal[1] = ((g_game.camera.frame & 8) != 0) ? (u8)0x88 : (u8)0x58;

	if((g_game.camera.frame & 1) == 0) {
		FUN_2762(0x10);
		frame = (u8)((a->u.t66_hostile.frame + 1) & 3);
		a->u.t66_hostile.frame = frame;
		anim = f6_ptr();
		FUN_276e(anim[(u16)(frame << 1)],
			anim[(u16)((frame << 1) + 1)]);
	}
	FUN_262f(0x18);

	ylo = (u8)a->y;
	yhi = (u8)(a->y >> 8);
	{
		u16 yp = (u16)((ylo | ((u16)yhi << 8)) - 0x9d);

		if((u8)(yp >> 8) == 0) {
			if(a->u.t66_hostile.y_limit < (u8)yp)
				FUN_1afe(0xFB);
		}
	}

	FUN_2289();
	s_walk_abort = FUN_1fc9(0x27);
}

/*
 * ai_blob_7728 - guest t$4E @$7728 (NERB green breathe blob).
 * If $0A!=0: X-2; always X-2; $31FC breathe; bump; $1FC1 #$25.
 * STAB relocates same body to @$7813.
 */
void ai_blob_7728(void)
{
	if(g_game.camera.scroll_gate != 0)
		FUN_1b02(0xFE);
	FUN_1b02(0xFE);
	FUN_31fc(0x1f);
	FUN_2289();
	FUN_1fc1(0x25);
}

/*
 * ai_station_774d - guest t$5C @$774D (BRAN space station).
 * +$20!=0: FUN_1be0(count, $5B) once. Park $0A=#7 when Xlo==$78.
 * While parked and no brain pulsed $BD: chip +$1F via $1BFE -> explode.
 * Side t$45 bolts every 64fr; palette shimmer; bump.
 */
void ai_station_774d(void)
{
	Actor *a = cur_actor();
	u8 n;

	n = a->u.t5c_station.spawn_count;
	if(n != 0) {
		a->u.t5c_station.spawn_count = 0;
		(void)FUN_1be0(n, 0x5b);
	}

	(void)FUN_1fff();

	if(g_game.camera.scroll_gate != 0 && g_game.actor_sys.brain_ran == 0) {
		if(FUN_1bfe(0x20, 0x1f) == 0)
			return;
		g_game.camera.scroll_gate = 0;
		(void)FUN_3031();
		FUN_1f93();
		return;
	}

	if((u8)a->x == 0x78) {
		g_game.camera.scroll_gate = 7;
	}

	if((g_game.camera.frame & 3) == 0) {
		FUN_1c55(0x0d, 0x0f);
		FUN_1c55(4, 7);
	}

	if((g_game.camera.frame & 0x3f) == 0) {
		if((g_game.camera.frame & 0x40) == 0) {
			if(FUN_1b42(0x45, 0xe3, 1) == 0)
				f6_ptr()[0x1f] = 0xfc;
		} else {
			if(FUN_1b42(0x45, 0x1d, 1) == 0)
				f6_ptr()[0x1f] = 4;
		}
	}

	FUN_2289();
}

/*
 * ai_city_7756 - guest t$37 @$7756 (STAR floating city).
 * Not breakable: FUN_1FFF (bomb hit may stub $307F), always FUN_2289.
 * Contact blocks/hurts like ground (godmode OFF + knock).
 */
void ai_city_7756(void)
{
	if(FUN_1fff() != 0) {
		/* Guest: if $6A==5 JSR $307F (spark)  -  Phase 0 omit */
		(void)g_game.box.hit_type;
	}
	FUN_2289();
}

/*
 * ai_box_7771 - guest t$77 @$7771 (BOXX destructible crate).
 * Stationary solid ($2289). HP in +$1F:
 *   <$54: intact SPRIMAGE (tmpl $77DD); occasional $1C55 flicker
 *   $54..$59: damaged art via $276E(Y=$F5,X=3) -> tmpl+$2F5 ($7A5D)
 *   >=$5A: $3031 + score $40 + $1F93 kill
 * Laser hit ($1FFF): +1 if $6A is 2 or 4, else +$0C; $3058 chip FX + score 1.
 */
void ai_box_7771(void)
{
	Actor *a = cur_actor();
	u8 hp = a->u.t77_box.hp;
	u8 dmg;

	if(hp < 0x54) {
		u8 idx = (u8)(hp >> 4);
		if((g_game.camera.frame & g_ram[(u16)(0x3313 + idx)]) == 0) {
			FUN_1c55(5, 7);
			FUN_1c55(0x0d, 0x0f);
		}
	}

	FUN_2289();
	if(FUN_1fff() != 0) {
		dmg = 1;
		if(g_game.box.hit_type != 4 && g_game.box.hit_type != 2)
			dmg = 0x0c;
		hp = (u8)(hp + dmg);
		a->u.t77_box.hp = hp;
		(void)FUN_3058();
		FUN_2269(1);
	}

	hp = a->u.t77_box.hp;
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
 * ai_truck_777e - guest t$86 @$777E (SNEX rear-turret truck).
 * Once: +$1F=1, X=$FFF6. Travels on t$29 floor via +$20 (stream=$02).
 * Stun +$21: while Xhi==0 and +$21!=0, only DEC +$21 every other
 * frame (stops forward roll). Xhi!=0 clears stun.
 * Palette $1C37(4,6) if +$20>=0 else $1C55; X+=+$20.
 * RNG < +$22: FUN_1b42(t$45, $D4, $EE); child +$1F=$FB (rear),
 * +$23=$A7; SFX $0C.
 * Laser $1FFF: only hit_class $03 chips  -  score $02, SFX $00, INC +$21;
 * at +$21>=$0F score $83 + $3031 + $1F93. Other weapons / miss -> bump.
 * Explains "default weapons can't destroy" (need class-3 / exhaust?).
 */
void ai_truck_777e(void)
{
	Actor *a = cur_actor();
	u8 stun;

	if(a->u.t86_truck.state == 0) {
		a->u.t86_truck.state = 1;
		a->x = 0xfff6;
	}

	if((a->x >> 8) != 0) {
		a->u.t86_truck.stun = 0;
	} else {
		stun = a->u.t86_truck.stun;
		if(stun != 0) {
			if((g_game.camera.frame & 1) == 0) {
				a->u.t86_truck.stun = (u8)(stun - 1);
			}
			goto truck_hit;
		}
	}

	if((s8)a->u.t86_truck.vel_x < 0)
		FUN_1c55(4, 6);
	else
		FUN_1c37(4, 6);

	FUN_1b02(a->u.t86_truck.vel_x);

	if(FUN_1fa0() < a->u.t86_truck.fire) {
		if(FUN_1b42(0x45, 0xd4, 0xee) == 0) {
			f6_ptr()[0x1f] = 0xfb;
			f6_ptr()[0x23] = 0xa7;
			(void)FUN_1cad(0x0c);
		}
	}

truck_hit:
	if(FUN_1fff() != 0 && g_game.box.hit_type == 3) {
		FUN_2269(0x02);
		(void)FUN_1cad(0x00);
		stun = (u8)(a->u.t86_truck.stun + 1);
		a->u.t86_truck.stun = stun;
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
 * ai_arm_778d - guest t$3C @$778D (ANEX tentacle).
 * If $0A==0 (eye dead / unparked): score + explode + death.
 * Else snap to eye $D7/$D8/$D9, random jitter, bump + FUN_1FFF.
 * Jitter is (rng&$3F) SBC #$20 with no SEC: the first borrows unless the
 * walk dispatched with C set (s_ai_carry); the second unless the first was
 * odd (CMP #$80 / ROR leaves its bit 0 in C).
 */
void ai_arm_778d(void)
{
	Actor *a = cur_actor();
	u8 dx;
	u8 dy;
	u8 t;
	u8 f6;
	u8 f7;

	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);

	if(g_game.camera.scroll_gate == 0) {
		FUN_2269(0x20);
		(void)FUN_3058();
		FUN_1f93();
		return;
	}

	a->x = g_game.scratch.eye_x;
	a->y = g_game.scratch.eye_y;

	t = FUN_1faf();
	dx = (u8)((t & 0x3f) - 0x21 + s_ai_carry);
	f6 = (u8)((s8)dx >> 1);
	g_game.scratch.tmp[0] = dx;
	set_f6_lo(f6);

	t = FUN_1faf();
	dy = (u8)((t & 0x3f) - 0x21 + (dx & 1));
	f7 = (u8)((s8)dy >> 1);
	g_game.scratch.tmp[1] = dy;
	set_f6_hi(f7);

	if((FUN_1faf() & 2) == 0) {
		dx = f6;
		dy = (u8)(f7 + dy);
	} else if((FUN_1faf() & 2) == 0) {
		dy = f7;
		dx = (u8)(f6 + dx);
	}
	g_game.scratch.tmp[0] = dx;
	g_game.scratch.tmp[1] = dy;

	FUN_1b02(dy);
	FUN_1afe(dx);

	{
		u8 flicker = (u8)((FUN_1fa0() << 2) & 0x30);
		a->sprctl0 = (u8)(a->sprctl0 ^ flicker);
	}

	FUN_2289();
	if(FUN_1fff() != 0) {
		if(g_game.box.hit_type == 5 && g_game.box.hit_kind == 2) {
			if(FUN_1fa0() >= 0x3c)
				return;
		}
		FUN_2269(0x20);
		(void)FUN_3058();
		FUN_1f93();
	}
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
	Actor *a = cur_actor();
	u8 thr;
	u8 idx;

	if(a->u.t4f_tank.state == 0) {
		a->u.t4f_tank.state = 1;
		a->x = 0xffef;
	}

	if(a->u.t4f_tank.reroll != 0) {
		thr = a->u.t4f_tank.reroll;
		if(FUN_1fa0() < thr) {
			idx = (u8)(FUN_1fa0() & 3);
			a->u.t4f_tank.vel_x = g_ram[(u16)(0x33cc + idx)];
			a->u.t4f_tank.fire = (u8)(FUN_1fa0() & 0x0f);
		}
	}

	if((s8)a->u.t4f_tank.vel_x < 0)
		FUN_1c55(4, 6);
	else
		FUN_1c37(4, 6);

	FUN_1b02(a->u.t4f_tank.vel_x);

	if(FUN_1fa0() < a->u.t4f_tank.fire) {
		(void)FUN_1b42(0x60, 3, 0xe4);
		(void)FUN_1cad(0x0c);
	}

	if(FUN_1fc9(0x59))
		return;
	FUN_2289();
}

/*
 * ai_tail_77fa - guest t$30 @$77FA (BARE dragon body segment).
 * +$1F==$64: follow next $2F/$30 via $23A1 + $1BBE (snake trail).
 * Else DEC DEC; on negative: score, FX, free. Bump + laser always tested.
 */
void ai_tail_77fa(void)
{
	Actor *a = cur_actor();
	u8 st;
	u8 t;

	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);
	FUN_2289();
	(void)FUN_1fff();

	st = a->u.t30_tail.state;
	if(st == 0x64) {
		set_f6_addr(cur_addr());
		for(;;) {
			if(FUN_23a1() != 0) {
				FUN_35f7();
				return;
			}
			t = f6_ptr()[2];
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

	st = (u8)(st - 2);
	a->u.t30_tail.state = st;
	if((s8)st < 0) {
		FUN_2269(0x10);
		(void)FUN_3058();
		FUN_35f7();
	}
}

/*
 * ai_fuzz_84 - guest t$84 @$781C (NEST bouncing blue fuzz).
 * VFLIP from +$23 sign; $288F(+$1F) gravity bounce (return ignored  - 
 * guest BEQ *+0). Bump; laser kill unless $6A==2: score $20 + $3058 +
 * $1F93. Finite population from stage data.
 */
void ai_fuzz_84(void)
{
	Actor *a = cur_actor();

	if((s8)(a->u.t84_fuzz.vel_y >> 8) < 0)
		a->sprctl0 = (u8)(a->sprctl0 & 0xef);
	else
		a->sprctl0 = (u8)(a->sprctl0 | 0x10);

	(void)FUN_288f(a->u.t84_fuzz.floor);
	FUN_2289();
	if(FUN_1fff() == 0)
		return;
	if(g_game.box.hit_type == 2)
		return;
	FUN_2269(0x20);
	(void)FUN_3058();
	FUN_1f93();
}

/*
 * ai_botz_92 - guest t$92 @$7824 (BOTZ probe droid body).
 * +$1F!=0 (head dead): mark both t$93 +$23, score, explode, $1F93.
 * Else retreat if grabbed / $1B|$0F; chase+grab on touch (needs both
 * arms). Snap head to body (?head+$21 Y); place arms; laser + bump.
 */
void ai_botz_92(void)
{
	Actor *a = cur_actor();
	u8 *pl;
	u16 pl_addr;
	u8 yoff;
	int do_sync = 1;

	FUN_1c55(4, 6);

	if((g_game.camera.frame & 0x0f) == 0)
		a->pal[0] = (u8)(a->pal[0] ^ 0x0c);

	if(a->u.t92_botz.head_dead != 0) {
		if(goz_240c(0x93) == 0) {
			f6_ptr()[0x23] = 1;
			if(FUN_23a1() == 0 && goz_2411() == 0)
				f6_ptr()[0x23] = 1;
		}
		FUN_2269(0x90);
		(void)FUN_3058();
		FUN_1afe(0x0f);
		(void)FUN_3058();
		FUN_1afe(0xf1);
		FUN_1f93();
		return;
	}

	if(a->u.t92_botz.grabbing != 0) {
		FUN_1b02(0xff);
		if((s8)(a->x >> 8) < 0 && (u8)a->x < 0xe0)
			goz_22e8();
	} else if(g_game.session.exit_armed != 0 || g_game.session.portal_seen != 0) {
		FUN_1b02(0xff);
	} else {
		if((u8)a->x < 0x8c)
			FUN_1b02(1);
		if((g_game.camera.frame & 1) == 0) {
			FUN_1afe(0x21);
			goz_2458();
			goz_284c(0x11);
			if(FUN_2349() != 0) {
				/* Grab requires arm1 + arm2; else skip to extents. */
				if(goz_240c(0x93) != 0) {
					do_sync = 0;
				} else {
					f6_ptr()[0x22] = 1;
					if(FUN_23a1() != 0 || goz_2411() != 0) {
						do_sync = 0;
					} else {
						f6_ptr()[0x22] = 1;
						a->u.t92_botz.grabbing = 1;
						pl_addr = player_addr();
						if(pl_addr >= GOZ_POOL_BASE &&
							pl_addr < GOZ_POOL_END) {
							pl = GUEST_PTR(pl_addr);
							pl[0x1f] = 1;
							pl[1] = (u8)(pl[1] | 4);
						}
						if(goz_32b6(1) == 0) {
							(void)FUN_1cad(6);
							f6_ptr()[0x20] = 1;
							if(pl_addr >= GOZ_POOL_BASE &&
								pl_addr < GOZ_POOL_END) {
								pl = GUEST_PTR(pl_addr);
								f6_ptr()[5] = pl[5];
								f6_ptr()[6] = pl[6];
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
			yoff = f6_ptr()[0x21];
			FUN_1bad();
			FUN_1b19((u8)(-(int)yoff));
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
 * ai_howitzer_7829 - guest t$51 @$7829 (EBYX tracked howitzer).
 * Once: +$1F=1, X=$FFEF (enter from left). Palette $1C55(4,6);
 * X+=+$20 (stream sets +$20=$02). Two independent RNG<$0C fire rolls:
 *   (1) FUN_1b42(t$50, $18, $F7) -> child +$1F=1, SFX $04
 *   (2) FUN_1b42(t$50, $F5, $FA) -> +$1F stays 0, SFX $04
 * Laser $1FFF: hit and $6A!=3 -> score $53, $3031, $1F93; else bump.
 */
void ai_howitzer_7829(void)
{
	Actor *a = cur_actor();

	if(a->u.t51_howitzer.state == 0) {
		a->u.t51_howitzer.state = 1;
		a->x = 0xffef;
	}

	FUN_1c55(4, 6);
	FUN_1b02(a->u.t51_howitzer.vel_x);

	if(FUN_1fa0() < 0x0c) {
		if(FUN_1b42(0x50, 0x18, 0xf7) == 0) {
			f6_ptr()[0x1f] = 1;
			(void)FUN_1cad(0x04);
		}
	}

	if(FUN_1fa0() < 0x0c) {
		if(FUN_1b42(0x50, 0xf5, 0xfa) == 0)
			(void)FUN_1cad(0x04);
	}

	if(FUN_1fff() != 0) {
		if(g_game.box.hit_type != 3) {
			FUN_2269(0x53);
			(void)FUN_3031();
			FUN_1f93();
			return;
		}
	}
	FUN_2289();
}

/*
 * ai_acid_782d - guest t$83 @$782D (STYX acid/water drop).
 * FUN_288f(+$24) gravity fall; on floor bounce free. Else bump (damages
 * ship) + $1FFF (no kill)  -  indestructible hazard.
 */
void ai_acid_782d(void)
{
	Actor *a = cur_actor();

	if(FUN_288f(a->u.t83_acid.floor) != 0) {
		FUN_35f7();
		return;
	}
	FUN_2289();
	(void)FUN_1fff();
}

/* fractal_board_ptr - t$5A's ($5D) pointer (guest $7869); $5D is password.repeat's byte. */
static void fractal_board_ptr(u8 page)
{
	g_game.password.repeat = 0;
	g_game.scratch.page = page;
}

/*
 * ai_fractal_7869 - guest t$5A @$7869 (SEBB midway boss).
 * Controller (+$1F!=0): park scroll $0A=5; 16x16 board at page
 * ($36AD+1); first time seed 5 cells via +$24 lo; then Conway-like
 * scan  -  neighbor sum 3, or 2+alive -> FUN_347d(t$5A) child at grid
 * xy (no motion). +$22 generation budget; extinct or exhausted ->
 * score $90, STZ $0A, free.
 * Cell (+$1F==0): bump; $1FC9 #$40; after +$21&$08 gate mark board
 * [+$20]=1 and free  -  appear/disappear in place (fractal grid).
 */
void ai_fractal_7869(void)
{
	Actor *a = cur_actor();
	u8 *board;
	u8 *child;
	u8 d2, sum, n, lo, hi;
	u8 offs[8] = {0xef, 0xf0, 0xf1, 0xff, 0x01, 0x0f, 0x10, 0x11};
	int i;

	if(a->u.t5a_fractal.role == 0) {
		/* Ephemeral grid cell */
		FUN_2289();
		if(FUN_1fc9(0x40))
			return;
		if((a->u.t5a_fractal.gate & g_game.camera.frame) != 0)
			return;
		hi = (u8)((g_game.video.draw_base >> 8) + 1);
		set_f6_addr((u16)(hi << 8));
		f6_ptr()[a->u.t5a_fractal.cell] = 1;
		FUN_35f7();
		return;
	}

	/* Controller: optional multi-page clear when +$1F>1 (guest BNE) */
	n = a->u.t5a_fractal.role;
	hi = (u8)((g_game.video.draw_base >> 8) + 1);
	fractal_board_ptr(hi);
	a->sprctl1 = (u8)(a->sprctl1 | 4);
	n = (u8)(n - 1);
	if(n != 0) {
		board = GUEST_PTR((u16)((u16)hi << 8));
		for(i = 0; i < 0x100; i++)
			board[i] = 0;
		return;
	}

	g_game.camera.scroll_gate = 5;

	if((a->u.t5a_fractal.gate & g_game.camera.frame) != 0)
		return;

	g_game.scratch.cell = 0;
	g_game.scratch.born = 0;

	if((s8)a->u.t5a_fractal.seeded >= 0) {
		/* Seed pattern once; +$24 = board lo within page */
		a->u.t5a_fractal.seeded = 0xff;
		lo = a->u.t5a_fractal.seed_lo;
		board = GUEST_PTR((u16)(lo | ((u16)hi << 8)));
		board[0x10] = 1;
		board[0x00] = 1;
		board[0x20] = 1;
		board[0x01] = 1;
		board[0x0f] = 1;
		fractal_board_ptr(hi);
	}

	board = GUEST_PTR((u16)((u16)hi << 8));
	fractal_board_ptr(hi);

	/* Full-page cellular scan */
	do {
		d2 = g_game.scratch.cell;
		sum = 0;
		for(i = 0; i < 8; i++) {
			sum = (u8)(sum + board[(u8)(d2 + offs[i])]);
		}
		if(sum == 3 || (sum == 2 && board[d2] != 0)) {
			FUN_347d(0x5a);
			if(f6_hi() != 0) {
				child = f6_ptr();
				child[0x21] = a->u.t5a_fractal.gate;
				child[0x20] = d2;
				/* Y from low nibble: n*12 + $9D (16-bit) */
				n = (u8)(d2 & 0x0f);
				n = (u8)(n + n + n);
				n = (u8)(n << 2);
				{
					u16 y = (u16)(n + 0x9d);
					child[9] = (u8)y;
					child[10] = (u8)(y >> 8);
				}
				/* X from high nibble: n*10 */
				n = (u8)((d2 >> 4) & 0x0f);
				n = (u8)(n + n + n + n + n);
				n = (u8)(n << 1);
				child[7] = n;
				child[8] = 0;
				g_game.scratch.born = 1;
			}
		}
		d2 = (u8)(d2 + 1);
		g_game.scratch.cell = d2;
	} while(d2 != 0);

	n = (u8)(a->u.t5a_fractal.gens - 1);
	if(n != 0) {
		a->u.t5a_fractal.gens = n;
		if(g_game.scratch.born != 0)
			return;
	}
	FUN_2269(0x90);
	g_game.camera.scroll_gate = 0;
	FUN_35f7();
}

/*
 * ai_drip_rock_7876 - guest t$82 @$7876 (STYX floating drip rock).
 * Active scenery: palette shimmer every 4 frames; INC +$20 drip timer;
 * when +$20 >= +$1F reset and spawn t$83 at (0,0) via $1B34, copying
 * parent +$21 -> child +$24 (floor base for $288F). Solid bump; $1FFF
 * only (no kill)  -  indestructible.
 */
void ai_drip_rock_7876(void)
{
	Actor *a = cur_actor();
	u8 ctr;

	if((g_game.camera.frame & 3) == 0)
		FUN_1c55(0x0d, 0x0f);

	ctr = (u8)(a->u.t82_drip_rock.timer + 1);
	a->u.t82_drip_rock.timer = ctr;
	if(ctr >= a->u.t82_drip_rock.period) {
		a->u.t82_drip_rock.timer = 0;
		if(FUN_1b34(0x83, 0, 0) == 0)
			f6_ptr()[0x24] = a->u.t82_drip_rock.child_floor;
	}

	FUN_2289();
	(void)FUN_1fff();
}

/*
 * ai_bubble_7898 - guest t$52 @$7898 (NERB floor bubbles).
 * On player touch (FUN_2349): $1F -= 4 (soft Y shove). Always Y-2 (rise);
 * X += (FUN_1FA0&3)-2 with INC if BMI -> {-1,0,0,1}.
 */
void ai_bubble_7898(void)
{
	byte dx;

	if(FUN_2349() != 0) {
		g_game.ship.knock_y = (char)(g_game.ship.knock_y - 4);
	}
	FUN_1afe(0xFE);
	dx = (byte)((FUN_1fa0() & 3) - 2);
	if((char)dx < 0)
		dx = (byte)(dx + 1);
	FUN_1b02(dx);
}

/*
 * ai_hostile_7906 - guest t$2D @$7906 (BASE) / @$75E2 (STAR).
 * Same glue: path VM @$10, FUN_288f bounce/scale, bump, palette, $1FFF kill.
 * Motion difference is path bytes in the type record (STAR: mode/wait loop
 * + vertical bounce only -- no X sine steps in the script).
 */
void ai_hostile_7906(void)
{
	Actor *a = cur_actor();
	u8 idx;
	u8 score;

	FUN_262f(0x10);
	if(FUN_288f(a->u.t2d_hostile.floor_y) != 0) {
		FUN_1cad(4);
		a->vsize = 0x0080;
	} else {
		a->vsize = 0x0100;
	}

	FUN_2289();

	idx = a->u.t2d_hostile.variant;
	a->pal[0] = g_ram[(u16)(0x32ED + idx)];
	score = g_ram[(u16)(0x32F1 + idx)];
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
 * ai_spinner_7909 - guest t$59 @$7909 (SEBB spinning vertical path); on
 * ANEX the t$11 overlay points this slot at $1750.
 * +$1F = signed Y step. While non-zero: find peer t$59 ahead ($23BA) and
 * behind ($23D4); if missing, STZ +$1F (path end / lone). If found and
 * Y within ~6px ($117F), negate +$1F. Then $1AFE(+$1F).
 * Spin: ($08>>1) [& inverted if +$1F<0] &3 -> $3397/$339B -> $2772.
 * Occasional X+1 when ($0A&4)==0 and ($08&1). HP +$20; laser $1FFF:
 * dmg $0A (or 1 if $6A==2; none if $6A==4), $3058; <0 -> score $60,
 * $3031, $1F93. Always $2289 bump.
 */
void ai_spinner_7909(void)
{
	Actor *a = cur_actor();
	u8 frame;
	u8 dmg;
	s8 hp;

	if(a->u.t59_spinner.vel_y != 0) {
		if(FUN_23ba(0x59) != 0) {
			a->u.t59_spinner.vel_y = 0;
		} else {
			if(FUN_117f() != 0)
				a->u.t59_spinner.vel_y = (u8)(-(s8)a->u.t59_spinner.vel_y);
			if(FUN_23d4(0x59) != 0) {
				a->u.t59_spinner.vel_y = 0;
			} else {
				if(FUN_117f() != 0)
					a->u.t59_spinner.vel_y = (u8)(-(s8)a->u.t59_spinner.vel_y);
				FUN_1afe(a->u.t59_spinner.vel_y);
			}
		}
	}

	frame = (u8)(g_game.camera.frame >> 1);
	if((s8)a->u.t59_spinner.vel_y < 0)
		frame ^= 0xff;
	frame &= 3;
	g_game.scratch.image[0] = g_ram[(u16)(0x3397 + frame)];
	g_game.scratch.image[1] = g_ram[(u16)(0x339b + frame)];
	FUN_2772();

	if((g_game.camera.scroll_gate & 4) == 0 && (g_game.camera.frame & 1) != 0)
		FUN_1b02(1);

	if(FUN_1fff() != 0) {
		dmg = 0x0a;
		if(g_game.box.hit_type != 4) {
			if(g_game.box.hit_type == 2)
				dmg = 1;
			(void)FUN_3058();
			hp = (s8)(a->u.t59_spinner.hp - dmg);
			a->u.t59_spinner.hp = (u8)hp;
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
 * ai_near_87 - guest t$87 @$793D (NEAR beating heart boss).
 * $0A=$05 park scroll; anti-cull; path @$5C. Pulse H/VSIZ by HSIZ>>5
 * with +$21 beat timer / +$20 direction (SFX stubs). Fill +$1B..+$1E from
 * $32D4(#$14). Laser: score $01, HSIZ/VSIZ -= 3. Die when VSIZ < $3C
 * (or hi neg): explode, score $99x5, STZ $0A, free. While HSIZ>=$5A
 * every 4 frames spawn t$88 blood (offsets via $32D4). JMP $2289 bump.
 */
void ai_near_87(void)
{
	Actor *a = cur_actor();
	u8 n;
	u8 i;
	u8 yoff;
	u8 xoff;
	u16 hs;
	u16 delta;

	g_game.camera.scroll_gate = 5;
	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);

	FUN_262f(0x5c);

	hs = a->hsize;
	delta = (u16)(hs >> 5);
	g_game.scratch.size = delta;

	n = (u8)(a->u.t87_near.beat_timer - 1);
	a->u.t87_near.beat_timer = n;
	if((s8)n < 0) {
		a->u.t87_near.beat_timer = 0x0a;
		a->u.t87_near.pulse_dir = (u8)(a->u.t87_near.pulse_dir ^ 0xff);
		if((s8)a->u.t87_near.pulse_dir >= 0) {
			for(i = 0; i < 4; i++) {
				FUN_2762(0x14);
				goz_1cc2(0xfb); /* guest LDY #$FB */
			}
			a->u.t87_near.beat_timer = (u8)(a->u.t87_near.beat_timer + 2);
		} else {
			for(i = 0; i < 4; i++) {
				FUN_2762(0x38);
				goz_1cc2(0xf9); /* guest LDY #$F9 */
			}
		}
	}

	/* +$20 negative -> contract (negate delta) */
	if((s8)a->u.t87_near.pulse_dir < 0) {
		delta = (u16)(0 - g_game.scratch.size);
		g_game.scratch.size = delta;
	}

	hs = a->hsize;
	hs = (u16)(hs + g_game.scratch.size);
	a->hsize = hs;
	g_game.scratch.size = hs;
	a->vsize = hs;

	n = goz_32d4(0x14);
	for(i = 0; i < 4; i++)
		((u8 *)a)[(u8)(0x1b + i)] = n;

	if(FUN_1fff() != 0) {
		FUN_2269(1);
		hs = a->hsize;
		hs = (u16)(hs - 3);
		a->hsize = hs;
		g_game.scratch.size = hs;
		a->vsize = hs;
	}

	/* die: VSIZ hi==0 && lo<$3C, or VSIZ hi negative */
	if((u8)(a->vsize >> 8) == 0) {
		if((u8)a->vsize < 0x3c)
			goto heart_die;
	} else if((s8)(a->vsize >> 8) < 0) {
		goto heart_die;
	}

	if(g_game.scratch.size >= 0x5a) {
		if((g_game.camera.frame & 3) == 0) {
			if((g_game.camera.frame & 4) == 0) {
				yoff = (u8)(-(int)goz_32d4(0x12));
				xoff = (u8)(-(int)goz_32d4(0x0a));
				(void)FUN_1b42(0x88, xoff, yoff);
			} else {
				yoff = goz_32d4(0x0d);
				xoff = (u8)(-(int)goz_32d4(0x12));
				if(FUN_1b42(0x88, xoff, yoff) == 0)
					f6_ptr()[0x1f] = 2;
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
	g_game.camera.scroll_gate = 0;
	FUN_35f7();
}

/*
 * ai_missile_794e - guest t$2B @$794E (ZORT missile from t$2C).
 * FUN_1FC9 #$05; bump; Y += +$20; X -= 3; age +$21; free at $40;
 * every 16 frames FUN_314B trail spawn (another $2B at X-4).
 */
void ai_missile_794e(void)
{
	Actor *a = cur_actor();
	u8 age;

	if(FUN_1fc9(5))
		return;
	FUN_2289();
	FUN_1afe(a->u.t2b_missile.vel_y);
	FUN_1b02(0xFD);
	age = (u8)(a->u.t2b_missile.age + 1);
	a->u.t2b_missile.age = age;
	if(age == 0x40) {
		FUN_35f7();
		return;
	}
	if((age & 0x0f) == 0) {
		/* guest $314B: FUN_1b42($2B, $FC, 0); INC then DEC child +$20 */
		if(FUN_1b42(0x2b, 0xfc, 0) == 0) {
			u8 v = f6_ptr()[0x20];
			f6_ptr()[0x20] = (u8)(v + 1);
			if(FUN_1b42(0x2b, 0xfc, 0) == 0)
				f6_ptr()[0x20] = (u8)(f6_ptr()[0x20] - 1);
		}
	}
}

/*
 * ai_shooter_79b9 - guest t$2C @$79B9 (ZORT shooter).
 * Palette; FUN_1FC1 #$30; bump; X-1; age +$21; every 16 frames spawn $2B.
 */
void ai_shooter_79b9(void)
{
	Actor *a = cur_actor();
	u8 age;

	FUN_1c55(4, 6);
	if(FUN_1fc1(0x30))
		return;
	FUN_2289();
	FUN_1b02(0xFF);
	age = (u8)(a->u.t2c_shooter.age + 1);
	a->u.t2c_shooter.age = age;
	if((age & 0x0f) == 0)
		(void)FUN_1b42(0x2b, 0, 0);
}

/*
 * omelet_wreck - guest $79E1. Explode FX, wreck image, +$20=3 corpse.
 */
static void omelet_wreck(void)
{
	Actor *a = cur_actor();

	(void)FUN_3058();
	FUN_276e(0x7f, 4);
	a->u.t62_omelet.state = 3;
	a->ext[2] = 0x0a;
	a->ext[3] = 0x0e;
}

/*
 * ai_omelet_7999 - guest t$62 (YARB @$7999 / BROT @$8F8C).
 * +$20==0 grow on plant (scale via +$21); laser kill +$30 -> wreck.
 * At grow $10: spawn chase sibling (+$20=2), self -> burst shell (+$20=1).
 * +$20==1: bump + laser -> wreck (no score).
 * +$20==2 chase: $31FC(+$22) breathe; $2442 toward player; $1FFF ignored
 * (unkillable by default weapons); leave via scroll cull / wreck debris.
 */
void ai_omelet_7999(void)
{
	Actor *a = cur_actor();
	u8 st = a->u.t62_omelet.state;
	u8 g;
	u8 e;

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
				g = (u8)(a->u.t62_omelet.counter + 1);
				a->u.t62_omelet.counter = g;
				if(g >= 0x0a)
					FUN_22dc();
			} else {
				a->u.t62_omelet.counter = 0;
				if((g_game.camera.frame & 1) == 0 && FUN_1fa0() >= 0x28)
					goz_2442();
				(void)FUN_1fff(); /* hit discarded - invulnerable */
			}
			if((g_game.camera.frame & 3) == 0) {
				a->sprctl0 = (u8)((a->sprctl0 & 0xcf) | (FUN_1fa0() & 0x30));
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
	if((u8)a->x < 0x96 && (g_game.camera.frame & 3) == 0) {
		g = (u8)(a->u.t62_omelet.counter + 1);
		if(g >= 0x10) {
			if(FUN_1b42(0x62, 0xee, 0x16) != 0)
				goto grow_contact;
			(void)FUN_1cad(4);
			FUN_2784(0x10, 5);
			f6_ptr()[0x20] = 2;
			a->u.t62_omelet.state = 1;
			if((a->sprctl0 & 0x20) != 0)
				FUN_1b1d(0x25);
			FUN_315e(0, 1);
			FUN_276e(0x25, 3);
			a->ext[2] = 0x14;
			a->ext[3] = 0x14;
			FUN_2289();
			if(FUN_1fff() != 0)
				omelet_wreck();
			return;
		}
		a->u.t62_omelet.counter = g;
		a->ext[2] = g;
		e = (u8)((g >> 2) + (g >> 1));
		a->ext[3] = e;
		FUN_315e((u8)(g << 4), 0);
	}

grow_contact:
	FUN_2289();
	if(FUN_1fff() != 0) {
		FUN_2269(0x30);
		omelet_wreck();
	}
}

/*
 * ai_shell_7a03 - guest t$50 @$7A03 (EBYX howitzer shell).
 * Motion by +$1F (set at spawn):
 *   0: SPRIMAGE type_rec+$0169; X+5, Y-5
 *   1: SPRIMAGE type_rec+$015F; X+10, Y-3
 *  >=2: SPRIMAGE +$0169; X-5; Y +5 if VFLIP else Y-5
 * Then $1FC9 #$05; JMP $2289. (Guest has no +accel gravity  -  lob is
 * fixed-step; two spawn modes give the up-then-across look.)
 */
void ai_shell_7a03(void)
{
	Actor *a = cur_actor();
	u8 mode = a->u.t50_shell.mode;
	u8 dy;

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
		if((a->sprctl0 & 0x10) == 0)
			dy = 0xfb;
		FUN_1afe(dy);
	}

	if(FUN_1fc9(0x05))
		return;
	FUN_2289();
}

/*
 * ai_botz_93 - guest t$93 @$7A86 (BOTZ probe arm).
 * +$23: die $1F93. +$22 (grab): fixed sprimage. Else aim $24A8 and
 * pick arm-pose word from tmpl+$0C (HFLIP adds 8 to octant index).
 */
void ai_botz_93(void)
{
	Actor *a = cur_actor();
	u8 idx;
	u8 lo;
	u8 hi;

	if(a->u.t93_botz.dying != 0) {
		FUN_1f93();
		return;
	}
	if(a->u.t93_botz.grabbing != 0) {
		FUN_276e(0x11, 0x03);
		return;
	}

	(void)goz_24a8();
	idx = g_game.aim.dir;
	g_game.scratch.tmp[0] = idx;
	if((a->sprctl0 & 0x20) != 0)
		idx = (u8)(idx | 8);
	idx = (u8)(idx << 1);
	FUN_2762(0x0c);
	lo = RAM(f6_addr() + idx);
	hi = RAM(f6_addr() + idx + 1);
	FUN_276e(lo, hi);
}

/*
 * ai_platform_7a91 - guest t$54 @$7A91 (NYET floating dish platform).
 * JMP $1FE9 only  -  scrolls with stage (no own motion); laser probe +
 * $2294 bump (lethal with godmode OFF). No score/explode (indestructible).
 * Holds t$34/$33 dish pair above it.
 */
void ai_platform_7a91(void)
{
	FUN_1fe9();
}

/*
 * ai_sucker_7ac5 - guest t$67 @$7AC5 (NERB tube sucker).
 * Path @$1E; mouth proximity ($284C #$12 + $2349): grow HSIZ/VSIZ lo +6
 * (same Suzy scale words t$4E breathes via $31FC), anim $276E(#$B7,#3),
 * pull $2193 (x3 inside mouth box $1A, else x1), bite box $16 $22DC; else laser
 * $1FFF -> score #$37 kill or $2314 contact.
 */
void ai_sucker_7ac5(void)
{
	Actor *a = cur_actor();
	u8 hs;
	u8 hit;

	if(g_game.camera.scroll_gate != 0)
		FUN_1b02(0xFE);
	FUN_262f(0x1E);
	goz_284c(0x12);
	if(FUN_2349() != 0) {
		/* Mouth: inflate both axes (Suzy SPRHSIZ/SPRVSIZ lo). */
		hs = (u8)a->hsize;
		if((u8)(hs + 6) >= hs) {
			hs = (u8)(hs + 6);
			a->hsize = (u16)((a->hsize & 0xff00) | hs);
			a->vsize = (u16)((a->vsize & 0xff00) | hs);
		}
		FUN_276e(0xB7, 3);
		FUN_1b02(1);
		goz_284c(0x1A);
		if(FUN_2349() != 0) {
			FUN_2193();
			FUN_2193();
		}
		FUN_2193();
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
		if(g_game.box.hit_type != 2) {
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
 * ai_solid_7ac6 - guest t$6A @$7AC6. JMP $1FE9 only (ground strip).
 * Contact damages + knocks (godmode OFF); no Y clamp in guest.
 */
void ai_solid_7ac6(void)
{
	FUN_1fe9();
}

/*
 * ai_emitter_7ad8 - guest t$1F @$7AD8 (SEBB beam emitter).
 * If $72!=0: $35F7 free. Else bump; laser -> insert t$0E before player
 * ($347D), $1BAD on success, $3031 + score $80 + $1F93. Miss: every
 * 16 frames $1B42(t$20, dx=0, dy=$FC)  -  beam starts just above emitter.
 */
void ai_emitter_7ad8(void)
{
	ushort saved;
	ushort pl;

	if(g_game.ship.weapons[2] != 0) {
		FUN_35f7();
		return;
	}
	FUN_2289();
	if(FUN_1fff() != 0) {
		saved = cur_addr();
		pl = player_addr();
		set_cur_addr(pl);
		FUN_347d(0x0e);
		set_cur_addr(saved);
		if(f6_hi() != 0)
			FUN_1bad();
		(void)FUN_3031();
		FUN_2269(0x80);
		FUN_1f93();
		return;
	}
	if((g_game.camera.frame & 0x0f) == 0)
		(void)FUN_1b42(0x20, 0x00, 0xFC);
}

/*
 * ai_bee_7b56 - guest t$2E @$7B56 (ROXX pixel bee).
 * Laser $1FFF: DEC +$1F; on wrap explode+$10+free; else JSR $307F (RTS stub
 * in dumps). Alive: pen churn $1C55(1,2), then $28ED spring toward player
 * with jitter - X=(rand&$1F)+$1F, Y=(rand&$1F)-$10. ADC #$1E has no CLC:
 * $1C55 ends in $1C6F on pen 1 (odd), which leaves C set; the ADC never
 * carries, so SBC #$0F acts as -$10. No FUN_2289.
 */
void ai_bee_7b56(void)
{
	Actor *a = cur_actor();
	u8 dx;
	u8 dy;
	u8 hp;

	if(FUN_1fff() != 0) {
		hp = (u8)(a->u.t2e_bee.hp - 1);
		a->u.t2e_bee.hp = hp;
		if((s8)hp < 0) {
			(void)FUN_3058();
			FUN_2269(0x10);
			FUN_35f7();
			return;
		}
		/* Guest JSR $307F - entry is RTS in every dump we have. */
	}

	FUN_1c55(1, 2);
	dx = (u8)((FUN_1fa0() & 0x1f) + 0x1f);
	dy = (u8)((FUN_1fa0() & 0x1f) - 0x10);
	goz_28ed(dx, dy);
}

/*
 * ai_scenery_7b72 - guest t$6B @$7B72 (ZORT green tower).
 * If +$1F!=0: random HFLIP via FUN_1fa0 (one frame before scale latch).
 * FUN_27E2 latches scale from +$1F; JMP $1750 scroll-cancel like t$11.
 */
void ai_scenery_7b72(void)
{
	Actor *a = cur_actor();

	if(a->u.t6b_scenery.scale != 0)
		a->sprctl0 = (u8)(a->sprctl0 ^ (u8)((FUN_1fa0() << 1) & 0x20));
	FUN_27e2();
	ai_queue_1750();
}

/*
 * ai_turret_7c30 - guest t$4B @$7C30 (STAR stationary aim turret).
 * $248A face/aim; every 8 frames when ($08&7)==3 spawn t$45 with vel/place
 * from $33AC..$33BB via $C4->$33A4; $1FC9 #$30; $2289. Not a walker.
 */
void ai_turret_7c30(void)
{
	byte idx;
	byte pat;

	goz_248a();
	if((g_game.camera.frame & 7) != 3)
		goto turret_hit;

	FUN_347d(0x45);
	if(f6_hi() == 0)
		goto turret_hit;
	FUN_1bad();

	idx = g_game.aim.dir;
	pat = g_ram[(ushort)(0x33a4 + idx)];
	if(pat == 0xff) {
		/* Only free the just-spawned shot  -  never the turret at $3D. */
		if(f6_hi() != 0 && f6_ptr()[2] == 0x45)
			FUN_362a();
		goto turret_hit;
	}
	f6_ptr()[0x1f] = g_ram[(ushort)(0x33ac + pat)];
	f6_ptr()[0x23] = g_ram[(ushort)(0x33b1 + pat)];
	f6_ptr()[0x22] = 0;
	FUN_1b1d(g_ram[(ushort)(0x33b6 + pat)]);
	g_ram[0x33a3] = pat;
	FUN_1b19(g_ram[(ushort)(0x33bb + pat)]);
	f6_ptr()[5] = 0xd8;
	f6_ptr()[6] = 0x14;

turret_hit:
	if(FUN_1fc9(0x30))
		return;
	FUN_2289();
}

/*
 * ai_vbeam_7c58 - guest t$20 @$7C58 (SEBB thin vertical beam).
 * Each frame: INC VSIZ hi (+$0E); +$1B = hi<<2 (top extent); Y-=4
 * ($1AFE #$FC)  -  grows upward. Laser $1FC9 #$10; JMP $2289 bump.
 * Spawned by t$1F via $1B42($20,0,$FC) every 16 frames.
 */
void ai_vbeam_7c58(void)
{
	Actor *a = cur_actor();
	u8 v;

	v = (u8)((a->vsize >> 8) + 1);
	a->vsize = (u16)((a->vsize & 0x00ff) | ((u16)v << 8));
	a->ext[0] = (u8)(v << 2);
	FUN_1afe(0xFC);
	if(FUN_1fc9(0x10))
		return;
	FUN_2289();
}

/*
 * ai_break_7c71 - guest t$6C @$7C71. If +$20!=0: JMP $1FE9 (wreck solid).
 * Else FUN_27E2 + laser: score $37, FUN_3031, +$20=1, FUN_276e wreck.
 */
void ai_break_7c71(void)
{
	Actor *a = cur_actor();

	if(a->u.t6c_break.wrecked != 0) {
		FUN_1fe9();
		return;
	}
	FUN_27e2();
	if(FUN_1fff() == 0)
		return;
	FUN_2269(0x37);
	(void)FUN_3031();
	a->u.t6c_break.wrecked = 1;
	FUN_276e(0x67, 2); /* guest LDX#2 LDY#$67 */
}

/*
 * ai_bar_7c92 - guest t$94 @$7C92 (TRYX metal bar / later crushers).
 * +$23!=0: skip motion (TRYX stationary gap under t$29).
 * +$23==0: oscillate  -  DEC +$21; on underflow reload +$21<-+$20, negate
 *   +$1F (Y vel); SFX $02 when reversing to +Y and CTL0 VFLIP clear;
 *   then Y+=+$1F.
 * Hit: $284C #$12 / #$16 extents -> $1FFF + $2289 each (blocks/damages;
 *   no score/explode  -  indestructible). Final $284C #$1A extents only.
 */
void ai_bar_7c92(void)
{
	Actor *a = cur_actor();
	u8 v;

	if(a->u.t94_bar.fixed == 0) {
		v = (u8)(a->u.t94_bar.timer - 1);
		a->u.t94_bar.timer = v;
		if((s8)v < 0) {
			a->u.t94_bar.timer = a->u.t94_bar.period;
			v = (u8)(~a->u.t94_bar.vel_y + 1);
			a->u.t94_bar.vel_y = v;
			if((s8)v >= 0) {
				if((a->sprctl0 & 0x10) == 0)
					(void)FUN_1cad(0x02);
			}
		}
		FUN_1afe(a->u.t94_bar.vel_y);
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
 * ai_zeta_8c - guest t$8C @$7CAF (ZETA track turret).
 * Anti-cull. $0C: DEC +$22; at 0 score $99 + explode + $1F93.
 * Alive: path @$0F ($6E->+$21); laser + bump; fire timer -> t$45 with
 * Y-off from CTL0 VFLIP ($E9 vs $15), child +$1F=$FD.
 */
void ai_zeta_8c(void)
{
	Actor *a = cur_actor();
	u8 n;
	u8 yoff;

	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);

	if(g_game.session.boss_dead != 0) {
		n = (u8)(a->u.t8c_zeta.hp - 1);
		a->u.t8c_zeta.hp = n;
		if(n != 0)
			return;
		FUN_2269(0x99);
		(void)FUN_3031();
		FUN_1f93();
		return;
	}

	FUN_262f(0x0f);
	if(g_game.path.event != 0)
		a->u.t8c_zeta.path_mode = g_game.path.event;

	(void)FUN_1fff();
	FUN_2289();

	n = (u8)(a->u.t8c_zeta.shot_timer - 1);
	a->u.t8c_zeta.shot_timer = n;
	if(n != 0)
		return;
	a->u.t8c_zeta.shot_timer = a->u.t8c_zeta.shot_period;

	yoff = 0xe9;
	if((a->sprctl0 & 0x10) != 0)
		yoff = 0x15;
	if(FUN_1b42(0x45, 0xe9, yoff) != 0)
		return;
	(void)FUN_1cad(0);
	if((a->sprctl0 & 0x10) == 0) {
		f6_ptr()[0x23] = 0xd0;
		f6_ptr()[0x1f] = 0xfd;
	} else {
		f6_ptr()[0x23] = 0x30;
		f6_ptr()[0x1f] = 0xfd;
	}
	if(a->u.t8c_zeta.path_mode == 2)
		FUN_1b1d(4);
}

/*
 * ai_near_88 - guest t$88 @$7CB3 (NEAR heart blood drop).
 * Y += +$1F; X -= 1; bump; $1FC9 #$10 (killable projectile).
 */
void ai_near_88(void)
{
	Actor *a = cur_actor();

	FUN_1afe(a->u.t88_near.vel_y);
	FUN_1b02(0xff);
	FUN_2289();
	FUN_1fc9(0x10);
}

/*
 * ai_vmissile_7d45 - guest t$60 @$7D45 (NEXA vertical missile).
 * Y-only: FUN_1afe(+$1F). Sign of +$1F selects direction (same sprite):
 *   >=0 -> set SPRCTL0 VFLIP ($10); <0 -> leave flip clear.
 * Palette $1C55(4,6); bump; $1FC9 #$23.
 */
void ai_vmissile_7d45(void)
{
	Actor *a = cur_actor();
	u8 dy = a->u.t60_vmissile.vel_y;

	FUN_1afe(dy);
	if((s8)dy >= 0)
		a->sprctl0 = (u8)(a->sprctl0 | 0x10);
	FUN_1c55(4, 6);
	FUN_2289();
	FUN_1fc9(0x23);
}

/*
 * ai_block_7de9 - guest t$55 @$7DE9 (NERB solid block, width 0..3).
 * +$1F==0: width = rand & 3. +$1F>=2 (script poke): width = +$1F.
 * Either way +$0C = width, +$1C = +$1E = width * $15, +$1F = 1.
 * Then JMP $1FE9.
 */
void ai_block_7de9(void)
{
	Actor *a = cur_actor();
	u8 w = a->u.t55_block.width;

	if(w != 1) {
		if(w == 0)
			w = (u8)(FUN_1fa0() & 3);
		a->u.t55_block.width = 1;
		a->hsize = (u16)((a->hsize & 0x00ff) | ((u16)w << 8));
		a->ext[1] = (u8)(w * 0x15);
		a->ext[3] = (u8)(w * 0x15);
	}
	FUN_1fe9();
}

/*
 * ai_shot_7e16 - guest t$45 @$7AE9 (walker/station bolt; STAR @$7E16).
 * Bump; X+=+$1F; $288F(#$C8) floor -- on bounce free; else $2522 face
 * from +$1F / (+$23 ASR 4) so SPRIMAGE leaves stub $14D8.
 */
void ai_shot_7e16(void)
{
	Actor *a = cur_actor();
	u8 y23;
	u8 y_fold;
	int i;

	FUN_2289();
	FUN_1b02(a->u.t45_shot.vel_x);
	if(FUN_288f(0xC8) != 0) {
		FUN_35f7();
		return;
	}
	/* Guest: four CMP#$80/ROR = signed ASR x4 on +$23 */
	y23 = a->u.t45_shot.face_y;
	y_fold = y23;
	for(i = 0; i < 4; i++)
		y_fold = (u8)((s8)y_fold >> 1);
	goz_2522(a->u.t45_shot.vel_x, y_fold);
}

/*
 * ai_zeta_8e - guest t$8E @$7EFD (ZETA shielded-eye boss).
 * Scroll: idle RTS while $0A==0 (armed by t$8B writing $0A=$07).
 * Path @$0D; $6E 1..2 -> +$1F phase; $6E>=3 spawn helper from tmpl+$47.
 * Vulnerable when +$1F==2: $284C #$43 + laser -> flash, DEC +$20 HP.
 * At HP 0: $0C=$1D=1, SKIP, score. Death coda: DEC +$21, STZ $0A at $28,
 * at 0 fade + $2F=$39 (post-boss stream) + clear pickups + free.
 */
void ai_zeta_8e(void)
{
	Actor *a = cur_actor();
	u8 n;
	u8 m6e;
	u8 typ;
	u8 yoff;

	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);

	if(g_game.session.boss_dead != 0) {
		n = (u8)(a->u.t8e_zeta.death_timer - 1);
		a->u.t8e_zeta.death_timer = n;
		if(n == 0) {
			g_game.session.xfer_timer = 0x12;
			g_game.session.dock_flags = 0xb0;
			g_game.session.stage = 0x39;
			FUN_07bb();
			FUN_35f7();
			return;
		}
		if(n == 0x28) {
			g_game.camera.scroll_gate = 0;
		}
		FUN_2269(5);
		if(FUN_3031() == 0) {
			u8 r = FUN_1fa0();

			f6_ptr()[7] = (u8)((r & 0x7f) + 0x10);
			r = FUN_1fa0();
			{
				u8 sum = (u8)(r + 0x9d);

				f6_ptr()[9] = sum;
				f6_ptr()[10] = CARRY1(r, 0x9d);
			}
		}
		return;
	}

	if(g_game.camera.scroll_gate == 0)
		return;

	FUN_1c55(4, 6);
	FUN_262f(0x0d);

	m6e = g_game.path.event;
	if(m6e != 0) {
		if(m6e < 3) {
			a->u.t8e_zeta.phase = m6e;
		} else {
			yoff = (m6e == 3) ? (u8)0xc9 : (u8)0x32;
			FUN_2762(0x47);
			typ = RAM(f6_addr() +
				(FUN_1fa0() & 7));
			if(FUN_1b42(typ, 0x0a, yoff) == 0 && g_game.camera.scroll_gate == 0)
				f6_ptr()[7] = 0xc7;
		}
	}

	if(a->u.t8e_zeta.phase == 2) {
		goz_284c(0x43);
		if(FUN_1fff() != 0) {
			a->u.t8e_zeta.phase = 1;
			(void)FUN_1cad(0x0d);
			(void)FUN_3031();
			FUN_2269(0x80);
			n = (u8)(a->u.t8e_zeta.hp - 1);
			a->u.t8e_zeta.hp = n;
			if(n == 0) {
				FUN_2269(0x99);
				g_game.session.boss_dead = 1;
				g_game.session.pickups_off = 1;
				a->sprctl1 = (u8)(a->sprctl1 | 4);
				return;
			}
		}
	}

	goz_284c(0x3f);
	(void)FUN_1fff();
	FUN_2289();

	if((g_game.camera.frame & 0x1f) != 0)
		return;
	(void)FUN_1cad(0);
	if((g_game.camera.frame & 0x20) == 0)
		(void)FUN_1b42(0x35, 0xf4, 0x0b);
	else
		(void)FUN_1b42(0x35, 0xf4, 0xf5);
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
 * ai_column_7f96 - guest t$6E/$72 @$7F96/@$84ED -> $279A -> $27A0 then $1FE9.
 * If +$1F!=0: spawn that many stacked copies (move parent by ?ext?1 each),
 * then lethal solid. Vertical column when script loads +$1F.
 * NERB relocates t$2F dragon to $7F96  -  FUN_165f must gate by type.
 *
 * Guest $27B0: LDY#$1B / CLC / LDA#0 / SBC ($3D),Y / STA $ED.
 * CLC before SBC forces borrow => $ED = -ext - 1 (not plain -ext).
 * t$6E +$1B=$10 -> $ED=$EF (-$11). gears_t6e Y $120/$131/$142/$153;
 * PC had -$10 so seams overlapped (missing yellow joint pixels).
 */
void ai_column_7f96(void)
{
	Actor *a = cur_actor();
	u8 n;
	u8 saved;
	u8 ed;

	n = a->u.t6e_column.stack_count;
	if(n != 0) {
		a->u.t6e_column.stack_count = 0;
		/* CLC; LDA #0; SBC (+$1B) => -ext - 1 */
		ed = (u8)(~a->ext[0]);
		g_game.scratch.ext_base[0] = ed;
		saved = DAT_35f6;
		DAT_35f6 = 1;
		g_ram[0x35f6] = 1;
		n = (u8)(n - 1); /* guest DEX before first spawn test */
		while(n != 0) {
			if(FUN_1b42(a->type, 0, 0) == 0)
				f6_ptr()[0x1f] = 0;
			/* Guest FUN_1afe($ED) on parent ($3D), not child, spawned or not */
			FUN_1afe(ed);
			n = (u8)(n - 1);
		}
		DAT_35f6 = saved;
		g_ram[0x35f6] = saved;
	}
	FUN_1fe9();
}

/*
 * ai_shot_7f99 - guest t$35 @$7F99 (twin spit + t$42 gun shots).
 * $1FC9 #$03; bump; X-16. TREY on-demand reloc ~$7F19  -  same body.
 */
void ai_shot_7f99(void)
{
	if(FUN_1fc9(3))
		return;
	FUN_2289();
	FUN_1b02(0xF0);
}

/*
 * ai_coil_7fc6 - guest t$65 coil (YARB @$7FC6 / ZEBA overlay @$7824).
 * If $0A: X-2. Path @$0C drives coil open/spin ($6E -> +$1F). X-1.
 * +$1F==5 (tight): $1FFF ignored, JMP $2314 contact shove -- invulnerable.
 * Else (open): optional SFX if $6E==2; fat +$1E bump then restore;
 * JMP $1FC9 #$34 killable. ZEBA shares PC $7824 with BOTZ t$92 -- see
 * FUN_165f case $7824 type dispatch.
 */
void ai_coil_7fc6(void)
{
	Actor *a = cur_actor();

	if(g_game.camera.scroll_gate != 0)
		FUN_1b02(0xfe);
	FUN_262f(0x0c);
	FUN_1b02(0xff);

	if(g_game.path.event != 0)
		a->u.t65_coil.state = g_game.path.event;

	if(a->u.t65_coil.state == 5) {
		(void)FUN_1fff();
		FUN_2314();
		return;
	}

	if(g_game.path.event == 2)
		(void)FUN_1cad(0x0d);
	a->ext[3] = 0x19;
	FUN_2289();
	a->ext[3] = 8;
	s_walk_abort = FUN_1fc9(0x34);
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
void ai_break_7fec(void)
{
	Actor *a = cur_actor();

	FUN_2289();
	if(a->u.t6f_break.wrecked == 0) {
		if(FUN_1fff() == 0)
			return;
		(void)FUN_3031();
		FUN_2269(0x80);
		a->u.t6f_break.wrecked = 1;
		/* guest BRA $800E -- wreck art this frame */
	}
	a->ext[0] = 0x13;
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
void ai_break_81f7(void)
{
	Actor *a = cur_actor();
	u8 n;

	FUN_2289();
	if(a->u.t71_break.wrecked == 0) {
		if(FUN_1fff() == 0)
			return;
		if(g_game.box.hit_type != 2)
			return;
		(void)FUN_3031();
		for(n = 0x28; n != 0; n--)
			FUN_2269(0x10);
		a->u.t71_break.wrecked = 1;
		/* guest BRA $8226 -- wreck art this frame */
	}
	a->ext[0] = 0x11;
	FUN_276e(0xb1, 2);
	(void)FUN_1fff();
}

/*
 * ai_near_89 - guest t$89 @$83B8 (NEAR giant vertical teeth).
 * +$1F delay then +$20 countdown: every other frame Y += +$21.
 * VFLIP if +$21 neg. Dual $284C #$0F/#$13 laser (ignore hit) + bump.
 * Indestructible solid.
 */
void ai_near_89(void)
{
	Actor *a = cur_actor();
	u8 n;

	n = a->u.t89_near.delay;
	if(n != 0) {
		a->u.t89_near.delay = (u8)(n - 1);
	} else {
		n = a->u.t89_near.move_count;
		if(n != 0) {
			a->u.t89_near.move_count = (u8)(n - 1);
			if((g_game.camera.frame & 1) == 0)
				FUN_1afe(a->u.t89_near.vel_y);
		}
	}

	if((s8)a->u.t89_near.vel_y < 0)
		a->sprctl0 = (u8)(a->sprctl0 | 0x10);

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
 * ai_eye_8439 - guest t$21 @$8439 (STAR eyeball).
 * If $70!=0 (twin already collected) free; else path @$09, $1FC9 #$40, bump.
 */
void ai_eye_8439(void)
{
	if(g_game.ship.weapons[0] != 0) {
		FUN_35f7();
		return;
	}
	FUN_262f(9);
	if(FUN_1fc9(0x40))
		return;
	FUN_2289();
}

/*
 * ai_mountain_8581 - guest t$57 (TRYX @$8581 / ZAXX @$78B7).
 * goz_1710(#$AF) left-cull; JMP $1FE9  -  laser probe + player bump $2294.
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
 * ai_near_8a - guest t$8A @$8669 (NEAR sliding claw).
 * +$21!=0 death/debris: DEC; free at 0; every $20 frames spawn twin
 * $8A (copy CTL0) via $1B34; X+=1.
 * Idle: once seed +$1F from RNG; sine-ish X from (+$1F++)&7 (sign-extend
 * bit2); laser (discard) + bump.
 */
void ai_near_8a(void)
{
	Actor *a = cur_actor();
	u8 n;
	u8 dx;

	n = a->u.t8a_near.death_timer;
	if(n != 0) {
		n = (u8)(n - 1);
		if(n == 0) {
			FUN_35f7();
			return;
		}
		a->u.t8a_near.death_timer = n;
		if((n & 0x1f) == 0) {
			if(FUN_1b34(0x8a, 0, 0) == 0)
				f6_ptr()[0] = a->sprctl0;
		}
		FUN_1b02(1);
		return;
	}

	if(a->u.t8a_near.seeded == 0) {
		a->u.t8a_near.seeded = 1;
		a->u.t8a_near.wave = (u8)(FUN_1fa0() & 7);
	}

	n = (u8)(a->u.t8a_near.wave + 1);
	a->u.t8a_near.wave = n;
	dx = (u8)(n & 7);
	if((dx & 4) != 0)
		dx = (u8)(dx | 0xfc);
	FUN_1b02(dx);
	(void)FUN_1fff();
	FUN_2289();
}

/*
 * ai_star_86a5 - guest t$3A @$86A5 (STAR 8-barrel star turret).
 * Stationary (world scroll only). Each frame: $1FC9 #$50, bump, spawn
 * t$39 at same xy; rotate host +$1F through 0..7 into child +$1F (barrel).
 */
void ai_star_86a5(void)
{
	Actor *a = cur_actor();
	u8 dir;

	if(FUN_1fc9(0x50))
		return;
	FUN_2289();
	FUN_347d(0x39);
	if(f6_hi() == 0)
		return;
	FUN_1bad();
	dir = (u8)((a->u.t3a_star.dir + 1) & 7);
	a->u.t3a_star.dir = dir;
	f6_ptr()[0x1f] = dir;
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
	Actor *a = cur_actor();
	u8 st = a->u.t36_frog.part;

	if(st == 0) {
		a->u.t36_frog.part = 1;
		if(FUN_1b42(0x36, 0, 7) != 0) {
			FUN_35f7();
			return;
		}
		f6_ptr()[0x1f] = 2;
		f6_ptr()[0x1c] = 0x0a;
		f6_ptr()[0x1d] = 0x11;
		a->pal[2] = 0x48;
		a->pal[3] = 0x9a;
		/* fall through as body */
	} else {
		st = (u8)(st - 1);
		if(st != 0)
			goto frog_mouth;
	}

	/* body (+$1F==1) */
	FUN_1c55(5, 7);
	if(FUN_23d4(0x36) != 0)
		return;

	if(f6_ptr()[0x20] == 0x08) {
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
	if(g_game.path.event != 0x10)
		return;
	FUN_1cad(0x0c);
	(void)FUN_1b42(0x5f, 4, 0x1e);
	return;

frog_mouth:
	if(a->u.t36_frog.mouth == 0x08)
		return;
	FUN_262f(0x0b);
	if(g_game.path.event != 0)
		a->u.t36_frog.mouth = g_game.path.event;
	if(a->u.t36_frog.mouth != 1)
		return;
	if(FUN_1fff() == 0)
		return;
	a->u.t36_frog.mouth = 0x08;
	(void)FUN_3031();
	FUN_1bf5();
}

/*
 * ai_near_90 - guest t$90 @$8815 (NEAR jaw body / mirrored head).
 * Anti-cull while Xhi==0. Laser discarded + bump  -  indestructible.
 */
void ai_near_90(void)
{
	Actor *a = cur_actor();

	if((u8)(a->x >> 8) == 0) {
		g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);
	}
	(void)FUN_1fff();
	FUN_2289();
}

/*
 * ai_eyes_89d4 - guest t$68 @$89D4 (YARB twin eyes on green tube).
 * +$1F==0 (paired): path @$09 (step/walk), bump, laser -> score $10,
 * spawn sibling t$68 at (0,+8) as flying eye (+$1F=1, +$1D=6, SPRIMAGE
 * tmpl+$02D4), convert self to other flying eye (+$1F=$FF, same image).
 * +$1F!=0 (split eye): Y+=(+$1F) so +1 or -1, X+=$FB, $1FC9 #$40, bump.
 */
void ai_eyes_89d4(void)
{
	Actor *a = cur_actor();

	if(a->u.t68_eyes.split_dy == 0) {
		FUN_262f(0x09);
		FUN_2289();
		if(FUN_1fff() == 0)
			return;
		FUN_2269(0x10);
		if(FUN_1b42(0x68, 0, 8) == 0) {
			f6_ptr()[0x1f] = 1;
			f6_ptr()[0x1d] = 6;
			FUN_2784(0xd4, 2);
		}
		a->u.t68_eyes.split_dy = 0xff;
		a->ext[2] = 6;
		FUN_276e(0xd4, 2);
		return;
	}

	FUN_1afe(a->u.t68_eyes.split_dy);
	FUN_1b02(0xfb);
	if(FUN_1fc9(0x40))
		return;
	FUN_2289();
}

/*
 * dish_shotgun_63 - guest $8AC5 / $8AF7: SFX $0A, then `count` t$63 at
 * X=$F6, Y=(rand&$1F)-$10. The SBC has no SEC: the first bolt borrows
 * from $1CAD's carry out (c, the caller's carry, when muted; else
 * $36E4's no-voice flag), each later one from $1B34's spawn-failed carry.
 * Landmine: whether a voice is free follows the sound engine's own clock,
 * so the first bolt's Y can be 1 off the guest's; that is not this code.
 */
static void dish_shotgun_63(byte count, byte c)
{
	byte dy;

	(void)FUN_1cad(0x0a);
	if(s_1cad_carry <= 1)
		c = s_1cad_carry;
	do {
		dy = (byte)((FUN_1fa0() & 0x1f) - 0x10 - (c ^ 1));
		c = FUN_1b34(0x63, 0xf6, dy);
	} while(--count != 0);
}

/*
 * ai_dish_8a9e - guest t$34 @$8A9E (XTNT megaphone / radar body).
 * Once: spawn t$33 eye at (0,0). Hitbox cycle $284C $0E/$12/$16.
 * Laser on primary box: SFX + 7x t$63 shotgun, no self damage.
 * +$1F!=0 (eye signaled kill): 12x shotgun, score $60, $3031, $1F93.
 */
void ai_dish_8a9e(void)
{
	Actor *a = cur_actor();

	if(a->u.t34_dish.spawned == 0) {
		a->u.t34_dish.spawned = 1;
		DAT_35f6 = 1;
		g_ram[0x35f6] = 1;
		(void)FUN_1b34(0x33, 0, 0);
		DAT_35f6 = 0;
		g_ram[0x35f6] = 0;
	}

	goz_284c(0x0e);
	FUN_2289();
	if(FUN_1fff() != 0) {
		dish_shotgun_63(7, 1);
		return;
	}

	goz_284c(0x12);
	FUN_2289();
	(void)FUN_1fff();
	goz_284c(0x16);

	if(a->u.t34_dish.eye_dead == 0)
		return;
	dish_shotgun_63(0x0c, (u8)((u16)g_game.actor_sys.type_rec >= 0xffea));
	FUN_2269(0x60);
	(void)FUN_3031();
	FUN_1f93();
}

/*
 * ai_blast_8b3b - guest t$63 @$8B3B (BASE) / @$8E64 (XTNT shotgun bolt).
 * On NERB $8E64 is t$12's JMP $1750 instead; the dispatch peeks for it.
 * Cart-loaded template. If +$1F < 0: +$1F = (FUN_1fa0()&3)+1 (speed 1..4).
 * +$0C = step; X += ~(step<<1) via $1B02 (fast left); +$1C = step<<3.
 * JMP $2308: FUN_2289; on hit FUN_1f93.
 */
void ai_blast_8b3b(void)
{
	Actor *act = cur_actor();
	u8 step = act->u.t63_blast.speed;
	u8 a;

	if((s8)step < 0) {
		step = (u8)((FUN_1fa0() & 3) + 1);
		act->u.t63_blast.speed = step;
	}
	act->hsize = (u16)((act->hsize & 0x00ff) | ((u16)step << 8));
	a = (u8)(step << 1);
	FUN_1b02((u8)(a ^ 0xFF));
	act->ext[1] = (u8)(a << 2);
	/* guest JMP $2308 */
	if(FUN_2289() != 0)
		FUN_1f93();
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
void ai_flame_8bd0(void)
{
	Actor *a = cur_actor();
	u8 phase;
	u8 x;

	if((g_game.camera.frame & 3) == 0)
		a->sprctl0 = (u8)(a->sprctl0 ^ 0x20);

	phase = (u8)(a->u.t76_flame.phase_step + a->u.t76_flame.phase);
	a->u.t76_flame.phase = phase;

	x = (u8)(phase & 0x1f);
	if((phase & 0x20) != 0)
		x = (u8)(x ^ 0x1f);
	x = (u8)(x + 8);

	FUN_312f(x);
	a->ext[0] = (u8)(x << 1);
	(void)FUN_2289();
}

/*
 * ai_eye_8d8c - guest t$33 @$8D8C (XTNT pulsing eye in dish).
 * Laser: score $60, explode, find t$34 via $23D4 and set its +$1F=1
 * (dish death shotgun), then $1F93. Miss: path @$09 pulse + bump.
 * Only the eye accepts real damage  -  dish hits just retaliate.
 */
void ai_eye_8d8c(void)
{
	if(FUN_1fff() != 0) {
		FUN_2269(0x60);
		(void)FUN_3058();
		if(FUN_23d4(0x34) != 0)
			return;
		f6_ptr()[0x1f] = 1;
		FUN_1f93();
		return;
	}
	FUN_262f(0x09);
	FUN_2289();
}

/*
 * ai_zeta_8d - guest t$8D @$8DBE (ZETA companion platform).
 * Anti-cull; free when boss latch $0C set. Otherwise idle (scenery).
 */
void ai_zeta_8d(void)
{
	g_game.actor_sys.cull_skip = (char)(g_game.actor_sys.cull_skip + 1);
	if(g_game.session.boss_dead != 0)
		FUN_35f7();
}

/*
 * ai_gun_8e6f - guest t$42 @$8E6F (STAR manned gun base).
 * +$20==0: fire  -  when ($08&7)==0 spawn t$35 at dx=$DD; JMP $1FE9.
 * +$20!=0: DEC each frame (armed by t$43 death); on 0 explode ($1B34 t$07
 * + $3031 + $1F93). Wide solid; not the $4B aim-turret.
 */
void ai_gun_8e6f(void)
{
	Actor *a = cur_actor();
	u8 st = a->u.t42_gun.fuse;

	/* +$20 fuse (set by t$43): still fires while counting; die at 0 */
	if(st != 0) {
		st = (u8)(st - 1);
		a->u.t42_gun.fuse = st;
		if(st == 0) {
			if(FUN_1b34(0x07, 0, 0x32) == 0)
				(void)FUN_3031();
			FUN_1f93();
			return;
		}
	}
	if((g_game.camera.frame & 7) == 0)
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
	if(g_game.box.hit_type != 3)
		return;
	FUN_2269(0x55);
	if(FUN_23ba(0x42) == 0)
		f6_ptr()[0x20] = 5;
	(void)FUN_3058();
	FUN_1f93();
}

/*
 * ai_eye_44 - guest t$44 (TREY floating eye; cart file $45 / ~$7B16).
 * $1FC9 #$30; bump; +$1F phase & $0F -> Y += $3387[phase]; X-2;
 * DEC +$20, on underflow reload #$0E and FUN_1b42($35, $EC, $09).
 * One sprite  -  bob is the animation (no frame cycle).
 */
void ai_eye_44(void)
{
	Actor *a = cur_actor();
	u8 phase;
	u8 t;
	s8 dy;

	if(FUN_1fc9(0x30))
		return;
	FUN_2289();

	phase = (u8)((a->u.t44_eye.bob_phase + 1) & 0x0f);
	a->u.t44_eye.bob_phase = phase;
	dy = (s8)g_ram[(u16)(0x3387 + phase)];
	/* Cold / missing table: bake guest bytes. */
	if(g_ram[0x3387] == 0 && g_ram[0x3388] == 0)
		dy = s_eye44_bob[phase];
	FUN_1afe((u8)dy);
	FUN_1b02(0xfe);

	t = (u8)(a->u.t44_eye.fire_timer - 1);
	a->u.t44_eye.fire_timer = t;
	if((s8)t >= 0)
		return;
	a->u.t44_eye.fire_timer = 0x0e;
	(void)FUN_1b42(0x35, 0xec, 0x09);
}

/*
 * ai_jelly_69 - guest t$69 (cart body; AI @ tmpl+$10).
 * Dual sprite: onion head (+$1F=1) + tentacles (+$1F=2) spawned at (1,13).
 * Head: bump + $1FC9 #$90. Tentacles: VSIZ pulse via $312F, solid $1FE9
 * (no kill path). On head death: fade (+$1F=3, +$20=$11, $3124 shrink).
 */
void ai_jelly_69(void)
{
	Actor *a = cur_actor();
	u8 phase;
	u8 step;
	u8 len;
	u8 extent;
	u8 st = a->u.t69_jelly.state;

	if(st == 0) {
		a->u.t69_jelly.state = 1;
		DAT_35f6 = 1;
		g_ram[0x35f6] = 1;
		if(FUN_1b34(0x69, 1, 0x0d) != 0) {
			FUN_35f7();
			return;
		}
		f6_ptr()[0x1f] = 2;
		f6_ptr()[0x0f] = 0x09;
		f6_ptr()[0x10] = 0xab;
		f6_ptr()[0x11] = 0xc0;
		FUN_2784(0xc0, 1);
		/* fall through as head (+$1F=1) */
		FUN_2289();
		s_walk_abort = FUN_1fc9(0x90);
		return;
	}

	st = (u8)(st - 1);
	if(st == 0) {
		/* was 1: onion head */
		FUN_2289();
		s_walk_abort = FUN_1fc9(0x90);
		return;
	}

	st = (u8)(st - 1);
	if(st != 0) {
		/* was 3+: fade countdown */
		goto jelly_fade;
	}

	/* was 2: tentacles */
	if(FUN_311a() != 0)
		goto jelly_fade_enter;

	if(FUN_1fa0() < 0x1e) {
		a->sprctl0 = (u8)(a->sprctl0 ^ (u8)((FUN_1fa0() << 2) & 0x20));
	}

	step = a->u.t69_jelly.step;
	phase = (u8)(a->u.t69_jelly.phase + step);
	a->u.t69_jelly.phase = phase;
	len = (u8)(phase & 0x3f);
	if((phase & 0x40) != 0)
		len = (u8)(len ^ 0x3f);
	len = (u8)(len + 8);
	FUN_312f(len);
	extent = (u8)(len >> 1);
	extent = (u8)(extent + extent + extent); /* 3*(len/2) */
	a->ext[2] = extent;
	FUN_1fe9();
	return;

jelly_fade_enter:
	a->u.t69_jelly.state = 3;
	a->u.t69_jelly.phase = 0x11;
jelly_fade:
	{
		u8 c = a->u.t69_jelly.phase;

		c = (u8)(c - 1);
		if(c == 0) {
			FUN_35f7();
			return;
		}
		a->u.t69_jelly.phase = c;
		FUN_3124(c);
		FUN_1fe9();
	}
}

/*
 * ai_missile_3e - guest t$3E (cart file $3F; not in STAR cold $4314).
 * Extents $00,$50,$0A,$00  -  long horizontal. Each frame:
 *   $1FFF -> on hit: $3058, spawn two t$07 at dx=$3C/$1E, score #$35, $1F93
 *   always $2289 then JMP $1B02 with A=$F1 (X -= 15)  -  fast R->L.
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

/*
 * ai_robot_head_5d - guest t$5D (TREY walker head; cart ~$7BE8).
 * +$1F!=0: spawn legs t$5E at (0,+1) once. +$20 death rise then score #$55.
 * +$21 fire latch (from legs): spawn t$45 at (-23,-1), child +$1F=$F6, SFX.
 * Bump + JMP $1FFF (laser on head alone does not kill -- legs arm +$20).
 * Landmine: when the legs cannot spawn the head frees itself and does
 * not return - FUN_35f7 leaves $3D on the next object, and the rest of
 * this body (+$20, +$21, bump, $1FFF) runs on that one.
 */
void ai_robot_head_5d(void)
{
	Actor *a = cur_actor();
	u8 t;

	if(a->u.t5d_robot_head.spawn_legs != 0) {
		a->u.t5d_robot_head.spawn_legs = 0;
		if(FUN_1b34(0x5e, 0, 1) != 0) {
			FUN_35f7();
			a = cur_actor();
		}
	}

	t = a->u.t5d_robot_head.death_timer;
	if(t != 0) {
		t = (u8)(t - 1);
		a->u.t5d_robot_head.death_timer = t;
		if(t == 0) {
			FUN_2269(0x55);
			(void)FUN_3031();
			FUN_1f93();
			return;
		}
		FUN_1afe(3);
	}

	if(a->u.t5d_robot_head.fire_latch != 0) {
		a->u.t5d_robot_head.fire_latch = 0;
		if(FUN_1b42(0x45, 0xe9, 0xff) == 0) {
			f6_ptr()[0x1f] = 0xf6; /* X step -10 */
			FUN_1cad(3);
		}
	}

	FUN_2289();
	(void)FUN_1fff();
}

/*
 * ai_robot_legs_5e - guest t$5E (TREY walker legs; TREY @$8977, cart ~$7F52).
 * $1710 #$AF cull; path @$0E; step SFX when $6E==2; glue head via $23EE+$1BAD
 * at (-4,+1); $6E!=0 arms head +$21 fire; laser hit -> head +$20=$0A + kill.
 * The head goes off-screen first and $1662 culls it; the legs then free on
 * the $23EE miss.
 */
void ai_robot_legs_5e(void)
{
	byte hit;

	if(goz_1710(0xaf) != 0)
		return;

	FUN_262f(0x0e);
	if(g_game.path.event == 2)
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

	if(g_game.path.event != 0)
		f6_ptr()[0x21] = 1;

	if(hit == 0)
		return;

	f6_ptr()[0x20] = 0x0a;
	FUN_2269(0x30);
	(void)FUN_3031();
	FUN_1f93();
}

/*
 * ai_ship_32 - guest t$32 (cart file $33).
 * Verified dump_ingame2_star: slot@$9201 AI@$921D  -  AI bytes == cart.
 *   $262F($0E) path/anim; $30DD(3,7) vel+step; X+=$FF; $1FC9 #$18; $2289.
 */
void ai_ship_32(void)
{
	FUN_262f(0x0E);
	goz_30dd(3, 7);
	FUN_1b02(0xFF);
	if(FUN_1fc9(0x18))
		return;
	FUN_2289();
}

/*
 * ai_shot_39 - guest t$39 (cart file $3A; shot from t$3A).
 * Path VM tmpl+$0E (sprite mode); $25DD 8-way step; lifetime +$20
 * (tmpl sets $14). +$20==$FF: bump only. Else $1FC9 #$03, bump, DEC life.
 */
void ai_shot_39(void)
{
	Actor *a = cur_actor();

	FUN_262f(0x0E);
	goz_25dd();
	if(a->u.t39_shot.life == 0xff) {
		FUN_2289();
		return;
	}
	if(FUN_1fc9(3))
		return;
	FUN_2289();
	a->u.t39_shot.life = (u8)(a->u.t39_shot.life - 1);
	if(a->u.t39_shot.life == 0)
		FUN_35f7();
}

/*
 * ai_static_38 - guest t$38 (TREY static orb; cart file $39).
 * Stationary hazard: FUN_2289 contact damage; FUN_1c55(1,$0F) pen churn;
 * XOR SPRCTL0 bits $10/$20 from (rng<<3)  -  TV-static flicker. No move/shoot.
 * On-demand load (not in TREY preload)  -  type-id dispatch only.
 */
void ai_static_38(void)
{
	Actor *a = cur_actor();

	FUN_2289();
	FUN_1c55(1, 0x0f);
	a->sprctl0 = (u8)(a->sprctl0 ^ (u8)((FUN_1fa0() << 3) & 0x30));
}

/*
 * ai_wasp_3d - guest t$3D (cart file $3E; dump_ingame2_star AI@$931E).
 * No shots. If $0A!=0: X-2. Anim frame +$20 via tmpl+$0B -> $276E.
 * Bump; laser: +$1F HP (tmpl=5) chip score #$05, or kill #$60+$3031+$1F93.
 * Miss: X-2, palette $1C55(9,$0C). Flies left through the stage.
 */
void ai_wasp_3d(void)
{
	Actor *a = cur_actor();
	u8 frame;
	u8 *anim;

	if(g_game.camera.scroll_gate != 0)
		FUN_1b02(0xFE);
	FUN_2762(0x0B);
	frame = (u8)((a->u.t3d_wasp.anim_frame + 1) & 3);
	a->u.t3d_wasp.anim_frame = frame;
	anim = f6_ptr();
	FUN_276e(anim[(u16)(frame << 1)],
		anim[(u16)((frame << 1) + 1)]);
	FUN_2289();
	if(FUN_1fff() != 0) {
		if(a->u.t3d_wasp.hp != 0) {
			a->u.t3d_wasp.hp = (u8)(a->u.t3d_wasp.hp - 1);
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

/* cloud_step - OURS. Guest table byte, or fb's copy while it is unloaded. */
static byte cloud_step(ushort base, byte idx, const byte *fb)
{
	byte v = RAM(base + idx);

	if(g_ram[0x247b] == 0 && g_ram[0x247c] == 0)
		return fb[idx & 7];
	return v;
}

/*
 * ai_zeta_8f - guest t$8F @$910A (ZETA grey grow/shrink chaser cloud).
 * Each frame: Y += +$20; +$1F += 2 (phase). Scale H/VSIZ lo from |phase|
 * (two ASLs, clamp $FF); copy hi-nibble into +$1B..+$1E extents. When
 * scale nibble hits 0 -> free (pop). Flicker CTL0 bits $30. On player
 * touch: $2193 knock. Else $24A8 aim + step toward ship ($247A/$2482).
 * Spawned by t$8B (VFLIP bank); cart-loaded type  -  absent until first spawn.
 */
void ai_zeta_8f(void)
{
	Actor *a = cur_actor();
	u8 phase;
	u8 scale;
	u8 nib;
	u8 idx;
	u8 i;

	FUN_1afe(a->u.t8f_zeta.vel_y);

	phase = (u8)(a->u.t8f_zeta.phase + 2);
	a->u.t8f_zeta.phase = phase;
	if((s8)phase < 0)
		phase = (u8)((phase ^ 0xff) & 0x7f);

	scale = (u8)(phase << 1);
	if((s8)scale < 0)
		scale = 0xff;
	scale = (u8)(scale << 1);

	a->vsize = (u16)((a->vsize & 0xff00) | scale);
	a->hsize = (u16)((a->hsize & 0xff00) | scale);

	nib = (u8)(scale >> 4);
	if(nib == 0) {
		FUN_35f7();
		return;
	}
	for(i = 0; i < 4; i++)
		((u8 *)a)[(u8)(0x1b + i)] = nib;

	a->sprctl0 = (u8)(a->sprctl0 ^ (u8)(FUN_1fa0() & 0x30));

	if(FUN_2349() != 0) {
		FUN_2193();
		return;
	}

	(void)goz_24a8();
	idx = g_game.aim.dir & 7;
	FUN_1b02(cloud_step(0x247a, idx, s_cloud_dx));
	FUN_1afe(cloud_step(0x2482, idx, s_cloud_dy));
}

/* cry_tab8 - OURS. Guest table byte, or fallback's while it is unloaded. */
static byte cry_tab8(ushort base, byte i, const byte *fallback)
{
	byte v = RAM(base + i);
	if(g_ram[0x323B] == 0 && g_ram[0x323D] == 0)
		return fallback[i & 7];
	return v;
}

/*
 * FUN_325d - guest $325D. If $0A!=0, RTS with no spawn and the caller's
 * carry: the crystal arrives from CMP #$19 with +$1F=1, C clear, so it
 * reads success. Else ring-offset spawn t$56 via $1B34($322B/$3233,X);
 * child +$20 = (orient+delta)&7.
 * Returns 1=SEC fail, 0=CLC ok. Crystal calls with delta $01 then $FF.
 */
byte FUN_325d(byte delta)
{
	byte orient;
	byte x_off;
	byte y_off;
	byte child_dir;

	if(g_game.camera.scroll_gate != 0)
		return 0;
	orient = cur_actor()->u.t56_crystal.orient & 7;
	y_off = cry_tab8(0x322B, orient, s_cry_ring_y);
	x_off = cry_tab8(0x3233, orient, s_cry_ring_x);
	if(FUN_1b34(0x56, x_off, y_off) != 0)
		return 1;
	child_dir = (byte)((orient + delta) & 7);
	f6_ptr()[0x20] = child_dir;
	return 0;
}

/*
 * ai_crystal_7534 - guest t$56 (XRXS @$7534 / BROT reloc @$76A8).
 * +$21!=0: mature (H/VSIZ hi=1), bump + FUN_1FC9 #$39.
 * Else: grow  -  orientation +$20 picks extents/flips/SPRIMAGE; +$1F from
 * $19->0 scales HSIZ/VSIZ lo; FUN_1FC9 #$40 each frame; bump if phase
 * large. Image addends from $324D/$3255 (upright vs diagonal pens).
 * WARNING: BROT AI PC $76A8 collides with YARB t$61 plant  -  FUN_165f
 * must type-dispatch (see case 0x76a8).
 */
void ai_crystal_7534(void)
{
	Actor *act = cur_actor();
	u8 phase;
	u8 orient;
	u8 scale;
	u8 a;

	/* Mature: full scale hi, lethal / shootable */
	if(act->u.t56_crystal.mature != 0) {
		act->vsize = (u16)((act->vsize & 0x00ff) | 0x0100);
		act->hsize = (u16)((act->hsize & 0x00ff) | 0x0100);
		FUN_2289();
		FUN_1fc9(0x39);
		return;
	}

	if(act->u.t56_crystal.param_22 != 0)
		g_game.palette.no_flash = 1;
	goz_0bed();

	phase = act->u.t56_crystal.phase;
	if(phase == 0x19) {
		orient = act->u.t56_crystal.orient & 7;
		act->ext[0] = cry_tab8(0x323B, orient, s_cry_e8);
		act->ext[1] = cry_tab8(0x323D, orient, s_cry_e9);
		act->ext[2] = 5;
		act->ext[3] = 5;
		act->sprctl0 = (u8)((act->sprctl0 & 0xCF) |
			cry_tab8(0x3245, orient, s_cry_flip));
		g_game.scratch.image[1] = cry_tab8(0x324D, orient, s_cry_img_hi);
		g_game.scratch.image[0] = cry_tab8(0x3255, orient, s_cry_img_lo);
		FUN_2772();
	}

	phase = (u8)(act->u.t56_crystal.phase - 1);
	act->u.t56_crystal.phase = phase;

	if(phase == 0) {
		if(FUN_325d(1) != 0)
			act->u.t56_crystal.phase = 1;
		else
			(void)FUN_325d(0xff);
	} else if((s8)phase < 0) {
		if(phase < 0xEB)
			FUN_1afe(3);
	} else {
		a = (u8)(0x1f - phase);
		scale = (u8)((((((a << 1) | 1) << 1) | 1) << 1) | 1);
		act->hsize = (u16)((act->hsize & 0xff00) | scale);
		act->vsize = (u16)((act->vsize & 0xff00) | scale);
	}

	if(FUN_1fc9(0x40))
		return;
	phase = act->u.t56_crystal.phase;
	if((s8)phase < 0 || phase < 0x14)
		FUN_2289();
}

/* digi_bake_pcm - OURS. s_digi_pcm from the guest's ROR-per-pass stream. */
static void digi_bake_pcm(void)
{
	int pass;
	int i;
	int n = 0;

	for(pass = 0; pass < GOZ_DIGI_PASSES; pass++) {
		for(i = 0; i < GOZ_DIGI_SAMP_LEN; i++) {
			byte samp = RAM(0x7a90 + i);
			byte x = (byte)pass;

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
	if(g_game.palette.blackout == 0) {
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
void ai_digi_8d90(void)
{
	Actor *a = cur_actor();
	u8 cnt;

	g_game.password.repeat = 0;
	a->x = (u16)((a->x & 0xff00) | 0x50);

	/* While laugh plays: scrub eyes; joy aborts PCM (attract skip stops too). */
	if(goz_pcm_playing()) {
		int pos = goz_pcm_pos();
		u8 samp;

		if(pos < 0)
			pos = 0;
		if(pos >= GOZ_DIGI_PCM_LEN)
			pos = GOZ_DIGI_PCM_LEN - 1;
		samp = (u8)s_digi_pcm[pos];
		digi_eyes_from_samp(samp);
		if(DAT_fcb0 != 0)
			goz_pcm_stop();
		return;
	}

	cnt = a->u.t95_digi.countdown;
	if(cnt == 0) {
		/* LAB_8d66 -- post-digi / idle: spawn t$2D bubbles + eye flicker */
		u8 xoff = (u8)((FUN_1fa0() & 0x3f) - 0x20);
		u8 br;
		if(FUN_1b42(0x2d, xoff, 0) == 0) {
			f6_ptr()[0x24] = 1;
			f6_ptr()[0x25] = 0xfa;
			(void)FUN_1cad(4);
		}
		/* Guest: STA $FDB7 = RNG (BR packed); G=0. */
		br = FUN_1fa0();
		digi_eyes_hw(0, br);
		return;
	}
	cnt = (u8)(cnt - 1);
	a->u.t95_digi.countdown = cnt;
	if(cnt != 0)
		return;

	/* ---- digi start (guest @$8DA3); host oneshot, no frame block ---- */
	digi_bake_pcm();
	FUN_2762(8);
	g_game.scratch.tmp[0] = (u8)GOZ_DIGI_SAMP_LEN;
	g_game.scratch.tmp[1] = (u8)(GOZ_DIGI_SAMP_LEN >> 8);
	/* rate/gain 0 -> host defaults (GOZ_PCM_RATE_HZ / GOZ_PCM_GAIN). */
	goz_pcm_play(s_digi_pcm, GOZ_DIGI_PCM_LEN, 0, 0);
	digi_eyes_from_samp((u8)s_digi_pcm[0]);
}

static short goz_s16(ushort addr)
{
	return (short)(RAM(addr) | ((ushort)RAM(addr + 1) << 8));
}

/*
 * ai_tentacle_7fea - guest t$41 @$7FEA (STAR city eye + whip chain; the
 * same code is at $75F0 in TENT and $84E6 in XTNT).
 *
 * Script FB 21 02 / FB 22 0A: +$21=2, +$22=10.
 *   Host (+$21!=0): spawn once, then whip. Eye invulnerable while any
 *   body segment remains (whip path skips host $1FFF).
 *   Body (+$21==0): if back-link is another body, copy +$1F (phase delay
 *   line) and ignore laser; else this is the arm tip  -  killable.
 * Whip: accumulate $3317/$3327 steps along back-links; first segment gets
 *   fresh phase from tip+$20 via $3367+tip+$24; later segs use lagged +$1F
 *   -> traveling sine / S-curve (not a straight windshield wiper).
 */
void ai_tentacle_7fea(void)
{
	Actor *a = cur_actor();
	u8 *seg;
	u8 phase;
	u8 first;
	u16 acc_x, acc_y;
	s16 dx, dy;
	int guard;

	if(goz_1710(0x96) != 0)
		return;

	/* ---- body segment (+$21==0) ---- */
	if(a->u.t41_tentacle.spawn_state == 0) {
		goz_2391();
		for(guard = 0; guard < 64; guard++) {
			u8 t;
			u16 cur = (u16)f6_addr();

			if(cur < GOZ_POOL_BASE || cur >= GOZ_POOL_END)
				break;
			t = f6_ptr()[2];
			if(t == 0x07) {
				if(FUN_239d() != 0)
					break;
				continue;
			}
			if(t == 0x41 && f6_ptr()[0x21] == 0) {
				/* Inner link: propagate phase; $1FFF result ignored */
				f6_ptr()[0x1f] = a->u.t41_tentacle.phase;
				(void)FUN_1fff();
				FUN_2289();
				return;
			}
			break;
		}
		/* Arm tip (no further body): killable */
		a->sprctl0 = (u8)(a->sprctl0 ^ (u8)(FUN_1fa0() & 0x30));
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
	if(a->u.t41_tentacle.spawn_state != 1) {
		a->u.t41_tentacle.spawn_state = (u8)(a->u.t41_tentacle.spawn_state - 1);
		(void)FUN_1be0(a->u.t41_tentacle.seg_count, 0x41);
		goz_284c(0x16);
	}
	FUN_2289();

	FUN_276e(0xC0, 3);

	/* Find first body segment on back-link chain ($2391, no pre-step) */
	goz_2391();
	for(guard = 0; guard < 64; guard++) {
		u8 t;
		u16 cur = (u16)f6_addr();

		if(cur < GOZ_POOL_BASE || cur >= GOZ_POOL_END)
			goto host_kill;
		t = f6_ptr()[2];
		if(t == 0x07) {
			if(FUN_239d() != 0)
				goto host_kill;
			continue;
		}
		if(t == 0x41 && f6_ptr()[0x21] == 0)
			break;
		goto host_kill;
	}
	if(guard >= 64)
		goto host_kill;

	/* Whip layout along back-links */
	acc_x = a->x;
	acc_y = a->y;
	g_game.scratch.seg_x = a->x;
	g_game.scratch.seg_y = a->y;
	first = 1;
	for(guard = 0; guard < 200; guard++) {
		seg = f6_ptr();
		if(first) {
			phase = (u8)((a->u.t41_tentacle.whip_phase + a->u.t41_tentacle.whip_step) & 0x1f);
			a->u.t41_tentacle.whip_phase = phase;
			phase = (u8)((g_ram[(u16)(0x3367 + phase)] + a->u.t41_tentacle.phase_offset) & 0x1f);
			seg[0x1f] = phase;
			first = 0;
		} else {
			phase = seg[0x1f];
		}
		dx = goz_s16((u16)(0x3317 + ((u16)phase << 1)));
		dy = goz_s16((u16)(0x3327 + ((u16)phase << 1)));
		acc_x = (u16)(acc_x + dx);
		acc_y = (u16)(acc_y + dy);
		seg[7] = (u8)acc_x;
		seg[8] = (u8)(acc_x >> 8);
		seg[9] = (u8)acc_y;
		seg[10] = (u8)(acc_y >> 8);
		g_game.scratch.seg_x = acc_x;
		g_game.scratch.seg_y = acc_y;

		for(;;) {
			if(FUN_239d() != 0)
				return;
			if(f6_ptr()[2] == 0x07)
				continue;
			if(f6_ptr()[2] == 0x41 && f6_ptr()[0x21] == 0)
				break;
			return;
		}
	}
	return;

host_kill:
	if(FUN_1fff() != 0) {
		FUN_2253(0x80, 5);
		(void)FUN_3031();
		FUN_1f93();
	}
}

/* shroom_tab8 - OURS. Guest table byte, or fallback's (0..7) if unloaded. */
static byte shroom_tab8(ushort base, byte i, const byte *fallback)
{
	byte v = RAM(base + i);
	if(g_ram[0x32f5] == 0 && g_ram[0x3309] == 0)
		return fallback[i & 7];
	return v;
}

/*
 * ai_shroom_78f6 - guest t$53 @$78F6 (NERB ceiling/floor mushrooms).
 * +$1F==0: set 1, RNG pick VSIZ word (+$0D/+0E) + +$1D from tables.
 * Else: pulse +$0D word +/-1 via +$20 phase (bit4 flips sign); JMP $1FE9.
 */
void ai_shroom_78f6(void)
{
	Actor *a = cur_actor();
	u8 idx;
	u8 dlo;
	u8 dhi;

	if(a->u.t53_shroom.state == 0) {
		a->u.t53_shroom.state = 1;
		idx = (u8)(FUN_1fa0() & 7);
		a->vsize = (u16)((a->vsize & 0xff00) |
			shroom_tab8(0x3309, idx, s_shroom_0d));
		a->vsize = (u16)((a->vsize & 0x00ff) |
			((u16)shroom_tab8(0x32FF, idx, s_shroom_0e) << 8));
		a->ext[2] = shroom_tab8(0x32F5, idx, s_shroom_1d);
	} else if(a->u.t53_shroom.state != 1) {
		/* Guest: force +$1F=1 and re-roll tables from mid-init. */
		a->u.t53_shroom.state = 1;
		idx = (u8)(FUN_1fa0() & 7);
		a->vsize = (u16)((a->vsize & 0xff00) |
			shroom_tab8(0x3309, idx, s_shroom_0d));
		a->vsize = (u16)((a->vsize & 0x00ff) |
			((u16)shroom_tab8(0x32FF, idx, s_shroom_0e) << 8));
		a->ext[2] = shroom_tab8(0x32F5, idx, s_shroom_1d);
	}

	dlo = 1;
	dhi = 0;
	a->u.t53_shroom.phase = (u8)(a->u.t53_shroom.phase + 1);
	if((a->u.t53_shroom.phase & 0x10) != 0) {
		dlo = 0xFF;
		dhi = 0xFF;
	}
	a->vsize = (u16)(a->vsize + (u16)(dlo | ((u16)dhi << 8)));
	FUN_1fe9();
}

/*
 * ai_crystal_79de - guest t$58 @$79DE (BROT vertical crystal barrier).
 * Looks mountain-like; indestructible solid via JMP $1FE9.
 * +$1F==0: already sized  -  solid only.
 * +$1F!=0: one-shot VSIZ/+ $1D from tables $3309/$32FF/$32F5 (same family
 *   as NERB t$53; index 0..9+ used  -  e.g. +$1F=$0A -> idx 9 -> vs=$0300),
 *   then clear +$1F. Bit7 set -> RNG idx &7 instead of DEC.
 * Cart @$F898; pair often same X, split Y (ceiling/floor pillars).
 */
void ai_crystal_79de(void)
{
	Actor *a = cur_actor();
	u8 idx;
	u8 n;

	n = a->u.t58_crystal.size;
	if(n != 0) {
		if((s8)n < 0)
			idx = (u8)(FUN_1fa0() & 7);
		else
			idx = (u8)(n - 1);
		a->vsize = (u16)((a->vsize & 0xff00) |
			shroom_tab8(0x3309, idx, s_shroom_0d));
		a->vsize = (u16)((a->vsize & 0x00ff) |
			((u16)shroom_tab8(0x32FF, idx, s_shroom_0e) << 8));
		a->ext[2] = shroom_tab8(0x32F5, idx, s_shroom_1d);
		a->u.t58_crystal.size = 0;
	}
	FUN_1fe9();
}
