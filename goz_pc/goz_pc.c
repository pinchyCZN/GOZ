#include <Windows.h>
#include <SDL.h>
#include <SDL_syswm.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char byte;
typedef unsigned short ushort;

/* From goz.c */
extern byte g_ram[0x10000];
extern byte DAT_fcb0;
extern byte DAT_fcb1;
extern byte DAT_0011; /* fire armed */
extern byte DAT_0012; /* fire ROF */
extern char DAT_0067; /* damage stage */
extern byte DAT_0068; /* (FCB0^FF)&3 */
extern byte DAT_00ae; /* shield energy */
extern byte DAT_00be; /* shield active */
extern char DAT_0013;
extern char DAT_000e; /* script stream stop (FF) */
extern char DAT_0010; /* frame coda / life-reload delay */
extern char DAT_009a;
extern char DAT_001b;
extern char DAT_0062;
extern byte DAT_002f;
extern byte DAT_0087;
extern char DAT_0084;
extern char DAT_0085;
extern char DAT_001c;
extern char DAT_0082;
extern byte DAT_006a;
extern byte DAT_00e6;
extern byte DAT_00e7;
extern byte DAT_00e8;
extern byte DAT_00e9;
extern byte DAT_00ea;
extern byte DAT_00eb;
extern byte DAT_00ec;
extern byte DAT_003f;
extern byte DAT_0040;
extern ushort DAT_0052;
extern byte DAT_006b;
int goz_load_dump(const char *path);
int goz_load_rom(const char *path);
int goz_cold_boot(void);
void goz_sync_from_ram(void);
void goz_sync_to_ram(void);
void main_loop_frame(void);
void goz_host_frame(void);
ushort goz_find_player(void);
/* Gear godmode: $2381 SEC($38)->CLC($18). PC: FUN_2349 always miss. */
int goz_godmode_get(void);
void goz_godmode_toggle(void);
/* Dock level-select: poke $87 + CODE HUD; numpad +/- steps playable rows. */
int goz_dock_stage_step(int dir);
void goz_host_clear_dock_fsms(void);
void goz_dock_reapply_stage_override(void);

/*
 * Boot dump path for R-reload. NULL = cold boot (title/menu path).
 * argv[1] dump path overrides; use "-" or "cold" for cold boot.
 * Mid-run assign to switch which file R loads.
 */
const char *g_boot_dump = NULL;

/*
 * Suzy JOYSTICK ($FCB0) - game-side form used by poll_input:
 *   UP=$80 DOWN=$40 LEFT=$20 RIGHT=$10 A=$01 B=$02
 *   OPT2=$04 OPT1=$08  (Option -> password on menu; Tab/V)
 */
#define JOY_UP    0x80
#define JOY_DOWN  0x40
#define JOY_LEFT  0x20
#define JOY_RIGHT 0x10
#define JOY_A     0x01
#define JOY_B     0x02
#define JOY_OPT1  0x08

/* Match goz.c pool: $4450 stride $27, wrap/end $62C8 (200 slots). */
#define GOZ_POOL_BASE  0x4450
#define GOZ_OBJ_SIZE   0x27
#define GOZ_POOL_END   0x62C8
/* Score digit SCB chain (play-list tail; type/SPRCOLL $FF; FUN_12cb). */
#define GOZ_SCORE_SCB_LO  0x14F2
#define GOZ_SCORE_SCB_HI  0x1573

static int goz_scb_in_pool(ushort b)
{
	return b >= GOZ_POOL_BASE && b < GOZ_POOL_END;
}

static int goz_scb_is_score(ushort b)
{
	return b >= GOZ_SCORE_SCB_LO && b <= GOZ_SCORE_SCB_HI;
}

/* Lynx framebuffer size; window scaled up so 2-digit type IDs stay readable. */
#define LYNX_W 160
#define LYNX_H 102
#define WIN_SCALE 5
/*
 * Host tick target: 60 Hz (Gear/PC present class). Lynx LCD can be ~75;
 * Suzy blit still stubbed -- this paces CPU logic to a handheld-like rate.
 */
#define TARGET_HZ 60

static SDL_Window *g_window = NULL;
static SDL_Renderer *g_renderer = NULL;
static unsigned g_frame = 0;
static int g_vsync = 0;
static Uint64 g_perf_freq = 0;
static Uint64 g_frame_start = 0;
/*
 * Debug draw filter (H cycles):
 *   0 combat — hide queue/spawner/marker clutter; portal props as dim outline
 *   1 props  — same but show clutter as dim outlines too
 *   2 all    — filled rects for everything (old dense view)
 */
static int g_draw_filter = 0;
/* P = player soft-Suzy vs rect. O = other live objs soft-Suzy vs rect. */
static int g_draw_player_sprite = 1;
static int g_draw_live_sprites = 1;

#define GOZ_LAST_BIN_PATH  "b:\\goz_last.bin"
#pragma warning(disable:4996)

/* Full 64K RAM image for post-mortem (call after goz_sync_to_ram). */
static void goz_dump_last_bin(void)
{
	FILE *f;

	f = fopen(GOZ_LAST_BIN_PATH, "wb");
	if(!f) {
		fprintf(stderr, "goz: cannot write %s\n", GOZ_LAST_BIN_PATH);
		return;
	}
	if(fwrite(g_ram, 1, 0x10000, f) != 0x10000)
		fprintf(stderr, "goz: short write %s\n", GOZ_LAST_BIN_PATH);
	fclose(f);
}

static HWND sdl_hwnd(void)
{
	SDL_SysWMinfo info;

	SDL_VERSION(&info.version);
	if(!g_window || !SDL_GetWindowWMInfo(g_window, &info))
		return NULL;
	return info.info.win.window;
}

static void reclaim_keyboard_focus(void)
{
	HWND hwnd = sdl_hwnd();

	if(!hwnd || GetForegroundWindow() != hwnd)
		return;
	if(GetFocus() != hwnd)
		SetFocus(hwnd);
	if(SDL_GetKeyboardFocus() != g_window) {
		SDL_RaiseWindow(g_window);
		SDL_SetWindowInputFocus(g_window);
	}
}

/* Map PC keys -> DAT_fcb0 / g_ram[$FCB0]. Call after goz_sync_from_ram. */
static void apply_sdl_joystick(void)
{
	const Uint8 *ks;
	byte joy = 0;

	ks = SDL_GetKeyboardState(NULL);
	/* PC Up/Down swapped vs FCB0: guest +Y is screen-down (Suzy/SDL).
	 * Physical Up -> JOY_DOWN (Y--) = move toward top of screen. */
	if(ks[SDL_SCANCODE_UP] || ks[SDL_SCANCODE_W])
		joy |= JOY_DOWN;
	if(ks[SDL_SCANCODE_DOWN] || ks[SDL_SCANCODE_S])
		joy |= JOY_UP;
	/* PC Left/Right swapped vs FCB0: guest Left=+X (Suzy rightward).
	 * So physical Left key -> JOY_RIGHT (X--) = move left on screen. */
	if(ks[SDL_SCANCODE_LEFT] || ks[SDL_SCANCODE_A])
		joy |= JOY_RIGHT;
	if(ks[SDL_SCANCODE_RIGHT] || ks[SDL_SCANCODE_D])
		joy |= JOY_LEFT;
	/* Lynx A/B: Z/X or J/K or Ctrl/Alt */
	if(ks[SDL_SCANCODE_Z] || ks[SDL_SCANCODE_J] || ks[SDL_SCANCODE_LCTRL])
		joy |= JOY_A;
	if(ks[SDL_SCANCODE_X] || ks[SDL_SCANCODE_K] || ks[SDL_SCANCODE_LALT])
		joy |= JOY_B;
	/* Option (OPT1): menu -> password (FUN_1064). */
	if(ks[SDL_SCANCODE_TAB] || ks[SDL_SCANCODE_V])
		joy |= JOY_OPT1;

	DAT_fcb0 = joy;
	g_ram[0xfcb0] = joy;
	DAT_fcb1 = 0;
	g_ram[0xfcb1] = 0;
}


