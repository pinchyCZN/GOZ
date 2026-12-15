#!/usr/bin/env python3
"""OURS. Draw the cart's types as the game draws them: the SCB a spawn
builds, decoded as Suzy does, in a stage palette. The shared renderer for
tools/goz_sprites.py and tools/goz_level.py; no command line.

    import goz_gfx
    types = goz_gfx.Types(rom)               the cart, no dump needed
    px = types.pens(t, pokes=[(o, v)], flip=0)   {(x, y): pen} or None
    rgb = goz_gfx.palette_rgb(rom, n)        template n as 16 (r, g, b)
    data, (w, h) = goz_gfx.png(px, rgb)      a PNG, SCALE x

A TYPE IS ONE CART FILE. $1A58 loads type t from cart file t+1 to the
heap and relocates its words +0 (SPRIMAGE; 0 becomes the blank stub
$14D8) and +2 (AI entry) by load address - $100. Types builds that in a
64 KiB image of its own: the resident program at $0400, the type at
LOAD, its record in the type table ($4314 + 2t).

THE SLOT. A pool slot is a Suzy SCB, so a type's picture is the slot
$34B1 builds on spawn: the 39 default bytes at $35CA, then the type
record as a template - +0/+1 SPRIMAGE, +4..+7 extents unless +4 is $FF,
then opcodes until $FF:

    $Fn  CTL0 = $80|n (3 bpp), 4 pen bytes to +$0F
    $En  CTL0 = $40|n (2 bpp), 2 pen bytes
    $Dn  CTL0 = n (1 bpp), 1 pen byte
    $80+o  word to +o (+$19 is relocated by the record address)
    o    byte to +o

The default CTL0 $C5 is 4 bpp, 8 pen bytes $01 $23 .. $EF (identity).
A script's $FB pokes land in the slot after that (stage.txt 4); a
background tile's flips are its queue byte's (stage.txt 5).

THE PICTURE. Suzy's DrawSprite as goz_pc/video.c soft_suzy_blit_scb
does it: quadrant walk, packed and literal lines, H/VSIZ 8.8 scaling,
flips, the pen map from the SCB, pen 0 transparent (pens 0 and $F for
boundary types 2/3). The origin (0, 0) is the SCB's X, Y.
"""
import struct
import zlib

import goz_rom

TYPE_TABLE = 0x4314
SLOT_DEFAULTS = 0x35CA
SLOT_SIZE = 0x27
BLANK_STUB = 0x14D8
LOAD = 0xA000
SCALE = 3
CANVAS = 512
MAX_LINES = 1024
QUAD_SEQ = ((0, 2, 3, 1), (1, 0, 2, 3), (2, 3, 1, 0), (3, 1, 0, 2))
GREY = [(v * 17, v * 17, v * 17) for v in range(16)]
DRAWN = {0, 1, 5, 6} | set(range(0x0b, 0x17))


def spawn_slot(b, t):
    """The 39 bytes $34B1 writes for type t in RAM b, and the record
    address; (None, rec) without a record."""
    rec = b[TYPE_TABLE + 2 * t] | b[TYPE_TABLE + 2 * t + 1] << 8
    if b[TYPE_TABLE + 2 * t + 1] == 0:
        return None, rec
    obj = bytearray(b[SLOT_DEFAULTS:SLOT_DEFAULTS + SLOT_SIZE])
    src = lambda i: b[(rec + i) & 0xffff]
    obj[5], obj[6], obj[2] = src(0), src(1), t
    y = 5
    if src(4) != 0xff:
        obj[0x1b:0x1f] = bytes(src(i) for i in range(4, 8))
        y = 8
    for _ in range(256):
        op = src(y)
        y = (y + 1) & 0xff
        if op == 0xff:
            return obj, rec
        hi = op & 0xf0
        if hi in (0xf0, 0xe0, 0xd0):
            obj[0] = (op & 0x0f) | {0xf0: 0x80, 0xe0: 0x40, 0xd0: 0}[hi]
            for k in range({0xf0: 4, 0xe0: 2, 0xd0: 1}[hi]):
                obj[0x0f + k] = src(y)
                y = (y + 1) & 0xff
        elif op & 0x80:
            o = op & 0x7f
            if o + 1 < SLOT_SIZE:
                obj[o], obj[o + 1] = src(y), src(y + 1)
                if o == 0x19:
                    w = (obj[0x19] | obj[0x1a] << 8) + rec - 0x100
                    obj[0x19], obj[0x1a] = w & 0xff, (w >> 8) & 0xff
            y = (y + 2) & 0xff
        else:
            if op < SLOT_SIZE:
                obj[op] = src(y)
            y = (y + 1) & 0xff
    return None, rec


