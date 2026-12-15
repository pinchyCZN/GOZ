/*
 * goz_base.c - OURS. The host's view of guest memory, under every other
 * layer: guest addresses onto g_actor_pool, g_stage or g_ram, the actor
 * list links, the zero-page pointers the AIs run on ($3D, $F6, the player
 * and its parts, the hit list) and leaf helpers. goz.c includes it first.
 */

/* OURS. The host byte for guest address addr: g_actor_pool for a pool
 * byte, g_stage for a stage pack byte, else g_ram. Never walk a pointer
 * from here across the edge of either. */
u8 *guest_ptr(u16 addr)
{
	if(addr >= GOZ_POOL_BASE && addr < GOZ_POOL_END)
		return (u8 *)g_actor_pool + (addr - GOZ_POOL_BASE);
	if(addr >= STAGE_BASE && addr < STAGE_END)
		return g_stage.image + (addr - STAGE_BASE);
	return &g_ram[addr];
}

/* OURS. The guest address of a pointer guest_ptr gave. */
u16 guest_addr(const void *p)
{
	const u8 *b = (const u8 *)p;

	if(b >= (const u8 *)g_actor_pool && b < (const u8 *)(g_actor_pool + ACTOR_MAX))
		return (u16)(GOZ_POOL_BASE + (b - (const u8 *)g_actor_pool));
	if(b >= g_stage.image && b < g_stage.image + sizeof(g_stage.image))
		return (u16)(STAGE_BASE + (b - g_stage.image));
	return (u16)(b - g_ram);
}

/* OURS. The actor at guest address addr - a slot, or a list record
 * outside the pool ($14F2 glyphs, the $FF end record). */
Actor *actor_at(u16 addr)
{
	return (Actor *)guest_ptr(addr);
}

/* OURS. Guest address -> ActorRef (goz_actor.h). */
ActorRef actor_ref(u16 addr)
{
	if(addr >= GOZ_POOL_BASE && addr < GOZ_POOL_END &&
		(addr - GOZ_POOL_BASE) % GOZ_OBJ_SIZE == 0)
		return (ActorRef)((addr - GOZ_POOL_BASE) / GOZ_OBJ_SIZE + 1);
	if(addr >= 1 && addr <= ACTOR_MAX)
		return (ActorRef)(GOZ_POOL_BASE + (addr - 1) * GOZ_OBJ_SIZE);
	return addr;
}

/* OURS. ActorRef -> guest address. The swap is its own inverse. */
u16 actor_ref_addr(ActorRef r)
{
	return actor_ref(r);
}

/* OURS. A slot's first byte. */
int actor_is_slot(u16 addr)
{
	ActorRef r = actor_ref(addr);

	return r >= 1 && r <= ACTOR_MAX;
}

/* OURS. The links of the record at guest address addr, as guest
 * addresses: +3 next, +$17 prev. A slot keeps them as ActorRef; the
 * records outside the pool keep the guest's bytes. Every link access
 * goes through these. */
u16 actor_next(u16 addr)
{
	if(actor_is_slot(addr))
		return actor_ref_addr(actor_at(addr)->next);
	return (u16)(RAM(addr + 3) | RAM(addr + 4) << 8);
}

/* OURS. See actor_next. */
void actor_set_next(u16 addr, u16 next)
{
	if(actor_is_slot(addr)) {
		actor_at(addr)->next = actor_ref(next);
		return;
	}
	RAM(addr + 3) = (u8)next;
	RAM(addr + 4) = (u8)(next >> 8);
}

/* OURS. See actor_next. */
u16 actor_prev(u16 addr)
{
	if(actor_is_slot(addr))
		return actor_ref_addr(actor_at(addr)->prev);
	return (u16)(RAM(addr + 0x17) | RAM(addr + 0x18) << 8);
}

/* OURS. See actor_next. */
void actor_set_prev(u16 addr, u16 prev)
{
	if(actor_is_slot(addr)) {
		actor_at(addr)->prev = actor_ref(prev);
		return;
	}
	RAM(addr + 0x17) = (u8)prev;
	RAM(addr + 0x18) = (u8)(prev >> 8);
}

/* OURS. A free slot: next hi (+4) is $FF. */
int actor_is_free(u16 addr)
{
	return (actor_next(addr) >> 8) == 0xff;
}

/* OURS. Store one guest byte that may be half of a slot's link. */
void actor_poke(u16 addr, u8 v)
{
	u16 slot, off, link;

	if(addr < GOZ_POOL_BASE || addr >= GOZ_POOL_END) {
		g_ram[addr] = v;
		return;
	}
	off = (u16)((addr - GOZ_POOL_BASE) % GOZ_OBJ_SIZE);
	slot = (u16)(addr - off);
	if(off == 3 || off == 4) {
		link = actor_next(slot);
		actor_set_next(slot, off == 3 ? (u16)((link & 0xff00) | v) : (u16)((link & 0xff) | v << 8));
	} else if(off == 0x17 || off == 0x18) {
		link = actor_prev(slot);
		actor_set_prev(slot, off == 0x17 ? (u16)((link & 0xff00) | v) : (u16)((link & 0xff) | v << 8));
	} else {
		RAM(addr) = v;
	}
}

