/*
 * audio.c - Mikey soft synth + SDL output + digi PCM oneshot.
 *
 * Guest music VM / goz_audio_tick are in goz_sound.c. Host wall-clock music
 * pacing (goz_music_host_step) stays in goz_pc.c and calls
 * goz_audio_frame_sync after each goz_music_tick.
 * AUD regs: goz_aud.h. No audio.h -- other protos are externs in callers.
 */
#include <SDL.h>
#include <stdio.h>
#include <string.h>

#include "goz_types.h"
#include "goz_aud.h"

int glog(const char *fmt, ...);

/* From goz.c */
extern byte g_ram[0x10000];

/* From goz_pc.c -- Space pause silences callback / skips frame_sync. */
extern int g_host_paused;

/* Public (also declared where needed in goz_pc.c / goz.c). */
int goz_audio_init(void);
void goz_audio_shutdown(void);
void goz_audio_frame_sync(void);
void goz_pcm_play(const signed char *src, int nsamp, int rate_hz, int gain);
void goz_pcm_stop(void);
int goz_pcm_playing(void);
int goz_pcm_pos(void);

/* Host output gain: 0..10 = 0%..100%. Mute silences without stopping synth. */
int g_audio_volume = 3;
int g_audio_mute = 0;

#pragma warning(disable:4996)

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
		return 1000000u / 240u;
	return (unsigned)(bak + 1u) * us;
}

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

/* OURS */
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
	while(ticks > 0) {
		if(c->counter > 0) {
			unsigned d = ticks < c->counter ? ticks : c->counter;

			c->counter = (byte)(c->counter - d);
			ticks -= d;
			continue;
		}
		ticks--;
		mikey_borrow(c);
	}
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
 * The channels clock with or without an output device: their LFSRs are
 * guest-visible ($FD23/$FD2B..), so game state must not depend on one.
 * With no device they clock in one step per channel, which leaves the
 * same state: mikey_clock_ch only accumulates cycles.
 */
static void goz_audio_render_samples(unsigned nsamp)
{
	unsigned i;
	unsigned cyc = GOZ_AUDIO_CYCLES_PER_SAMPLE;

	if(nsamp == 0)
		return;
	if(g_audio_mu)
		SDL_LockMutex(g_audio_mu);
	if(!s_mikey_guest_init || !g_audio_dev) {
		for(i = 0; s_mikey_guest_init && i < 4; i++)
			mikey_clock_ch(&s_mikey_ch[i], nsamp * cyc);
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
		//glog("audio: ring underrun x%u (overrun x%u)\n",
		//	s_pcm_underruns, s_pcm_overruns);
	}
}

/*
 * OURS. After soft music IRQ: render one timer6 period of PCM (per-sample
 * Mikey clocks) into the ring.
 */
void goz_audio_frame_sync(void)
{
	unsigned period_us;
	unsigned nsamp;

	if(g_host_paused)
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

int goz_audio_init(void)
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
		glog("goz: SDL audio: %s (silent)\n", SDL_GetError());
		return -1;
	}
	glog(
		"audio: %d Hz mono S16, LPF %d Hz, PCM ring %u, device ok\n",
		have.freq, (int)GOZ_AUDIO_LPF_HZ, (unsigned)GOZ_PCM_RING_SIZE);
	SDL_PauseAudioDevice(g_audio_dev, 0);
	return 0;
}

void goz_audio_shutdown(void)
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
