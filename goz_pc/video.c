/*
 * video.c - SDL window + soft-Suzy display list (host Present path).
 *
 * goz.c never calls here; goz_pc presents after each logic frame by
 * reading g_ram. No video.h -- prototypes live next to callers in goz_pc.c.
 */
#include <Windows.h>
#include <SDL.h>
#include <SDL_syswm.h>
#include <stdio.h>

typedef unsigned char byte;
typedef unsigned short ushort;

int glog(const char *fmt, ...);

/* From goz.c */
extern byte g_ram[0x10000];
/* Digi wrote $FDA7/$FDB7 this object pass (brain eyes; not all fades). */
extern byte g_digi_eye_lit;

/* Public API (also declared in goz_pc.c). */
int goz_video_init(void);
void goz_video_shutdown(void);
void goz_video_present(void);
void goz_video_set_overlay(int mode);
int goz_video_get_overlay(void);
int goz_video_cycle_overlay(void);
void goz_video_reclaim_focus(void);
int goz_video_async_escape(void);
int goz_video_toggle_fullscreen(void);

/* Lynx framebuffer size; window scaled up so 2-digit type IDs stay readable. */
#define LYNX_W 160
#define LYNX_H 102
#define WIN_SCALE 5

/* Match goz.c pool: $4450 stride $27, wrap/end $62C8 (200 slots). */
#define GOZ_POOL_BASE  0x4450
#define GOZ_OBJ_SIZE   0x27
#define GOZ_POOL_END   0x62C8
/* Score digit SCB chain (play-list tail; type/SPRCOLL $FF; FUN_12cb). */
#define GOZ_SCORE_SCB_LO  0x14F2
#define GOZ_SCORE_SCB_HI  0x1573

static SDL_Window *g_window = NULL;
static SDL_Renderer *g_renderer = NULL;
static int g_vsync = 0;
static int g_fullscreen = 0;
static int g_win_x = 0, g_win_y = 0, g_win_w = 0, g_win_h = 0;

/*
 * Debug overlay (O cycles), Lynx logical pixels on top of soft-Suzy:
 *   0 none -- sprites only
 *   1 ID   -- hex type above partly-visible sprites
 *   2 box  -- ID + outline rect (SPRHSIZ/SPRVSIZ)
 */
static int g_draw_overlay = 0;

static int goz_scb_in_pool(ushort b)
{
	return b >= GOZ_POOL_BASE && b < GOZ_POOL_END;
}

static int goz_scb_is_score(ushort b)
{
	return b >= GOZ_SCORE_SCB_LO && b <= GOZ_SCORE_SCB_HI;
}

static void move_console_window(int x, int y, int w, int h)
{
	HWND hwnd = GetConsoleWindow();
	RECT rc;
	int width, height;

	if(!hwnd)
		return;
	GetWindowRect(hwnd, &rc);
	width = (w > 0) ? w : (rc.right - rc.left);
	height = (h > 0) ? h : (rc.bottom - rc.top);
	MoveWindow(hwnd, x, y, width, height, TRUE);
}

void save_window_positions(void)
{
	extern int save_console_pos_ini(int x, int y, int w, int h);
	extern int save_win_pos_ini(int x, int y, int w, int h);
	HWND hwnd;
	RECT rc;
	int x, y, w, h;

	hwnd = GetConsoleWindow();
	if(hwnd) {
		GetWindowRect(hwnd, &rc);
		save_console_pos_ini(rc.left, rc.top,
			rc.right - rc.left, rc.bottom - rc.top);
	}
	if(g_window) {
		/* Prefer last windowed geometry over desktop FS size. */
		if(g_fullscreen && g_win_w > 0 && g_win_h > 0) {
			x = g_win_x;
			y = g_win_y;
			w = g_win_w;
			h = g_win_h;
		} else {
			SDL_GetWindowPosition(g_window, &x, &y);
			SDL_GetWindowSize(g_window, &w, &h);
		}
		save_win_pos_ini(x, y, w, h);
	}
}

static HWND sdl_hwnd(void)
{
	SDL_SysWMinfo info;

	SDL_VERSION(&info.version);
	if(!g_window || !SDL_GetWindowWMInfo(g_window, &info))
		return NULL;
	return info.info.win.window;
}