static void frame_pace_begin(void)
{
	if(g_perf_freq == 0)
		g_perf_freq = SDL_GetPerformanceFrequency();
	g_frame_start = SDL_GetPerformanceCounter();
}

/* Sleep/spin so one host tick ~= 1/TARGET_HZ. Vsync Present already
 * blocks about one refresh; limiter only fills remaining time (or the
 * full period if vsync is off).
 */
static void frame_pace_end(void)
{
	Uint64 period, now, deadline, left;
	Uint32 ms;

	if(g_perf_freq == 0)
		g_perf_freq = SDL_GetPerformanceFrequency();
	period = g_perf_freq / TARGET_HZ;
	deadline = g_frame_start + period;
	now = SDL_GetPerformanceCounter();
	if(now >= deadline) {
		/* Over budget -- do not accumulate debt (keeps feel stable). */
		return;
	}
	left = deadline - now;
	ms = (Uint32)((left * 1000) / g_perf_freq);
	if(ms > 1)
		SDL_Delay(ms - 1);
	while(SDL_GetPerformanceCounter() < deadline) {
		/* short spin for sub-ms accuracy */
	}
}

static void move_console_window(int x, int y, int w, int h)
{
	HWND hwnd = GetConsoleWindow();
	if(!hwnd)
		return;
	RECT rc;
	GetWindowRect(hwnd, &rc);
	int width  = (w > 0) ? w : (rc.right - rc.left);
	int height = (h > 0) ? h : (rc.bottom - rc.top);
	MoveWindow(hwnd, x, y, width, height, TRUE);
}


int window_init(void)
{
	if(SDL_Init(SDL_INIT_VIDEO) != 0) {
		fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
		return -1;
	}

	SDL_SetHint(SDL_HINT_IME_INTERNAL_EDITING, "0");
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");

	g_window = SDL_CreateWindow(
		"Gates of Zendecon - PC port",
		SDL_WINDOWPOS_CENTERED,
		SDL_WINDOWPOS_CENTERED,
		LYNX_W * WIN_SCALE,
		LYNX_H * WIN_SCALE,
		0);
	if(!g_window) {
		fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
		SDL_Quit();
		return -1;
	}

	g_vsync = 1;
	g_renderer = SDL_CreateRenderer(g_window, -1,
		SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
	if(!g_renderer) {
		g_vsync = 0;
		g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_ACCELERATED);
	}
	if(!g_renderer) {
		fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError());
		SDL_DestroyWindow(g_window);
		SDL_Quit();
		return -1;
	}
	SDL_RenderSetLogicalSize(g_renderer, LYNX_W, LYNX_H);
	g_perf_freq = SDL_GetPerformanceFrequency();
	fprintf(stderr, "video: target %d Hz, vsync=%s\n",
		TARGET_HZ, g_vsync ? "on" : "off");

	SDL_SetWindowPosition(g_window, 1920/2+40, 200);
	move_console_window(0, 0, 0, 800);
	return 0;
}

/*
 * Guest -> SDL: X as Suzy (+X = right). Y unflipped: guest +Y = screen-down
 * (matches bomb gravity and Suzy). Up/Down keys swapped in apply_sdl_joystick.
 */
static void guest_xy_to_fb(ushort x, ushort y, int *sx, int *sy)
{
	ushort cam;

	*sx = (int)(short)x;
	/* Camera word $C8/$C9 (not lo byte alone). */
	cam = (ushort)(g_ram[0xc8] | ((ushort)g_ram[0xc9] << 8));
	*sy = (int)(short)y - (int)(short)cam;
}

/* ---- Soft Suzy (player first; GearLynx DrawSprite / lynx_sprite_browser) ---- */

/*
 * DR=0 DL=1 UR=2 UL=3; bit0=left bit1=up. Same table as Gear ComputeQuadLUT.
 * Screen step = sequence[start][quad] XOR (HFLIP|VFLIP). H/VSIZOFF init uses
 * the unflipped size cell (Gear). HFLIP must yield dx=-1 so partners at X and
 * X-1 (dock t$10 / level t$14) abut instead of stacking rightward.
 */
static const int s_quad_seq[4][4] = {
	{ 0, 2, 3, 1 },
	{ 1, 0, 2, 3 },
	{ 2, 3, 1, 0 },
	{ 3, 1, 0, 2 }
};

typedef struct {
	const byte *data;
	ushort pos;
	ushort end;
	unsigned bitbuf;
	int bitsleft;
} SuzyBits;

static void suzy_bits_init(SuzyBits *b, const byte *data, ushort start, ushort end)
{
	b->data = data;
	b->pos = start;
	b->end = end;
	b->bitbuf = 0;
	b->bitsleft = 0;
}

/* MSB-first; EOF when not enough bits (Gear drops the last pad bit). */
static int suzy_bits_get(SuzyBits *b, int n)
{
	int rem;

	if(n <= 0)
		return -1;
	rem = b->bitsleft + (int)(b->end - b->pos) * 8;
	if(n >= rem)
		return -1;
	while(b->bitsleft < n) {
		b->bitbuf = (b->bitbuf << 8) | b->data[b->pos];
		b->pos++;
		b->bitsleft += 8;
	}
	b->bitsleft -= n;
	return (int)((b->bitbuf >> b->bitsleft) & ((1u << n) - 1));
}

/*
 * Mikey RGB from guest palette bank $0320/$0330 (copied to $FDA0 in FUN_0926).
 * Prefer $0320 when any nibble is live. If the working bank is all zero
 * (dock fade template @$099F), return true black -- do not fall back to a
 * stale $FDA0 dock palette (that left a dark-blue clear behind black sprites).
 */
static void suzy_pen_rgb(byte pen, Uint8 *r, Uint8 *g, Uint8 *b)
{
	byte gv, br, rv, bv;
	int i;
	int any = 0;

	pen &= 0x0f;
	for(i = 0; i < 32; i++) {
		if(g_ram[(ushort)(0x320 + i)] != 0) {
			any = 1;
			break;
		}
	}
	if(!any) {
		*r = 0;
		*g = 0;
		*b = 0;
		return;
	}
	gv = (byte)(g_ram[(ushort)(0x320 + pen)] & 0x0f);
	br = g_ram[(ushort)(0x330 + pen)];
	rv = (byte)(br & 0x0f);
	bv = (byte)((br >> 4) & 0x0f);
	*r = (Uint8)(rv * 255 / 15);
	*g = (Uint8)(gv * 255 / 15);
	*b = (Uint8)(bv * 255 / 15);
}

static int suzy_pen_transparent(int type, byte pen)
{
	/* Gear DrawPixel type table (shadow-error numbering). */
	switch(type & 7) {
	case 0: case 1:
		return 0;
	case 2: case 3:
		return pen == 0 || pen == 0x0f;
	default:
		return pen == 0;
	}
}

