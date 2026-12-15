#!/usr/bin/env python3
"""OURS. The path programs - the bytecode FUN_262f steps an actor through:
moves, waits, images, flips and jumps - decoded from the cart.

    py -3.10 tools/goz_path.py list             every program the code starts
    py -3.10 tools/goz_path.py show T [--off N] [--entry I ...]
    py -3.10 tools/goz_path.py builtin          the spawners' program at $25FF
    py -3.10 tools/goz_path.py dump FILE ADDR [--entry I ...]
    --rom PATH                                  another .lnx

The VM is docs/functions/hostiles.txt 3. A program's base is the type
record + A for FUN_262f(A) (FUN_262b(A) the same, with $B7 := X), so a
type's program is at file offset A: list finds each LDA #A / JSR in the
type files. The index into it is +$1A, a byte, so a program is at most
256 bytes and its jumps are indices from its base. show and dump decode
what is reachable from the entries (default 0) in index order; image
offsets are file offsets of the type, as goz_rom.py types prints them.

builtin decodes the resident's program at $25FF, which FUN_261f runs for
the t$08 spawners, with each entry the stage scripts poke into a t$08's
+$1A (tools/goz_stage.py) and the stages that use it.
"""
import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import goz_rom  # noqa: E402

BUILTIN = 0x25FF
BUILTIN_END = 0x261F
CALLS = {0x262F: 'FUN_262f', 0x262B: 'FUN_262b'}


def s8(v):
    return v - 256 if v & 0x80 else v


def ticks(n):
    return ', then on' if n == 0 else ' for %d tick%s' % (n, '' if n == 1 else 's')


def decode_op(get, i):
    """-> (bytes, text, next indices) for the op at index i, or None."""
    op = get(i)
    if op is None:
        return None
    arg = [get((i + k) & 0xFF) for k in (1, 2)]
    if op < 0x40:
        if arg[0] is None:
            return None
        return 2, 'image +$%03X' % (((op & 0x3F) << 8 | arg[0]) - 0x100), [i + 2]
    if op < 0x80:
        if None in arg:
            return None
        return 3, 'move %+d,%+d%s' % (s8(arg[0]), s8(arg[1]), ticks(op & 0x3F)), [i + 3]
    if op < 0xA0:
        flip = ' '.join(f for f, bit in (('H', 0x10), ('V', 0x08)) if op & bit) or 'none'
        text = '%s, flip %s' % ('hidden' if op & 4 else 'shown', flip)
        if not op & 3:
            return 1, text, [i + 1]
        if None in arg:
            return None
        w = arg[0] | arg[1] << 8
        sizes = [n for n, bit in (('VSIZ', 1), ('HSIZ', 2)) if op & bit]
        return 3, text + ', %s := $%04X' % (' '.join(sizes), w), [i + 3]
    if op < 0xC0:
        return 1, 'step toward the ship%s' % ticks(op & 0x1F), [i + 1]
    if op < 0xE0:
        return 1, 'wait%s' % ticks(op & 0x1F), [i + 1]
    if arg[0] is None:
        return None
    c, n = op & 0x1F, arg[0]
    if c == 0:
        return 2, 'goto %02X' % n, [n]
    if c == 0x1E:
        return 2, '$6E := $%02X' % n, [i + 2]
    return 2, 'goto %02X if rand & $%02X = 0' % (n, c), [i + 2, n]


def reach(get, entries):
    """{index: (bytes, text)} of every op reachable from entries."""
    ops = {}
    todo = list(entries)
    while todo:
        i = todo.pop() & 0xFF
        if i in ops:
            continue
        d = decode_op(get, i)
        if d is None:
            ops[i] = (0, 'past the end of the data')
            continue
        ops[i] = d[:2]
        todo += [j & 0xFF for j in d[2]]
    return ops


def listing(get, entries, at, labels=None):
    """Lines for the reachable ops; at(i) is the address column."""
    labels = labels or {}
    ops = reach(get, entries)
    out = []
    end = None
    for i in sorted(ops):
        if end is not None and i != end:
            out.append('    ...')
        n, text = ops[i]
        raw = ' '.join('%02X' % get((i + k) & 0xFF) for k in range(n))
        mark = labels.get(i, '')
        out.append('  %02X %s  %-9s %s%s' % (i, at(i), raw, text,
                                            '   <- ' + mark if mark else ''))
        end = i + n
    return out


