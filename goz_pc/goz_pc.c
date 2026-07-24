#include <Windows.h>
#include <SDL.h>
#include <SDL_syswm.h>
#include <stdio.h>

typedef unsigned char byte;
typedef unsigned short ushort;

/* From goz.c */
extern byte g_ram[0x10000];
int goz_load_dump(const char *path);
void goz_sync_from_ram(void);
void goz_sync_to_ram(void);
void main_loop_frame(void);
ushort goz_find_player(void);

static SDL_Window *g_window = NULL;
static SDL_Renderer *g_renderer = NULL;
static unsigned g_frame = 0;

static HWND sdl_hwnd(void)
{
	SDL_SysWMinfo info;

	SDL_VERSION(&info.version);
	if(!g_window || !SDL_GetWindowWMInfo(g_window, &info))
		return NULL;
	return info.info.win.window;
}

/*
 * Console+SDL same process: Alt-Tab from the console back to the game
 * often leaves Win32 foreground on the SDL HWND but keyboard focus on
 * the console, so SDL_KEYDOWN never fires. Reclaim focus when needed.
 */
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

int window_init(void)
{
	if(SDL_Init(SDL_INIT_VIDEO) != 0) {
		fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
		return -1;
	}

	/* Prefer raw keyboard messages to the game window over IME/console quirks. */
	SDL_SetHint(SDL_HINT_IME_INTERNAL_EDITING, "0");

	g_window = SDL_CreateWindow(
		"Gates of Zendecon - PC port",
		SDL_WINDOWPOS_CENTERED,
		SDL_WINDOWPOS_CENTERED,
		320,
		240,
		0);
	if(!g_window) {
		fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
		SDL_Quit();
		return -1;
	}

	g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_ACCELERATED);
	if(!g_renderer) {
		fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError());
		SDL_DestroyWindow(g_window);
		SDL_Quit();
		return -1;
	}

	return 0;
}

static void log_player_xy(void)
{
	ushort pl = goz_find_player();
	ushort x, y;

	if(!pl) {
		if((g_frame & 63) == 0)
			fprintf(stderr, "[frame %u] no player GoObj\n", g_frame);
		return;
	}
	x = (ushort)(g_ram[pl + 7] | (g_ram[pl + 8] << 8));
	y = (ushort)(g_ram[pl + 9] | (g_ram[pl + 10] << 8));
	if((g_frame & 15) == 0) {
		fprintf(stderr, "[frame %u] player@%04X xy=%04X,%04X stage=%02X\n",
			g_frame, pl, x, y, g_ram[0x2f]);
	}
}

void main_loop(void)
{
	int running = 1;
	SDL_Event ev;

	while(running) {
		reclaim_keyboard_focus();

		/* Poll before game tick so Esc still works if a frame hangs. */
		while(SDL_PollEvent(&ev)) {
			if(ev.type == SDL_QUIT)
				running = 0;
			else if(ev.type == SDL_KEYDOWN && ev.key.keysym.sym == SDLK_ESCAPE)
				running = 0;
			else if(ev.type == SDL_WINDOWEVENT) {
				if(ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED ||
					ev.window.event == SDL_WINDOWEVENT_ENTER ||
					ev.window.event == SDL_WINDOWEVENT_RESTORED) {
					reclaim_keyboard_focus();
				}
			}
		}

		/* Fallback: Esc via Win32 when our HWND is foreground (SDL miss). */
		{
			HWND hwnd = sdl_hwnd();
			if(hwnd && GetForegroundWindow() == hwnd &&
				(GetAsyncKeyState(VK_ESCAPE) & 1)) {
				running = 0;
			}
		}

		if(!running)
			break;

		if(g_renderer) {
			SDL_SetRenderDrawColor(g_renderer, 0, 0, 0, 255);
			SDL_RenderClear(g_renderer);
			SDL_RenderPresent(g_renderer);
		}

		goz_sync_from_ram();
		main_loop_frame();
		goz_sync_to_ram();
		log_player_xy();
		g_frame++;

		SDL_Delay(16); /* ~60 Hz */
	}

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

	if(argc >= 2)
		dump = argv[1];

	if(goz_load_dump(dump) != 0)
		return 1;

	if(window_init() != 0)
		return 1;

	fprintf(stderr, "Phase0: dump loaded, entering frame loop (Esc or quit to exit)\n");
	main_loop();
	return 0;
}
