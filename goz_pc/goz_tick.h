/*
 * OURS. One logic tick with no wall clock (goz_tick.c): what the agent
 * pipe and goz_test both run, so a test exercises the agent's path.
 */
#ifndef GOZ_TICK_H
#define GOZ_TICK_H

#include "goz_types.h"

/*
 * The host wakes at HOST_HZ (~Mikey timer 6, the music IRQ) and runs
 * music every wake (goz_pc.c main_loop). A tick with no wall clock -
 * the agent's and goz_test's - is given GOZ_TICK_MUSIC_US of music,
 * three 60 Hz frames: the hard speed's tick.
 */
#define TARGET_HZ 60
#define HOST_HZ   240
#define VIDEO_DIV (HOST_HZ / TARGET_HZ)
#define GOZ_TICK_MUSIC_US (3u * VIDEO_DIV * (1000000u / HOST_HZ))

void goz_music_host_step(unsigned elapsed_us);
void goz_tick(u8 joy, u8 sw);
void goz_tick_sync_ram(void);
int goz_tick_load(const char *path);

#endif /* GOZ_TICK_H */
