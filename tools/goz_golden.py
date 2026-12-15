"""Golden traces: a recording's guest RAM after every tick, from Gearlynx,
stored once so the port can be checked against it without the emulator.

    py -3.10 tools/goz_golden.py record NAME [NAME...] | --all
    py -3.10 tools/goz_golden.py info NAME [NAME...]
    py -3.10 tools/goz_golden.py dump NAME TICK OUT.bin
    py -3.10 tools/goz_golden.py verify NAME TICK [TICK...]

RECORD replays captures/NAME/input.txt in Gearlynx exactly as
`goz_sync run` does - STATE load of start.state, the cheats whose bytes
stand in start.bin on and every other one off, then per tick INPUT hold=
and STEP ticks=1 max=120 (1800 for a --screens capture, which waits
through stage loads) - but inside Gearlynx, with one GOLDEN verb
(README-agent 4), not a pipe round trip per tick. It first checks that
Gearlynx's RAM after the load is start.bin. The file is written to
golden.bin.tmp and renamed when the verb finishes.

INFO prints a file's size, ticks and the counts of logged values. DUMP
rebuilds the RAM after TICK (0-based, as goz_sync numbers ticks) into
OUT.bin. VERIFY replays NAME over the pipe as goz_sync run does and
compares its DUMPRAM after each TICK with DUMP's, the frame buffers
left out; it is the check that GOLDEN and goz_sync agree.

A recording gives a byte-identical file however long Gearlynx has run
before it: a STATE load clears the bus's pending cycles
(GearlynxCore::LoadState), which a save state does not hold.

THE FILE, captures/NAME/golden.bin, little-endian:

    header   "GOZGOLD1", u32 version (1), u32 ticks, u32 flags (0),
             u32 FNV-1a-32 of the RAM the first XOR is against
             (start.bin)
    a tick   u8  keys   $FCB0 bits held (INPUT's keys, active high)
             u8  sw     $FCB1 bits held (pause = $01)
             u16 frames the tick took
             u16 vidbas, u16 dispadr   the two frame buffers' bases
             u16 n_rng, then n_rng bytes
             u16 n_carry, then ceil(n_carry/8) bytes, bit 0 first
             u32 zlen, then zlen bytes: raw deflate of RAM XOR the
                 previous tick's RAM (start.bin for tick 0)

Each tick's RAM has every frame buffer seen so far zeroed before the
XOR - 8160 bytes at the vidbas and dispadr of this tick and of every
earlier one: they are pictures, not state. The game draws into two
buffers in turn, and at the tick pc both bases name the same one, so
this tick's bases alone would leave last tick's picture in the other.
Nothing else is masked; the comparing side chooses what to compare.

n_rng holds the A of every return of $1FAF, the PRNG whose "table" is
all of RAM, in call order. n_carry holds the carry of every return of
$1CAD, the voice request that fails while no sound voice is free. Both
hang on the sound engine's timing, which the port cannot reproduce
(README-agent 7.1), so the port is fed these values.

A tick that does not reach the tick pc within 120 frames - a death,
dock or portal sequence - ends the recording there, as it ends a
goz_sync run.

RUN THIS FROM POWERSHELL - the sandboxed Bash cannot see \\\\.\\pipe\\.
"""
import os
import struct
import sys
import tempfile
import time
import zlib

import gearctl
import goz_sync

HEAD = struct.Struct('<8sIIII')
TICK = struct.Struct('<BBHHHH')
MAGIC = b'GOZGOLD1'
FB_BYTES = goz_sync.FB_BYTES


class GoldenError(Exception):
    pass


def fnv1a(data):
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


def golden_path(name):
    return os.path.join(goz_sync.cap_dir(name), 'golden.bin')


