#include <SDL.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

typedef unsigned char byte;
typedef unsigned short ushort;
#include "goz_aud.h"
#pragma warning(disable:4996)

int glog(const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vprintf(fmt, ap);
	va_end(ap);
	return n;
}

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
int goz_load_dump(const char *path);
int goz_load_rom(const char *path);
int goz_cold_boot(void);
void goz_sync_from_ram(void);
void goz_sync_to_ram(void);
void main_loop_frame(void);
void goz_host_frame(void);
void goz_audio_tick(void);
void goz_music_tick(void);
extern int g_godmode;
extern int g_damage_enable;
/* Dock level-select: poke $87 + CODE HUD; numpad +/- steps playable rows. */
int goz_dock_stage_step(int dir);
void goz_host_clear_dock_fsms(void);
void goz_dock_reapply_stage_override(void);

int create_save_state_path(const char *fname, char *out, int size);

/* video.c -- SDL window + soft-Suzy Present */
int goz_video_init(void);
void goz_video_shutdown(void);
void goz_video_present(void);
void goz_video_set_overlay(int mode);
int goz_video_get_overlay(void);
int goz_video_cycle_overlay(void);
void goz_video_reclaim_focus(void);
int goz_video_async_escape(void);
int goz_video_toggle_fullscreen(void);
void save_window_positions();

/* audio.c -- Mikey + SDL + digi PCM */
int goz_audio_init(void);
void goz_audio_shutdown(void);
void goz_audio_frame_sync(void);
void goz_pcm_play(const signed char *src, int nsamp, int rate_hz, int gain);
void goz_pcm_stop(void);
int goz_pcm_playing(void);
int goz_pcm_pos(void);
extern int g_audio_volume;
extern int g_audio_mute;

/*
 * Boot dump path for R-reload. NULL = cold boot (title/menu path).
 * argv[1] dump path overrides; use "-" or "cold" for cold boot.
 * Mid-run assign to switch which file R loads.
 */
const char *g_boot_dump = NULL;

/*
 * Suzy JOYSTICK ($FCB0) - game-side form used by poll_input:
 *   UP=$80 DOWN=$40 LEFT=$20 RIGHT=$10 A=$01 B=$02
 *   OPT2=$04  OPT1=$08 (Option -> password)
 * Suzy SWITCHES ($FCB1): PAUSE=$01
 */
#define JOY_UP    0x80
#define JOY_DOWN  0x40
#define JOY_LEFT  0x20
#define JOY_RIGHT 0x10
#define JOY_A     0x01
#define JOY_B     0x02
#define JOY_OPT2  0x04
#define JOY_OPT1  0x08
#define SW_PAUSE  0x01

/*
 * Single-thread host clock: wake at HOST_HZ (~Mikey timer 6 / music IRQ),
 * run audio every wake, video/logic every VIDEO_DIV wakes (~TARGET_HZ).
 * Gear $0515 wall ~80ms is logic feel (speed 1/N), not the audio clock.
 */
#define TARGET_HZ 60
#define HOST_HZ   240
#define VIDEO_DIV (HOST_HZ / TARGET_HZ) /* 4: audio 4ms, video 16ms */
/*
 * Music IRQ @$3B36 follows Mikey timer 6 ($FD18/$FD19).
 * 0 = ticks from FD18/FD19 vs wall time (recommended).
 * N>0 = force N music IRQs per host wake (debug override).
 */
#ifndef GOZ_MUSIC_TICKS_PER_WAKE
#define GOZ_MUSIC_TICKS_PER_WAKE 0
#endif

/* Wall-us remainder for FD18/FD19-derived music IRQs. */
static unsigned s_music_us_accum = 0;
static Uint64 s_music_last_counter = 0;

static Uint64 g_perf_freq = 0;
static Uint64 g_frame_start = 0;

/* Space pause: freeze logic/music IRQ; audio.c callback silences. */
int g_host_paused = 0;

static void apply_sdl_joystick(void);