def type_calls(rom, t):
    """[(call offset, program offset or None, routine)] in type t's file."""
    d = rom.type_file(t)
    out = []
    for k in range(len(d) - 2):
        if d[k] == 0x20 and (d[k + 1] | d[k + 2] << 8) in CALLS:
            fn = CALLS[d[k + 1] | d[k + 2] << 8]
            off = d[k - 1] if k >= 2 and d[k - 2] == 0xA9 else None
            out.append((k, off, fn))
    return out


def file_get(d, base):
    return lambda i: d[base + i] if base + i < len(d) else None


def cmd_list(rom, a):
    print('  T   call   routine   program  bytes  ops')
    for t in range(1, goz_rom.TYPE_LAST + 1):
        d = rom.type_file(t)
        for k, off, fn in type_calls(rom, t):
            if off is None:
                print(' t$%02X  +%03X  %s  (A computed at run time)' % (t, k, fn))
                continue
            ops = reach(file_get(d, off), [0])
            n = sum(b for b, _ in ops.values())
            print(' t$%02X  +%03X  %s  +%03X    %5d  %3d' % (t, k, fn, off, n, len(ops)))


def cmd_show(rom, a):
    t = int(a.type.lstrip('t$'), 16)
    d = rom.type_file(t)
    offs = [a.off] if a.off is not None else sorted(
        {off for _, off, _ in type_calls(rom, t) if off is not None})
    if not offs:
        print('t$%02X: no LDA #A / JSR $262F in its file; give --off' % t)
        return 1
    for off in offs:
        print('t$%02X program at +$%03X' % (t, off))
        for line in listing(file_get(d, off), a.entry or [0], lambda i: '+%03X' % (off + i)):
            print(line)
    return 0


def builtin_entries(rom):
    """{+$1A entry: [stage names]} poked into t$08 spawns by the scripts."""
    import goz_stage
    used = {}
    for s in range(goz_rom.STAGE_COUNT):
        for e in goz_stage.Sim(rom, s).run():
            if e['kind'] == 'spawn' and e['type'] == 0x08:
                i = dict(e['pokes']).get(0x1A, 0)
                names = used.setdefault(i, [])
                if rom.stage_name(s) not in names:
                    names.append(rom.stage_name(s))
    return used


def cmd_builtin(rom, a):
    data = rom.resident(BUILTIN, BUILTIN_END - BUILTIN)
    used = builtin_entries(rom)
    labels = {i: ' '.join(v) for i, v in used.items()}
    print('the spawners\' program at $%04X (FUN_261f)' % BUILTIN)
    for line in listing(file_get(data, 0), sorted(used) or [0],
                        lambda i: '$%04X' % (BUILTIN + i), labels):
        print(line)
    return 0


def cmd_dump(rom, a):
    data = open(a.file, 'rb').read()
    base = int(a.addr.lstrip('$'), 16)
    for line in listing(file_get(data, base), a.entry or [0],
                        lambda i: '$%04X' % ((base + i) & 0xFFFF)):
        print(line)
    return 0


def main():
    ap = argparse.ArgumentParser(description='GOZ path programs (FUN_262f).')
    ap.add_argument('--rom', default=goz_rom.DEFAULT_ROM)
    sub = ap.add_subparsers(dest='cmd', required=True)
    sub.add_parser('list')
    p = sub.add_parser('show')
    p.add_argument('type')
    p.add_argument('--off', type=lambda v: int(v.lstrip('$+'), 16))
    p.add_argument('--entry', type=lambda v: int(v, 16), action='append')
    sub.add_parser('builtin')
    p = sub.add_parser('dump')
    p.add_argument('file')
    p.add_argument('addr')
    p.add_argument('--entry', type=lambda v: int(v, 16), action='append')
    a = ap.parse_args()
    rom = goz_rom.Rom(a.rom)
    return {'list': cmd_list, 'show': cmd_show, 'builtin': cmd_builtin,
            'dump': cmd_dump}[a.cmd](rom, a) or 0


if __name__ == '__main__':
    sys.exit(main())
