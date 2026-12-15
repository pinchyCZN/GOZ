#!/usr/bin/env python3
"""OURS. The agents' SCREEN vram= files: render one, or diff two.

    py -3.10 tools/goz_vram.py png A.vram OUT.png [--scale N]
    py -3.10 tools/goz_vram.py diff A.vram B.vram [--png OUT.png]

A vram file (tools/README-agent.txt 6) is 16 green then 16 blue/red
palette bytes, then 102 lines of 80 bytes, the left pixel in the high
nibble. Gearlynx writes what the game drew at DISPADR; the port writes
the pens its soft-Suzy drew. A pen is 4 bits per channel, scaled x17.

diff compares PEN INDICES and the palette separately, so a frame drawn
right in the wrong colours is told apart from one drawn wrong. --png
writes A beside B beside a mask of the differing pixels (red). Exit
status 0 when both match.
"""
import struct
import sys
import zlib

W, H = 160, 102


def load(path):
    data = open(path, 'rb').read()
    if len(data) != 32 + 80 * H:
        sys.exit('%s: %d bytes, a vram file is %d' % (path, len(data), 32 + 80 * H))
    pal = [((data[16 + i] & 15) * 17, (data[i] & 15) * 17, (data[16 + i] >> 4) * 17)
           for i in range(16)]
    pens = [[0] * W for _ in range(H)]
    for y in range(H):
        for x in range(W):
            b = data[32 + y * 80 + x // 2]
            pens[y][x] = b >> 4 if x % 2 == 0 else b & 15
    return pal, pens


def write_png(path, rows):
    """rows: lists of (r, g, b). Plain zlib PNG, no dependencies."""
    h, w = len(rows), len(rows[0])
    raw = b''.join(b'\0' + bytes(c for px in row for c in px) for row in rows)

    def chunk(tag, body):
        return (struct.pack('>I', len(body)) + tag + body
                + struct.pack('>I', zlib.crc32(tag + body) & 0xffffffff))

    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
                + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def scaled(rows, n):
    return [[px for px in row for _ in range(n)] for row in rows for _ in range(n)]


def render(pal, pens):
    return [[pal[p] for p in row] for row in pens]


def main(argv):
    if len(argv) >= 3 and argv[0] == 'png':
        n = int(argv[argv.index('--scale') + 1]) if '--scale' in argv else 1
        pal, pens = load(argv[1])
        write_png(argv[2], scaled(render(pal, pens), n))
        print('wrote %s' % argv[2])
        return 0
    if len(argv) >= 3 and argv[0] == 'diff':
        pa, a = load(argv[1])
        pb, b = load(argv[2])
        bad = [(x, y) for y in range(H) for x in range(W) if a[y][x] != b[y][x]]
        pdiff = [i for i in range(16) if pa[i] != pb[i]]
        print('pixels differing: %d of %d' % (len(bad), W * H))
        if bad:
            xs, ys = [p[0] for p in bad], [p[1] for p in bad]
            print('  box x=%d..%d y=%d..%d' % (min(xs), max(xs), min(ys), max(ys)))
        print('palette entries differing: %s' % (' '.join('%x' % i for i in pdiff) or 'none'))
        if '--png' in argv:
            ra, rb = render(pa, a), render(pb, b)
            mask = [[(255, 0, 0) if a[y][x] != b[y][x] else (0, 0, 0) for x in range(W)]
                    for y in range(H)]
            gap = [(64, 64, 64)] * 4
            rows = [ra[y] + gap + rb[y] + gap + mask[y] for y in range(H)]
            out = argv[argv.index('--png') + 1]
            write_png(out, scaled(rows, 3))
            print('wrote %s' % out)
        return 1 if bad or pdiff else 0
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