def read_golden(name):
    """header dict, list of tick dicts (z still deflated)."""
    data = open(golden_path(name), 'rb').read()
    magic, version, ticks, flags, fnv = HEAD.unpack_from(data, 0)
    if magic != MAGIC or version != 1:
        raise GoldenError('%s: not a version 1 golden file' % name)
    at, out = HEAD.size, []
    for _ in range(ticks):
        keys, sw, frames, vid, disp, n_rng = TICK.unpack_from(data, at)
        at += TICK.size
        rng = data[at:at + n_rng]
        at += n_rng
        n_carry, = struct.unpack_from('<H', data, at)
        at += 2
        bits = data[at:at + (n_carry + 7) // 8]
        at += len(bits)
        carry = [(bits[i // 8] >> (i % 8)) & 1 for i in range(n_carry)]
        zlen, = struct.unpack_from('<I', data, at)
        at += 4
        out.append({'keys': keys, 'sw': sw, 'frames': frames, 'vid': vid, 'disp': disp,
                    'rng': rng, 'carry': carry, 'z': data[at:at + zlen]})
        at += zlen
    if at != len(data):
        raise GoldenError('%s: %d bytes past the last tick' % (name, len(data) - at))
    return {'ticks': ticks, 'flags': flags, 'fnv': fnv, 'size': len(data)}, out


def rebuild(name, tick):
    """RAM after tick `tick`, and that tick's record."""
    head, ticks = read_golden(name)
    if not 0 <= tick < head['ticks']:
        raise GoldenError('%s has ticks 0-%d' % (name, head['ticks'] - 1))
    start = open(os.path.join(goz_sync.cap_dir(name), 'start.bin'), 'rb').read()
    if fnv1a(start) != head['fnv']:
        raise GoldenError('%s: start.bin is not the RAM the golden file starts from' % name)
    ram = int.from_bytes(start, 'little')
    for t in ticks[:tick + 1]:
        ram ^= int.from_bytes(zlib.decompress(t['z'], -15), 'little')
    return ram.to_bytes(0x10000, 'little'), ticks[tick]


def load_start(d):
    """Gearlynx at the recording's start, cheats as goz_sync run sets them."""
    goz_sync.hold_gear()
    goz_sync.call(goz_sync.GEAR, 'INPUT stop')
    goz_sync.call(goz_sync.GEAR, 'STATE load path="%s"' % os.path.join(d, 'start.state'))
    goz_sync.gear_tick_pcs(goz_sync.capture_tick_pcs(d))
    goz_sync.gear_cheats(goz_sync.capture_cheats(d))


def gear_ram():
    fd, path = tempfile.mkstemp(suffix='.bin')
    os.close(fd)
    try:
        goz_sync.call(goz_sync.GEAR, 'DUMPRAM path="%s"' % path)
        return open(path, 'rb').read()
    finally:
        os.remove(path)


def record(name):
    d = goz_sync.cap_dir(name)
    _, end = goz_sync.load_input(d)
    if end is None:
        raise GoldenError('%s: input.txt has no end line' % name)
    load_start(d)
    start = open(os.path.join(d, 'start.bin'), 'rb').read()
    ram = gear_ram()
    bad = [a for a in range(0x10000) if ram[a] != start[a]]
    if bad:
        raise GoldenError('%s: Gearlynx RAM after the load differs from start.bin at %d bytes, '
                          'first $%04x' % (name, len(bad), bad[0]))
    out = golden_path(name)
    tmp = out + '.tmp'
    t0 = time.time()
    head, _ = goz_sync.call(goz_sync.GEAR, 'GOLDEN input="%s" out="%s" ticks=%d max=%d'
                            % (os.path.join(d, 'input.txt'), tmp, end, goz_sync.tick_max(d)),
                            wait_s=30)
    w = goz_sync.words(head)
    os.replace(tmp, out)
    ticks = int(w['ticks'])
    size = os.path.getsize(out)
    print('%s: %d of %d ticks, stop=%s, %d bytes (%.0f per tick), rng=%s carry=%s, %.1f s'
          % (name, ticks, end, w['stop'], size, size / max(1, ticks), w['rng'], w['carry'],
             time.time() - t0))


def info(name):
    head, ticks = read_golden(name)
    z = sum(len(t['z']) for t in ticks)
    print('%s: %d ticks, %d bytes (%.0f per tick, deflate %d), %d frames' % (
        name, head['ticks'], head['size'], head['size'] / max(1, head['ticks']), z,
        sum(t['frames'] for t in ticks)))
    for k in ('rng', 'carry'):
        n = [len(t[k]) for t in ticks]
        hit = [i for i, c in enumerate(n) if c]
        print('  %-5s %d values in %d ticks%s' % (k, sum(n), len(hit),
              ', first at tick %d' % hit[0] if hit else ''))


def fb_mask(name, tick):
    """The frame buffers the golden file has zeroed by tick `tick`."""
    _, ticks = read_golden(name)
    mask = bytearray(0x10000)
    for rec in ticks[:tick + 1]:
        for base in (rec['vid'], rec['disp']):
            end = min(0x10000, base + FB_BYTES)
            mask[base:end] = b'\1' * (end - base)
    return mask


def verify(name, wanted):
    d = goz_sync.cap_dir(name)
    steps, _ = goz_sync.load_input(d)
    load_start(d)
    held, last, bad = None, max(wanted), 0
    for tick in range(last + 1):
        keys = goz_sync.keys_at(steps, tick)
        if keys != held:
            goz_sync.call(goz_sync.GEAR, 'INPUT hold=%s' % keys)
            held = keys
        head, _ = goz_sync.call(goz_sync.GEAR, 'STEP ticks=1 max=%d' % goz_sync.tick_max(d),
                                wait_s=60)
        if goz_sync.words(head).get('stop') != 'done':
            raise GoldenError('%s: tick %d did not finish: %s' % (name, tick, head))
        if tick not in wanted:
            continue
        live = gear_ram()
        gold, _ = rebuild(name, tick)
        mask = fb_mask(name, tick)
        diff = [a for a in range(0x10000) if not mask[a] and live[a] != gold[a]]
        bad += len(diff) > 0
        print('%s tick %d: %s' % (name, tick, 'identical outside the frame buffers' if not diff
              else '%d bytes differ, first $%04x' % (len(diff), diff[0])))
    return bad


def main(argv):
    if len(argv) < 2 or argv[0] not in ('record', 'info', 'dump', 'verify'):
        sys.exit(__doc__)
    cmd, args = argv[0], argv[1:]
    try:
        if cmd == 'record':
            names = args
            if args == ['--all']:
                names = sorted(n for n in os.listdir(goz_sync.CAPTURES)
                               if os.path.exists(os.path.join(goz_sync.CAPTURES, n, 'input.txt')))
            for n in names:
                record(n)
        elif cmd == 'info':
            for n in args:
                info(n)
        elif cmd == 'dump':
            ram, _ = rebuild(args[0], int(args[1]))
            open(args[2], 'wb').write(ram)
            print('%s tick %s -> %s' % (args[0], args[1], args[2]))
        else:
            return 1 if verify(args[0], {int(t) for t in args[1:]}) else 0
    except (GoldenError, goz_sync.SyncError, gearctl.NoAgent) as e:
        sys.exit('goz_golden: %s' % e)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
