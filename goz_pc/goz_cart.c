/*
 * goz_cart.c - the cart loader ($4161-$42C9): page select ($428D), the
 * $FCB2 byte stream, seek ($4182), chunk headers and copies into RAM
 * ($4161, $41D3, $41FE) and the page-table math ($42C9). goz.c includes it.
 */

/*
 * FUN_428d - select cart page via Mikey AUDIN bit-bang (guest $428D).
 *
 * Guest: page in X; shift page bits out on $FD8B bit1 with $FD87 clocks.
 * Host: set g_cart_page / g_cart_off=0 so goz_cart_read() streams that page.
 *
 * Page size from LNX (gates: 512). Absolute byte = page * pagesz + off.
 */
void FUN_428d(byte param_1)

{
	/* SYSCTL1=$02  IODIR=iodir|$02 */
	g_game.cart.pin_hi = g_game.cart.iodat | 2;
	g_game.cart.pin_lo = g_game.cart.iodat & 0xfd;
	/* 8x, page MSB first: IODAT=pin_hi or pin_lo  SYSCTL1=$03,$02 */

	g_cart_page = param_1;
	g_cart_off = 0;
	g_game.cart.page = (char)param_1;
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
 * Pure math, no MMIO; returns X, A/Y left in g_game.cart.index. Verified
 * against Gearlynx's NEXA $17 load vectors.
 */
byte FUN_42c9(byte param_1)

{
	byte y;
	byte x;
	ushort w;

	y = (byte)(param_1 + 1);
	x = 1;
	w = 0;
	for(;;) {
		y--;
		if(y == 0)
			break;
		w = (ushort)(w + 8);
		if(w > 0x01ff) {
			w = (ushort)(w - 0x200);
			x++;
		}
	}
	g_game.cart.index = w;
	return x;
}

/*
 * goz_cart_read - OURS. A read of $FCB2: the next byte of the current
 * cart page; wraps to the next page at pagesz (the guest re-runs $428D
 * from $41FE on its own counters).
 */
byte goz_cart_read(void)

{
	unsigned abs_off;
	byte v;

	if(g_rom_size == 0 || g_rom_pagesz == 0) {
		return 0xff;
	}
	abs_off = (unsigned)g_cart_page * g_rom_pagesz + g_cart_off;
	v = (abs_off < g_rom_size) ? g_rom[abs_off] : (byte)0xff;
	g_cart_off++;
	if(g_cart_off >= g_rom_pagesz) {
		g_cart_off = 0;
		g_cart_page++;
	}
	return v;
}

/*
 * FUN_4182 - select cart page + skip A/Y bytes via $FCB2 (guest $4182).
 * Entry: A=seek lo, X=page, Y=seek hi. Ghidra missed LDX $FCB2 discard.
 * The skip runs in the cart's read mode ($FD8B |= $10, $FD8A |= $12).
 */
void FUN_4182(byte param_1, u8 param_2, byte param_3)

{
	ushort skip;
	ushort i;

	g_game.cart.seek = (u16)(param_1 | param_3 << 8);
	g_game.cart.page = (char)param_2;

	FUN_428d(param_2);

	g_game.cart.iodat = (byte)((g_game.cart.iodat | 0x10) & 0xfd);
	g_game.cart.iodir = (byte)(g_game.cart.iodir | 0x12);
	/* IODAT=iodat  IODIR=iodir */

	skip = g_game.cart.seek;
	for(i = 0; i < skip; i++)
		(void)goz_cart_read();

	g_game.cart.iodat = (byte)(g_game.cart.iodat | 2);
	g_game.cart.iodir = (byte)(g_game.cart.iodir | 2);
	/* IODAT=iodat  IODIR=iodir */
	return;
}

/*
 * FUN_41fe - stream $FCB2 -> ($00) until cart.count INC-wraps (guest $41FE).
 * cart.page_left counts up to the page's end ($10000 - seed = bytes left
 * in the 512-byte page); on wrap INC page + FUN_428d. cart.count is the
 * ones' complement length ($4161 or $41D3). The seed's SBC $4155 borrows
 * the C=1 that SBC $4154 <= $FF leaves.
 */
void FUN_41fe(void)

{
	byte t;

	g_game.cart.iodat = (byte)((g_game.cart.iodat | 0x10) & 0xfd);
	g_game.cart.iodir = (byte)(g_game.cart.iodir | 0x12);
	/* IODAT=iodat  IODIR=iodir */

	t = (byte)(0x01 - (g_game.cart.seek >> 8));
	g_game.cart.page_left = (u16)((g_game.cart.seek & 0xff) | (byte)(t ^ 0xff) << 8);

	for(;;) {
		g_game.cart.count++;
		if(g_game.cart.count == 0)
			break;
		{
			u16 dst = g_game.cart.dst++;
			u8 b = goz_cart_read();

			RAM(dst) = b;
			game_store(dst, b);
			g_game.cart.page_left++;
			if(g_game.cart.page_left == 0) {
				g_game.cart.page = (byte)(g_game.cart.page + 1);
				FUN_428d(g_game.cart.page);
				g_game.cart.page_left = 0xfe00;
			}
		}
	}

	g_game.cart.seek = (u16)((g_game.cart.page_left & 0xff) |
		(byte)((g_game.cart.page_left >> 8) + 2) << 8);
	g_game.cart.iodat = (byte)(g_game.cart.iodat | 2);
	g_game.cart.iodir = (byte)(g_game.cart.iodir | 2);
	/* IODAT=iodat  IODIR=iodir */
	return;
}

/*
 * FUN_4161 - cart seek + load 8-byte chunk header @ $4159 (guest $4161).
 * Entry A/X/Y from FUN_42c9 (seek lo / page / seek hi). After header load,
 * falls into FUN_4182 with page/seek from hdr[0..2] (payload primed).
 * cart.count $FFF7 is the ones' complement of 8, the header's length.
 */
void FUN_4161(byte param_1, u8 param_2, byte param_3)

{
	FUN_4182(param_1, param_2, param_3);
	g_game.cart.count = 0xfff7;
	g_game.cart.dst = 0x4159;
	FUN_41fe();
	FUN_4182(g_ram[0x415a], g_ram[0x4159], g_ram[0x415b]);
}

/*
 * FUN_41d3 - fill dest from cart using length in hdr@$4159+6 (guest $41D3).
 * A!=0: dest = X/Y. A==0: dest = hdr[+4/+5]. cart.count := ~length, the
 * INC counter FUN_41fe runs to zero. Falls into FUN_41fe.
 */
void FUN_41d3(char param_1, u8 param_2, u8 param_3)

{
	g_game.cart.count = (u16)~(g_ram[0x415f] | g_ram[0x4160] << 8);

	if(param_1 == 0) {
		param_2 = g_ram[0x415d];
		param_3 = g_ram[0x415e];
	}
	g_game.cart.dst = (u16)((byte)param_2 | (byte)param_3 << 8);
	FUN_41fe();
	return;
}