static void suzy_put_pixel(int x, int y, byte pen)
{
	Uint8 r, g, b;
	SDL_Rect p;

	if((unsigned)x >= (unsigned)LYNX_W || (unsigned)y >= (unsigned)LYNX_H)
		return;
	suzy_pen_rgb(pen, &r, &g, &b);
	SDL_SetRenderDrawColor(g_renderer, r, g, b, 255);
	p.x = x;
	p.y = y;
	p.w = 1;
	p.h = 1;
	SDL_RenderFillRect(g_renderer, &p);
}

/* Paint one packed/literal scanline (scale via hsiz 8.8). Returns 0 ok. */
static void suzy_paint_line(ushort data_begin, ushort data_end, int x, int y,
	int dx, int bpp, int type, ushort hsiz, unsigned haccum_init,
	int literal_only, const byte pen_map[16])
{
	SuzyBits br;
	unsigned h_accum = haccum_init;
	int render = ((unsigned)y < (unsigned)LYNX_H);

	suzy_bits_init(&br, g_ram, data_begin, data_end);

	if(literal_only) {
		for(;;) {
			int pi = suzy_bits_get(&br, bpp);
			int pixel_count, p;
			byte pen;

			if(pi < 0)
				break;
			pen = pen_map[pi & 0x0f];
			h_accum += hsiz;
			pixel_count = (int)(h_accum >> 8);
			h_accum &= 0xff;
			if(pixel_count <= 0)
				continue;
			if(render) {
				for(p = 0; p < pixel_count; p++) {
					if(!suzy_pen_transparent(type, pen))
						suzy_put_pixel(x, y, pen);
					x += dx;
				}
				if((dx > 0 && x >= LYNX_W) || (dx < 0 && x < 0))
					render = 0;
			} else
				x += dx * pixel_count;
		}
		return;
	}

	for(;;) {
		int header = suzy_bits_get(&br, 5);
		int is_literal, count;

		if(header <= 0)
			break;
		is_literal = header >> 4;
		count = (header & 0x0f) + 1;
		if(is_literal) {
			while(count--) {
				int pi = suzy_bits_get(&br, bpp);
				int pixel_count, p;
				byte pen;

				if(pi < 0)
					return;
				pen = pen_map[pi & 0x0f];
				h_accum += hsiz;
				pixel_count = (int)(h_accum >> 8);
				h_accum &= 0xff;
				if(pixel_count <= 0)
					continue;
				if(render) {
					for(p = 0; p < pixel_count; p++) {
						if(!suzy_pen_transparent(type, pen))
							suzy_put_pixel(x, y, pen);
						x += dx;
					}
					if((dx > 0 && x >= LYNX_W) || (dx < 0 && x < 0))
						render = 0;
				} else
					x += dx * pixel_count;
			}
		} else {
			int pi = suzy_bits_get(&br, bpp);
			byte pen;
			int pixel_count, p;

			if(pi < 0)
				return;
			pen = pen_map[pi & 0x0f];
			while(count--) {
				h_accum += hsiz;
				pixel_count = (int)(h_accum >> 8);
				h_accum &= 0xff;
				if(pixel_count <= 0)
					continue;
				if(render) {
					for(p = 0; p < pixel_count; p++) {
						if(!suzy_pen_transparent(type, pen))
							suzy_put_pixel(x, y, pen);
						x += dx;
					}
					if((dx > 0 && x >= LYNX_W) || (dx < 0 && x < 0))
						render = 0;
				} else
					x += dx * pixel_count;
			}
		}
	}
}

/*
 * Suzy pen remap and H/V size stick across SCBs until SPRCTL1 reloads them.
 * REUSEPAL (CTL1 bit3) must NOT reset to identity -- title shadow/stars and
 * any in-game REUSEPAL chain rely on the previous penpal (CTL1 $08/$88).
 */
static byte s_suzy_pen_map[16] = {
	0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15
};
static ushort s_suzy_hsiz = 0x0100;
static ushort s_suzy_vsiz = 0x0100;

static void suzy_pen_map_reset(void)
{
	int i;

	for(i = 0; i < 16; i++)
		s_suzy_pen_map[i] = (byte)i;
	s_suzy_hsiz = 0x0100;
	s_suzy_vsiz = 0x0100;
}

/*
 * Soft-paint one GoObj SCB into the Lynx FB at camera-relative (sx,sy).
 * Returns 1 if any attempt to paint (incl. empty end), 0 if SKIP / bad ptr.
 * No stretch/tilt yet. Mirrors Gear DrawSprite: quadrant XOR flip; HSIZOFF
 * from unflipped size_pos. HFLIP => dx=-1 so tiles at X and X-1 abut
 * (dock t$10 / level t$14).
 */
