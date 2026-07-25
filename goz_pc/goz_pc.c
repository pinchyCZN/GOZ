#include <Windows.h>
#include <SDL.h>
#include <SDL_syswm.h>
#include <stdio.h>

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
extern char DAT_009a;
extern char DAT_001b;
extern char DAT_0062;
int goz_load_dump(const char *path);
int goz_load_rom(const char *path);
void goz_sync_from_ram(void);
void goz_sync_to_ram(void);
void main_loop_frame(void);
ushort goz_find_player(void);
int goz_test_42c9(void);
int goz_test_428d(void);
int goz_test_4161(void);

/*
 * Suzy JOYSTICK ($FCB0) - game-side form used by poll_input:
 *   UP=$80 DOWN=$40 LEFT=$20 RIGHT=$10 A=$01 B=$02
 *   OPT2=$04 OPT1=$08  (leave clear - pause/menu paths can hang Phase 0)
 */
#define JOY_UP    0x80
#define JOY_DOWN  0x40
#define JOY_LEFT  0x20
#define JOY_RIGHT 0x10
#define JOY_A     0x01
#define JOY_B     0x02

/* Match goz.c pool: $4450 stride $27, wrap/end $62C8 (200 slots). */
#define GOZ_POOL_BASE  0x4450
#define GOZ_OBJ_SIZE   0x27
#define GOZ_POOL_END   0x62C8

/* Lynx framebuffer size; window is 3x for visibility. */
#define LYNX_W 160
#define LYNX_H 102
#define WIN_SCALE 3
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
static FILE *g_debug_log = NULL;

#define GOZ_DEBUG_LOG_PATH "b:\\goz_debug_log.txt"
#define GOZ_LAST_BIN_PATH  "b:\\goz_last.bin"
#define GOZ_CENSUS_EVERY   10
#pragma warning(disable:4996)

/* Truncate debug log, then keep an append handle for census lines. */
static void goz_debug_log_init(void)
{
	FILE *f;

	f = fopen(GOZ_DEBUG_LOG_PATH, "w");
	if(f) {
		fprintf(f, "goz census log (every %d frames)\n", GOZ_CENSUS_EVERY);
		fclose(f);
	}
	g_debug_log = fopen(GOZ_DEBUG_LOG_PATH, "a");
	if(!g_debug_log)
		fprintf(stderr, "goz: cannot open %s for append\n", GOZ_DEBUG_LOG_PATH);
}

static void goz_debug_log_close(void)
{
	if(g_debug_log) {
		fclose(g_debug_log);
		g_debug_log = NULL;
	}
}

/*
 * Path D: list census vs pool counts. Called every frame; writes every
 * GOZ_CENSUS_EVERY-th call. list_* = reachable from $4450; pool_* = linear
 * scan of non-free slots. freed_at = first +4=$FF hit on list walk (0=none).
 */
static void goz_debug_census(void)
{
	static unsigned tick = 0;
	ushort b;
	ushort next;
	int guard;
	int list_n = 0, list_2d = 0, list_05 = 0, list_08 = 0;
	int pool_2d = 0, pool_05 = 0, pool_08 = 0, pool_live = 0;
	ushort freed_at = 0;
	byte t;
	int i;

	tick++;
	if((tick % GOZ_CENSUS_EVERY) != 0)
		return;
	if(!g_debug_log)
		return;

	b = GOZ_POOL_BASE;
	for(guard = 0; guard < 256; guard++) {
		if(b < GOZ_POOL_BASE || b >= GOZ_POOL_END)
			break;
		if(g_ram[(ushort)(b + 4)] == 0xff) {
			freed_at = b;
			break;
		}
		t = g_ram[(ushort)(b + 2)];
		if(t == 0xff)
			break;
		list_n++;
		if(t == 0x2d)
			list_2d++;
		else if(t == 0x05)
			list_05++;
		else if(t == 0x08)
			list_08++;
		next = (ushort)(g_ram[b + 3] | (g_ram[b + 4] << 8));
		if(next == 0)
			break;
		/* Leave pool only for HUD score chain @$14F2 etc. */
		if(next < GOZ_POOL_BASE || next >= GOZ_POOL_END)
			break;
		b = next;
	}

	for(i = 0; i < 256; i++) {
		b = (ushort)(GOZ_POOL_BASE + i * GOZ_OBJ_SIZE);
		if(b + GOZ_OBJ_SIZE > GOZ_POOL_END)
			break;
		if(g_ram[(ushort)(b + 4)] == 0xff)
			continue;
		pool_live++;
		t = g_ram[(ushort)(b + 2)];
		if(t == 0x2d)
			pool_2d++;
		else if(t == 0x05)
			pool_05++;
		else if(t == 0x08)
			pool_08++;
	}

	fprintf(g_debug_log,
		"[f %u] list n=%d 2D=%d 05=%d 08=%d | pool live=%d 2D=%d 05=%d 08=%d | "
		"freed_at=%04X $36=%02X $61=%02X\n",
		g_frame, list_n, list_2d, list_05, list_08,
		pool_live, pool_2d, pool_05, pool_08,
		(unsigned)freed_at,
		(unsigned)g_ram[0x36], (unsigned)g_ram[0x61]);
	fflush(g_debug_log);
}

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
	else
		fprintf(stderr, "goz: wrote %s (64K)\n", GOZ_LAST_BIN_PATH);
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