void goz_video_reclaim_focus(void)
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

int goz_video_async_escape(void)
{
	HWND hwnd = sdl_hwnd();

	if(!hwnd || GetForegroundWindow() != hwnd)
		return 0;
	return (GetAsyncKeyState(VK_ESCAPE) & 1) ? 1 : 0;
}

void goz_video_set_overlay(int mode)
{
	if(mode < 0)
		mode = 0;
	if(mode > 2)
		mode = 2;
	g_draw_overlay = mode;
}

int goz_video_get_overlay(void)
{
	return g_draw_overlay;
}

int goz_video_cycle_overlay(void)
{
	g_draw_overlay = (g_draw_overlay + 1) % 3;
	return g_draw_overlay;
}

/*
 * Create window + renderer. Caller must SDL_Init(VIDEO) first.
 * On failure only destroys what this file created (no SDL_Quit).
 */
int goz_video_init(void)
{
	SDL_SetHint(SDL_HINT_IME_INTERNAL_EDITING, "0");
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");

	g_window = SDL_CreateWindow(
		"Gates of Zendecon - PC port",
		SDL_WINDOWPOS_CENTERED,
		SDL_WINDOWPOS_CENTERED,
		LYNX_W * WIN_SCALE,
		LYNX_H * WIN_SCALE,
		SDL_WINDOW_RESIZABLE);
	if(!g_window) {
		glog("SDL_CreateWindow: %s\n", SDL_GetError());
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
		glog("SDL_CreateRenderer: %s\n", SDL_GetError());
		SDL_DestroyWindow(g_window);
		g_window = NULL;
		return -1;
	}
	SDL_RenderSetLogicalSize(g_renderer, LYNX_W, LYNX_H);
	glog("video: %dx%d logical x%d, vsync=%s (resizable)\n",
		LYNX_W, LYNX_H, WIN_SCALE, g_vsync ? "on" : "off");

	{
		int x, y, w, h;
		extern int get_win_pos_ini(int *x, int *y, int *w, int *h);
		extern int get_console_pos_ini(int *x, int *y, int *w, int *h);
		x=1920 / 2 + 40;
		y=200;
		w=h=0;
		get_win_pos_ini(&x, &y, &w, &h);
		SDL_SetWindowPosition(g_window, x, y);
		if(w > 0 && h > 0)
			SDL_SetWindowSize(g_window, w, h);
		g_win_x = x;
		g_win_y = y;
		SDL_GetWindowSize(g_window, &g_win_w, &g_win_h);
		x=y=w=0;
		h=800;
		get_console_pos_ini(&x,&y,&w,&h);
		move_console_window(x,y,w,h);
	}
	return 0;
}

/*
 * F toggle: borderless desktop fullscreen (keeps desktop / other windows).
 * Not exclusive SDL_WINDOW_FULLSCREEN.
 */
int goz_video_toggle_fullscreen(void)
{
	if(!g_window)
		return 0;
	if(!g_fullscreen) {
		SDL_GetWindowPosition(g_window, &g_win_x, &g_win_y);
		SDL_GetWindowSize(g_window, &g_win_w, &g_win_h);
		if(SDL_SetWindowFullscreen(g_window,
			SDL_WINDOW_FULLSCREEN_DESKTOP) != 0) {
			glog("video: fullscreen failed: %s\n", SDL_GetError());
			return 0;
		}
		g_fullscreen = 1;
		glog("video: fullscreen ON (desktop)\n");
	} else {
		if(SDL_SetWindowFullscreen(g_window, 0) != 0) {
			glog("video: leave fullscreen failed: %s\n",
				SDL_GetError());
			return 1;
		}
		g_fullscreen = 0;
		if(g_win_w > 0 && g_win_h > 0) {
			SDL_SetWindowSize(g_window, g_win_w, g_win_h);
			SDL_SetWindowPosition(g_window, g_win_x, g_win_y);
		}
		glog("video: fullscreen OFF\n");
	}
	return g_fullscreen;
}