static int soft_suzy_blit_scb(ushort scb, int sx, int sy)
{
	/* Avoid Windows dlgs.h macros ctl0/ctl1. */
	byte sprctl0, sprctl1;
	ushort img, hsiz, vsiz;
	int bpp, type, spr_flip, start_quad;
	int literal_only, reload_depth, reload_palette;
	int i;
	int quadrant;
	int start_left, start_up;
	int pos_left, pos_up, size_left, size_up;
	int start_pos_left, start_pos_up;
	int dx, dy, cur_y;
	unsigned vsiz_acum;
	ushort line_addr;
	unsigned hsizoff = 0x007fu; /* Suzy init $FC28 */
	unsigned vsizoff = 0x007fu; /* Suzy init $FC2A */

	if(!g_renderer || (!goz_scb_in_pool(scb) && !goz_scb_is_score(scb)))
		return 0;

	sprctl0 = g_ram[scb];
	sprctl1 = g_ram[(ushort)(scb + 1)];
	if((sprctl1 & 4) != 0)
		return 0; /* SPRCTL1 SKIP */

	img = (ushort)(g_ram[(ushort)(scb + 5)] | (g_ram[(ushort)(scb + 6)] << 8));
	if(img == 0)
		return 0; /* blank stub */

	bpp = ((sprctl0 >> 6) & 3) + 1;
	type = sprctl0 & 7;
	/* SPRCTL0 bit5 HFLIP -> XOR bit0 (left); bit4 VFLIP -> XOR bit1 (up). */
	spr_flip = ((sprctl0 & 0x20) ? 1 : 0) | ((sprctl0 & 0x10) ? 2 : 0);
	literal_only = (sprctl1 & 0x80) != 0;
	reload_depth = (sprctl1 >> 4) & 3;
	reload_palette = (sprctl1 & 8) == 0; /* bit3 clear = load penpal */
	start_left = (sprctl1 & 1) != 0;
	start_up = (sprctl1 & 2) != 0;
	start_quad = (start_left ? 1 : 0) | (start_up ? 2 : 0);

	if(reload_depth >= 1) {
		s_suzy_hsiz = (ushort)(g_ram[(ushort)(scb + 0x0b)] |
			(g_ram[(ushort)(scb + 0x0c)] << 8));
		s_suzy_vsiz = (ushort)(g_ram[(ushort)(scb + 0x0d)] |
			(g_ram[(ushort)(scb + 0x0e)] << 8));
	}
	hsiz = s_suzy_hsiz;
	vsiz = s_suzy_vsiz;
	if(reload_palette) {
		/* Palette follows VPOS; size/stretch/tilt words shift it. */
		ushort pal = (ushort)(scb + 11);
		if(reload_depth >= 1)
			pal = (ushort)(pal + 4);
		if(reload_depth >= 2)
			pal = (ushort)(pal + 2);
		if(reload_depth >= 3)
			pal = (ushort)(pal + 2);
		for(i = 0; i < 8; i++) {
			byte pb = g_ram[(ushort)(pal + i)];
			s_suzy_pen_map[i * 2] = (byte)((pb >> 4) & 0x0f);
			s_suzy_pen_map[i * 2 + 1] = (byte)(pb & 0x0f);
		}
	}

	quadrant = 0;
	{
		int fq = s_quad_seq[start_quad][quadrant] ^ spr_flip;
		int sq = s_quad_seq[start_quad][quadrant]; /* size_pos ignores flip */
		pos_left = (fq & 1) != 0;
		pos_up = (fq & 2) != 0;
		size_left = (sq & 1) != 0;
		size_up = (sq & 2) != 0;
	}
	start_pos_left = pos_left;
	start_pos_up = pos_up;
	dx = pos_left ? -1 : 1;
	dy = pos_up ? -1 : 1;
	cur_y = sy;
	vsiz_acum = size_up ? 0u : vsizoff;
	line_addr = img;

	for(;;) {
		byte sprdoff;
		ushort next_ptr, data_begin, data_end;
		int pixel_height, row;

		sprdoff = g_ram[line_addr];
		next_ptr = (ushort)(line_addr + sprdoff);

		if(sprdoff <= 1) {
			if(sprdoff == 0)
				break;
			/* next quadrant */
			quadrant = (quadrant + 1) & 3;
			{
				int fq = s_quad_seq[start_quad][quadrant] ^ spr_flip;
				int sq = s_quad_seq[start_quad][quadrant];
				pos_left = (fq & 1) != 0;
				pos_up = (fq & 2) != 0;
				size_left = (sq & 1) != 0;
				size_up = (sq & 2) != 0;
			}
			dx = pos_left ? -1 : 1;
			dy = pos_up ? -1 : 1;
			cur_y = sy;
			vsiz_acum = size_up ? 0u : vsizoff;
			if(pos_up != start_pos_up)
				cur_y += dy;
			line_addr = next_ptr;
			continue;
		}

		data_begin = (ushort)(line_addr + 1);
		data_end = next_ptr;
		vsiz_acum += vsiz;
		pixel_height = (int)(vsiz_acum >> 8);
		vsiz_acum &= 0xff;

		for(row = 0; row < pixel_height; row++) {
			int start_x = sx;
			unsigned haccum_init;

			/* Later quads that reverse H get one-pixel shift (Gear). */
			if(pos_left != start_pos_left)
				start_x += dx;
			/* Gear: HSIZOFF from unflipped size_pos (not draw dir). */
			haccum_init = size_left ? 0u : hsizoff;
			suzy_paint_line(data_begin, data_end, start_x, cur_y, dx, bpp,
				type, hsiz, haccum_init, literal_only, s_suzy_pen_map);
			cur_y += dy;
		}
		line_addr = next_ptr;
	}
	return 1;
}

/*
 * Debug rect from SPRHSIZ/SPRVSIZ 8.8 ($0100 = scale 1.0).
 * ~8px per 1.0 unit. Width capped so dock clutter stays readable; height
 * uses the full Lynx FB so background tiles (huge VSIZ) stay tall strips
 * instead of being squashed into squares.
 */
static void obj_debug_rect(ushort b, int sx, int sy, SDL_Rect *r)
{
	int hs = (int)(g_ram[(ushort)(b + 0x0b)] | (g_ram[(ushort)(b + 0x0c)] << 8));
	int vs = (int)(g_ram[(ushort)(b + 0x0d)] | (g_ram[(ushort)(b + 0x0e)] << 8));
	int w = (hs + 0x80) >> 8; /* round 8.8 -> int scale */
	int h = (vs + 0x80) >> 8;
	int max_w = LYNX_W / 4;
	int max_h = LYNX_H;

	if(w < 1)
		w = 1;
	if(h < 1)
		h = 1;
	w *= 8;
	h *= 8;
	if(w > max_w)
		w = max_w;
	if(h > max_h)
		h = max_h;
	r->x = sx - w / 2;
	r->y = sy - h / 2;
	r->w = w;
	r->h = h;
}

/*
 * Tiny 3x5 hex nibbles (bit2=left). Drawn in logical Lynx pixels so
 * WIN_SCALE enlarges them with the rest of the debug view.
 */
static const byte s_hex3x5[16][5] = {
	{0x7, 0x5, 0x5, 0x5, 0x7}, /* 0 */
	{0x2, 0x6, 0x2, 0x2, 0x7}, /* 1 */
	{0x7, 0x1, 0x7, 0x4, 0x7}, /* 2 */
	{0x7, 0x1, 0x7, 0x1, 0x7}, /* 3 */
	{0x5, 0x5, 0x7, 0x1, 0x1}, /* 4 */
	{0x7, 0x4, 0x7, 0x1, 0x7}, /* 5 */
	{0x7, 0x4, 0x7, 0x5, 0x7}, /* 6 */
	{0x7, 0x1, 0x2, 0x2, 0x2}, /* 7 */
	{0x7, 0x5, 0x7, 0x5, 0x7}, /* 8 */
	{0x7, 0x5, 0x7, 0x1, 0x7}, /* 9 */
	{0x7, 0x5, 0x7, 0x5, 0x5}, /* A */
	{0x6, 0x5, 0x6, 0x5, 0x6}, /* B */
	{0x7, 0x4, 0x4, 0x4, 0x7}, /* C */
	{0x6, 0x5, 0x5, 0x5, 0x6}, /* D */
	{0x7, 0x4, 0x7, 0x4, 0x7}, /* E */
	{0x7, 0x4, 0x7, 0x4, 0x4}, /* F */
};

static void draw_hex_nibble(int x, int y, byte nib, Uint8 cr, Uint8 cg, Uint8 cb)
{
	int row, col;
	SDL_Rect p;

	nib &= 0x0f;
	SDL_SetRenderDrawColor(g_renderer, cr, cg, cb, 255);
	p.w = 1;
	p.h = 1;
	for(row = 0; row < 5; row++) {
		byte bits = s_hex3x5[nib][row];
		for(col = 0; col < 3; col++) {
			if(bits & (4 >> col)) {
				p.x = x + col;
				p.y = y + row;
				SDL_RenderFillRect(g_renderer, &p);
			}
		}
	}
}

/* Two-digit hex type id. Prefer just above the sprite; if that would sit
 * off the top of the FB, put it under the sprite (clamped into the FB).
 * Only called for sprites that intersect the screen. */
static void draw_type_id(int cx, int top_y, int bot_y, byte t, int dim)
{
	int x = cx - 3; /* 3+1+3 wide, centered on cx */
	int y = top_y - 6; /* sit just above the rect top */
	Uint8 fg = dim ? 160 : 255;

	if(y < 0)
		y = bot_y; /* ID would be off top — draw under the sprite */
	if(y + 5 > LYNX_H)
		y = LYNX_H - 5;
	if(y < 0)
		y = 0;
	if(x < 0)
		x = 0;
	if(x + 7 > LYNX_W)
		x = LYNX_W - 8;

	/* Dark underlay then digits for contrast on any fill color. */
	draw_hex_nibble(x + 1, y + 1, (byte)(t >> 4), 0, 0, 0);
	draw_hex_nibble(x + 5, y + 1, (byte)(t & 0x0f), 0, 0, 0);
	draw_hex_nibble(x, y, (byte)(t >> 4), fg, fg, fg);
	draw_hex_nibble(x + 4, y, (byte)(t & 0x0f), fg, fg, fg);
}

