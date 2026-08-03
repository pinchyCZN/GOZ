#include <Windows.h>
#include <SDL.h>
#include <SDL_syswm.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char byte;
typedef unsigned short ushort;
#include "goz_aud.h"
#pragma warning(disable:4996)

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
/* Digi wrote $FDA7/$FDB7 this object pass (brain eyes; not all fades). */
extern byte g_digi_eye_lit;
int goz_load_dump(const char *path);
int goz_load_rom(const char *path);
int goz_cold_boot(void);
void goz_sync_from_ram(void);
void goz_sync_to_ram(void);
void main_loop_frame(void);
void goz_host_frame(void);
void goz_audio_tick(void);
void goz_music_tick(void);
ushort goz_find_player(void);
extern int g_godmode;
extern int g_damage_enable;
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

static SDL_Window *g_window = NULL;
static SDL_Renderer *g_renderer = NULL;
static unsigned g_frame = 0;
static int g_vsync = 0;
static Uint64 g_perf_freq = 0;
static Uint64 g_frame_start = 0;

/* Forward: pull $FDxx into synth (defined with Mikey block). */
static void goz_audio_frame_sync(void);
static void apply_sdl_joystick(void);
static void draw_live_object_rects(void);
static void suzy_pen_rgb(byte pen, Uint8 *r, Uint8 *g, Uint8 *b);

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

/*
 * Mikey soft synth + SDL output
 *
 * Compared to GearLynx (mikey_inline.h / audio.cpp):
 *   KEEP: AdvanceLFSR taps/parity/integrate, borrow reload, ultrasonic
 *   mute ((bak+1)*period >= 32), 44.1k point sample, one-pole LPF.
 *   Soft AUD I/O: goz_aud_read/write -> Gear WriteAudio/ReadAudio on
 *   MikeyCh (L8/OTHER always RebuildLFSR; OTHER bit1 borrow; keep O
 *   on L8 STA). g_ram[$FD20..] mirror only; no poll pull.
 *   CLOCK: music IRQ owns Mikey -- after soft tick, render N samples
 *   (per-sample mikey_clock_ch) into a PCM ring. SDL callback only
 *   drains the ring (no Mikey clock). Still per-sample LFSR (no rumble);
 *   soft STA then immediately evolves for that IRQ's samples.
 *   SKIP: CPU-cycle bus coupling, channel link timers, stereo ATTEN
 *   (port is mono; portal logs show MPAN/MSTEREO=0 anyway).
 * Default LPF 3000 Hz (ear-tuned for this port). Override GOZ_AUDIO_LPF_HZ
 * (0=off). Do not drop to Gear Init 1000 -- muffles all music/SFX.
 */
#define GOZ_AUDIO_RATE 44100
#define GOZ_AUDIO_LYNX_HZ 16000000u
/*
 * Host PCM oneshot (brain laugh, etc.). Tweaked by ear vs Gear; 3000 Hz
 * matches the laugh. Override: /DGOZ_PCM_RATE_HZ=N
 */
#ifndef GOZ_PCM_RATE_HZ
#define GOZ_PCM_RATE_HZ 3000
#endif
#ifndef GOZ_PCM_GAIN
#define GOZ_PCM_GAIN 10
#endif
/* Gear GLYNX_AUDIO_CYCLES_PER_SAMPLE */
#define GOZ_AUDIO_CYCLES_PER_SAMPLE 363u
/* Power-of-two ring; ~186 ms at 44.1 kHz. */
#define GOZ_PCM_RING_SIZE 8192u
#define GOZ_PCM_RING_MASK (GOZ_PCM_RING_SIZE - 1u)

/* Oneshot voice: linear S8 mixed under Mikey in the render path. */
static const signed char *s_pcm_src = NULL;
static int s_pcm_len = 0;
static int s_pcm_pos = 0;
static int s_pcm_rate = GOZ_PCM_RATE_HZ;
static int s_pcm_gain = GOZ_PCM_GAIN;
static int s_pcm_phase = 0;
static signed char s_pcm_hold = 0;
static int s_pcm_playing = 0;

