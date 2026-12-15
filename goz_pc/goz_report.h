/*
 * OURS. The GOZ agent verb's text, from a 64 KiB guest RAM image. One
 * file for both programs: the port links it, and so does Gearlynx's
 * Debug build (..\..\..\goz_pc\goz_report.c), so the emulator and the
 * port print the same fields in the same form and a diff of the two
 * shows only the game's differences. tools/README-agent.txt 4.1.
 */
#ifndef GOZ_REPORT_H
#define GOZ_REPORT_H

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*goz_report_fn)(void *ctx, const char *text);

/*
 * The head fields into head, and one line per live pool object to line.
 * type < 0 lists every type. Returns the number of objects listed.
 */
int goz_report(const unsigned char *ram, int type, char *head, int head_size,
	goz_report_fn line, void *ctx);

/* The 39 bytes of the object at addr, as one line of hex. */
void goz_report_obj(const unsigned char *ram, unsigned short addr, char *out, int out_size);

#ifdef __cplusplus
}
#endif

#endif