/* True if rect overlaps the Lynx FB (fully on-screen or straddling an edge). */
static int rect_intersects_fb(const SDL_Rect *r)
{
	return r->w > 0 && r->h > 0 &&
		r->x < LYNX_W && (r->x + r->w) > 0 &&
		r->y < LYNX_H && (r->y + r->h) > 0;
}

/* Non-combat props that crowd BASE. t$11 is queue-ship / scroll scenery
 * (img $7BC8) -- keep visible; not clutter. */
static int draw_is_clutter(byte t)
{
	return t == 0x08 || t == 0xa9 || t == 0x22;
}

static int draw_is_portal_prop(byte t)
{
	return t == 0x09 || t == 0x7c;
}

static void draw_player_overlays(int sx, int sy);

/*
 * Draw pool in Suzy painters order (SCBNEXT from $4450): earlier = behind.
 * Includes player t$01 mid-list so dock bg (e.g. t$49 huge HV) stays under
 * the ship. t$03 exhaust volume is never drawn (SKIP / collision only).
 * Play-list continues into score digit SCBs @$14F2..$1573 (SPRCOLL $FF);
 * those are outside the pool -- still soft-blit. P/O select soft-Suzy vs
 * debug rect for player / others.
 */
static void draw_live_object_rects(void)
{
	ushort b;
	int guard;
	int sx, sy;
	ushort x, y;
	SDL_Rect r;
	byte t;
	Uint8 cr, cg, cb;
	int outline_only;
	int dim_label;
	int drew_sprite;
	int use_sprite;
	int pl_sx = -1, pl_sy = -1;

	if(!g_renderer)
		return;

	/* Fresh Suzy pen/size state per display list. */
	suzy_pen_map_reset();

	b = GOZ_POOL_BASE;
	for(guard = 0; guard < 256; guard++) {
		/* Score chain: type/SPRCOLL $FF is a glyph, not list end. */
		if(goz_scb_is_score(b)) {
			if((g_ram[(ushort)(b + 1)] & 4) != 0)
				goto next;
			x = (ushort)(g_ram[b + 7] | (g_ram[b + 8] << 8));
			y = (ushort)(g_ram[b + 9] | (g_ram[b + 10] << 8));
			guest_xy_to_fb(x, y, &sx, &sy);
			if(sx < -160 || sx >= LYNX_W + 160 ||
				sy < -160 || sy >= LYNX_H + 160)
				goto next;
			if(g_draw_live_sprites)
				(void)soft_suzy_blit_scb(b, sx, sy);
			goto next;
		}
		if(!goz_scb_in_pool(b))
			break;
		if(g_ram[(ushort)(b + 4)] == 0xff)
			break;
		t = g_ram[(ushort)(b + 2)];
		if(t == 0xff)
			break;
		/* Exhaust hit volume -- logic only; flame is in t$01 art. */
		if(t == 0x03)
			goto next;
		/* SPRCTL1 SKIP: not painted (except we already dropped t$03). */
		if((g_ram[(ushort)(b + 1)] & 4) != 0)
			goto next;
		/* Combat focus: drop queue / spawner / list-head marker */
		if(t != 0x01 && g_draw_filter == 0 && draw_is_clutter(t))
			goto next;
		x = (ushort)(g_ram[b + 7] | (g_ram[b + 8] << 8));
		y = (ushort)(g_ram[b + 9] | (g_ram[b + 10] << 8));
		guest_xy_to_fb(x, y, &sx, &sy);
		if(t == 0x01) {
			pl_sx = sx;
			pl_sy = sy;
		}

		/*
		 * Loose cull before decode. Allow large |sy|: XTNT t$16 floor band
		 * at world Y=$164 uses VFLIP and paints upward into the FB from
		 * sy~180 (camera C8~$B0). Old LYNX_H+80 (=182) dropped those
		 * rows whenever C8<=$AE -- "bottom BG blanks when flying up".
		 */
		if(sx < -160 || sx >= LYNX_W + 160 ||
			sy < -160 || sy >= LYNX_H + 160)
			goto next;

		use_sprite = (t == 0x01) ? g_draw_player_sprite : g_draw_live_sprites;
		drew_sprite = 0;
		if(use_sprite)
			drew_sprite = soft_suzy_blit_scb(b, sx, sy);
		if(drew_sprite) {
			draw_type_id(sx, sy - 8, sy + 8, t, 0);
			goto next;
		}

		if(t == 0x01) {
			r.x = sx - 6;
			r.y = sy - 4;
			r.w = 12;
			r.h = 8;
			{
				ushort mode = (ushort)(g_ram[b + 5] | (g_ram[b + 6] << 8));
				Uint8 pr = 80, pg = 220, pb = 255;
				if(mode == 0x2A3A) {
					pr = 80; pg = 255; pb = 80;
				} else if(mode == 0x29BE) {
					pr = 255; pg = 180; pb = 40;
				} else if(mode != 0x294D) {
					pr = 255; pg = 80; pb = 255;
				}
				SDL_SetRenderDrawColor(g_renderer, pr, pg, pb, 255);
			}
			SDL_RenderFillRect(g_renderer, &r);
			SDL_SetRenderDrawColor(g_renderer, 255, 255, 255, 255);
			SDL_RenderDrawRect(g_renderer, &r);
			draw_type_id(sx, r.y, r.y + r.h, 0x01, 0);
			goto next;
		}

		obj_debug_rect(b, sx, sy, &r);
		/* Make floor turrets obvious in the bottom clutter */
		if(t == 0x4B) {
			if(r.w < 16)
				r.w = 16;
			if(r.h < 16)
				r.h = 16;
			r.x = sx - r.w / 2;
			r.y = sy - r.h / 2;
		}
		/* No off-screen pin: only draw if the sprite intersects the FB. */
		if(!rect_intersects_fb(&r))
			goto next;
		outline_only = 0;
		dim_label = 0;
		switch(t) {
		case 0x02: /* nose / laser cue */
			cr = 255; cg = 80; cb = 80; break;
		case 0x03: /* rear kill volume (SKIP on Lynx) */
			cr = 255; cg = 140; cb = 40; break;
		case 0x04: /* shield part */
			cr = 255; cg = 255; cb = 120; break;
		case 0x05: /* bomb */
			cr = 255; cg = 240; cb = 80; break;
		case 0x56: /* grow crystal (XRXS) */
			cr = 180; cg = 255; cb = 220; break;
		case 0x3B: /* ANEX boss eye */
			cr = 255; cg = 80; cb = 200; break;
		case 0x3C: /* ANEX tentacle */
			cr = 255; cg = 140; cb = 220; break;
		case 0x2F: /* BARE dragon head */
			cr = 255; cg = 100; cb = 40; break;
		case 0x30: /* BARE dragon segment */
			cr = 255; cg = 160; cb = 60; break;
		case 0x06: /* laser beam tip */
			cr = 255; cg = 40; cb = 40; break;
		case 0x07: /* explosion */
			cr = 255; cg = 120; cb = 40; break;
		case 0x08: /* spawner */
			cr = 180; cg = 60; cb = 180;
			outline_only = 1;
			dim_label = 1;
			break;
		case 0x09: /* ENTER PORTAL sign */
			cr = 255; cg = 220; cb = 80;
			outline_only = (g_draw_filter != 2);
			dim_label = (g_draw_filter != 2);
			break;
		case 0x0B: /* death FX */
			cr = 255; cg = 255; cb = 255; break;
		case 0x11: /* queue ship (non-combat crawl) */
			cr = 70; cg = 70; cb = 100;
			outline_only = 1;
			dim_label = 1;
			break;
		case 0x64: /* YARB rocky seafloor -- staggered Y */
			cr = 40; cg = 200; cb = 90;
			/* Outline so 1-2px Y stagger is visible when soft-Suzy is off. */
			outline_only = (g_draw_filter != 2);
			break;
		case 0x37: /* STAR floating city */
			cr = 160; cg = 160; cb = 180; break;
		case 0x41: /* STAR tentacle eye / arm */
			cr = 255; cg = 100; cb = 180; break;
		case 0x3E: /* STAR long R→L missile */
			cr = 255; cg = 220; cb = 60; break;
		case 0x40: /* STAB sea urchin */
			cr = 180; cg = 120; cb = 255; break;
		case 0x3F: /* STAB urchin spike */
			cr = 255; cg = 200; cb = 255; break;
		case 0x4E: /* NERB/STAB breathe blob */
			cr = 80; cg = 220; cb = 120; break;
		case 0x3A: /* STAR 8-way star turret */
			cr = 255; cg = 200; cb = 80; break;
		case 0x39: /* STAR turret shot */
			cr = 255; cg = 160; cb = 40; break;
		case 0x32: /* STAR late-level ship (cart $33) */
			cr = 120; cg = 220; cb = 255; break;
		case 0x4B: /* STAR aim turret (different from $42) */
			cr = 200; cg = 120; cb = 255; break;
		case 0x45: /* STAR aim-turret shot */
			cr = 255; cg = 100; cb = 255; break;
		case 0x42: /* STAR manned gun base */
			cr = 180; cg = 140; cb = 255; break;
		case 0x43: /* STAR gun operator */
			cr = 255; cg = 80; cb = 160; break;
		case 0x3D: /* STAR wasp */
			cr = 255; cg = 200; cb = 40; break;
		case 0x0C: /* STAR eye-twin / pickup weapon */
			cr = 255; cg = 220; cb = 80; break;
		case 0x0D: /* TREY sonic beam pickup */
			cr = 80; cg = 255; cb = 200; break;
		case 0x0E: /* SEBB vertical laser pickup */
			cr = 255; cg = 80; cb = 120; break;
		case 0x21: /* STAR eyeball host */
			cr = 255; cg = 255; cb = 120; break;
		case 0x35: /* STAR twin spit */
			cr = 255; cg = 180; cb = 40; break;
		case 0x2A: /* ROXX/STYX rock */
			cr = 160; cg = 140; cb = 100; break;
		case 0x82: /* STYX drip rock */
			cr = 100; cg = 180; cb = 140; break;
		case 0x83: /* STYX acid drop */
			cr = 80; cg = 255; cb = 60; break;
		case 0x2B: /* ZORT missile */
			cr = 255; cg = 200; cb = 40; break;
		case 0x2C: /* ZORT shooter */
			cr = 255; cg = 80; cb = 60; break;
		case 0x2D: /* BASE sine-chain */
			cr = 120; cg = 255; cb = 80; break;
		case 0x5F: /* BASE/NEXA stream missile */
			cr = 100; cg = 140; cb = 255; break;
		case 0x60: /* NEXA/TRAX/ZETA vertical missile */
			cr = 255; cg = 140; cb = 80; break;
		case 0x8B: /* ZETA side platform / generator */
			cr = 160; cg = 170; cb = 190; break;
		case 0x8C: /* ZETA track turret */
			cr = 255; cg = 160; cb = 60; break;
		case 0x8D: /* ZETA companion platform */
			cr = 140; cg = 150; cb = 170; break;
		case 0x8E: /* ZETA shielded-eye boss */
			cr = 255; cg = 80; cb = 200; break;
		case 0x8F: /* ZETA grow/shrink chaser cloud */
			cr = 180; cg = 180; cb = 200; break;
		case 0x87: /* NEAR beating heart boss */
			cr = 255; cg = 40; cb = 60; break;
		case 0x88: /* NEAR heart blood drop */
			cr = 220; cg = 20; cb = 40; break;
		case 0x89: /* NEAR giant teeth */
			cr = 240; cg = 240; cb = 220; break;
		case 0x8A: /* NEAR sliding claw */
			cr = 200; cg = 80; cb = 40; break;
		case 0x90: /* NEAR jaw body */
			cr = 160; cg = 100; cb = 80; break;
		case 0x91: /* BOTZ probe head */
			cr = 200; cg = 200; cb = 220; break;
		case 0x92: /* BOTZ probe body */
			cr = 160; cg = 160; cb = 180; break;
		case 0x93: /* BOTZ probe arm */
			cr = 220; cg = 180; cb = 100; break;
		case 0x96: /* final twin-brain boss */
			cr = 255; cg = 60; cb = 120; break;
		case 0x27: /* ending ship rear half */
			cr = 180; cg = 200; cb = 220; break;
		case 0x28: /* ending welcome-home text */
			cr = 255; cg = 255; cb = 180; break;
		case 0x49: /* ending blue lake */
			cr = 40; cg = 100; cb = 220;
			outline_only = 1;
			break;
		case 0x78: /* ending lake scenery */
		case 0x7A:
			cr = 60; cg = 140; cb = 80;
			outline_only = 1;
			break;
		case 0x79: /* ending rising planet */
			cr = 200; cg = 120; cb = 255; break;
		case 0x7B: /* ending lake sparkle */
			cr = 180; cg = 255; cb = 255; break;
		case 0x7E: /* ending fireworks */
			cr = 255; cg = 160; cb = 40; break;
		case 0x80: /* ending portal color panel */
			cr = 120; cg = 80; cb = 255; break;
		case 0x81: /* ending sun quadrant */
			cr = 255; cg = 200; cb = 40; break;
		case 0x9D: /* ending ambient/music stub */
		case 0x9A: /* BOTZ ambient/music stub */
			cr = 80; cg = 80; cb = 100;
			outline_only = 1;
			dim_label = 1;
			break;
		case 0x4F: /* TRAX floor tank */
			cr = 180; cg = 200; cb = 60; break;
		case 0x86: /* SNEX rear-turret truck */
			cr = 200; cg = 120; cb = 40; break;
		case 0x51: /* EBYX tracked howitzer */
			cr = 200; cg = 180; cb = 40; break;
		case 0x50: /* EBYX howitzer shell */
			cr = 255; cg = 160; cb = 40; break;
		case 0x59: /* SEBB vertical spinner */
			cr = 255; cg = 100; cb = 200; break;
		case 0x5A: /* SEBB Game-of-Life boss cell */
			cr = 255; cg = 220; cb = 40; break;
		case 0x20: /* SEBB thin vertical beam */
			cr = 255; cg = 60; cb = 60; break;
		case 0x1F: /* SEBB beam emitter */
			cr = 200; cg = 40; cb = 40; break;
		case 0x66: /* BASE solo ship */
			cr = 80; cg = 160; cb = 255; break;
		case 0x68: /* YARB/NEST twin eyes */
			cr = 255; cg = 255; cb = 120; break;
		case 0x85: /* NEST floor tentacle */
			cr = 200; cg = 80; cb = 160; break;
		case 0x84: /* NEST bouncing fuzz */
			cr = 100; cg = 180; cb = 255; break;
		case 0x63: /* fast R→L blast / meteor */
			cr = 255; cg = 120; cb = 40; break;
		case 0x6A: /* ZORT ground / grey strip */
			cr = 140; cg = 140; cb = 150; break;
		case 0x54: /* NYET floating dish platform */
			cr = 160; cg = 170; cb = 190; break;
		case 0x23: /* STAX horizontal barrier */
			cr = 170; cg = 170; cb = 200; break;
		case 0x24: /* STAX vertical barrier */
			cr = 150; cg = 150; cb = 190; break;
		case 0x22: /* end-gate scroll-hold helper (invisible on Gear) */
			cr = 80; cg = 80; cb = 120;
			outline_only = 1;
			dim_label = 1;
			break;
		case 0x57: /* TRYX/ZAXX mountain solid */
			cr = 120; cg = 100; cb = 70; break;
		case 0x58: /* BROT vertical crystal barrier */
			cr = 140; cg = 220; cb = 255; break;
		case 0x61: /* YARB/BROT plant stack segment */
			cr = 80; cg = 200; cb = 100; break;
		case 0x62: /* YARB/BROT omelet (plant fruit) */
			cr = 180; cg = 255; cb = 80; break;
		case 0x29: /* EBYX/TRAX mid-screen floor divider */
			cr = 160; cg = 160; cb = 180; break;
		case 0x94: /* TRYX metal bar / later vertical crusher */
			cr = 180; cg = 180; cb = 200; break;
		case 0x12: /* tall/scroll BG strips (BOXX/YARB/ROXX/...) */
		case 0x13:
		case 0x14:
		case 0x15:
		case 0x16:
		case 0x17:
		case 0x18:
		case 0x19:
		case 0x10: /* TRAX scroll BG */
		case 0x1a: /* RATT scroll BG */
		case 0x1b: /* EBYX scroll BG */
		case 0x1c: /* ZYRB scroll BG */
		case 0x1d: /* YARR scroll BG */
			cr = 90; cg = 90; cb = 110;
			outline_only = 1;
			dim_label = 1;
			break;
		case 0x77: /* BOXX/NEXA destructible crate */
			cr = 220; cg = 160; cb = 60; break;
		case 0x6B: /* ZORT green tower (scenery) */
			cr = 60; cg = 200; cb = 80; break;
		case 0x6C: /* ZORT breakable (green chip / wreck) */
			cr = 80; cg = 255; cb = 120; break;
		case 0x6E: /* ZORT flame column */
			cr = 255; cg = 100; cb = 20; break;
		case 0x6F: /* ZORT cone tower */
			cr = 200; cg = 180; cb = 60; break;
		case 0x70: /* ZORT VSIZ flame / pipe top */
			cr = 255; cg = 60; cb = 20; break;
		case 0x71: /* ZORT dome */
			cr = 180; cg = 180; cb = 200; break;
		case 0x72: /* ZORT column pipe */
		case 0x73:
		case 0x74:
			cr = 160; cg = 100; cb = 60; break;
		case 0x7C: /* portal gate visual */
			cr = 200; cg = 160; cb = 255;
			outline_only = (g_draw_filter != 2);
			dim_label = (g_draw_filter != 2);
			break;
		case 0xA9: /* list/cam marker */
			cr = 60; cg = 60; cb = 80;
			outline_only = 1;
			dim_label = 1;
			break;
		default: /* unknown — blue fill (or outline in filtered modes) */
			cr = 40; cg = 90; cb = 255;
			if(g_draw_filter != 2 && !draw_is_portal_prop(t)) {
				outline_only = 1;
				dim_label = 1;
			}
			break;
		}
		/* Filtered modes: never fill clutter/portal props */
		if(g_draw_filter != 2 &&
			(draw_is_clutter(t) || draw_is_portal_prop(t)))
			outline_only = 1;
		SDL_SetRenderDrawColor(g_renderer, cr, cg, cb, 255);
		if(outline_only)
			SDL_RenderDrawRect(g_renderer, &r);
		else
			SDL_RenderFillRect(g_renderer, &r);
		draw_type_id(r.x + r.w / 2, r.y, r.y + r.h, t, dim_label);
	next:
		b = (ushort)(g_ram[b + 3] | (g_ram[b + 4] << 8));
	}

	/* Player HUD after painters pass so it stays on top. */
	if(pl_sx >= 0)
		draw_player_overlays(pl_sx, pl_sy);
}

