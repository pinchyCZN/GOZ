/*
 * video.c - SDL window + soft-Suzy display list (host Present path).
 *
 * goz.c never calls here; goz_pc presents after each logic frame by
 * walking the actor list. No video.h -- prototypes live next to callers
 * in goz_pc.c and host_web.c. Under __EMSCRIPTEN__ the Win32 window
 * placement, console and async-key code is left out.
 */
#ifndef __EMSCRIPTEN__
#include <Windows.h>
#endif
#include <SDL.h>
#ifndef __EMSCRIPTEN__
#include <SDL_syswm.h>
#endif
#include <stdio.h>
#include <string.h>

#include "goz_types.h"
#include "goz_map.h"
#include "goz_actor.h"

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
int goz_video_toggle_playfield(void);
int goz_video_get_playfield(void);
int goz_video_help(const char *title, const char *text);

/* Lynx framebuffer size; window scaled up so 2-digit type IDs stay readable. */
#define LYNX_W 160
#define LYNX_H 102
#define WIN_SCALE 5
/* The playfield view: two screens from the camera's floor $9D (FUN_2dc1). */
#define PLAY_TOP 0x9D
#define PLAY_H (2 * LYNX_H)

/* Score digit SCB chain (play-list tail; type/SPRCOLL $FF; FUN_12cb). */
#define GOZ_SCORE_SCB_LO  0x14F2
#define GOZ_SCORE_SCB_HI  0x1573

static SDL_Window *g_window = NULL;
/* Pen index of each pixel the last present drew; the agent's SCREEN vram=. */
static byte s_pens[PLAY_H][LYNX_W];
static Uint32 s_argb[PLAY_H][LYNX_W];
/* F2: 1 shows the whole playfield, s_fb_h lines of s_pens; 0 the screen. */
static int s_playfield = 0;
static int s_fb_h = LYNX_H;
/* Where the camera's screen starts in s_pens; the overlay is drawn there. */
static int s_label_dy = 0;
static SDL_Renderer *g_renderer = NULL;
static SDL_Texture *s_frame = NULL;
static Uint8 s_clear_r, s_clear_g, s_clear_b;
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

#ifdef __EMSCRIPTEN__
/* OURS. The page sizes the canvas; there is no monitor to keep it on. */
static void clamp_client_rect(int *x, int *y, int *w, int *h, int min_w, int min_h)
{
	(void)x; (void)y; (void)w; (void)h; (void)min_w; (void)min_h;
}
#else
/*
 * OURS. clamp_window_rect - keep a window fully on the nearest monitor work area.
 * Floors to min_w/min_h, caps to that monitor, then clamps x/y so nothing
 * hangs off (even slightly). Mutates *x,*y,*w,*h.
 */
static void clamp_window_rect(int *x, int *y, int *w, int *h,
	int min_w, int min_h)
{
	RECT want, wa;
	HMONITOR mon;
	MONITORINFO mi;
	int mw, mh;

	if(!x || !y || !w || !h)
		return;
	if(min_w < 1)
		min_w = 160;
	if(min_h < 1)
		min_h = 120;

	if(*w < min_w)
		*w = min_w;
	if(*h < min_h)
		*h = min_h;

	want.left = *x;
	want.top = *y;
	want.right = *x + *w;
	want.bottom = *y + *h;

	mon = MonitorFromRect(&want, MONITOR_DEFAULTTONEAREST);
	memset(&mi, 0, sizeof(mi));
	mi.cbSize = sizeof(mi);
	if(!GetMonitorInfoA(mon, &mi))
		return;

	wa = mi.rcWork;
	mw = wa.right - wa.left;
	mh = wa.bottom - wa.top;
	if(mw < 1 || mh < 1)
		return;

	if(*w > mw)
		*w = mw;
	if(*h > mh)
		*h = mh;
	if(*w < min_w)
		*w = (min_w < mw) ? min_w : mw;
	if(*h < min_h)
		*h = (min_h < mh) ? min_h : mh;

	if(*x < wa.left)
		*x = wa.left;
	if(*y < wa.top)
		*y = wa.top;
	if(*x + *w > wa.right)
		*x = wa.right - *w;
	if(*y + *h > wa.bottom)
		*y = wa.bottom - *h;
}

