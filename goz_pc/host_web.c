/*
 * OURS. The browser host (emscripten): goz_pc.c's job without a loop of
 * its own. The browser calls web_frame once a display refresh; each
 * call polls the keys, runs the game ticks the elapsed time owes, steps
 * the music and draws, then returns. The game starts when the page
 * hands the player's ROM to web_load_rom - no ROM is packaged.
 * Built by tools/build.py web; the page is host_web.html.
 *
 * No F1 box here: a browser alert stops the page's one thread, audio's
 * refill with it, and the last sound buffer loops until it closes. The
 * page lists the keys and shows each setting through Module.onState.
 */
#include <SDL.h>
#include <emscripten.h>
#include <stdarg.h>
#include <stdio.h>

#include "goz_types.h"
#include "goz_aud.h"
#include "goz_map.h"
#include "goz_tick.h"

/* goz.c */
extern byte g_ram[0x10000];
extern byte DAT_fcb0;
extern byte DAT_fcb1;
extern int g_godmode;
extern int g_damage_enable;
int goz_load_rom(const char *path);
int goz_cold_boot(void);
void goz_sync_from_ram(void);
void goz_sync_to_ram(void);
void goz_host_frame(void);
int goz_stage_select_step(int dir);
int goz_weapon_toggle(int i);
/* video.c */
int goz_video_init(void);
void goz_video_present(void);
int goz_video_cycle_overlay(void);
int goz_video_toggle_fullscreen(void);
int goz_video_toggle_playfield(void);
int goz_video_get_playfield(void);
int goz_video_get_overlay(void);
/* audio.c */
int goz_audio_init(void);
void goz_pcm_stop(void);
extern int g_audio_volume;
extern int g_audio_mute;
/* goz_keys.c */
u8 goz_keys_pad(void);

/* Space pause: freezes logic and music; audio.c's callback silences. */
int g_host_paused = 0;

/* A Lynx frame (goz_pc.c LYNX_FRAME_US): 59.9 Hz. */
#define LYNX_FRAME_US 16695u

static int s_rom_loaded;
static int s_speed_num = 1, s_speed_den = 1;
static Uint64 s_owed_us;
static Uint64 s_last;
static int s_shift_hold, s_godmode_saved;

/* OURS. Tell the page every setting it shows, after any change. */
static void web_state(void)
{
	int weapons = 0, n;

	for(n = 0; n < 4; n++)
		if(g_game.ship.weapons[n] != 0)
			weapons |= 1 << n;
	EM_ASM({
		if(Module.onState)
			Module.onState({ playfield: $0, damage: $1, godmode: $2,
				shift_hold: $3, speed_num: $4, speed_den: $5, overlay: $6,
				volume: $7, mute: $8, paused: $9, weapons: $10 });
	}, goz_video_get_playfield(), g_damage_enable, g_godmode, s_shift_hold,
		s_speed_num, s_speed_den, goz_video_get_overlay(), g_audio_volume,
		g_audio_mute, g_host_paused, weapons);
}

/* OURS. The page's playfield checkbox: on 1 or 0, as F2 would set it. */
EMSCRIPTEN_KEEPALIVE void web_set_playfield(int on)
{
	if(!on != !goz_video_get_playfield())
		(void)goz_video_toggle_playfield();
	web_state();
}

/* OURS. The port's log: the browser console. */
int glog(const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vprintf(fmt, ap);
	va_end(ap);
	return n;
}

/* OURS. Cold boot from what g_rom holds now. */
static void web_boot(void)
{
	goz_pcm_stop();
	g_host_paused = 0;
	if(!goz_cold_boot())
		glog("goz: cold boot failed\n");
	goz_aud_load_channels_from_ram();
	s_owed_us = 0;
}

/*
 * OURS. Called by the page once the dropped or opened file is in the
 * in-memory file system at path. 1 when it is a Lynx ROM and the game
 * has started.
 */
EMSCRIPTEN_KEEPALIVE int web_load_rom(const char *path)
{
	if(!goz_load_rom(path))
		return 0;
	web_boot();
	s_rom_loaded = 1;
	glog("goz: ROM %s loaded, cold boot\n", path);
	web_state();
	return 1;
}

