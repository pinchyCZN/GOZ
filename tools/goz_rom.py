#!/usr/bin/env python3
"""OURS. Read the Gates of Zendocon cart (.lnx): its directory, what each
file is, the stages, the types and the palettes. Read-only; extract writes
copies elsewhere.

    py -3.10 tools/goz_rom.py info                 the cart in one screen
    py -3.10 tools/goz_rom.py dir                  every directory entry
    py -3.10 tools/goz_rom.py stages               every stage's header
    py -3.10 tools/goz_rom.py types                every type file
    py -3.10 tools/goz_rom.py palettes             the 16 palette templates
    py -3.10 tools/goz_rom.py extract OUT [--entry N ...]
    --rom PATH                                     another .lnx (default
                                                   goz_pc/gates.lnx)

As a library: Rom(path) gives .entries, .file(i), .resident(addr, n),
.stage(s), .type_file(t), .stage_name(s), .palette(n).

THE CART (docs/functions/stage.txt 3). A 64-byte LNX header, then the
cart in 512-byte pages. Page 0 holds the encrypted boot; the directory
starts at page 1 offset 0 (FUN_42c9 counts entry A from there, 8 bytes
each) and runs up to the first file. An entry is page, offset (2), flag,
load address (2), length (2); FUN_41d3 complements the length into its
counter, so the cart stores the plain byte count.

    entry 0          the loader, at $6000
    entry 1          the resident program, at $0400
    entry T + 1      type T ($01-$9D), relocated to the heap; T = 0
                     would be the resident program
    entry S + $9F    stage S's pack ($00-$3A), read to the heap

A stage pack is the header - palette, $98, $99, the types to load up to
$FF - then the script (stage.txt 2, 4). A stage's name is its password,
two bytes at $0FC6 + 2S, high nibble first, letters ABENORSTXYZ; $B is
blank. The screen stages have no password and get the names below.
"""
import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_ROM = os.path.join(os.path.dirname(HERE), 'goz_pc', 'gates.lnx')

LNX_HEADER = 64
PAGE = 512
DIR_AT = PAGE
RESIDENT = 0x0400
PW_TABLE = 0x0FC6
PW_ALPHABET = 'ABENORSTXYZ'
PAL_TABLE = 0x099F
TYPE_LAST = 0x9D
STAGE_FIRST = 0x9F
STAGE_COUNT = 0x3B
# docs/functions/screens.txt 1; $37 and $39 have blank passwords
SCREEN_NAMES = {0x00: 'DOCK', 0x01: 'INTRO', 0x02: 'GAMEOVER', 0x03: 'TITLE',
                0x05: 'ENDING', 0x37: 'SECRET', 0x38: 'BRAIN', 0x39: 'FINAL'}


class RomError(Exception):
    pass


class Entry:
    def __init__(self, index, page, offset, flag, dest, length):
        self.index = index
        self.page = page
        self.offset = offset
        self.flag = flag
        self.dest = dest
        self.length = length
        self.start = page * PAGE + offset
        self.end = self.start + length


class Rom:
    def __init__(self, path=DEFAULT_ROM):
        data = open(path, 'rb').read()
        if data[:4] != b'LYNX':
            raise RomError('%s: not an .lnx file' % path)
        self.path = path
        self.title = data[0x0A:0x2A].split(b'\0', 1)[0].decode('ascii', 'replace')
        self.maker = data[0x2A:0x3A].split(b'\0', 1)[0].decode('ascii', 'replace')
        if struct.unpack_from('<H', data, 4)[0] != PAGE:
            raise RomError('%s: page size is not %d' % (path, PAGE))
        self.cart = data[LNX_HEADER:]
        self.entries = self._directory()
        if len(self.entries) != STAGE_FIRST + STAGE_COUNT:
            raise RomError('%s: %d directory entries, the game has %d' % (
                path, len(self.entries), STAGE_FIRST + STAGE_COUNT))
        res = self.entries[1]
        if res.dest != RESIDENT:
            raise RomError('entry 1 loads at $%04X, not $%04X' % (res.dest, RESIDENT))
        self._res = self.file(1)

    def _directory(self):
        out = []
        at = DIR_AT
        first = len(self.cart)
        while at + 8 <= min(first, len(self.cart)):
            e = Entry(len(out), *struct.unpack_from('<BHBHH', self.cart, at))
            if e.length == 0 or e.end > len(self.cart):
                break
            out.append(e)
            first = min(first, e.start)
            at += 8
        return out

    def file(self, i):
        e = self.entries[i]
        return self.cart[e.start:e.end]

    def resident(self, addr, n=1):
        off = addr - RESIDENT
        if off < 0 or off + n > len(self._res):
            raise RomError('$%04X+%d is outside the resident program' % (addr, n))
        return self._res[off:off + n]

    def stage(self, s):
        return self.file(STAGE_FIRST + s)

    def type_file(self, t):
        if not 1 <= t <= TYPE_LAST:
            raise RomError('t$%02X has no type file' % t)
        return self.file(t + 1)

    def password(self, s):
        hi, lo = self.resident(PW_TABLE + 2 * s, 2)
        digits = [hi >> 4, hi & 15, lo >> 4, lo & 15]
        if any(d >= len(PW_ALPHABET) for d in digits):
            return None
        return ''.join(PW_ALPHABET[d] for d in digits)

    def stage_name(self, s):
        return SCREEN_NAMES.get(s) or self.password(s) or '$%02X' % s

    def stage_by_name(self, text):
        t = text.strip().upper()
        for s in range(STAGE_COUNT):
            if self.stage_name(s) == t:
                return s
        try:
            s = int(t[1:], 16) if t.startswith('$') else int(t, 0)
        except ValueError:
            raise RomError('no stage %r' % text)
        if not 0 <= s < STAGE_COUNT:
            raise RomError('stage $%02X is past $%02X' % (s, STAGE_COUNT - 1))
        return s

    def stage_header(self, s):
        d = self.stage(s)
        end = d.index(0xFF, 3)
        return {'palette': d[0], 'y98': d[1], 'roll99': d[2],
                'types': list(d[3:end]), 'script': end + 1}

    def palette(self, n):
        """16 (r, g, b) nibbles: 16 green bytes, then 16 blue-red."""
        raw = self.resident(PAL_TABLE + 32 * n, 32)
        return [(raw[16 + i] & 15, raw[i] & 15, raw[16 + i] >> 4) for i in range(16)]

    def kind(self, i):
        if i == 0:
            return 'loader'
        if i == 1:
            return 'resident'
        if i < STAGE_FIRST:
            return 't$%02X' % (i - 1)
        return 'stage $%02X %s' % (i - STAGE_FIRST, self.stage_name(i - STAGE_FIRST))

    def gaps(self):
        """(start, end) cart ranges no file covers, past the directory."""
        spans = sorted((e.start, e.end) for e in self.entries)
        out = []
        at = DIR_AT + 8 * len(self.entries)
        for s, e in spans:
            if s > at:
                out.append((at, s))
            at = max(at, e)
        if at < len(self.cart):
            out.append((at, len(self.cart)))
        return out