/* Pre-volume S16 PCM; music/render pushes, SDL drains. */
static Sint16 s_pcm_ring[GOZ_PCM_RING_SIZE];
static unsigned s_pcm_ring_r;
static unsigned s_pcm_ring_w;
static unsigned s_pcm_ring_count;
static Sint16 s_pcm_ring_last;
static unsigned s_pcm_underruns;
static unsigned s_pcm_overruns;
/* Fractional samples: accum += period_us * RATE; nsamp = accum / 1e6. */
static unsigned s_audio_samp_us_accum;
#ifndef GOZ_AUDIO_LPF_HZ
#define GOZ_AUDIO_LPF_HZ 3000
#endif
/* alpha_q15 = round((1-exp(-2*pi*fc/44100))*32768); Gear SetLowpassCutoff */
#if GOZ_AUDIO_LPF_HZ <= 0
#define GOZ_AUDIO_LPF_ALPHA_Q15 0
#elif GOZ_AUDIO_LPF_HZ <= 1000
#define GOZ_AUDIO_LPF_ALPHA_Q15 4356
#elif GOZ_AUDIO_LPF_HZ <= 2000
#define GOZ_AUDIO_LPF_ALPHA_Q15 8126
#else
#define GOZ_AUDIO_LPF_ALPHA_Q15 11390 /* ~3000 Hz */
#endif

static const unsigned s_mikey_period_cycles[8] = {
	16u, 32u, 64u, 128u, 256u, 512u, 1024u, 0u
};

typedef struct {
	signed char volume;
	byte feedback;
	signed char output;
	byte lfsr_low;
	byte backup;
	byte control;
	byte counter;
	byte other;
	unsigned short lfsr;
	unsigned short taps;
	unsigned period_cycles;
	unsigned cycles_acc;
	int mix;
} MikeyCh;

static MikeyCh s_mikey_ch[4];
static int s_mikey_guest_init;
/* Bumps on goz_aud_write; SDL callback skips channel writeback if gen
 * moved (soft STA must not be clobbered by pre-STA local clocks). */
static unsigned s_mikey_wr_gen;
static SDL_AudioDeviceID g_audio_dev = 0;
static SDL_mutex *g_audio_mu = NULL;
/* Host output gain: 0..10 = 0%..100% (default 50%). Mute silences output
 * without stopping the Mikey synth / voice tick. */
int g_audio_volume = 3;
int g_audio_mute = 0;
/* Space pause: freeze logic/music IRQ; callback outputs silence (not M). */
static int g_host_paused = 0;
/* Mono LPF state (Gear m_lpf_left/right; we are mono). */
static int s_audio_lpf_y = 0;

static int parity16(unsigned x)
{
	x ^= x >> 8;
	x ^= x >> 4;
	x ^= x >> 2;
	x ^= x >> 1;
	return (int)(x & 1u);
}

static void mikey_rebuild_taps(MikeyCh *c)
{
	unsigned short mask = (unsigned short)(c->feedback & 0x3f);
	mask |= (unsigned short)((c->feedback & 0xc0) << 4);
	mask |= (unsigned short)(c->control & 0x80);
	c->taps = mask;
}

static void mikey_rebuild_lfsr(MikeyCh *c)
{
	c->lfsr = (unsigned short)(c->lfsr_low |
		((unsigned)(c->other & 0xf0) << 4));
}