/*
 * Player debug HUD (not Suzy art). Shield bubble is t$04 soft-Suzy
 * (HSIZ pulse) -- do not draw a host ring when $BE==1.
 */
static void draw_player_overlays(int sx, int sy)
{
	/* Debug: white = fire-arm $11 (bomb tap). Laser = live t$02/$06. */
	if(DAT_0011 != 0) {
		SDL_Rect bolt;
		bolt.x = sx + 12;
		bolt.y = sy + 3;
		bolt.w = 10;
		bolt.h = 4;
		SDL_SetRenderDrawColor(g_renderer, 255, 255, 255, 255);
		SDL_RenderFillRect(g_renderer, &bolt);
	}

	/* Debug: shield energy bar (top-left screen). */
	{
		int ew = (int)DAT_00ae * 40 / 0xF0;
		SDL_Rect bg, fg;
		if(ew < 0) ew = 0;
		if(ew > 40) ew = 40;
		bg.x = 2; bg.y = 2; bg.w = 42; bg.h = 5;
		fg.x = 3; fg.y = 3; fg.w = ew; fg.h = 3;
		SDL_SetRenderDrawColor(g_renderer, 40, 40, 40, 255);
		SDL_RenderFillRect(g_renderer, &bg);
		if(DAT_00be != 0)
			SDL_SetRenderDrawColor(g_renderer, 255, 220, 60, 255);
		else
			SDL_SetRenderDrawColor(g_renderer, 80, 180, 255, 255);
		SDL_RenderFillRect(g_renderer, &fg);
	}
}