static void log_player_xy(ushort pl, int sx, int sy)
{
	ushort x, y;

	if(!pl) {
		if((g_frame & 63) == 0)
			fprintf(stderr, "[frame %u] no player GoObj\n", g_frame);
		return;
	}
	x = (ushort)(g_ram[pl + 7] | (g_ram[pl + 8] << 8));
	y = (ushort)(g_ram[pl + 9] | (g_ram[pl + 10] << 8));
	if((g_frame & 15) == 0) {
		fprintf(stderr,
			"[frame %u] player@%04X xy=%04X,%04X scr=%d,%d joy=%02X cam=%02X mode=%04X "
			"68=%02X AE=%02X BE=%u 13=%02X 9A=%02X 0E=%02X 0A=%02X\n",
			g_frame, pl, x, y, sx, sy, DAT_fcb0, g_ram[0xc8],
			(unsigned)(g_ram[pl + 5] | (g_ram[pl + 6] << 8)),
			DAT_0068, (unsigned)DAT_00ae, (unsigned)DAT_00be,
			(unsigned)(byte)DAT_0013, (unsigned)(byte)DAT_009a,
			(unsigned)g_ram[0x0e], (unsigned)g_ram[0x0a]);
	}
}

/*
 * Guest -> SDL: X as Suzy (+X = right). Y unflipped: guest +Y = screen-down
 * (matches bomb gravity and Suzy). Up/Down keys swapped in apply_sdl_joystick.
 */
static void guest_xy_to_fb(ushort x, ushort y, int *sx, int *sy)
{
	*sx = (int)(short)x;
	*sy = (int)(short)y - (int)g_ram[0xc8];
}

/* Draw t$05 bomb drops (yellow): B-fire spawn, arcs via AI $7053 / $2878. */
static void draw_bomb_rects(void)
{
	ushort b;
	int i, sx, sy;
	ushort x, y;
	SDL_Rect r;

	if(!g_renderer)
		return;
	for(i = 0; i < 256; i++) {
		b = (ushort)(GOZ_POOL_BASE + i * GOZ_OBJ_SIZE);
		if(b + GOZ_OBJ_SIZE > GOZ_POOL_END)
			break;
		if(g_ram[(ushort)(b + 4)] == 0xff)
			continue;
		if(g_ram[(ushort)(b + 2)] != 0x05)
			continue;
		x = (ushort)(g_ram[b + 7] | (g_ram[b + 8] << 8));
		y = (ushort)(g_ram[b + 9] | (g_ram[b + 10] << 8));
		guest_xy_to_fb(x, y, &sx, &sy);
		r.x = sx - 2;
		r.y = sy - 1;
		r.w = 6;
		r.h = 3;
		SDL_SetRenderDrawColor(g_renderer, 255, 240, 80, 255);
		SDL_RenderFillRect(g_renderer, &r);
	}
}