/* OURS. $3D, the actor whose AI is running, as a guest address. Every
 * access to it goes through these. */
u16 cur_addr(void)
{
	return actor_ref_addr(g_game.actor_sys.cur);
}

/* OURS. See cur_addr. */
void set_cur_addr(u16 addr)
{
	g_game.actor_sys.cur = actor_ref(addr);
}

/* OURS. $3F, the player, as a guest address. Every access goes through
 * these. */
u16 player_addr(void)
{
	return actor_ref_addr(g_game.actor_sys.player);
}

/* OURS. See player_addr. */
void set_player_addr(u16 addr)
{
	g_game.actor_sys.player = actor_ref(addr);
}

/* OURS. $56, the t$04 shield part. See player_addr. */
u16 shield_part_addr(void)
{
	return actor_ref_addr(g_game.actor_sys.shield_part);
}

/* OURS. See player_addr. */
void set_shield_part_addr(u16 addr)
{
	g_game.actor_sys.shield_part = actor_ref(addr);
}

/* OURS. $52, the t$02 laser nose part. See player_addr. */
u16 nose_part_addr(void)
{
	return actor_ref_addr(g_game.actor_sys.nose_part);
}

/* OURS. See player_addr. */
void set_nose_part_addr(u16 addr)
{
	g_game.actor_sys.nose_part = actor_ref(addr);
}

/* OURS. $54, the t$06 laser impact tip. See player_addr. */
u16 tip_part_addr(void)
{
	return actor_ref_addr(g_game.actor_sys.tip_part);
}

/* OURS. See player_addr. */
void set_tip_part_addr(u16 addr)
{
	g_game.actor_sys.tip_part = actor_ref(addr);
}

/* OURS. $58, the t$03 rear hit part. See player_addr. */
u16 exhaust_part_addr(void)
{
	return actor_ref_addr(g_game.actor_sys.exhaust_part);
}

/* OURS. See player_addr. */
void set_exhaust_part_addr(u16 addr)
{
	g_game.actor_sys.exhaust_part = actor_ref(addr);
}

/* OURS. Hit list entry x's actor ($62C8/$62EC,X), as a guest address.
 * Every access goes through these. */
u16 hit_actor(u8 x)
{
	return actor_ref_addr(g_hit_list.actor[x]);
}

/* OURS. See hit_actor. */
void hit_set_actor(u8 x, u16 addr)
{
	g_hit_list.actor[x] = actor_ref(addr);
}

/* OURS. An entry is live while its actor hi byte is nonzero. */
int hit_live(u8 x)
{
	return (hit_actor(x) >> 8) != 0;
}

/* OURS. Retire entry x the guest's way: hi byte 0, lo kept. */
void hit_drop(u8 x)
{
	hit_set_actor(x, (u16)(hit_actor(x) & 0xff));
}

/* OURS. $F6/$F7, the guest's working pointer (a new actor, a link, a
 * table), as a guest address. Every access goes through these; the byte
 * forms are for code that treats $F6/$F7 as two bytes. */
u16 f6_addr(void)
{
	return actor_ref_addr(g_game.actor_sys.work);
}

/* OURS. See f6_addr. */
void set_f6_addr(u16 addr)
{
	g_game.actor_sys.work = actor_ref(addr);
}

/* OURS. See f6_addr. */
u8 f6_lo(void)
{
	return (u8)f6_addr();
}

/* OURS. See f6_addr. $F7 == 0 is the allocator's failure. */
u8 f6_hi(void)
{
	return (u8)(f6_addr() >> 8);
}

/* OURS. See f6_addr. */
void set_f6_lo(u8 v)
{
	set_f6_addr((u16)((f6_addr() & 0xff00) | v));
}

/* OURS. See f6_addr. */
void set_f6_hi(u8 v)
{
	set_f6_addr((u16)((f6_addr() & 0xff) | v << 8));
}

/* OURS. The host bytes at $F6/$F7 ("($F6),Y"). */
u8 *f6_ptr(void)
{
	return guest_ptr(f6_addr());
}

/* OURS. The host bytes of the player at $3F ("($3F),Y"). */
u8 *player_ptr(void)
{
	return guest_ptr(player_addr());
}

/* OURS. The actor whose AI is running: $3D. */
Actor *cur_actor(void)
{
	return actor_at(cur_addr());
}

/*
 * actor_copy_xy - dst's X and Y := src's. Guest: the word copies at $1BB4
 * and $1BC5, each run for +7 and +9.
 */
static void actor_copy_xy(Actor *dst, const Actor *src)
{
	dst->x = src->x;
	dst->y = src->y;
}

/*
 * goz_bcd8_adc - OURS. One byte of a 65C02 decimal-mode ADC.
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

/*
 * goz_find_player - OURS. The player's slot: the first live pool slot
 * of type $01 in array order; 0 when there is none.
 */
ushort goz_find_player(void)
{
	ushort b;
	int i;

	for(i = 0; i < 256; i++) {
		b = (ushort)(GOZ_POOL_BASE + i * GOZ_OBJ_SIZE);
		if(b + GOZ_OBJ_SIZE > GOZ_POOL_END)
			break;
		if(actor_is_free(b))
			continue;
		if(RAM(b + 2) == 0x01)
			return b;
	}
	return 0;
}