class Bits:
    """Suzy's MSB-first reader; EOF when n bits would reach the end."""

    def __init__(self, b, start, end):
        self.b, self.pos, self.end = b, start, end
        self.buf = self.left = 0

    def get(self, n):
        if n >= self.left + (self.end - self.pos) * 8:
            return -1
        while self.left < n:
            self.buf = (self.buf << 8 | self.b[self.pos & 0xffff]) & 0xffffffff
            self.pos += 1
            self.left += 8
        self.left -= n
        return (self.buf >> self.left) & ((1 << n) - 1)


def draw(b, obj):
    """{(x, y): pen} for one SCB drawn at the origin, or None."""
    ctl0, ctl1 = obj[0], obj[1]
    img = obj[5] | obj[6] << 8
    if ctl1 & 4 or img in (0, BLANK_STUB):
        return None
    bpp = (ctl0 >> 6) + 1
    stype = ctl0 & 7
    flip = (1 if ctl0 & 0x20 else 0) | (2 if ctl0 & 0x10 else 0)
    literal = ctl1 & 0x80
    depth = (ctl1 >> 4) & 3
    start_quad = (ctl1 & 1) | (ctl1 & 2)
    hsiz = vsiz = 0x100
    if depth >= 1:
        hsiz = obj[0x0b] | obj[0x0c] << 8
        vsiz = obj[0x0d] | obj[0x0e] << 8
    pal = 0x0b + (4 if depth >= 1 else 0) + (2 if depth >= 2 else 0) + (2 if depth >= 3 else 0)
    pen_map = list(range(16))
    if not ctl1 & 8:
        for i in range(8):
            pb = obj[pal + i] if pal + i < SLOT_SIZE else 0
            pen_map[2 * i], pen_map[2 * i + 1] = pb >> 4, pb & 0x0f
    clear = (0, 0x0f) if stype in (2, 3) else (() if stype in (0, 1) else (0,))
    px = {}

    def quad(q):
        sq = QUAD_SEQ[start_quad][q]
        fq = sq ^ flip
        return bool(fq & 1), bool(fq & 2), bool(sq & 1), bool(sq & 2)

    q = 0
    pos_left, pos_up, size_left, size_up = quad(q)
    start_left, start_up = pos_left, pos_up
    cur_y = 0
    vacc = 0 if size_up else 0x7f
    line = img
    for _ in range(MAX_LINES):
        off = b[line & 0xffff]
        nxt = line + off
        if off == 0:
            break
        if off == 1:
            q = (q + 1) & 3
            pos_left, pos_up, size_left, size_up = quad(q)
            cur_y = 0
            vacc = 0 if size_up else 0x7f
            if pos_up != start_up:
                cur_y += -1 if pos_up else 1
            line = nxt
            continue
        dx = -1 if pos_left else 1
        dy = -1 if pos_up else 1
        vacc += vsiz
        rows, vacc = vacc >> 8, vacc & 0xff
        for _r in range(rows):
            x = dx if pos_left != start_left else 0
            hacc = 0 if size_left else 0x7f
            br = Bits(b, line + 1, nxt)

            def run(x, pen, hacc):
                hacc += hsiz
                n, hacc = hacc >> 8, hacc & 0xff
                for _p in range(n):
                    if pen not in clear and abs(x) < CANVAS and abs(cur_y) < CANVAS:
                        px[(x, cur_y)] = pen
                    x += dx
                return x, hacc

            if literal:
                while True:
                    pi = br.get(bpp)
                    if pi < 0:
                        break
                    x, hacc = run(x, pen_map[pi & 15], hacc)
            else:
                while True:
                    head = br.get(5)
                    if head <= 0:
                        break
                    count = (head & 15) + 1
                    if head >> 4:
                        for _c in range(count):
                            pi = br.get(bpp)
                            if pi < 0:
                                break
                            x, hacc = run(x, pen_map[pi & 15], hacc)
                    else:
                        pi = br.get(bpp)
                        if pi < 0:
                            break
                        for _c in range(count):
                            x, hacc = run(x, pen_map[pi & 15], hacc)
            cur_y += dy
        line = nxt
    return px or None