/* Mikey timer 6 period in microseconds; fallback ~240 Hz (4167us). */
static unsigned goz_mikey_timer6_period_us(void)
{
	byte bak = g_ram[0xfd18];
	byte ctl = g_ram[0xfd19];
	unsigned psel = (unsigned)(ctl & 7);
	static const unsigned us_tab[8] = {
		1u, 2u, 4u, 8u, 16u, 32u, 64u, 0u
	};
	unsigned us = us_tab[psel];

	if(us == 0 || bak == 0 || (ctl & 0x10) == 0)
		return 1000000u / (unsigned)HOST_HZ;
	return (unsigned)(bak + 1u) * us;
}

/*
 * Space guest music IRQs in wall time (not burst at present).
 * elapsed_us = time since last call; catch-up capped after Present stalls.
 * Soft STA via goz_aud_write; then frame_sync renders that IRQ's PCM.
 */
static void goz_music_host_step(unsigned elapsed_us)
{
	int n;
	int i;

	if(elapsed_us == 0)
		return;
	if(elapsed_us > 50000u)
		elapsed_us = 50000u;

#if GOZ_MUSIC_TICKS_PER_WAKE > 0
	n = GOZ_MUSIC_TICKS_PER_WAKE;
#else
	{
		unsigned period_us = goz_mikey_timer6_period_us();

		s_music_us_accum += elapsed_us;
		n = 0;
		while(s_music_us_accum >= period_us && n < 16) {
			s_music_us_accum -= period_us;
			n++;
		}
	}
#endif
	for(i = 0; i < n; i++) {
		goz_music_tick();
		goz_audio_frame_sync();
	}
}


/* Full 64K RAM image for post-mortem (call after goz_sync_to_ram). */
static void goz_dump_last_bin(void)
{
	FILE *f;
	int addr;
	const char *path=0;
	const char *get_save_state_file();
	path=get_save_state_file();
	f = fopen(path, "wb");
	if(!f) {
		glog("goz: cannot write %s\n", path);
		return;
	}
	for(addr = 0xFD20; addr <= 0xFD3F; addr++)
		g_ram[addr] = goz_aud_read((ushort)addr);
	if(fwrite(g_ram, 1, 0x10000, f) != 0x10000)
		glog("goz: short write %s\n", path);
	fclose(f);
}

/* Slot path: goz_saveN.bin under optional INI folder, else cwd. */
static int goz_slot_path(int slot, char *out, int size)
{
	char name[32];

	if(slot < 1 || slot > 4 || !out || size < 2)
		return 0;
	sprintf(name, "goz_save%d.bin", slot);
	return create_save_state_path(name, out, size);
}

/* Hot-swap load slot 1..4 (same mid-run cleanup as R reload). */
static int load_game_state(int slot)
{
	char path[260];

	if(!goz_slot_path(slot, path, (int)sizeof(path))) {
		glog("goz: load slot %d: bad path\n", slot);
		return 0;
	}
	if(!goz_load_dump(path)) {
		glog("goz: load slot %d failed: %s\n", slot, path);
		return 0;
	}
	goz_host_clear_dock_fsms();
	goz_dock_reapply_stage_override();
	glog("goz: loaded slot %d %s\n", slot, path);
	return 1;
}

/* Hot-swap save slot 1..4 (sync globals + live Mikey AUD into dump). */
static int save_game_state(int slot)
{
	char path[260];
	FILE *f;
	int addr;

	if(!goz_slot_path(slot, path, (int)sizeof(path))) {
		glog("goz: save slot %d: bad path\n", slot);
		return 0;
	}
	goz_sync_to_ram();
	for(addr = 0xFD20; addr <= 0xFD3F; addr++)
		g_ram[addr] = goz_aud_read((ushort)addr);
	f = fopen(path, "wb");
	if(!f) {
		glog("goz: save slot %d: cannot write %s\n", slot, path);
		return 0;
	}
	if(fwrite(g_ram, 1, 0x10000, f) != 0x10000) {
		glog("goz: save slot %d: short write %s\n", slot, path);
		fclose(f);
		return 0;
	}
	fclose(f);
	glog("goz: saved slot %d %s\n", slot, path);
	return 1;
}