void goz_video_shutdown(void)
{
	if(g_renderer) {
		SDL_DestroyRenderer(g_renderer);
		g_renderer = NULL;
	}
	if(g_window) {
		SDL_DestroyWindow(g_window);
		g_window = NULL;
	}
}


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
 * Digi eyes: g_digi_eye_lit -> pen 7 from $FDA7/$FDB7 (guest STA $FDB7);
 * scoped so dock exit fade still blacks the ship window.
 */
static void suzy_pen_rgb(byte pen, Uint8 *r, Uint8 *g, Uint8 *b)
{
	byte gv, br, rv, bv;
	int i;
	int any = 0;

	pen &= 0x0f;
	if(g_digi_eye_lit && pen == 7) {
		gv = (byte)(g_ram[0xfda7] & 0x0f);
		br = g_ram[0xfdb7];
		rv = (byte)(br & 0x0f);
		bv = (byte)((br >> 4) & 0x0f);
		*r = (Uint8)(rv * 255 / 15);
		*g = (Uint8)(gv * 255 / 15);
		*b = (Uint8)(bv * 255 / 15);
		return;
	}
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

/*
 * Soft-blit bounding box (logical Lynx px). Includes transparent pixel
 * slots so the outline matches Suzy footprint, not just opaque ink.
 * Only updated when g_draw_overlay != 0.
 */
static int s_blit_bbox_any;
static int s_blit_min_x, s_blit_min_y, s_blit_max_x, s_blit_max_y;

static void suzy_bbox_reset(void)
{
	s_blit_bbox_any = 0;
}

static void suzy_bbox_include(int x, int y)
{
	if(!s_blit_bbox_any) {
		s_blit_min_x = s_blit_max_x = x;
		s_blit_min_y = s_blit_max_y = y;
		s_blit_bbox_any = 1;
		return;
	}
	if(x < s_blit_min_x)
		s_blit_min_x = x;
	if(x > s_blit_max_x)
		s_blit_max_x = x;
	if(y < s_blit_min_y)
		s_blit_min_y = y;
	if(y > s_blit_max_y)
		s_blit_max_y = y;
}

/* True if last soft_suzy_blit_scb touched any pixel slots. */
static int soft_suzy_blit_bbox(SDL_Rect *r)
{
	if(!s_blit_bbox_any)
		return 0;
	r->x = s_blit_min_x;
	r->y = s_blit_min_y;
	r->w = s_blit_max_x - s_blit_min_x + 1;
	r->h = s_blit_max_y - s_blit_min_y + 1;
	return 1;
}

/* One scaled pen run: advance x by pixel_count, track bbox, paint opaque. */
static void suzy_paint_run(int *x, int y, int dx, int pixel_count,
	byte pen, int type, int *render)
{
	int p;

	for(p = 0; p < pixel_count; p++) {
		if(g_draw_overlay > 0)
			suzy_bbox_include(*x, y);
		if(*render && !suzy_pen_transparent(type, pen))
			suzy_put_pixel(*x, y, pen);
		*x += dx;
		if(*render && ((dx > 0 && *x >= LYNX_W) || (dx < 0 && *x < 0)))
			*render = 0;
	}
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
			int pixel_count;
			byte pen;

			if(pi < 0)
				break;
			pen = pen_map[pi & 0x0f];
			h_accum += hsiz;
			pixel_count = (int)(h_accum >> 8);
			h_accum &= 0xff;
			if(pixel_count <= 0)
				continue;
			suzy_paint_run(&x, y, dx, pixel_count, pen, type, &render);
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
				int pixel_count;
				byte pen;

				if(pi < 0)
					return;
				pen = pen_map[pi & 0x0f];
				h_accum += hsiz;
				pixel_count = (int)(h_accum >> 8);
				h_accum &= 0xff;
				if(pixel_count <= 0)
					continue;
				suzy_paint_run(&x, y, dx, pixel_count, pen, type, &render);
			}
		} else {
			int pi = suzy_bits_get(&br, bpp);
			byte pen;
			int pixel_count;

			if(pi < 0)
				return;
			pen = pen_map[pi & 0x0f];
			while(count--) {
				h_accum += hsiz;
				pixel_count = (int)(h_accum >> 8);
				h_accum &= 0xff;
				if(pixel_count <= 0)
					continue;
				suzy_paint_run(&x, y, dx, pixel_count, pen, type, &render);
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

	suzy_bbox_reset();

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

/* True if rect overlaps the Lynx FB (fully on-screen or straddling an edge). */
static int rect_intersects_fb(const SDL_Rect *r)
{
	return r->w > 0 && r->h > 0 &&
		r->x < LYNX_W && (r->x + r->w) > 0 &&
		r->y < LYNX_H && (r->y + r->h) > 0;
}

/*
 * Two-digit hex type id. Prefer above + centered on the debug rect.
 * If that Y is off the top, clamp into the FB (same preferred Y, inside
 * border) -- never flip under the sprite or pin to the bottom edge for
 * fully off-screen objects (caller gates on rect_intersects_fb).
 */
static void draw_type_id(int cx, int top_y, byte t)
{
	int x = cx - 3; /* 3+1+3 wide, centered on cx */
	int y = top_y - 6; /* sit just above the rect top */

	if(y < 0)
		y = 0;
	if(y + 5 > LYNX_H)
		y = LYNX_H - 5;
	if(x < 0)
		x = 0;
	if(x + 7 > LYNX_W)
		x = LYNX_W - 8;

	/* Dark underlay then digits for contrast on any sprite. */
	draw_hex_nibble(x + 1, y + 1, (byte)(t >> 4), 0, 0, 0);
	draw_hex_nibble(x + 5, y + 1, (byte)(t & 0x0f), 0, 0, 0);
	draw_hex_nibble(x, y, (byte)(t >> 4), 255, 255, 255);
	draw_hex_nibble(x + 4, y, (byte)(t & 0x0f), 255, 255, 255);
}

/* ID and/or outline from last soft_suzy_blit_scb footprint. */
static void draw_debug_overlay(byte t)
{
	SDL_Rect r;

	if(g_draw_overlay <= 0)
		return;
	if(!soft_suzy_blit_bbox(&r))
		return;
	if(!rect_intersects_fb(&r))
		return;
	if(g_draw_overlay >= 2) {
		SDL_SetRenderDrawColor(g_renderer, 255, 255, 80, 255);
		SDL_RenderDrawRect(g_renderer, &r);
	}
	draw_type_id(r.x + r.w / 2, r.y, t);
}

/*
 * Draw pool in Suzy painters order (SCBNEXT from $4450): earlier = behind.
 * Includes player t$01 mid-list so dock bg (e.g. t$49 huge HV) stays under
 * the ship. t$03 exhaust volume is never drawn (SKIP / collision only).
 * Play-list continues into score digit SCBs @$14F2..$1573 (SPRCOLL $FF);
 * those are outside the pool -- still soft-blit. O cycles debug overlay.
 */
static void draw_live_object_rects(void)
{
	ushort b;
	int guard;
	int sx, sy;
	ushort x, y;
	byte t;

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
		x = (ushort)(g_ram[b + 7] | (g_ram[b + 8] << 8));
		y = (ushort)(g_ram[b + 9] | (g_ram[b + 10] << 8));
		guest_xy_to_fb(x, y, &sx, &sy);

		/*
		 * Loose cull before decode. Allow large |sy|: XTNT t$16 floor band
		 * at world Y=$164 uses VFLIP and paints upward into the FB from
		 * sy~180 (camera C8~$B0). Old LYNX_H+80 (=182) dropped those
		 * rows whenever C8<=$AE -- "bottom BG blanks when flying up".
		 */
		if(sx < -160 || sx >= LYNX_W + 160 ||
			sy < -160 || sy >= LYNX_H + 160)
			goto next;

		(void)soft_suzy_blit_scb(b, sx, sy);
		draw_debug_overlay(t);
	next:
		b = (ushort)(g_ram[b + 3] | (g_ram[b + 4] << 8));
	}
}


void goz_video_present(void)
{
	Uint8 cr, cg, cb;

	if(!g_renderer)
		return;
	/* Clear with pen0 from $0320 so dock fade reaches true black. */
	suzy_pen_rgb(0, &cr, &cg, &cb);
	SDL_SetRenderDrawColor(g_renderer, cr, cg, cb, 255);
	SDL_RenderClear(g_renderer);
	draw_live_object_rects();
	SDL_RenderPresent(g_renderer);
}