/* Draw t$07 explosion FX (orange): kill spawn via FUN_3058; scale pulse +$0B. */
static void draw_explosion_rects(void)
{
	ushort b;
	int i, sx, sy, rad;
	ushort x, y;
	SDL_Rect r;
	byte hs;

	if(!g_renderer)
		return;
	for(i = 0; i < 256; i++) {
		b = (ushort)(GOZ_POOL_BASE + i * GOZ_OBJ_SIZE);
		if(b + GOZ_OBJ_SIZE > GOZ_POOL_END)
			break;
		if(g_ram[(ushort)(b + 4)] == 0xff)
			continue;
		if(g_ram[(ushort)(b + 2)] != 0x07)
			continue;
		x = (ushort)(g_ram[b + 7] | (g_ram[b + 8] << 8));
		y = (ushort)(g_ram[b + 9] | (g_ram[b + 10] << 8));
		guest_xy_to_fb(x, y, &sx, &sy);
		hs = g_ram[b + 0x0b];
		rad = 2 + (int)(hs >> 5);
		if(rad > 8)
			rad = 8;
		r.x = sx - rad;
		r.y = sy - rad;
		r.w = rad * 2;
		r.h = rad * 2;
		SDL_SetRenderDrawColor(g_renderer, 255, 120, 40, 255);
		SDL_RenderFillRect(g_renderer, &r);
	}
}

/* Draw t$08 spawners (magenta), t$2D hostiles (lime), t$0B death FX
 * (white) via live list walk — not a linear pool scan. */
static void draw_spawner_hostile_rects(void)
{
	ushort b;
	int guard;
	int sx, sy;
	ushort x, y;
	SDL_Rect r;
	byte t;

	if(!g_renderer)
		return;
	b = GOZ_POOL_BASE;
	for(guard = 0; guard < 256; guard++) {
		if(b < GOZ_POOL_BASE || b >= GOZ_POOL_END)
			break;
		if(g_ram[(ushort)(b + 4)] == 0xff)
			break;
		t = g_ram[(ushort)(b + 2)];
		if(t == 0xff)
			break;
		if(t == 0x08 || t == 0x2D || t == 0x0B) {
			x = (ushort)(g_ram[b + 7] | (g_ram[b + 8] << 8));
			y = (ushort)(g_ram[b + 9] | (g_ram[b + 10] << 8));
			guest_xy_to_fb(x, y, &sx, &sy);
			if(t == 0x08) {
				r.x = sx - 4;
				r.y = sy - 4;
				r.w = 8;
				r.h = 8;
				SDL_SetRenderDrawColor(g_renderer, 255, 80, 255, 255);
				SDL_RenderDrawRect(g_renderer, &r);
			} else if(t == 0x0B) {
				r.x = sx - 4;
				r.y = sy - 4;
				r.w = 8;
				r.h = 8;
				SDL_SetRenderDrawColor(g_renderer, 255, 255, 255, 255);
				SDL_RenderFillRect(g_renderer, &r);
			} else {
				r.x = sx - 3;
				r.y = sy - 3;
				r.w = 6;
				r.h = 6;
				SDL_SetRenderDrawColor(g_renderer, 120, 255, 80, 255);
				SDL_RenderFillRect(g_renderer, &r);
			}
		}
		b = (ushort)(g_ram[b + 3] | (g_ram[b + 4] << 8));
	}
}

/*
 * Phase 0 draw: player as a filled rect.
 * X Suzy-like; Y = VPOS - $C8 (guest +Y = screen-down).
 */