def cmd_info(rom, a):
    used = sum(e.length for e in rom.entries)
    free = rom.gaps()
    print('%s' % os.path.abspath(rom.path))
    print('title %r, maker %r, %d KiB in %d-byte pages' % (
        rom.title, rom.maker, len(rom.cart) // 1024, PAGE))
    print('boot      $00000-$%05X  page 0, encrypted' % (DIR_AT - 1))
    print('directory $%05X-$%05X  %d entries' % (
        DIR_AT, DIR_AT + 8 * len(rom.entries) - 1, len(rom.entries)))
    print('files     %d bytes: loader 1, resident 1, types %d, stages %d' % (
        used, TYPE_LAST, STAGE_COUNT))
    print('free      %d bytes: %s' % (
        sum(e - s for s, e in free), ', '.join('$%05X-$%05X' % (s, e - 1) for s, e in free) or 'none'))


def cmd_dir(rom, a):
    print('  #  cart          len   load  kind')
    for e in rom.entries:
        print('%3d  $%05X-$%05X %5X  %s  %s' % (
            e.index, e.start, e.end - 1, e.length,
            '$%04X' % e.dest if e.dest else ' heap', rom.kind(e.index)))


def cmd_stages(rom, a):
    print('  S   name      pw    len  pal  $98  $99  types')
    for s in range(STAGE_COUNT):
        h = rom.stage_header(s)
        print(' $%02X  %-8s  %-4s  %4d  %3d  $%02X  $%02X  %s' % (
            s, rom.stage_name(s), rom.password(s) or '-', len(rom.stage(s)),
            h['palette'], h['y98'], h['roll99'], ' '.join('%02X' % t for t in h['types'])))


def cmd_types(rom, a):
    where = {}
    for s in range(STAGE_COUNT):
        for t in rom.stage_header(s)['types']:
            where.setdefault(t, []).append(rom.stage_name(s))
    print('  T    len  image   AI      stage headers listing it')
    for t in range(1, TYPE_LAST + 1):
        d = rom.type_file(t)
        img, ai = struct.unpack_from('<HH', d, 0) if len(d) >= 4 else (0, 0)
        # words are relative to load address - $100 (goz_sprites.py)
        img_s = '+%04X' % (img - 0x100) if img else 'blank'
        ai_s = '+%04X' % (ai - 0x100) if 0x100 <= ai < 0x100 + len(d) else '$%04X' % ai
        if ai_s.startswith('+') and d[ai - 0x100] == 0x60:
            ai_s += ' RTS'
        print(' $%02X %5d  %-6s  %-10s  %s' % (t, len(d), img_s, ai_s, ' '.join(where.get(t, []))))


def cmd_palettes(rom, a):
    for n in range(16):
        print('%2d  %s' % (n, ' '.join('%X%X%X' % c for c in rom.palette(n))))


def cmd_extract(rom, a):
    out = os.path.abspath(a.out)
    if os.path.normcase(out) == os.path.normcase(os.path.dirname(os.path.abspath(rom.path))):
        raise RomError('extract writes beside the cart; pick another directory')
    os.makedirs(out, exist_ok=True)
    picks = a.entry or range(len(rom.entries))
    for i in picks:
        name = '%03d_%s.bin' % (i, rom.kind(i).replace('$', '').replace(' ', '_'))
        with open(os.path.join(out, name), 'wb') as f:
            f.write(rom.file(i))
    print('%d file(s) -> %s' % (len(picks), out))


def main():
    ap = argparse.ArgumentParser(description='Read the GOZ cart.')
    ap.add_argument('--rom', default=DEFAULT_ROM, help='.lnx path (default goz_pc/gates.lnx)')
    sub = ap.add_subparsers(dest='cmd', required=True)
    for name in ('info', 'dir', 'stages', 'types', 'palettes'):
        sub.add_parser(name)
    ex = sub.add_parser('extract')
    ex.add_argument('out', help='directory to write the files to')
    ex.add_argument('--entry', type=lambda s: int(s, 0), action='append',
                    help='one entry index (repeatable); default every entry')
    a = ap.parse_args()
    try:
        rom = Rom(a.rom)
        globals()['cmd_' + a.cmd](rom, a)
    except RomError as e:
        sys.exit('goz_rom: %s' % e)


if __name__ == '__main__':
    main()
