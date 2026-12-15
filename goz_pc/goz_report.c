/*
 * OURS. See goz_report.h. Field meanings are docs/data.txt and the
 * Actor layout in goz_actor.h; this file only prints them.
 *
 * The pool is walked by SLOT, not by list order, so both programs list
 * the same objects in the same order whatever their link order. A slot
 * is free when its +4 (next_hi) is $FF - the test update_objects and
 * goz_find_player use.
 */
#include <stdio.h>
#include <string.h>

#include "goz_report.h"

#define POOL_BASE 0x4450
#define OBJ_SIZE  0x27
#define POOL_END  0x62C8

/* OURS */
static unsigned word(const unsigned char *ram, unsigned a)
{
	return ram[a & 0xffff] | (ram[(a + 1) & 0xffff] << 8);
}

/* OURS */
int goz_report(const unsigned char *ram, int type, char *head, int head_size,
	goz_report_fn line, void *ctx)
{
	char     text[160];
	unsigned b;
	int      slot = 0, n = 0, live = 0;

	for(b = POOL_BASE; b + OBJ_SIZE <= POOL_END; b += OBJ_SIZE, slot++) {
		const unsigned char *o = ram + b;
		if(o[4] == 0xff)
			continue;
		live++;
		if(type >= 0 && o[2] != (unsigned char)type)
			continue;
		_snprintf(text, sizeof text,
			"slot=%03d $%04x t=$%02x x=$%04x y=$%04x mode=$%04x st=$%02x "
			"f=$%02x%02x size=$%04x/$%04x next=$%04x",
			slot, b, o[2], word(ram, b + 7), word(ram, b + 9), word(ram, b + 5),
			o[0x1f], o[0], o[1], word(ram, b + 0x0b), word(ram, b + 0x0d),
			word(ram, b + 3));
		text[sizeof text - 1] = 0;
		line(ctx, text);
		n++;
	}
	_snprintf(head, head_size,
		"stage=$%02x lives=$%02x score=%02x%02x%02x%02x dmg=$%02x shield=$%02x "
		"dock=$%02x delay=$%02x free=$%02x tick8=$%02x objs=%d",
		ram[0x2f], ram[0x82], ram[0x35], ram[0x34], ram[0x33], ram[0x32],
		ram[0x67], ram[0xae], ram[0x62], ram[0x10], ram[0x36], ram[0x08], live);
	head[head_size - 1] = 0;
	return n;
}

/* OURS */
void goz_report_obj(const unsigned char *ram, unsigned short addr, char *out, int out_size)
{
	int i, at = 0;

	out[0] = 0;
	for(i = 0; i < OBJ_SIZE && at + 3 < out_size; i++)
		at += _snprintf(out + at, out_size - at, "%02x", ram[(unsigned short)(addr + i)]);
}
