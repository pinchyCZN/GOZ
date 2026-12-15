/*
 * OURS. Guest RAM variables by name: each DAT_xxxx IS g_ram[$xxxx], typed
 * as goz.c uses it (char = signed, ushort/short = the little-endian word
 * at $xxxx/$xxxx+1), so the port has one copy of guest memory, as the
 * guest does. A new DAT_xxxx in guest RAM goes here, not in a .c file.
 * Hardware registers ($FC00+) stay separate C variables.
 *
 * Game state that g_game owns (goz_map.h) has no DAT_ name: its bytes
 * in g_ram are only a copy, written by game_pack.
 */
#ifndef GOZ_RAM_H
#define GOZ_RAM_H

extern unsigned char g_ram[0x10000];

/* Zero page */

#endif