static void mikey_advance_lfsr(MikeyCh *c)
{
	int vol = (int)c->volume;
	unsigned short x = (unsigned short)(c->lfsr & c->taps);
	int data_in = parity16(x) ^ 1;
	int v;

	c->lfsr = (unsigned short)(((c->lfsr << 1) & 0x0ffe) | (unsigned)data_in);
	if(c->control & 0x20) {
		v = (int)c->output + (data_in ? vol : -vol);
		if(v > 127) v = 127;
		if(v < -128) v = -128;
		c->output = (signed char)v;
	} else {
		v = data_in ? vol : -vol;
		if(v > 127) v = 127;
		if(v < -128) v = -128;
		c->output = (signed char)v;
	}
	c->lfsr_low = (byte)(c->lfsr & 0xff);
	c->other = (byte)((c->other & 0x0f) | ((c->lfsr >> 4) & 0xf0));
}

static void mikey_borrow(MikeyCh *c)
{
	if(c->counter > 0) {
		c->counter--;
		return;
	}
	if((c->control & 0x10) != 0) /* reload */
		c->counter = c->backup;
	mikey_advance_lfsr(c);
}

static void mikey_clock_ch(MikeyCh *c, unsigned cycles)
{
	unsigned period = c->period_cycles;
	unsigned ticks;

	if((c->control & 0x08) == 0) {
		c->mix = 1; /* disabled timer: still emit DAC/PCM */
		return;
	}
	if(period == 0)
		return;
	c->cycles_acc += cycles;
	ticks = c->cycles_acc / period;
	c->cycles_acc -= ticks * period;
	while(ticks-- > 0)
		mikey_borrow(c);
	{
		unsigned wave = (unsigned)(c->backup + 1) * period;
		c->mix = (wave >= 32u);
	}
}

/*
 * mikey_write_audio - Gear Mikey::WriteAudio for one channel reg.
 * Caller holds g_audio_mu. Always RebuildLFSR on L8/OTHER STA.
 */
static void mikey_write_audio(int i, int reg, byte value)
{
	MikeyCh *c = &s_mikey_ch[i];
	ushort addr = (ushort)(GOZ_AUD_BASE + i * 8 + reg);

	g_ram[addr] = value;

	switch(reg) {
	case 0:
		c->volume = (signed char)value;
		break;
	case 1:
		c->feedback = value;
		mikey_rebuild_taps(c);
		break;
	case 2:
		c->output = (signed char)value;
		break;
	case 3:
		c->lfsr_low = value;
		mikey_rebuild_lfsr(c);
		break;
	case 4:
		c->backup = value;
		break;
	case 5: {
		byte old_ctl = c->control;
		int enable_rising =
			((old_ctl & 0x08) == 0) && ((value & 0x08) != 0);
		int prescaler_changed = ((old_ctl & 7) != (value & 7));

		c->control = value;
		c->period_cycles = s_mikey_period_cycles[value & 7];
		mikey_rebuild_taps(c);
		if((value & 0x40) != 0)
			c->other = (byte)(c->other & (byte)~0x08);
		if((value & 0x08) == 0)
			c->mix = 1;
		if(prescaler_changed || enable_rising) {
			if(enable_rising && c->period_cycles != 0)
				c->cycles_acc = (c->period_cycles / 2u) + 1u;
			else
				c->cycles_acc = 0;
		}
		break;
	}
	case 6:
		c->counter = value;
		if(c->period_cycles != 0)
			c->cycles_acc = (c->period_cycles / 2u) + 1u;
		else
			c->cycles_acc = 0;
		break;
	case 7:
		/* Gear: bit1 rising on written value -> borrow; then &0xF8. */
		if(((c->other & 0x02) == 0) && ((value & 0x02) != 0))
			mikey_borrow(c);
		c->other = (byte)(value & 0xf8);
		mikey_rebuild_lfsr(c);
		break;
	default:
		break;
	}
	s_mikey_wr_gen++;
}

