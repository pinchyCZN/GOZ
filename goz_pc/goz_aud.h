/*
 * goz_aud.h - Mikey audio channel regs $FD20..$FD3F accessors.
 *
 * Soft code must not touch g_ram[$FDxx] for AUD directly. These helpers
 * are the only goz.c path. Today they write-through g_ram so mikey_pull
 * / dumps behave as before (sound unchanged). Later they can apply
 * Gear WriteAudio into host MikeyCh without changing call sites.
 *
 * Not for $FD18 timer, $FDA0 palette, or $FD8x I/O.
 */
#ifndef GOZ_AUD_H
#define GOZ_AUD_H

#define GOZ_AUD_BASE 0xfd20
#define GOZ_AUD_END  0xfd3f
#define GOZ_AUD_BYTES 0x20

/* byte / ushort: provided by includer (goz.c / goz_pc.c). */
byte goz_aud_read(ushort addr);
void goz_aud_write(ushort addr, byte val);
/* Write n bytes starting at addr (clamped to $FD20..$FD3F). */
void goz_aud_write_block(ushort addr, const byte *src, int n);
/*
 * After dump/savestate filled g_ram: re-seed host MikeyCh from
 * $FD20..$FD3F (goz_pc.c). Safe if audio not inited yet.
 */
void goz_aud_load_channels_from_ram(void);

#endif /* GOZ_AUD_H */