void main_loop(void)
{
	int running = 1;
	int paused = 0;
	/*
	 * Engine speed as num/den vs display presents (1/1 = realtime).
	 * Slow: 1/2..1/10 — one tick, then skip (den-1) presents.
	 * Fast: 2/1..7/1 — num ticks per present. [/] step along that scale.
	 */
	int speed_num = 1;
	int speed_den = 1;
	int skip_left = 0;
	SDL_Event ev;

	while(running) {
		reclaim_keyboard_focus();

		while(SDL_PollEvent(&ev)) {
			if(ev.type == SDL_QUIT)
				running = 0;
			else if(ev.type == SDL_KEYDOWN && !ev.key.repeat) {
				if(ev.key.keysym.sym == SDLK_ESCAPE)
					running = 0;
				else if(ev.key.keysym.sym == SDLK_SPACE) {
					paused = !paused;
					fprintf(stderr, "goz: %s\n", paused ? "paused" : "resumed");
				} else if(ev.key.keysym.sym == SDLK_LEFTBRACKET) {
					/* Slower: 7/1 → … → 1/1 → 1/2 → … → 1/10 */
					if(speed_num > 1)
						speed_num--;
					else if(speed_den < 10)
						speed_den++;
					skip_left = 0;
					fprintf(stderr, "goz: speed %d/%d\n",
						speed_num, speed_den);
				} else if(ev.key.keysym.sym == SDLK_RIGHTBRACKET) {
					/* Faster: 1/10 → … → 1/1 → 2/1 → … → 7/1 */
					if(speed_den > 1)
						speed_den--;
					else if(speed_num < 7)
						speed_num++;
					skip_left = 0;
					fprintf(stderr, "goz: speed %d/%d\n",
						speed_num, speed_den);
				} else if(ev.key.keysym.sym == SDLK_h) {
					static const char *names[] = {
						"combat (hide 08/A9/22)",
						"props (dim outlines)",
						"all filled"
					};
					g_draw_filter = (g_draw_filter + 1) % 3;
					fprintf(stderr, "goz: draw filter=%d %s\n",
						g_draw_filter, names[g_draw_filter]);
				} else if(ev.key.keysym.sym == SDLK_g) {
					/* Same idea as Gear $2381 SEC->CLC, but in C. */
					goz_godmode_toggle();
					fprintf(stderr, "goz: godmode %s (FUN_2349 %s)\n",
						goz_godmode_get() ? "ON" : "OFF",
						goz_godmode_get() ? "always miss" : "live");
				} else if(ev.key.keysym.sym == SDLK_p) {
					g_draw_player_sprite = !g_draw_player_sprite;
					fprintf(stderr, "goz: player draw=%s\n",
						g_draw_player_sprite ? "sprite" : "rect");
				} else if(ev.key.keysym.sym == SDLK_o) {
					g_draw_live_sprites = !g_draw_live_sprites;
					fprintf(stderr, "goz: live objs draw=%s\n",
						g_draw_live_sprites ? "sprite" : "rect");
				} else if(ev.key.keysym.sym == SDLK_KP_PLUS ||
					ev.key.keysym.sym == SDLK_EQUALS) {
					/* Dock level-select (Gear GOZ level select). */
					if(goz_dock_stage_step(1) < 0)
						fprintf(stderr,
							"goz: stage step needs dock ($62)\n");
				} else if(ev.key.keysym.sym == SDLK_KP_MINUS ||
					ev.key.keysym.sym == SDLK_MINUS) {
					if(goz_dock_stage_step(-1) < 0)
						fprintf(stderr,
							"goz: stage step needs dock ($62)\n");
				} else if(ev.key.keysym.sym == SDLK_r) {
					/* Reload dump, or re-cold-boot when no dump path. */
					if(g_boot_dump == NULL || g_boot_dump[0] == 0) {
						if(goz_cold_boot() != 0)
							fprintf(stderr, "goz: R cold boot failed\n");
						else
							fprintf(stderr, "goz: R cold boot\n");
					} else if(goz_load_dump(g_boot_dump) != 0) {
						fprintf(stderr, "goz: R reload failed: %s\n",
							g_boot_dump);
					} else {
						goz_host_clear_dock_fsms();
						/* Re-poke last +/- stage if user ever selected one. */
						goz_dock_reapply_stage_override();
						fprintf(stderr, "goz: reloaded %s\n", g_boot_dump);
					}
				}
			}
			else if(ev.type == SDL_WINDOWEVENT) {
				if(ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED ||
					ev.window.event == SDL_WINDOWEVENT_ENTER ||
					ev.window.event == SDL_WINDOWEVENT_RESTORED) {
					reclaim_keyboard_focus();
				}
			}
		}

		{
			HWND hwnd = sdl_hwnd();
			if(hwnd && GetForegroundWindow() == hwnd &&
				(GetAsyncKeyState(VK_ESCAPE) & 1)) {
				running = 0;
			}
		}

		if(!running)
			break;

		frame_pace_begin();

		/* Pause: freeze engine; keep last frame's sprites on screen.
		 * speed_num ticks per active present; skip_left = den-1 after. */
		if(!paused) {
			if(skip_left > 0) {
				skip_left--;
			} else {
				int t;

				for(t = 0; t < speed_num; t++) {
					goz_sync_from_ram();
					apply_sdl_joystick();
					goz_host_frame();
					goz_sync_to_ram();
				}
				skip_left = speed_den - 1;
			}
		}

		if(g_renderer) {
			/* Clear with pen0 from $0320 so dock fade reaches true black.
			 * Hardcoded (12,12,28) left a dark-blue field behind black SCBs. */
			{
				Uint8 cr, cg, cb;
				suzy_pen_rgb(0, &cr, &cg, &cb);
				SDL_SetRenderDrawColor(g_renderer, cr, cg, cb, 255);
			}
			SDL_RenderClear(g_renderer);
			/* Painters order from pool head (includes player mid-list). */
			draw_live_object_rects();
			SDL_RenderPresent(g_renderer);
		}

		g_frame++;
		frame_pace_end();
	}

	goz_sync_to_ram();
	goz_dump_last_bin();

	if(g_renderer) {
		SDL_DestroyRenderer(g_renderer);
		g_renderer = NULL;
	}
	if(g_window) {
		SDL_DestroyWindow(g_window);
		g_window = NULL;
	}
	SDL_Quit();
}

