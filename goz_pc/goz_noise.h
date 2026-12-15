/*
 * OURS. The guest bytes the port and Gearlynx keep differently on
 * purpose, so a byte compare of the two skips them: goz_test's golden
 * cases (goz_test/goz_test.c) and tools/goz_sync.py, which parses this
 * list. The frame buffers are not here; both mask every buffer that
 * VIDBAS/DISPADR named.
 *
 *   N(lo, hi, why)
 */
#ifndef GOZ_NOISE_H
#define GOZ_NOISE_H

#define GOZ_NOISE(N) \
	N(0x0100, 0x01ff, "stack") \
	N(0x00f6, 0x00fd, "zp scratch") \
	N(0x3900, 0x40af, "music and sound streams") \
	N(0xfc00, 0xffff, "hardware") \
	N(0x002a, 0x002c, "VBL idle auto-off timer ($40E8), not in the port") \
	N(0x0046, 0x0046, "frames per tick ($05E2), not in the port") \
	N(0x0368, 0x0371, "FUN_11a3 box scratch") \
	N(0x006c, 0x006c, "path VM stream index: the port leaves it ahead") \
	N(0x00a8, 0x00a8, "delta sign scratch: every reader ($1ABA, $1AFE-$1B33) writes it first")

#endif /* GOZ_NOISE_H */