def palette(b):
    """16 (r, g, b) from a RAM image's fade target bank $0300/$0310."""
    out = []
    for p in range(16):
        g = b[0x0300 + p] & 15
        br = b[0x0310 + p]
        out.append(((br & 15) * 17, g * 17, (br >> 4) * 17))
    return out


def palette_rgb(rom, n):
    """Palette template n ($099F + 32n) as 16 (r, g, b)."""
    return [(r * 17, g * 17, b * 17) for r, g, b in rom.palette(n)]


def png(px, pal, scale=SCALE):
    """PNG bytes of a pen map, scale x, transparent where nothing is; and
    the unscaled (w, h)."""
    xs = [x for x, _ in px]
    ys = [y for _, y in px]
    x0, y0 = min(xs), min(ys)
    w, h = max(xs) - x0 + 1, max(ys) - y0 + 1
    rows = []
    for y in range(h):
        row = bytearray()
        for x in range(w):
            pen = px.get((x + x0, y + y0))
            row += (bytes(pal[pen]) + b'\xff' if pen is not None else b'\0\0\0\0') * scale
        rows.append(b'\0' + bytes(row))
    raw = b''.join(r for r in rows for _ in range(scale))
    return png_rgba(raw, w * scale, h * scale), (w, h)


def png_rgba(raw, w, h):
    """A PNG from filtered RGBA rows (each row starts with filter byte 0)."""
    def chunk(tag, data):
        return (struct.pack('>I', len(data)) + tag + data +
                struct.pack('>I', zlib.crc32(tag + data) & 0xffffffff))

    ihdr = struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', ihdr) +
            chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def load_type(base, rom, t, at=LOAD):
    """base (a 64 KiB RAM image) with type t read and relocated at `at`,
    as $1A58 does, and its type-table record pointing there."""
    f = bytearray(rom.type_file(t))
    for y in (0, 2):
        w = f[y] | f[y + 1] << 8
        w = (w + at - 0x100) & 0xffff if w else (BLANK_STUB if y == 0 else 0)
        f[y], f[y + 1] = w & 0xff, w >> 8
    b = bytearray(base)
    b[at:at + len(f)] = f
    b[TYPE_TABLE + 2 * t] = at & 0xff
    b[TYPE_TABLE + 2 * t + 1] = at >> 8
    return bytes(b)


class Types:
    """Every type's spawn picture from the cart alone."""

    def __init__(self, rom):
        self.rom = rom
        res = rom.file(1)
        b = bytearray(0x10000)
        b[goz_rom.RESIDENT:goz_rom.RESIDENT + len(res)] = res
        self.base = bytes(b)
        self._ram = {}
        self._pens = {}

    def ram(self, t):
        if t not in self._ram:
            self._ram[t] = load_type(self.base, self.rom, t)
        return self._ram[t]

    def slot(self, t, pokes=(), flip=None):
        """The SCB a spawn of t builds, with $FB pokes and tile flips."""
        obj, _ = spawn_slot(self.ram(t), t)
        if obj is None:
            return None
        for o, v in pokes:
            k = o & 0x7f
            if k < SLOT_SIZE:
                obj[k] = obj[k] ^ v if o & 0x80 else v
        if flip is not None:
            obj[0] = (obj[0] & 0xcf) | (flip << 4)
        return obj

    def pens(self, t, pokes=(), flip=None):
        """{(x, y): pen} of t's spawn picture, or None; cached. Only pokes
        into the fields draw reads change it."""
        pokes = tuple((o, v) for o, v in pokes if (o & 0x7f) in DRAWN)
        key = (t, pokes, flip)
        if key not in self._pens:
            obj = self.slot(t, pokes, flip)
            self._pens[key] = draw(self.ram(t), obj) if obj is not None else None
        return self._pens[key]