static void draw_player_rect(ushort pl, int *out_sx, int *out_sy)
{
	ushort x, y;
	int sx, sy;
	SDL_Rect r;

	*out_sx = -1;
	*out_sy = -1;
	if(!pl || !g_renderer)
		return;

	x = (ushort)(g_ram[pl + 7] | (g_ram[pl + 8] << 8));
	y = (ushort)(g_ram[pl + 9] | (g_ram[pl + 10] << 8));
	guest_xy_to_fb(x, y, &sx, &sy);
	*out_sx = sx;
	*out_sy = sy;

	r.x = sx - 6;
	r.y = sy - 4;
	r.w = 12;
	r.h = 8;
	/* Debug: color by SPRIMAGE mode word (+5/+6). */
	{
		ushort mode = (ushort)(g_ram[pl + 5] | (g_ram[pl + 6] << 8));
		Uint8 cr = 80, cg = 220, cb = 255; /* idle $294D cyan */
		if(mode == 0x2A3A) { /* up */
			cr = 80; cg = 255; cb = 80;
		} else if(mode == 0x29BE) { /* down */
			cr = 255; cg = 180; cb = 40;
		} else if(mode != 0x294D) {
			cr = 255; cg = 80; cb = 255; /* unexpected */
		}
		SDL_SetRenderDrawColor(g_renderer, cr, cg, cb, 255);
	}
	SDL_RenderFillRect(g_renderer, &r);
	SDL_SetRenderDrawColor(g_renderer, 255, 255, 255, 255);
	SDL_RenderDrawRect(g_renderer, &r);

	/* Debug: shield ring when $BE==1. */
	if(DAT_00be != 0) {
		SDL_Rect ring;
		ring.x = sx - 10;
		ring.y = sy - 8;
		ring.w = 20;
		ring.h = 16;
		SDL_SetRenderDrawColor(g_renderer, 255, 255, 120, 255);
		SDL_RenderDrawRect(g_renderer, &ring);
		ring.x += 1; ring.y += 1; ring.w -= 2; ring.h -= 2;
		SDL_RenderDrawRect(g_renderer, &ring);
	}

	/* Debug: red = B-hold laser (same gate as ai_weapon_738a: $68==1).
	 * White below = fire-arm $11 (bomb edge, one frame). */
	if((DAT_0068 & 3) == 1 && DAT_0067 != 2 && DAT_0062 == 0) {
		SDL_Rect beam;
		SDL_SetRenderDrawColor(g_renderer, 255, 60, 60, 255);
		SDL_RenderDrawLine(g_renderer, sx + 6, sy, sx + 28, sy);
		SDL_RenderDrawLine(g_renderer, sx + 6, sy - 1, sx + 28, sy - 1);
		beam.x = sx + 8;
		beam.y = sy - 2;
		beam.w = 18;
		beam.h = 4;
		SDL_RenderDrawRect(g_renderer, &beam);
	}

	/* Debug: white = fire-arm $11 (bomb tap), not laser. */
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
	/* 0 = full speed; N = skip N display frames between engine ticks (max 9). */
	int engine_skip = 10;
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
					if(engine_skip < 9) {
						engine_skip++;
						skip_left = 0;
						fprintf(stderr,
							"goz: engine_skip=%d (1/%d speed)\n",
							engine_skip, engine_skip + 1);
					}
				} else if(ev.key.keysym.sym == SDLK_RIGHTBRACKET) {
					if(engine_skip > 0) {
						engine_skip--;
						skip_left = 0;
						fprintf(stderr,
							"goz: engine_skip=%d (1/%d speed)\n",
							engine_skip, engine_skip + 1);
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
		 * engine_skip: 0=every frame, N=process 1 then skip N display frames. */
		if(!paused) {
			if(skip_left > 0) {
				skip_left--;
			} else {
				goz_sync_from_ram();
				apply_sdl_joystick();
				main_loop_frame();
				goz_sync_to_ram();
				goz_debug_census();
				skip_left = engine_skip;
			}
		}

		if(g_renderer) {
			ushort pl = goz_find_player();
			int sx = 0, sy = 0;

			SDL_SetRenderDrawColor(g_renderer, 12, 12, 28, 255);
			SDL_RenderClear(g_renderer);
			draw_player_rect(pl, &sx, &sy);
			draw_bomb_rects();       /* t$05 yellow */
			draw_explosion_rects();  /* t$07 orange */
			draw_spawner_hostile_rects();
			SDL_RenderPresent(g_renderer);
			if(!paused)
				log_player_xy(pl, sx, sy);
		} else if(!paused) {
			log_player_xy(goz_find_player(), -1, -1);
		}

		g_frame++;
		frame_pace_end();
	}

	goz_sync_to_ram();
	goz_dump_last_bin();
	goz_debug_log_close();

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
	const char *dump = "n:\\DEV\\GOZ\\dump_level1.bin";
	const char *rom = "n:\\DEV\\GOZ\\gates.lnx";

	if(argc >= 2)
		dump = argv[1];
	if(argc >= 3)
		rom = argv[2];

	if(goz_load_rom(rom) != 0)
		return 1;
	if(goz_load_dump(dump) != 0)
		return 1;

	/* Cart bring-up: $42C9, $428D, then $4161/$4182/$41FE/$41D3. */
	if(goz_test_42c9() != 0)
		return 1;
	if(goz_test_428d() != 0)
		return 1;
	if(goz_test_4161() != 0)
		return 1;

	if(window_init() != 0)
		return 1;

	goz_debug_log_init();
	fprintf(stderr,
		"Phase0: +X=right, L/R keys swapped. Arrows/WASD, Z/J=A X/K=B, Space=pause, Esc\n"
		"[/]=slower/faster engine (skip 0..9), Space=pause, Esc\n"
		"debug: census -> %s (/%d); exit dump -> %s\n",
		GOZ_DEBUG_LOG_PATH, GOZ_CENSUS_EVERY, GOZ_LAST_BIN_PATH);
	main_loop();
	return 0;
}