/* Seed all four channels from g_ram $FD20.. (dump / cold). Holds mutex. */
static void mikey_seed_all_from_ram(void)
{
	int i;

	for(i = 0; i < 4; i++) {
		ushort base = (ushort)(GOZ_AUD_BASE + i * 8);
		MikeyCh *c = &s_mikey_ch[i];
		byte ctl = g_ram[(ushort)(base + 5)];

		c->volume = (signed char)g_ram[base];
		c->feedback = g_ram[(ushort)(base + 1)];
		c->output = (signed char)g_ram[(ushort)(base + 2)];
		c->lfsr_low = g_ram[(ushort)(base + 3)];
		c->backup = g_ram[(ushort)(base + 4)];
		c->control = ctl;
		c->counter = g_ram[(ushort)(base + 6)];
		c->other = (byte)(g_ram[(ushort)(base + 7)] & 0xf8);
		c->period_cycles = s_mikey_period_cycles[ctl & 7];
		c->cycles_acc = 0;
		c->mix = 1;
		mikey_rebuild_taps(c);
		mikey_rebuild_lfsr(c);
	}
	s_mikey_guest_init = 1;
}

byte goz_aud_read(ushort addr)
{
	int i, reg;
	MikeyCh *c;
	byte v;

	if(addr < GOZ_AUD_BASE || addr > GOZ_AUD_END)
		return 0xff;
	i = (int)((addr - GOZ_AUD_BASE) >> 3);
	reg = (int)(addr & 7);
	if(g_audio_mu)
		SDL_LockMutex(g_audio_mu);
	if(!s_mikey_guest_init)
		mikey_seed_all_from_ram();
	c = &s_mikey_ch[i];
	switch(reg) {
	case 0: v = (byte)c->volume; break;
	case 1: v = c->feedback; break;
	case 2: v = (byte)c->output; break;
	case 3: v = c->lfsr_low; break;
	case 4: v = c->backup; break;
	case 5: v = c->control; break;
	case 6: v = c->counter; break;
	default: v = c->other; break;
	}
	if(g_audio_mu)
		SDL_UnlockMutex(g_audio_mu);
	return v;
}

void goz_aud_write(ushort addr, byte val)
{
	int i, reg;

	if(addr < GOZ_AUD_BASE || addr > GOZ_AUD_END)
		return;
	i = (int)((addr - GOZ_AUD_BASE) >> 3);
	reg = (int)(addr & 7);
	if(g_audio_mu)
		SDL_LockMutex(g_audio_mu);
	if(!s_mikey_guest_init)
		mikey_seed_all_from_ram();
	mikey_write_audio(i, reg, val);
	if(g_audio_mu)
		SDL_UnlockMutex(g_audio_mu);
}

void goz_aud_write_block(ushort addr, const byte *src, int n)
{
	int i;

	if(!src || n <= 0)
		return;
	for(i = 0; i < n; i++)
		goz_aud_write((ushort)(addr + i), src[i]);
}

/* Caller holds g_audio_mu. Drop oldest on full (bound latency). */
static void pcm_ring_push(Sint16 s)
{
	if(s_pcm_ring_count >= GOZ_PCM_RING_SIZE) {
		s_pcm_ring_r = (s_pcm_ring_r + 1u) & GOZ_PCM_RING_MASK;
		s_pcm_ring_count--;
		s_pcm_overruns++;
	}
	s_pcm_ring[s_pcm_ring_w] = s;
	s_pcm_ring_w = (s_pcm_ring_w + 1u) & GOZ_PCM_RING_MASK;
	s_pcm_ring_count++;
	s_pcm_ring_last = s;
}

/* Caller holds g_audio_mu. Returns 0 on underrun. */
static int pcm_ring_pop(Sint16 *out)
{
	if(s_pcm_ring_count == 0u)
		return 0;
	*out = s_pcm_ring[s_pcm_ring_r];
	s_pcm_ring_r = (s_pcm_ring_r + 1u) & GOZ_PCM_RING_MASK;
	s_pcm_ring_count--;
	return 1;
}

