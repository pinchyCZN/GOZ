/*
 * OURS. The tick the agent pipe and goz_test run, and the music pacing
 * goz_pc.c's wall-clock loop shares with it.
 */
#include "goz_types.h"
#include "goz_aud.h"
#include "goz_tick.h"

extern byte g_ram[0x10000];
extern byte DAT_fcb0;
extern byte DAT_fcb1;
void goz_sync_from_ram(void);
void goz_sync_to_ram(void);
void goz_host_frame(void);
void goz_music_tick(void);
void goz_audio_frame_sync(void);
void goz_pcm_stop(void);
int goz_load_dump(const char *path);
int goz_cold_boot(void);
void goz_host_clear_dock_fsms(void);

/*
 * Music IRQ @$3B36 follows Mikey timer 6 ($FD18/$FD19).
 * 0 = ticks from FD18/FD19 vs wall time (recommended).
 * N>0 = force N music IRQs per host wake (debug override).
 */
#ifndef GOZ_MUSIC_TICKS_PER_WAKE
#define GOZ_MUSIC_TICKS_PER_WAKE 0
#endif

static unsigned s_music_us_accum;

/* OURS. Mikey timer 6 period in microseconds; fallback ~240 Hz (4167us). */
static unsigned mikey_timer6_period_us(void)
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
 * OURS. Space guest music IRQs in wall time (not burst at present).
 * elapsed_us = time since last call; catch-up capped after Present stalls.
 * Soft STA via goz_aud_write; then frame_sync renders that IRQ's PCM.
 */
void goz_music_host_step(unsigned elapsed_us)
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
		unsigned period_us = mikey_timer6_period_us();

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

/* OURS. main_loop's per-tick body with joy/sw for the keyboard, then a tick of music. */
void goz_tick(u8 joy, u8 sw)
{
	goz_sync_from_ram();
	DAT_fcb0 = joy;
	g_ram[0xfcb0] = joy;
	DAT_fcb1 = sw;
	g_ram[0xfcb1] = sw;
	goz_host_frame();
	goz_sync_to_ram();
	goz_music_host_step(GOZ_TICK_MUSIC_US);
}

/* OURS. g_ram as a dump holds it: globals synced, live Mikey AUD regs. */
void goz_tick_sync_ram(void)
{
	int addr;

	goz_sync_to_ram();
	for(addr = 0xFD20; addr <= 0xFD3F; addr++)
		g_ram[addr] = goz_aud_read((ushort)addr);
}

/* OURS. Load a dump the way the agent's LOADRAM does, or cold boot when path is NULL. */
int goz_tick_load(const char *path)
{
	goz_pcm_stop();
	s_music_us_accum = 0;
	if(path ? !goz_load_dump(path) : !goz_cold_boot())
		return 0;
	if(path)
		goz_host_clear_dock_fsms();
	goz_aud_load_channels_from_ram();
	return 1;
}
