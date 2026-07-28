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
void goz_sync_from_ram(void);
void goz_sync_to_ram(void);
void main_loop_frame(void);
ushort goz_find_player(void);
/* Gear godmode: $2381 SEC($38)->CLC($18). PC: FUN_2349 always miss. */
int goz_godmode_get(void);
void goz_godmode_toggle(void);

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
	*sx = (int)(short)x;
	*sy = (int)(short)y - (int)g_ram[0xc8];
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

/* Non-combat props that crowd BASE before the portal. */
static int draw_is_clutter(byte t)
{
	return t == 0x08 || t == 0x11 || t == 0xa9 || t == 0x22;
}

static int draw_is_portal_prop(byte t)
{
	return t == 0x09 || t == 0x7c;
}

/*
 * Draw every live list object (except player t$01 — draw_player_rect).
 * Includes ship parts $02-$06 with type IDs. Filter (H): hide/dim
 * queue+spawner clutter; portal props stay as outlines.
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
		/* Player drawn in draw_player_rect; t$03 exhaust volume drawn below
		 * for debug (retail SKIP — flame is in t$01 art). */
		if(t == 0x01)
			goto next;
		/* Suzy SPRCTL1 bit2 = SKIP: still in list, not painted (Gear).
		 * t$02 laser / t$04 shield clear it when active.
		 * Debug: always show t$03 so we can verify $2D7E glue. */
		if(t != 0x03 && (g_ram[(ushort)(b + 1)] & 4) != 0)
			goto next;
		/* Combat focus: drop queue / spawner / list-head marker */
		if(g_draw_filter == 0 && draw_is_clutter(t))
			goto next;
		x = (ushort)(g_ram[b + 7] | (g_ram[b + 8] << 8));
		y = (ushort)(g_ram[b + 9] | (g_ram[b + 10] << 8));
		guest_xy_to_fb(x, y, &sx, &sy);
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
		case 0x12: /* BOXX (and peers) tall BG tile strip */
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
	draw_type_id(sx, r.y, r.y + r.h, 0x01, 0);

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
						"combat (hide 08/11/A9)",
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
					main_loop_frame();
					goz_sync_to_ram();
				}
				skip_left = speed_den - 1;
			}
		}

		if(g_renderer) {
			ushort pl = goz_find_player();
			int sx = 0, sy = 0;

			SDL_SetRenderDrawColor(g_renderer, 12, 12, 28, 255);
			SDL_RenderClear(g_renderer);
			draw_player_rect(pl, &sx, &sy);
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
	//const char *dump = "n:\\DEV\\GOZ\\dump_level_zybx.bin";
	//const char *dump = "n:\\DEV\\GOZ\\dump_level_xrxs.bin";
	const char *dump = "n:\\DEV\\GOZ\\dump_final_boss.bin";
	//const char *dump = "n:\\DEV\\GOZ\\dump_ending.bin";
	const char *rom = "n:\\DEV\\GOZ\\gates.lnx";

	if(argc >= 2)
		dump = argv[1];
	if(argc >= 3)
		rom = argv[2];

	if(goz_load_rom(rom) != 0)
		return 1;
	if(goz_load_dump(dump) != 0)
		return 1;

	if(window_init() != 0)
		return 1;

	fprintf(stderr,
		"Final boss harness (dump_final_boss.bin). Space=pause, Esc quit, [/]=speed, H=draw filter\n"
		"G=godmode (default ON). t$96 twin brain; spawns cart t$2D balls.\n");
	fprintf(stderr, "goz: godmode %s\n",
		goz_godmode_get() ? "ON" : "OFF");
	main_loop();
	return 0;
}