static void pcm_ring_clear(void)
{
	s_pcm_ring_r = 0;
	s_pcm_ring_w = 0;
	s_pcm_ring_count = 0;
	s_pcm_ring_last = 0;
	s_audio_samp_us_accum = 0;
}

/*
 * Render nsamp of Mikey (+ oneshot PCM) into the ring.
 * Per-sample clock -- not a held OUTPUT. Caller may hold mutex; we lock.
 */
static void goz_audio_render_samples(unsigned nsamp)
{
	unsigned i;
	unsigned cyc = GOZ_AUDIO_CYCLES_PER_SAMPLE;

	if(!g_audio_dev || nsamp == 0)
		return;
	if(g_audio_mu)
		SDL_LockMutex(g_audio_mu);
	if(!s_mikey_guest_init) {
		if(g_audio_mu)
			SDL_UnlockMutex(g_audio_mu);
		return;
	}
	for(i = 0; i < nsamp; i++) {
		int ch;
		int mix = 0;

		for(ch = 0; ch < 4; ch++) {
			mikey_clock_ch(&s_mikey_ch[ch], cyc);
			if(s_mikey_ch[ch].mix)
				mix += (int)s_mikey_ch[ch].output;
		}
#if GOZ_AUDIO_LPF_ALPHA_Q15 > 0
		s_audio_lpf_y += (GOZ_AUDIO_LPF_ALPHA_Q15 * (mix - s_audio_lpf_y)) >> 15;
		mix = s_audio_lpf_y;
#endif
		if(s_pcm_playing && s_pcm_src && s_pcm_pos < s_pcm_len) {
			s_pcm_phase += s_pcm_rate;
			while(s_pcm_phase >= (int)GOZ_AUDIO_RATE) {
				s_pcm_phase -= (int)GOZ_AUDIO_RATE;
				if(s_pcm_pos < s_pcm_len)
					s_pcm_hold = s_pcm_src[s_pcm_pos++];
				if(s_pcm_pos >= s_pcm_len) {
					s_pcm_playing = 0;
					break;
				}
			}
			mix += (int)s_pcm_hold * s_pcm_gain;
		}
		mix *= 40;
		if(mix > 32767) mix = 32767;
		if(mix < -32768) mix = -32768;
		pcm_ring_push((Sint16)mix);
	}
	if(g_audio_mu)
		SDL_UnlockMutex(g_audio_mu);
}

/* SDL: drain ring only. Volume/mute applied here (instant mute). */
static void SDLCALL goz_audio_callback(void *userdata, Uint8 *stream, int len)
{
	Sint16 *out = (Sint16 *)stream;
	int n = len / (int)sizeof(Sint16);
	int i;
	int vol;
	unsigned und0;

	(void)userdata;
	vol = (g_audio_mute || g_host_paused) ? 0 : g_audio_volume;
	if(vol < 0)
		vol = 0;
	if(vol > 10)
		vol = 10;

	if(g_audio_mu)
		SDL_LockMutex(g_audio_mu);
	und0 = s_pcm_underruns;
	for(i = 0; i < n; i++) {
		Sint16 s;
		int mix;

		if(!pcm_ring_pop(&s)) {
			s = 0;
			s_pcm_underruns++;
		}
		mix = ((int)s * vol) / 10;
		if(mix > 32767) mix = 32767;
		if(mix < -32768) mix = -32768;
		out[i] = (Sint16)mix;
	}
	if(g_audio_mu)
		SDL_UnlockMutex(g_audio_mu);
	if(s_pcm_underruns != und0 && (s_pcm_underruns % 64u) == 1u) {
		//fprintf(stderr, "audio: ring underrun x%u (overrun x%u)\n",
		//	s_pcm_underruns, s_pcm_overruns);
	}
}

/*
 * After soft music IRQ: render one timer6 period of PCM (per-sample
 * Mikey clocks) into the ring.
 */