/* Map PC keys -> DAT_fcb0 / g_ram[$FCB0]. Call after goz_sync_from_ram. */
static void apply_sdl_joystick(void)
{
	const Uint8 *ks;
	byte joy = 0;

	ks = SDL_GetKeyboardState(NULL);
	/* Arrows only (no WASD). PC Up/Down swapped vs FCB0: guest +Y is
	 * screen-down. Physical Up -> JOY_DOWN (Y--) = toward top of screen. */
	if(ks[SDL_SCANCODE_UP])
		joy |= JOY_DOWN;
	if(ks[SDL_SCANCODE_DOWN])
		joy |= JOY_UP;
	/* PC Left/Right swapped vs FCB0: guest Left=+X (Suzy rightward). */
	if(ks[SDL_SCANCODE_LEFT])
		joy |= JOY_RIGHT;
	if(ks[SDL_SCANCODE_RIGHT])
		joy |= JOY_LEFT;
	/* Lynx A/B: Z/X  */
	if(ks[SDL_SCANCODE_Z])
		joy |= JOY_A;
	if(ks[SDL_SCANCODE_X])
		joy |= JOY_B;
	/* Option: A = OPT1 (menu password), S = OPT2. */
	if(ks[SDL_SCANCODE_A])
		joy |= JOY_OPT1;
	if(ks[SDL_SCANCODE_S])
		joy |= JOY_OPT2;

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

/* Sleep/spin so one host wake ~= 1/HOST_HZ (~4ms). Video Present (every
 * VIDEO_DIV wakes) may block ~16ms under vsync; music catch-up uses
 * measured elapsed on the next wake(s).
 */
static void frame_pace_end(void)
{
	Uint64 period, now, deadline, left;
	Uint32 ms;

	if(g_perf_freq == 0)
		g_perf_freq = SDL_GetPerformanceFrequency();
	period = g_perf_freq / HOST_HZ;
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

void main_loop(void)
{
	int running = 1;
	/*
	 * Engine speed as num/den vs display presents (video wakes).
	 * Default 1/5 ~= 12 Hz logic at 60 Hz present -- matches ~80ms Gear
	 * $0515 wall spacing when play looks right ( [/] still adjusts).
	 * Slow: 1/2..1/10. Fast: 2/1..7/1.
	 */
	int speed_num = 1;
	int speed_den = 3; //3 seems to be closest to retail
	int skip_left = 0;
	int video_phase = 0;
	/* LSHIFT hold: force g_godmode off; restore prior on release. */
	int godmode_shift_hold = 0;
	int godmode_saved = 0;
	SDL_Event ev;

	if(g_perf_freq == 0)
		g_perf_freq = SDL_GetPerformanceFrequency();
	s_music_last_counter = SDL_GetPerformanceCounter();

	while(running) {
		Uint64 now;
		unsigned elapsed_us;

		goz_video_reclaim_focus();

		while(SDL_PollEvent(&ev)) {
			if(ev.type == SDL_QUIT)
				running = 0;
			else if(ev.type == SDL_KEYUP) {
				if(ev.key.keysym.sym == SDLK_LSHIFT && godmode_shift_hold) {
					godmode_shift_hold = 0;
					g_godmode = godmode_saved;
				}
			} else if(ev.type == SDL_KEYDOWN && !ev.key.repeat) {
				if(ev.key.keysym.sym == SDLK_ESCAPE)
					running = 0;
				else if(ev.key.keysym.sym == SDLK_LSHIFT) {
					if(!godmode_shift_hold) {
						godmode_saved = g_godmode;
						godmode_shift_hold = 1;
						g_godmode = 0;
					}
				} else if(ev.key.keysym.sym == SDLK_SPACE) {
					g_host_paused = !g_host_paused;
					glog("goz: %s\n",
						g_host_paused ? "paused" : "resumed");
				} else if(ev.key.keysym.sym == SDLK_LEFTBRACKET) {
					/* Slower: 7/1 -> ... -> 1/1 -> 1/2 -> ... -> 1/10 */
					if(speed_num > 1)
						speed_num--;
					else if(speed_den < 10)
						speed_den++;
					skip_left = 0;
					glog("goz: speed %d/%d\n",
						speed_num, speed_den);
				} else if(ev.key.keysym.sym == SDLK_RIGHTBRACKET) {
					/* Faster: 1/10 -> ... -> 1/1 -> 2/1 -> ... -> 7/1 */
					if(speed_den > 1)
						speed_den--;
					else if(speed_num < 7)
						speed_num++;
					skip_left = 0;
					glog("goz: speed %d/%d\n",
						speed_num, speed_den);
				} else if(ev.key.keysym.sym == SDLK_g) {
					/* Same idea as Gear $2381 SEC->CLC, but in C. */
					if(godmode_shift_hold) {
						/* Hold keeps OFF; G flips what release restores. */
						godmode_saved = !godmode_saved;
					} else {
						g_godmode = !g_godmode;
						glog("goz: godmode %s (FUN_2349 %s)\n",
							g_godmode ? "ON" : "OFF",
							g_godmode ? "always miss" : "live");
					}
				} else if(ev.key.keysym.sym == SDLK_h) {
					g_damage_enable = !g_damage_enable;
					glog("goz: damage %s\n",
						g_damage_enable ? "ON" : "OFF");
				} else if(ev.key.keysym.sym == SDLK_o) {
					static const char *names[] = {
						"none", "ID only", "ID+rect"
					};
					int ov = goz_video_cycle_overlay();
					glog("goz: overlay=%d %s\n",
						ov, names[ov]);
				} else if(ev.key.keysym.sym == SDLK_u) {
					if(g_audio_volume > 0)
						g_audio_volume--;
					glog("goz: volume=%d/10%s\n",
						g_audio_volume,
						g_audio_mute ? " (muted)" : "");
				} else if(ev.key.keysym.sym == SDLK_i) {
					if(g_audio_volume < 10)
						g_audio_volume++;
					glog("goz: volume=%d/10%s\n",
						g_audio_volume,
						g_audio_mute ? " (muted)" : "");
				} else if(ev.key.keysym.sym == SDLK_m) {
					g_audio_mute = !g_audio_mute;
					glog("goz: mute %s (vol=%d/10)\n",
						g_audio_mute ? "ON" : "OFF",
						g_audio_volume);
				} else if(ev.key.keysym.sym == SDLK_KP_PLUS ||
					ev.key.keysym.sym == SDLK_EQUALS) {
					/* Dock level-select (Gear GOZ level select). */
					if(goz_dock_stage_step(1) < 0)
						glog("goz: stage step needs dock ($62)\n");
				} else if(ev.key.keysym.sym == SDLK_KP_MINUS ||
					ev.key.keysym.sym == SDLK_MINUS) {
					if(goz_dock_stage_step(-1) < 0)
						glog("goz: stage step needs dock ($62)\n");
				} else if(ev.key.keysym.sym == SDLK_r) {
					/*
					 * Ctrl+R: always cold boot -> menu.
					 * R: reload dump if set, else cold boot (same as before).
					 */
					if((ev.key.keysym.mod & KMOD_CTRL) != 0) {
						goz_pcm_stop();
						g_host_paused = 0;
						if(!goz_cold_boot())
							glog("goz: Ctrl+R cold boot failed\n");
						else {
							goz_aud_load_channels_from_ram();
							glog("goz: Ctrl+R cold boot\n");
						}
					} else if(g_boot_dump == NULL ||
						g_boot_dump[0] == 0) {
						if(!goz_cold_boot())
							glog("goz: R cold boot failed\n");
						else
							glog("goz: R cold boot\n");
					} else if(!goz_load_dump(g_boot_dump)) {
						glog("goz: R reload failed: %s\n",
							g_boot_dump);
					} else {
						goz_host_clear_dock_fsms();
						goz_dock_reapply_stage_override();
						goz_aud_load_channels_from_ram();
						glog("goz: reloaded %s\n",
							g_boot_dump);
					}
				} else if(!ev.key.repeat &&
					ev.key.keysym.sym >= SDLK_1 &&
					ev.key.keysym.sym <= SDLK_4) {
					/* 1..4 load slot; Ctrl+1..4 save slot. */
					int slot = (int)(ev.key.keysym.sym - SDLK_1) + 1;
					if((ev.key.keysym.mod & KMOD_CTRL) != 0)
						(void)save_game_state(slot);
					else
						(void)load_game_state(slot);
				} else if(!ev.key.repeat &&
					ev.key.keysym.sym == SDLK_f) {
					(void)goz_video_toggle_fullscreen();
				}
			}
			else if(ev.type == SDL_WINDOWEVENT) {
				if(ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED ||
					ev.window.event == SDL_WINDOWEVENT_ENTER ||
					ev.window.event == SDL_WINDOWEVENT_RESTORED) {
					goz_video_reclaim_focus();
				}
			}
		}

		if(goz_video_async_escape())
			running = 0;

		if(!running)
			break;

		frame_pace_begin();

		/* Wall time since last music step (catch-up after Present/vsync). */
		now = SDL_GetPerformanceCounter();
		if(s_music_last_counter == 0 || now <= s_music_last_counter)
			elapsed_us = 1000000u / (unsigned)HOST_HZ;
		else
			elapsed_us = (unsigned)(((now - s_music_last_counter) *
				1000000ull) / g_perf_freq);
		s_music_last_counter = now;

		/*
		 * Host wake @ HOST_HZ: music IRQ spaced in wall time.
		 * Every VIDEO_DIV wakes (~TARGET_HZ): logic + Present.
		 * Pause freezes logic+music; keep last sprites on screen.
		 */
		if(!g_host_paused)
			goz_music_host_step(elapsed_us);

		video_phase++;
		if(video_phase >= VIDEO_DIV) {
			video_phase = 0;

			if(!g_host_paused) {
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

			goz_video_present();
		}

		frame_pace_end();
	}
	save_window_positions();
	goz_sync_to_ram();
	int ini_save_state_exit();
	if(ini_save_state_exit()){
		goz_dump_last_bin();
	}

	goz_audio_shutdown();
	goz_video_shutdown();
	SDL_Quit();
}

int main(int argc, char *argv[])
{
	const char *get_rom_path();
	int ini_load_save_state();
	const char *get_save_state_file();

	const char *save_state = 0;
	const char *rom = 0;
	int cold=0;

	rom=get_rom_path();
	if((0==rom) || (0==rom[0]) || (!goz_load_rom(rom))){
		rom = "gates.lnx";
		if(!goz_load_rom(rom)){
			return 1;
		}
	}
	if(ini_load_save_state()){
		save_state=get_save_state_file();
		if(save_state && save_state[0]){
			if(goz_load_dump(save_state))
				g_boot_dump=save_state;
		}
	}
	if(!g_boot_dump){
		cold=1;
		if(!goz_cold_boot())
			return 1;
	}

	if(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
		glog("SDL_Init: %s\n", SDL_GetError());
		return 1;
	}
	if(goz_video_init() != 0) {
		SDL_Quit();
		return 1;
	}
	(void)goz_audio_init();

	glog(
		"GOZ PC. Arrows move, Z/X=A/B, A/S=OPT1/2\n"
		"Space=pause, Esc quit, [/]=speed, G=godmode, H=damage\n"
		"O=overlay none/ID/ID+rect, U/I=vol-,+ M=mute, F=fullscreen\n"
		"Numpad +/- (or =/-) = dock stage\n"
		"1-4 = load goz_saveN.bin; Ctrl+1-4 = save slot\n"
		"R = reload %s (or cold boot); Ctrl+R = always cold boot\n",
		g_boot_dump ? g_boot_dump : "cold boot");
	glog(
		"goz: boot=%s; godmode %s; damage %s; overlay=%d; vol=%d/10\n",
		cold ? "cold (seeds + menu)" : "dump",
		g_godmode ? "ON" : "OFF",
		g_damage_enable ? "ON" : "OFF",
		goz_video_get_overlay(),
		g_audio_volume);
	if(cold)
		glog("goz: cold boot -- cart @$0B67 -> RAM @$0400, then menu\n");
	main_loop();
	return 0;
}