/*
 * OURS. The game window's title bar and borders. SDL sizes and places the
 * client area; Win32 placement rects are the whole frame.
 */
static void frame_insets(int *l, int *t, int *r, int *b)
{
	*l = *t = *r = *b = 0;
	if(g_window && SDL_GetWindowBordersSize(g_window, t, l, b, r) != 0)
		*l = *t = *r = *b = 0;
}

/* OURS. clamp_window_rect for a client rect: the title bar stays on screen too. */
static void clamp_client_rect(int *x, int *y, int *w, int *h, int min_w, int min_h)
{
	int l, t, r, b;

	frame_insets(&l, &t, &r, &b);
	*x -= l;
	*y -= t;
	*w += l + r;
	*h += t + b;
	clamp_window_rect(x, y, w, h, min_w + l + r, min_h + t + b);
	*x += l;
	*y += t;
	*w -= l + r;
	*h -= t + b;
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

static HWND sdl_hwnd(void)
{
	SDL_SysWMinfo info;

	SDL_VERSION(&info.version);
	if(!g_window || !SDL_GetWindowWMInfo(g_window, &info))
		return NULL;
	return info.info.win.window;
}

/*
 * OURS. The console's outer rect and the game window's CLIENT rect, as
 * goz_video_init restores them. rcNormalPosition is the frame, in
 * workspace coordinates (offset by a top or left taskbar on the primary
 * monitor). Restored as a client rect unconverted, it grows the window by
 * its title bar and borders on every run.
 */
void save_window_positions(void)
{
	extern int save_console_pos_ini(int x, int y, int w, int h);
	extern int save_win_pos_ini(int x, int y, int w, int h);
	HWND hwnd;
	WINDOWPLACEMENT wp;
	RECT rc;
	int x, y, w, h;

	/*
	 * Use GetWindowPlacement.rcNormalPosition -- GetWindowRect /
	 * SDL_GetWindowPosition return junk when minimized (-32000,...).
	 */
	hwnd = GetConsoleWindow();
	if(hwnd) {
		memset(&wp, 0, sizeof(wp));
		wp.length = sizeof(wp);
		if(GetWindowPlacement(hwnd, &wp)) {
			rc = wp.rcNormalPosition;
			save_console_pos_ini(rc.left, rc.top,
				rc.right - rc.left, rc.bottom - rc.top);
		}
	}
	if(g_window) {
		/* Prefer last windowed geometry over desktop FS size. */
		if(g_fullscreen && g_win_w > 0 && g_win_h > 0) {
			x = g_win_x;
			y = g_win_y;
			w = g_win_w;
			h = g_win_h;
		} else {
			hwnd = sdl_hwnd();
			memset(&wp, 0, sizeof(wp));
			wp.length = sizeof(wp);
			if(hwnd && GetWindowPlacement(hwnd, &wp)) {
				POINT       origin = { 0, 0 };
				MONITORINFO mi;
				int         l, t, r, b;

				rc = wp.rcNormalPosition;
				memset(&mi, 0, sizeof(mi));
				mi.cbSize = sizeof(mi);
				if(GetMonitorInfoA(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY), &mi))
					OffsetRect(&rc, mi.rcWork.left - mi.rcMonitor.left, mi.rcWork.top - mi.rcMonitor.top);
				frame_insets(&l, &t, &r, &b);
				x = rc.left + l;
				y = rc.top + t;
				w = rc.right - rc.left - l - r;
				h = rc.bottom - rc.top - t - b;
			} else {
				SDL_GetWindowPosition(g_window, &x, &y);
				SDL_GetWindowSize(g_window, &w, &h);
			}
		}
		if(s_playfield)
			h /= 2;
		save_win_pos_ini(x, y, w, h);
	}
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
#endif

/*
 * OURS. F1: a modal box over the window; the caller's loop waits on it.
 * An Esc that closed it would still be in goz_video_async_escape's
 * pressed-since bit and quit the game, so the bit is read away here.
 * Returns 1 when Left Shift is still down.
 */
int goz_video_help(const char *title, const char *text)
{
	if(SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, title, text, g_window) != 0)
		glog("video: help box failed: %s\n", SDL_GetError());
#ifdef __EMSCRIPTEN__
	return (SDL_GetModState() & KMOD_LSHIFT) ? 1 : 0;
#else
	(void)GetAsyncKeyState(VK_ESCAPE);
	return (GetAsyncKeyState(VK_LSHIFT) & 0x8000) ? 1 : 0;
#endif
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
 * OURS. SDL's index of direct3d11, or -1 for SDL's own choice. SDL picks
 * direct3d (D3D9) first on Windows, and D3D9 draws s_frame as solid
 * white. SDL_RENDER_DRIVER, when set, still wins.
 */
static int preferred_driver(void)
{
	SDL_RendererInfo ri;
	const char *hint = SDL_GetHint(SDL_HINT_RENDER_DRIVER);
	int i;

	if(hint && hint[0])
		return -1;
	for(i = 0; i < SDL_GetNumRenderDrivers(); i++)
		if(SDL_GetRenderDriverInfo(i, &ri) == 0 && strcmp(ri.name, "direct3d11") == 0)
			return i;
	return -1;
}

/*
 * OURS. Create window + renderer. Caller must SDL_Init(VIDEO) first.
 * On failure only destroys what this file created (no SDL_Quit).
 */
int goz_video_init(void)
{
	SDL_SetHint(SDL_HINT_IME_INTERNAL_EDITING, "0");
	SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");

	g_window = SDL_CreateWindow(
		"Gates of Zendocon - PC port",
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
	g_renderer = SDL_CreateRenderer(g_window, preferred_driver(),
		SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
	if(!g_renderer)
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
	{
		SDL_RendererInfo ri;

		SDL_GetRendererInfo(g_renderer, &ri);
		glog("video: %dx%d logical x%d, %s, vsync=%s (resizable)\n",
			LYNX_W, LYNX_H, WIN_SCALE, ri.name, g_vsync ? "on" : "off");
	}

#ifndef __EMSCRIPTEN__
	{
		int x, y, w, h;
		extern int get_win_pos_ini(int *x, int *y, int *w, int *h);
		extern int get_console_pos_ini(int *x, int *y, int *w, int *h);

		x = 1920 / 2 + 40;
		y = 200;
		w = h = 0;
		get_win_pos_ini(&x, &y, &w, &h);
		if(w <= 0 || h <= 0) {
			w = LYNX_W * WIN_SCALE;
			h = LYNX_H * WIN_SCALE;
		}
		clamp_client_rect(&x, &y, &w, &h, LYNX_W * 2, LYNX_H * 2);
		SDL_SetWindowPosition(g_window, x, y);
		SDL_SetWindowSize(g_window, w, h);
		g_win_x = x;
		g_win_y = y;
		g_win_w = w;
		g_win_h = h;

		x = y = w = 0;
		h = 800;
		get_console_pos_ini(&x, &y, &w, &h);
		if(w <= 0)
			w = 640;
		if(h <= 0)
			h = 800;
		clamp_window_rect(&x, &y, &w, &h, 400, 200);
		move_console_window(x, y, w, h);
	}
#endif
	s_frame =SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_ARGB8888,
		SDL_TEXTUREACCESS_STREAMING, LYNX_W, PLAY_H);
	if(!s_frame) {
		glog("SDL_CreateTexture: %s\n", SDL_GetError());
		SDL_DestroyRenderer(g_renderer);
		g_renderer = NULL;
		SDL_DestroyWindow(g_window);
		g_window = NULL;
		return -1;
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

/* OURS. 1 while F2's whole-playfield view is on. */
int goz_video_get_playfield(void)
{
	return s_playfield;
}

/*
 * OURS. F2: the screen or the whole playfield. The window's height doubles
 * or halves with it (the saved fullscreen restore size too); in fullscreen
 * the logical size letterboxes it.
 */
int goz_video_toggle_playfield(void)
{
	int x, y, w, h;

	if(!g_window)
		return s_playfield;
	s_playfield = !s_playfield;
	s_fb_h = s_playfield ? PLAY_H : LYNX_H;
	SDL_RenderSetLogicalSize(g_renderer, LYNX_W, s_fb_h);
	if(g_fullscreen)
		g_win_h = s_playfield ? g_win_h * 2 : g_win_h / 2;
	else {
		SDL_GetWindowPosition(g_window, &x, &y);
		SDL_GetWindowSize(g_window, &w, &h);
		h = s_playfield ? h * 2 : h / 2;
		clamp_client_rect(&x, &y, &w, &h, LYNX_W * 2, s_fb_h * 2);
		SDL_SetWindowSize(g_window, w, h);
		SDL_SetWindowPosition(g_window, x, y);
	}
	goz_video_present();
	return s_playfield;
}

void goz_video_shutdown(void)
{
	if(s_frame) {
		SDL_DestroyTexture(s_frame);
		s_frame = NULL;
	}
	if(g_renderer) {
		SDL_DestroyRenderer(g_renderer);
		g_renderer = NULL;
	}
	if(g_window) {
		SDL_DestroyWindow(g_window);
		g_window = NULL;
	}
}


/* World Y top is the frame's first line: the camera, or PLAY_TOP for F2. */
static void guest_xy_to_fb(ushort x, ushort y, int top, int *sx, int *sy)
{
	*sx = (int)(short)x;
	*sy = (int)(short)y - top;
}

/* ---- Soft Suzy (player first; GearLynx DrawSprite) ---- */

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
	ushort pos;
	ushort end;
	unsigned bitbuf;
	int bitsleft;
} SuzyBits;

static void suzy_bits_init(SuzyBits *b, ushort start, ushort end)
{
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
		b->bitbuf = (b->bitbuf << 8) | *guest_ptr(b->pos);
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
	if((unsigned)x >= (unsigned)LYNX_W || (unsigned)y >= (unsigned)s_fb_h)
		return;
	s_pens[y][x] = (byte)(pen & 0x0f);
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
	int render = ((unsigned)y < (unsigned)s_fb_h);

	suzy_bits_init(&br, data_begin, data_end);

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
 * Soft-paint one actor SCB into the Lynx FB at camera-relative (sx,sy).
 * Returns 1 if any attempt to paint (incl. empty end), 0 if SKIP / bad ptr.
 * No stretch/tilt yet. Mirrors Gear DrawSprite: quadrant XOR flip; HSIZOFF
 * from unflipped size_pos. HFLIP => dx=-1 so tiles at X and X-1 abut
 * (dock t$10 / level t$14).
 */
static int soft_suzy_blit_scb(ushort scb, int sx, int sy)
{
	/* Avoid Windows dlgs.h macros ctl0/ctl1. */
	byte sprctl0, sprctl1;
	const u8 *rec;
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

	rec = guest_ptr(scb);
	sprctl0 = rec[0];
	sprctl1 = rec[1];
	if((sprctl1 & 4) != 0)
		return 0; /* SPRCTL1 SKIP */

	img = (ushort)(rec[5] | (rec[6] << 8));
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
		s_suzy_hsiz = (ushort)(rec[0x0b] | (rec[0x0c] << 8));
		s_suzy_vsiz = (ushort)(rec[0x0d] | (rec[0x0e] << 8));
	}
	hsiz = s_suzy_hsiz;
	vsiz = s_suzy_vsiz;
	if(reload_palette) {
		/* Palette follows VPOS; size/stretch/tilt words shift it. */
		int pal = 11;
		if(reload_depth >= 1)
			pal += 4;
		if(reload_depth >= 2)
			pal += 2;
		if(reload_depth >= 3)
			pal += 2;
		for(i = 0; i < 8; i++) {
			byte pb = rec[pal + i];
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

		sprdoff = *guest_ptr(line_addr);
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
	y += s_label_dy;

	/* Dark underlay then digits for contrast on any sprite. */
	draw_hex_nibble(x + 1, y + 1, (byte)(t >> 4), 0, 0, 0);
	draw_hex_nibble(x + 5, y + 1, (byte)(t & 0x0f), 0, 0, 0);
	draw_hex_nibble(x, y, (byte)(t >> 4), 255, 255, 255);
	draw_hex_nibble(x + 4, y, (byte)(t & 0x0f), 255, 255, 255);
}

/* The overlay's labels for the frame in s_frame, drawn over it by show_frame. */
static struct {
	SDL_Rect r;
	byte     t;
} s_labels[256];
static int s_label_count;

/* ID and/or outline from last soft_suzy_blit_scb footprint, in screen space. */
static void draw_debug_overlay(byte t)
{
	SDL_Rect r;

	if(g_draw_overlay <= 0 || s_label_count >= 256)
		return;
	if(!soft_suzy_blit_bbox(&r))
		return;
	r.y -= s_label_dy;
	if(!rect_intersects_fb(&r))
		return;
	s_labels[s_label_count].r = r;
	s_labels[s_label_count].t = t;
	s_label_count++;
}

static void draw_labels(void)
{
	int i;

	for(i = 0; i < s_label_count; i++) {
		if(g_draw_overlay >= 2) {
			SDL_Rect r = s_labels[i].r;

			r.y += s_label_dy;
			SDL_SetRenderDrawColor(g_renderer, 255, 255, 80, 255);
			SDL_RenderDrawRect(g_renderer, &r);
		}
		draw_type_id(s_labels[i].r.x + s_labels[i].r.w / 2, s_labels[i].r.y,
			s_labels[i].t);
	}
}

/*
 * Draw pool in Suzy painters order (SCBNEXT from $4450): earlier = behind.
 * Includes player t$01 mid-list so dock bg (e.g. t$49 huge HV) stays under
 * the ship. t$03 exhaust volume is never drawn (SKIP / collision only).
 * Play-list continues into score digit SCBs @$14F2..$1573 (SPRCOLL $FF);
 * those are outside the pool -- still soft-blit. O cycles debug overlay.
 * Under F2 the frame starts at PLAY_TOP, or at a camera above it (off the
 * playfield).
 */
static void draw_live_object_rects(void)
{
	ushort b;
	const Actor *a;
	int guard;
	int sx, sy;
	int cam, top;
	byte t;

	if(!g_renderer)
		return;

	/* Fresh Suzy pen/size state per display list. */
	suzy_pen_map_reset();

	cam =(short)g_game.camera.y;
	top = (s_playfield && cam > PLAY_TOP) ? PLAY_TOP : cam;
	s_label_dy = cam - top;

	b = GOZ_POOL_BASE;
	for(guard = 0; guard < 256; guard++) {
		/* Score chain: type/SPRCOLL $FF is a glyph, not list end. */
		a = actor_at(b);
		if(goz_scb_is_score(b)) {
			if((a->sprctl1 & 4) != 0)
				goto next;
			/* FUN_12cb pins the score to the camera: it stays in screen space. */
			guest_xy_to_fb(a->x, a->y, cam, &sx, &sy);
			if(sx < -160 || sx >= LYNX_W + 160 ||
				sy < -160 || sy >= s_fb_h + 160)
				goto next;
			(void)soft_suzy_blit_scb(b, sx, sy);
			goto next;
		}
		if(!goz_scb_in_pool(b))
			break;
		if(actor_is_free(b))
			break;
		t = a->type;
		if(t == 0xff)
			break;
		/* Exhaust hit volume -- logic only; flame is in t$01 art. */
		if(t == 0x03)
			goto next;
		/* SPRCTL1 SKIP: not painted (except we already dropped t$03). */
		if((a->sprctl1 & 4) != 0)
			goto next;
		guest_xy_to_fb(a->x, a->y, top, &sx, &sy);

		/*
		 * Loose cull before decode. Allow large |sy|: XTNT t$16 floor band
		 * at world Y=$164 uses VFLIP and paints upward into the FB from
		 * sy~180 (camera C8~$B0). Old LYNX_H+80 (=182) dropped those
		 * rows whenever C8<=$AE -- "bottom BG blanks when flying up".
		 */
		if(sx < -160 || sx >= LYNX_W + 160 ||
			sy < -160 || sy >= s_fb_h + 160)
			goto next;

		(void)soft_suzy_blit_scb(b, sx, sy);
		draw_debug_overlay(t);
	next:
		b = actor_next(b);
	}
}


/*
 * OURS. Soft-Suzy the display list into s_pens, then turn the pens into
 * colour once, through this frame's palette, into s_frame. The clear is
 * pen 0 from $0320 so the dock fade reaches true black.
 */
static void render_frame(void)
{
	Uint32 pal[16];
	Uint8 r, g, b;
	int x, y, pen;

	memset(s_pens, 0, sizeof s_pens);
	s_label_count = 0;
	draw_live_object_rects();
	for(pen = 0; pen < 16; pen++) {
		suzy_pen_rgb((byte)pen, &r, &g, &b);
		pal[pen] = 0xff000000u | (Uint32)r << 16 | (Uint32)g << 8 | b;
	}
	suzy_pen_rgb(0, &s_clear_r, &s_clear_g, &s_clear_b);
	for(y = 0; y < s_fb_h; y++)
		for(x = 0; x < LYNX_W; x++)
			s_argb[y][x] = pal[s_pens[y][x]];
	SDL_UpdateTexture(s_frame, NULL, s_argb, sizeof s_argb[0]);
}

/* OURS. Put the last rendered frame and its overlay on the window. */
static void show_frame(void)
{
	SDL_Rect src = { 0, 0, LYNX_W, 0 };

	src.h = s_fb_h;
	SDL_SetRenderDrawColor(g_renderer, s_clear_r, s_clear_g, s_clear_b, 255);
	SDL_RenderClear(g_renderer);
	SDL_RenderCopy(g_renderer, s_frame, &src, NULL);
	draw_labels();
	SDL_RenderPresent(g_renderer);
}

/* OURS. Draw the guest's display list as it stands and show it. */
void goz_video_present(void)
{
	if(!g_renderer)
		return;
	render_frame();
	show_frame();
}

/* OURS. Show the last frame again: the window needs repainting, not the game. */
void goz_video_show(void)
{
	if(!g_renderer)
		return;
	show_frame();
}

/*
 * OURS. The last present as Gearlynx's SCREEN vram= lays it out: 16
 * green then 16 blue/red palette bytes, then 102 lines of 80 bytes, the
 * left pixel in the high nibble. The palette is the one suzy_pen_rgb
 * draws with ($0320/$0330, or black, or the digi eye's pen 7), not
 * Mikey's $FDA0, because that is what reaches this screen. Under F2 the
 * screen is drawn again for this, then the playfield.
 */
void goz_video_vram(byte *out)
{
	Uint8 r, g, b;
	int x, y, pen;
	int playfield = s_playfield;

	if(playfield) {
		s_playfield = 0;
		s_fb_h = LYNX_H;
		render_frame();
	}

	for(pen = 0; pen < 16; pen++) {
		suzy_pen_rgb((byte)pen, &r, &g, &b);
		out[pen] = (byte)(g / 17);
		out[16 + pen] = (byte)((b / 17) << 4 | (r / 17));
	}
	for(y = 0; y < LYNX_H; y++)
		for(x = 0; x < LYNX_W; x += 2)
			out[32 + y * 80 + x / 2] = (byte)(s_pens[y][x] << 4 | s_pens[y][x + 1]);
	if(playfield) {
		s_playfield = 1;
		s_fb_h = PLAY_H;
		render_frame();
	}
}