static void goz_audio_frame_sync(void)
{
	unsigned period_us;
	unsigned nsamp;

	if(!g_audio_dev || g_host_paused)
		return;
	period_us = goz_mikey_timer6_period_us();
	s_audio_samp_us_accum += period_us * (unsigned)GOZ_AUDIO_RATE;
	nsamp = s_audio_samp_us_accum / 1000000u;
	s_audio_samp_us_accum -= nsamp * 1000000u;
	if(nsamp == 0)
		return;
	/* Cap 250 ms -- hitch / debugger. */
	if(nsamp > (unsigned)GOZ_AUDIO_RATE / 4u)
		nsamp = (unsigned)GOZ_AUDIO_RATE / 4u;
	goz_audio_render_samples(nsamp);
}

/*
 * goz_pcm_play - fire-and-forget signed-8 PCM oneshot under Mikey.
 * rate_hz <= 0 uses GOZ_PCM_RATE_HZ; gain <= 0 uses GOZ_PCM_GAIN.
 * src must stay valid until playback ends (or goz_pcm_stop).
 */
void goz_pcm_play(const signed char *src, int nsamp, int rate_hz, int gain)
{
	if(!src || nsamp <= 0)
		return;
	if(g_audio_mu)
		SDL_LockMutex(g_audio_mu);
	s_pcm_src = src;
	s_pcm_len = nsamp;
	s_pcm_pos = 0;
	s_pcm_phase = 0;
	s_pcm_hold = 0;
	s_pcm_rate = (rate_hz > 0) ? rate_hz : GOZ_PCM_RATE_HZ;
	s_pcm_gain = (gain > 0) ? gain : GOZ_PCM_GAIN;
	s_pcm_playing = 1;
	if(g_audio_mu)
		SDL_UnlockMutex(g_audio_mu);
}

void goz_pcm_stop(void)
{
	if(g_audio_mu)
		SDL_LockMutex(g_audio_mu);
	s_pcm_playing = 0;
	s_pcm_src = NULL;
	s_pcm_len = 0;
	s_pcm_pos = 0;
	s_pcm_phase = 0;
	s_pcm_hold = 0;
	if(g_audio_mu)
		SDL_UnlockMutex(g_audio_mu);
}

int goz_pcm_playing(void)
{
	return s_pcm_playing && s_pcm_pos < s_pcm_len;
}

int goz_pcm_pos(void)
{
	return s_pcm_pos;
}

/* After dump reload: re-seed synth from $FD (do not keep old LFSR). */
static void goz_audio_reset_from_ram(void)
{
	if(g_audio_mu)
		SDL_LockMutex(g_audio_mu);
	memset(s_mikey_ch, 0, sizeof(s_mikey_ch));
	s_audio_lpf_y = 0;
	pcm_ring_clear();
	mikey_seed_all_from_ram();
	if(g_audio_mu)
		SDL_UnlockMutex(g_audio_mu);
}

/* Public: goz_load_dump / R-reload seed MikeyCh from g_ram $FD20.. */
void goz_aud_load_channels_from_ram(void)
{
	goz_audio_reset_from_ram();
}

static int goz_audio_init(void)
{
	SDL_AudioSpec want, have;

	memset(s_mikey_ch, 0, sizeof(s_mikey_ch));
	s_mikey_guest_init = 0;
	s_audio_lpf_y = 0;
	pcm_ring_clear();
	s_pcm_underruns = 0;
	s_pcm_overruns = 0;
	g_audio_mu = SDL_CreateMutex();
	SDL_zero(want);
	want.freq = GOZ_AUDIO_RATE;
	want.format = AUDIO_S16SYS;
	want.channels = 1;
	want.samples = 512;
	want.callback = goz_audio_callback;
	g_audio_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
	if(!g_audio_dev) {
		fprintf(stderr, "goz: SDL audio: %s (silent)\n", SDL_GetError());
		return -1;
	}
	fprintf(stderr,
		"audio: %d Hz mono S16, LPF %d Hz, PCM ring %u, device ok\n",
		have.freq, (int)GOZ_AUDIO_LPF_HZ, (unsigned)GOZ_PCM_RING_SIZE);
	SDL_PauseAudioDevice(g_audio_dev, 0);
	return 0;
}