int main(int argc, char *argv[])
{
	/* Default: cold boot (menu). Pass a 64KB dump path to jump mid-run.
	 * Examples:
	 *   goz_pc.exe
	 *   goz_pc.exe n:\\DEV\\GOZ\\dump_base.bin
	 *   goz_pc.exe -                    (force cold)
	 *   goz_pc.exe cold gates.lnx
	 */
	const char *dump = NULL;
	const char *rom = "n:\\DEV\\GOZ\\gates.lnx";
	int cold = 1;

	/* Keep dump paths handy for RE -- uncomment to default-load one:
	 * dump = "n:\\DEV\\GOZ\\dump_base.bin"; cold = 0;
	 * dump = "n:\\DEV\\GOZ\\dump_level06.bin"; cold = 0;
	 * dump = "n:\\DEV\\GOZ\\dump_menu.bin"; cold = 0;
	 */
	dump = "n:\\DEV\\GOZ\\dump_base.bin"; cold = 0;

	if(argc >= 2) {
		if(argv[1][0] == 0 ||
			strcmp(argv[1], "-") == 0 ||
			strcmp(argv[1], "cold") == 0) {
			dump = NULL;
			cold = 1;
		} else {
			dump = argv[1];
			cold = 0;
		}
	}
	if(argc >= 3)
		rom = argv[2];

	g_boot_dump = dump;

	if(goz_load_rom(rom) != 0)
		return 1;
	if(cold) {
		if(goz_cold_boot() != 0)
			return 1;
	} else if(goz_load_dump(g_boot_dump) != 0) {
		return 1;
	}

	if(window_init() != 0)
		return 1;

	fprintf(stderr,
		"GOZ PC. Space=pause, Esc quit, [/]=speed, H=draw filter\n"
		"P=player sprite/rect, O=other objs sprite/rect, G=godmode\n"
		"Numpad +/- (or =/-) = next/prev dock stage CODE\n"
		"R = reload %s\n",
		g_boot_dump ? g_boot_dump : "cold boot");
	fprintf(stderr, "goz: boot=%s; godmode %s; player=%s; live=%s\n",
		cold ? "cold (seeds + menu)" : "dump",
		goz_godmode_get() ? "ON" : "OFF",
		g_draw_player_sprite ? "sprite" : "rect",
		g_draw_live_sprites ? "sprite" : "rect");
	if(cold)
		fprintf(stderr,
			"goz: cold boot -- cart @$0B67 -> RAM @$0400, then menu\n");
	main_loop();
	return 0;
}
