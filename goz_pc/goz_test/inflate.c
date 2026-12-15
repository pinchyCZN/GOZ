/*
 * OURS. Raw deflate (RFC 1951) decoding into a fixed buffer, for the
 * golden traces' per-tick RAM (tools/goz_golden.py). The canonical
 * Huffman decode of zlib's puff.c: slow and small, which is enough for
 * 64 KiB a tick.
 */
#include <string.h>

#include "../goz_types.h"

#define MAXBITS 15

typedef struct Inflate {
	const u8 *src, *end;
	u8 *out;
	u32 olen, ocap;
	u32 bits;
	int nbits;
	int err;
} Inflate;

typedef struct Huff {
	u16 count[MAXBITS + 1];
	u16 symbol[288];
} Huff;

static const u16 k_len_base[29] = {
	3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
	35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const u8 k_len_extra[29] = {
	0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
	3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const u16 k_dist_base[30] = {
	1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
	257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const u8 k_dist_extra[30] = {
	0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
	7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

/* OURS */
static int get_bits(Inflate *s, int n)
{
	u32 v;

	while(s->nbits < n) {
		if(s->src >= s->end) {
			s->err = 1;
			return 0;
		}
		s->bits |= (u32)*s->src++ << s->nbits;
		s->nbits += 8;
	}
	v = s->bits & ((1u << n) - 1);
	s->bits >>= n;
	s->nbits -= n;
	return (int)v;
}

/* OURS */
static void huff_build(Huff *h, const u8 *len, int n)
{
	u16 offs[MAXBITS + 1];
	int i;

	memset(h->count, 0, sizeof h->count);
	for(i = 0; i < n; i++)
		h->count[len[i]]++;
	h->count[0] = 0;
	offs[1] = 0;
	for(i = 1; i < MAXBITS; i++)
		offs[i + 1] = (u16)(offs[i] + h->count[i]);
	for(i = 0; i < n; i++)
		if(len[i])
			h->symbol[offs[len[i]]++] = (u16)i;
}

/* OURS */
static int huff_decode(Inflate *s, const Huff *h)
{
	int code = 0, first = 0, index = 0, len, count;

	for(len = 1; len <= MAXBITS; len++) {
		code |= get_bits(s, 1);
		count = h->count[len];
		if(code - count < first)
			return h->symbol[index + (code - first)];
		index += count;
		first = (first + count) << 1;
		code <<= 1;
	}
	s->err = 1;
	return 0;
}

/* OURS */
static void put(Inflate *s, u8 b)
{
	if(s->olen >= s->ocap)
		s->err = 1;
	else
		s->out[s->olen++] = b;
}

/* OURS */
static void codes(Inflate *s, const Huff *lit, const Huff *dist)
{
	int sym, len, d;

	while(!s->err) {
		sym = huff_decode(s, lit);
		if(sym < 256) {
			put(s, (u8)sym);
			continue;
		}
		if(sym == 256 || sym > 285)
			return;
		sym -= 257;
		len = k_len_base[sym] + get_bits(s, k_len_extra[sym]);
		sym = huff_decode(s, dist);
		if(sym > 29) {
			s->err = 1;
			return;
		}
		d = k_dist_base[sym] + get_bits(s, k_dist_extra[sym]);
		if((u32)d > s->olen) {
			s->err = 1;
			return;
		}
		while(len-- > 0 && !s->err)
			put(s, s->out[s->olen - d]);
	}
}

/* OURS */
static void stored(Inflate *s)
{
	u32 n;

	s->bits = 0;
	s->nbits = 0;
	if(s->end - s->src < 4) {
		s->err = 1;
		return;
	}
	n = s->src[0] | (u32)s->src[1] << 8;
	s->src += 4;
	if((u32)(s->end - s->src) < n) {
		s->err = 1;
		return;
	}
	while(n-- && !s->err)
		put(s, *s->src++);
}

/* OURS */
static void fixed(Inflate *s)
{
	static Huff lit, dist;
	static int ready;
	u8 len[288];
	int i;

	if(!ready) {
		for(i = 0; i < 144; i++)
			len[i] = 8;
		for(; i < 256; i++)
			len[i] = 9;
		for(; i < 280; i++)
			len[i] = 7;
		for(; i < 288; i++)
			len[i] = 8;
		huff_build(&lit, len, 288);
		for(i = 0; i < 30; i++)
			len[i] = 5;
		huff_build(&dist, len, 30);
		ready = 1;
	}
	codes(s, &lit, &dist);
}

/* OURS */
static void dynamic(Inflate *s)
{
	static const u8 order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
	Huff lit, dist, cl;
	u8 len[320];
	int nlen, ndist, ncode, i, sym, rep, prev;

	nlen = get_bits(s, 5) + 257;
	ndist = get_bits(s, 5) + 1;
	ncode = get_bits(s, 4) + 4;
	if(nlen > 286 || ndist > 30) {
		s->err = 1;
		return;
	}
	memset(len, 0, 19);
	for(i = 0; i < ncode; i++)
		len[order[i]] = (u8)get_bits(s, 3);
	huff_build(&cl, len, 19);
	for(i = 0; i < nlen + ndist && !s->err;) {
		sym = huff_decode(s, &cl);
		if(sym < 16) {
			len[i++] = (u8)sym;
			continue;
		}
		prev = 0;
		if(sym == 16) {
			if(i == 0) {
				s->err = 1;
				return;
			}
			prev = len[i - 1];
			rep = 3 + get_bits(s, 2);
		} else if(sym == 17)
			rep = 3 + get_bits(s, 3);
		else
			rep = 11 + get_bits(s, 7);
		if(i + rep > nlen + ndist) {
			s->err = 1;
			return;
		}
		while(rep--)
			len[i++] = (u8)prev;
	}
	huff_build(&lit, len, nlen);
	huff_build(&dist, len + nlen, ndist);
	codes(s, &lit, &dist);
}

/* OURS. Decode src into out[cap]; returns the bytes written, or -1. */
long inflate_raw(const u8 *src, u32 srclen, u8 *out, u32 cap)
{
	Inflate s;
	int last, type;

	memset(&s, 0, sizeof s);
	s.src = src;
	s.end = src + srclen;
	s.out = out;
	s.ocap = cap;
	do {
		last = get_bits(&s, 1);
		type = get_bits(&s, 2);
		if(type == 0)
			stored(&s);
		else if(type == 1)
			fixed(&s);
		else if(type == 2)
			dynamic(&s);
		else
			s.err = 1;
	} while(!last && !s.err);
	return s.err ? -1 : (long)s.olen;
}