/* OURS. goz_pc.c main_loop's keys, less quit, reload, save slots and F1. */
static void web_key(const SDL_KeyboardEvent *k)
{
	SDL_Keycode sym = k->keysym.sym;

	if(k->type == SDL_KEYUP) {
		if(sym == SDLK_LSHIFT && s_shift_hold) {
			s_shift_hold = 0;
			g_godmode = s_godmode_saved;
			web_state();
		}
		return;
	}
	if(k->repeat)
		return;
	switch(sym) {
	case SDLK_LSHIFT:
		if(!s_shift_hold) {
			s_godmode_saved = g_godmode;
			s_shift_hold = 1;
			g_godmode = 0;
		}
		break;
	case SDLK_SPACE:
		g_host_paused = !g_host_paused;
		break;
	case SDLK_LEFTBRACKET:
		if(s_speed_num > 1)
			s_speed_num--;
		else if(s_speed_den < 10)
			s_speed_den++;
		break;
	case SDLK_RIGHTBRACKET:
		if(s_speed_den > 1)
			s_speed_den--;
		else if(s_speed_num < 7)
			s_speed_num++;
		break;
	case SDLK_g:
		if(s_shift_hold)
			s_godmode_saved = !s_godmode_saved;
		else
			g_godmode = !g_godmode;
		break;
	case SDLK_h:
		g_damage_enable = !g_damage_enable;
		break;
	case SDLK_o:
		(void)goz_video_cycle_overlay();
		break;
	case SDLK_u:
		if(g_audio_volume > 0)
			g_audio_volume--;
		break;
	case SDLK_i:
		if(g_audio_volume < 10)
			g_audio_volume++;
		break;
	case SDLK_m:
		g_audio_mute = !g_audio_mute;
		break;
	case SDLK_KP_PLUS:
	case SDLK_EQUALS:
		(void)goz_stage_select_step(1);
		break;
	case SDLK_KP_MINUS:
	case SDLK_MINUS:
		(void)goz_stage_select_step(-1);
		break;
	case SDLK_r:
		if(s_rom_loaded)
			web_boot();
		break;
	case SDLK_5:
	case SDLK_6:
	case SDLK_7:
	case SDLK_8:
		(void)goz_weapon_toggle((int)(sym - SDLK_5));
		break;
	case SDLK_f:
		(void)goz_video_toggle_fullscreen();
		break;
	case SDLK_F2:
		(void)goz_video_toggle_playfield();
		break;
	default:
		return;
	}
	web_state();
}

/*
 * OURS. One browser frame. Owed time is goz_pc.c main_loop's: a tick per
 * 3 (hard) or 5 (easy) Lynx frames, scaled by [/], and more than four
 * ticks behind (a background tab) is dropped, not raced through.
 */
static void web_frame(void)
{
	SDL_Event ev;
	Uint64 now = SDL_GetPerformanceCounter();
	unsigned elapsed_us;
	Uint64 tick_us;
	int ticked = 0;

	elapsed_us = s_last ? (unsigned)((now - s_last) * 1000000ull /
		SDL_GetPerformanceFrequency()) : 0;
	s_last = now;
	while(SDL_PollEvent(&ev))
		if(ev.type == SDL_KEYDOWN || ev.type == SDL_KEYUP)
			web_key(&ev.key);
	if(!s_rom_loaded)
		return;
	if(g_host_paused) {
		s_owed_us = 0;
		goz_video_present();
		return;
	}
	goz_music_host_step(elapsed_us);
	tick_us = (Uint64)(g_game.session.difficulty != 0 ? 3 : 5) *
		LYNX_FRAME_US * (Uint64)s_speed_den;
	s_owed_us += (Uint64)elapsed_us * (Uint64)s_speed_num;
	if(s_owed_us > 4 * tick_us)
		s_owed_us = tick_us;
	while(s_owed_us >= tick_us) {
		s_owed_us -= tick_us;
		goz_sync_from_ram();
		DAT_fcb0 = goz_keys_pad();
		g_ram[0xfcb0] = DAT_fcb0;
		DAT_fcb1 = 0;
		g_ram[0xfcb1] = 0;
		goz_host_frame();
		goz_sync_to_ram();
		ticked = 1;
	}
	if(ticked)
		goz_video_present();
}

/* OURS. SDL, the canvas and audio; then the browser drives web_frame. */
int main(void)
{
	if(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
		glog("SDL_Init: %s\n", SDL_GetError());
		return 1;
	}
	if(goz_video_init() != 0)
		return 1;
	(void)goz_audio_init();
	glog("goz: waiting for a ROM\n");
	web_state();
	emscripten_set_main_loop(web_frame, 0, 1);
	return 0;
}