static void goz_audio_shutdown(void)
{
	if(g_audio_dev) {
		SDL_CloseAudioDevice(g_audio_dev);
		g_audio_dev = 0;
	}
	if(g_audio_mu) {
		SDL_DestroyMutex(g_audio_mu);
		g_audio_mu = NULL;
	}
}
/*
 * Debug overlay (O cycles), Lynx logical pixels on top of soft-Suzy:
 *   0 none -- sprites only
 *   1 ID   -- hex type above partly-visible sprites
 *   2 box  -- ID + outline rect (SPRHSIZ/SPRVSIZ)
 */
static int g_draw_overlay = 0;

#define GOZ_LAST_BIN_PATH  "b:\\goz_last.bin"

/* Full 64K RAM image for post-mortem (call after goz_sync_to_ram). */
static void goz_dump_last_bin(void)
{
	FILE *f;
	int addr;
	f = fopen(GOZ_LAST_BIN_PATH, "wb");
	if(!f) {
		fprintf(stderr, "goz: cannot write %s\n", GOZ_LAST_BIN_PATH);
		return;
	}
	for(addr = 0xFD20; addr <= 0xFD3F; addr++)
		g_ram[addr] = goz_aud_read((ushort)addr);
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
	if(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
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
	fprintf(stderr, "video: %d Hz present, host %d Hz (audio), vsync=%s\n",
		TARGET_HZ, HOST_HZ, g_vsync ? "on" : "off");
	(void)goz_audio_init();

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

		reclaim_keyboard_focus();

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
					fprintf(stderr, "goz: %s\n",
						g_host_paused ? "paused" : "resumed");
				} else if(ev.key.keysym.sym == SDLK_LEFTBRACKET) {
					/* Slower: 7/1 -> ... -> 1/1 -> 1/2 -> ... -> 1/10 */
					if(speed_num > 1)
						speed_num--;
					else if(speed_den < 10)
						speed_den++;
					skip_left = 0;
					fprintf(stderr, "goz: speed %d/%d\n",
						speed_num, speed_den);
				} else if(ev.key.keysym.sym == SDLK_RIGHTBRACKET) {
					/* Faster: 1/10 -> ... -> 1/1 -> 2/1 -> ... -> 7/1 */
					if(speed_den > 1)
						speed_den--;
					else if(speed_num < 7)
						speed_num++;
					skip_left = 0;
					fprintf(stderr, "goz: speed %d/%d\n",
						speed_num, speed_den);
				} else if(ev.key.keysym.sym == SDLK_g) {
					/* Same idea as Gear $2381 SEC->CLC, but in C. */
					if(godmode_shift_hold) {
						/* Hold keeps OFF; G flips what release restores. */
						godmode_saved = !godmode_saved;
					} else {
						g_godmode = !g_godmode;
						fprintf(stderr, "goz: godmode %s (FUN_2349 %s)\n",
							g_godmode ? "ON" : "OFF",
							g_godmode ? "always miss" : "live");
					}
				} else if(ev.key.keysym.sym == SDLK_h) {
					g_damage_enable = !g_damage_enable;
					fprintf(stderr, "goz: damage %s\n",
						g_damage_enable ? "ON" : "OFF");
				} else if(ev.key.keysym.sym == SDLK_o) {
					static const char *names[] = {
						"none", "ID only", "ID+rect"
					};
					g_draw_overlay = (g_draw_overlay + 1) % 3;
					fprintf(stderr, "goz: overlay=%d %s\n",
						g_draw_overlay, names[g_draw_overlay]);
				} else if(ev.key.keysym.sym == SDLK_u) {
					if(g_audio_volume > 0)
						g_audio_volume--;
					fprintf(stderr, "goz: volume=%d/10%s\n",
						g_audio_volume,
						g_audio_mute ? " (muted)" : "");
				} else if(ev.key.keysym.sym == SDLK_i) {
					if(g_audio_volume < 10)
						g_audio_volume++;
					fprintf(stderr, "goz: volume=%d/10%s\n",
						g_audio_volume,
						g_audio_mute ? " (muted)" : "");
				} else if(ev.key.keysym.sym == SDLK_m) {
					g_audio_mute = !g_audio_mute;
					fprintf(stderr, "goz: mute %s (vol=%d/10)\n",
						g_audio_mute ? "ON" : "OFF",
						g_audio_volume);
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
					/*
					 * Ctrl+R: always cold boot -> menu.
					 * R: reload dump if set, else cold boot (same as before).
					 */
					if((ev.key.keysym.mod & KMOD_CTRL) != 0) {
						goz_pcm_stop();
						g_host_paused = 0;
						if(goz_cold_boot() != 0)
							fprintf(stderr,
								"goz: Ctrl+R cold boot failed\n");
						else {
							goz_audio_reset_from_ram();
							fprintf(stderr, "goz: Ctrl+R cold boot\n");
						}
					} else if(g_boot_dump == NULL ||
						g_boot_dump[0] == 0) {
						if(goz_cold_boot() != 0)
							fprintf(stderr, "goz: R cold boot failed\n");
						else
							fprintf(stderr, "goz: R cold boot\n");
					} else if(goz_load_dump(g_boot_dump) != 0) {
						fprintf(stderr, "goz: R reload failed: %s\n",
							g_boot_dump);
					} else {
						goz_host_clear_dock_fsms();
						goz_dock_reapply_stage_override();
						goz_audio_reset_from_ram();
						fprintf(stderr, "goz: reloaded %s\n",
							g_boot_dump);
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
		}

		frame_pace_end();
	}

	goz_sync_to_ram();
	goz_dump_last_bin();

	goz_audio_shutdown();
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
	 *   goz_pc.exe dump_base.bin
	 *   goz_pc.exe -                    (force cold)
	 *   goz_pc.exe cold gates.lnx
	 */
	const char *dump = NULL;
	const char *rom = "gates.lnx";
	int cold = 1;

	/* Keep dump paths handy for RE -- uncomment to default-load one:
	 * dump = dump_base.bin"; cold = 0;
	 * dump = dump_level06.bin"; cold = 0;
	 * dump = dump_menu.bin"; cold = 0;
	 */
	//dump = "n:\\DEV\\GOZ\\dump_dock.bin"; cold = 0;
	dump="b:\\gears_dock.bin"; cold=0;
	//dump = "b:\\gears_last_boss.bin"; cold=0;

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
		"GOZ PC. Arrows move, Z/X=A/B, A/S=OPT1/2\n"
		"Space=pause, Esc quit, [/]=speed, G=godmode, H=damage\n"
		"O=overlay none/ID/ID+rect, U/I=vol-,+ M=mute\n"
		"Numpad +/- (or =/-) = dock stage\n"
		"R = reload %s (or cold boot); Ctrl+R = always cold boot\n",
		g_boot_dump ? g_boot_dump : "cold boot");
	fprintf(stderr,
		"goz: boot=%s; godmode %s; damage %s; overlay=%d; vol=%d/10\n",
		cold ? "cold (seeds + menu)" : "dump",
		g_godmode ? "ON" : "OFF",
		g_damage_enable ? "ON" : "OFF",
		g_draw_overlay,
		g_audio_volume);
	if(cold)
		fprintf(stderr,
			"goz: cold boot -- cart @$0B67 -> RAM @$0400, then menu\n");
	main_loop();
	return 0;
}
