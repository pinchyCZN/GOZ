#!/usr/bin/env python3
"""OURS. Read a stage's pack from the cart: its header, its script as a
listing, and the script run tick by tick into a timeline of what it
spawns. verify checks that timeline against Gearlynx.

    py -3.10 tools/goz_stage.py list STAGE        header and the script
    py -3.10 tools/goz_stage.py timeline STAGE    what happens on which tick
            [--ticks N] [--tiles]
    py -3.10 tools/goz_stage.py summary           every stage in a line
    py -3.10 tools/goz_stage.py verify STAGE      against Gearlynx (from
            [--ticks N]                           PowerShell; it restarts
                                                  the emulator's game)
    --rom PATH                                    another .lnx

STAGE is a name (BASE, SECRET, DOCK) or an index ($04, 4).

THE SCRIPT (docs/functions/stage.txt 4) is five lanes. Lane 4 reads the
pack from just past the header, straight through. Lanes 0-3 read page
$0200 at their own index: $F3 copies a block there, $F4-$F7 start a lane
at an index, $F2 moves a lane's index. FUN_1766 runs lane 4, then lanes
3-0, once a tick; a lane reads on until a spawn leaves a wait, and that
wait counts down a tick at a time. $FB pokes the last spawn, whichever
lane made it.

TICKS. Tick 1 is load_stage's first pre-roll tick. load_stage runs $99
ticks, then 4, unseen (FUN_0906, $08F2); the first tick drawn is
$99 + 5. The timeline counts FUN_1766 calls, so it includes them.

What the timeline cannot know: a spawn fails when the pool is full (the
script skips its bytes, and the next pokes go to the spawn before), and
a parked portal sets $0A, which stops the script (bit 0) and the tiles
(bit 2). verify reads both from Gearlynx and feeds them in.

TILES (stage.txt 5). FUN_190e counts $43 down each tick from 1; at 0 it
spawns a pair from the queue at $0340 (bytes $FD set, wrapping at $FF)
and sets $43 := $50. $FE spawns five pairs at once. A stage that sets no
queue before its first pair uses the one the last stage left.
"""
import argparse
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import goz_rom  # noqa: E402

LANE4 = 4
SPAWN_X = 0xC8
# FUN_1935's placement table, by (flip bits >> 4) | side
TILE_X_LO, TILE_X_HI, TILE_Y_LO, TILE_Y_HI = 0x1985, 0x198D, 0x1995, 0x199D
TILE_PERIOD = 0x50


def world_y(y, w):
    """$1834-$185A: Y + $9D, its high byte w bit 7 plus the carry."""
    return y + 0x9D + (0x100 if w & 0x80 else 0)


# --- listing ---------------------------------------------------------------

def decode_one(get, at):
    """One instruction at `at`: (length, text, kind, args). get(i) is a byte."""
    op = get(at)
    if op < 0xF1:
        y, w = get(at + 1), get(at + 2)
        if op == 0x0B:
            return 3, 'wait %d' % (w & 0x7F), 'wait', (w & 0x7F,)
        return 3, 'spawn t$%02X y=%d wait %d' % (op, world_y(y, w), w & 0x7F), 'spawn', (op, y, w)
    if op == 0xF1:
        p = get(at + 1)
        return 2, 'palette %d%s' % (p & 0x7F, ' slow' if p & 0x80 else ''), 'palette', (p,)
    if op == 0xF2:
        return 2, 'goto $%02X' % get(at + 1), 'goto', (get(at + 1),)
    if op == 0xF3:
        n = get(at + 1) or 256
        return 2 + n, 'block %d bytes to $0200' % n, 'block', (n,)
    if op <= 0xF7:
        return 2, 'start lane %d at $%02X' % (op - 0xF4, get(at + 1)), 'start', (op - 0xF4, get(at + 1))
    if op <= 0xFA:
        return 1, 'class %d' % (op - 0xF8), 'class', (op - 0xF8,)
    if op == 0xFB:
        o, v = get(at + 1), get(at + 2)
        if o & 0x80:
            return 3, '  poke +$%02X ^= $%02X' % (o & 0x7F, v), 'poke', (o, v)
        return 3, '  poke +$%02X = $%02X' % (o, v), 'poke', (o, v)
    if op == 0xFC:
        return 1, 'next spawn after the tiles', 'behind', ()
    if op == 0xFD:
        n = 1
        while get(at + n) != 0xFF:
            n += 1
        q = [get(at + i) for i in range(1, n + 1)]
        return n + 1, 'tiles %s' % ' '.join('%02X' % b for b in q), 'tiles', tuple(q)
    if op == 0xFE:
        return 1, 'tiles restart: five pairs now', 'restart', ()
    return 1, 'end', 'end', ()


def listing(rom, s):
    d = rom.stage(s)
    h = rom.stage_header(s)
    out = ['%s ($%02X)  %d bytes  palette %d  $98=$%02X  $99=$%02X (first tick drawn: %d)' % (
        rom.stage_name(s), s, len(d), h['palette'], h['y98'], h['roll99'], h['roll99'] + 5),
        'types: %s' % ' '.join('t$%02X' % t for t in h['types']), '', 'lane 4:']
    at = h['script']
    blocks = []
    while at < len(d):
        n, text, kind, args = decode_one(lambda i: d[i], at)
        out.append('  %04X  %-12s %s' % (at, ' '.join('%02X' % b for b in d[at:at + min(n, 4)]) +
                                         (' ..' if n > 4 else ''), text))
        if kind == 'block':
            blocks.append([d[at + 2:at + n], set()])
        elif kind == 'start' and blocks:
            blocks[-1][1].add(args[1])
        at += n
        if kind == 'end':
            break
    for i, (blk, entries) in enumerate(blocks):
        out += ['', 'block %d ($0200, %d bytes), lanes start at %s:' % (
            i, len(blk), ' '.join('$%02X' % e for e in sorted(entries)) or 'none')]
        get = lambda j: blk[j & 0xFF] if (j & 0xFF) < len(blk) else 0
        seen = set()
        todo = sorted(entries)
        while todo:
            at = todo.pop(0)
            if at in seen:
                continue
            out.append('  $%02X:' % at)
            while at not in seen and at < len(blk):
                seen.add(at)
                n, text, kind, args = decode_one(get, at)
                out.append('  %04X  %-12s %s' % (0x200 + at, ' '.join(
                    '%02X' % get(at + k) for k in range(min(n, 4))), text))
                if kind == 'goto':
                    todo.append(args[0])
                    break
                if kind == 'end':
                    break
                at += n
    return out


# --- the run ---------------------------------------------------------------

class Sim:
    """FUN_1766 and FUN_190e, a tick at a time, on the pack's bytes.

    gate(tick) -> $0A for that tick (0 when not given); fails: a set of
    (tick, lane) spawns that failed in the run being matched."""

    def __init__(self, rom, s, gate=None, fails=()):
        self.rom = rom
        self.d = rom.stage(s)
        self.p4 = rom.stage_header(s)['script']
        self.page = bytearray(256)
        self.read = [0] * 5
        self.active = [0] * 4
        self.wait = [0, 0, 0, 0, 1]
        self.ended = False
        self.queue = None
        self.queue_at = 0
        self.tile_wait = 1
        self.gate = gate or (lambda t: 0)
        self.fails = set(fails)
        self.tick = 0
        self.events = []
        self.last_spawn = None

    def byte(self, lane):
        if lane == LANE4:
            if self.p4 >= len(self.d):
                raise goz_rom.RomError('lane 4 ran off the pack at tick %d' % self.tick)
            b = self.d[self.p4]
            self.p4 += 1
            return b
        b = self.page[self.read[lane]]
        self.read[lane] = (self.read[lane] + 1) & 0xFF
        return b

    def where(self, lane):
        return self.p4 if lane == LANE4 else 0x200 + self.read[lane]

    def emit(self, lane, at, kind, **kw):
        e = dict(tick=self.tick, lane=lane, at=at, kind=kind, **kw)
        self.events.append(e)
        return e

    def lane_run(self, lane):
        """cart_script_vm: FUN_1784."""
        if self.ended:
            return
        self.wait[lane] = (self.wait[lane] - 1) & 0xFF
        if self.wait[lane] != 0:
            return
        cls = 1
        behind = False
        for _ in range(4096):
            at = self.where(lane)
            op = self.byte(lane)
            if op == 0xFB:
                o, v = self.byte(lane), self.byte(lane)
                if self.last_spawn is not None:
                    self.last_spawn['pokes'].append((o, v))
            elif op == 0xFD:
                q = []
                while True:
                    q.append(self.byte(lane))
                    if q[-1] == 0xFF:
                        break
                self.queue, self.queue_at = q, 0
                self.emit(lane, at, 'tiles', queue=q)
            elif op == 0xFE:
                self.emit(lane, at, 'restart')
                for k in range(5):
                    self.pair(at, shift=-0x28 * (4 - k))
            elif op == 0xFF:
                self.emit(lane, at, 'end')
                if lane != LANE4:
                    self.active[lane] = 0
                else:
                    self.ended = True
                return
            elif op == 0xF1:
                p = self.byte(lane)
                self.emit(lane, at, 'palette', palette=p & 0x7F, slow=bool(p & 0x80))
            elif 0xF4 <= op <= 0xF7:
                n = op - 0xF4
                self.read[n] = self.byte(lane)
                self.active[n] = 1
                self.wait[n] = 1
                self.emit(lane, at, 'start', target=n, index=self.read[n])
            elif op == 0xF3:
                n = self.byte(lane) or 256
                for i in range(n):
                    self.page[i] = self.byte(lane)
                self.active = [0] * 4
                self.emit(lane, at, 'block', size=n)
            elif op == 0xF2:
                self.read[lane] = self.byte(lane)
            elif op == 0xFC:
                behind = True
            elif op >= 0xF8:
                cls = (op + 8) & 0xFF
            else:
                y, w = self.byte(lane), self.byte(lane)
                self.wait[lane] = w & 0x7F
                if op != 0x0B:
                    ok = (self.tick, lane) not in self.fails
                    e = self.emit(lane, at, 'spawn', type=op, y=world_y(y, w), wait=w & 0x7F,
                                  cls=cls, behind=behind, ok=ok, pokes=[])
                    if ok:
                        self.last_spawn = e
                behind = False
                if w & 0x7F:
                    return
        raise goz_rom.RomError('lane %d never waits at tick %d' % (lane, self.tick))

    def pair(self, at, shift=0):
        """FUN_191c: two tiles, sides 0 and 4."""
        self.tile_wait = TILE_PERIOD
        tiles = []
        for side in (0, 4):
            if self.queue is None:
                tiles.append(None)
                continue
            guard = 0
            while self.queue[self.queue_at % len(self.queue)] == 0xFF and guard < 2:
                self.queue_at = 0
                guard += 1
            q = self.queue[self.queue_at % len(self.queue)]
            qi = self.queue_at
            self.queue_at += 1
            bits = (q >> 2) & 0x30
            idx = (bits >> 4) | side
            r = self.rom.resident
            tiles.append(dict(type=(q & 0x3F) + 0x10, flip=bits >> 4, q=qi,
                              x=r(TILE_X_LO + idx)[0] | r(TILE_X_HI + idx)[0] << 8,
                              y=r(TILE_Y_LO + idx)[0] | r(TILE_Y_HI + idx)[0] << 8))
        self.emit(None, at, 'pair', tiles=tiles, shift=shift)

    def step(self):
        """One FUN_1766 and one FUN_190e."""
        self.tick += 1
        g = self.gate(self.tick)
        if not g & 1:
            self.lane_run(LANE4)
            for lane in (3, 2, 1, 0):
                if self.active[lane]:
                    self.lane_run(lane)
        if not g & 4:
            self.tile_wait = (self.tile_wait - 1) & 0xFF
            if self.tile_wait == 0:
                self.pair(None)

    def run(self, ticks=20000, past_end=0):
        while self.tick < ticks:
            self.step()
            if self.ended:
                past_end -= 1
                if past_end < 0:
                    break
        return self.events


def describe(rom, e):
    lane = '-' if e['lane'] is None else str(e['lane'])
    at = '' if e['at'] is None else '$%04X' % e['at']
    k = e['kind']
    if k == 'spawn':
        text = 't$%02X y=%d wait %d' % (e['type'], e['y'], e['wait'])
        if e['cls'] != 1:
            text += ' class %d' % e['cls']
        if e['behind']:
            text += ' behind the tiles'
        if not e['ok']:
            text += ' FAILED (pool full)'
        if e['type'] == 0x09:
            dest = [v for o, v in e['pokes'] if o == 0x20]
            if dest:
                text += ' -> portal to %s' % rom.stage_name(dest[-1])
        if e['pokes']:
            text += '  ' + ' '.join(('+%02X^=%02X' if o & 0x80 else '+%02X=%02X') % (o & 0x7F, v)
                                    for o, v in e['pokes'])
    elif k == 'pair':
        text = 'tile pair%s: %s' % (' shifted %d' % e['shift'] if e['shift'] else '', ', '.join(
            'old queue' if t is None else 't$%02X%s at %d,%d' % (
                t['type'], ' flip%d' % t['flip'] if t['flip'] else '', t['x'], t['y'])
            for t in e['tiles']))
    elif k == 'tiles':
        text = 'tile queue %s' % ' '.join('%02X' % b for b in e['queue'])
    elif k == 'palette':
        text = 'palette %d%s' % (e['palette'], ' slow' if e['slow'] else '')
    elif k == 'start':
        text = 'start lane %d at $%02X' % (e['target'], e['index'])
    elif k == 'block':
        text = 'block %d bytes to $0200; lanes 0-3 stop' % e['size']
    elif k == 'restart':
        text = 'tiles restart'
    else:
        text = 'end' + (' of the script' if e['lane'] == LANE4 else ' of lane %s' % lane)
    return '%5d  %s  %-6s %s' % (e['tick'], lane, at, text)


# --- verify against Gearlynx -------------------------------------------------

HOOKS = (
    'HOOK add pc=07C3 tag=L max=100',
    'HOOK add pc=1766 log=$000A tag=T max=100000',
    'HOOK add pc=181C log=y,$0064 tag=S max=100000',
    'HOOK add pc=1829 tag=K max=100000',
    'HOOK add pc=1935 log=$00A3,$0028 tag=Q max=100000',
)
TRACE_TAG = re.compile(r'tag=(\w+)')


def gear_run(s, play_ticks):
    """Start stage s in Gearlynx with the hooks set before load_stage, run
    play_ticks ticks with no input and nodamage, and return its trace."""
    import goz_cheats
    import goz_start
    call = goz_start.call

    def hooks():
        call('HOOK clear')
        call('WATCH clear')
        for h in HOOKS:
            call(h)

    seq = int(re.search(r'seq=(\d+)', call('STATUS')[0]).group(1))
    goz_start.start(s, setup=hooks)
    for line in goz_cheats.gear_lines(['nodamage']):
        call(line)
    call('INPUT hold=-')
    left = play_ticks
    while left > 0:
        n = min(left, 500)
        head, _ = call('STEP ticks=%d max=120' % n, wait_s=600.0)
        left -= n
        if 'stop=no-tick' in head:
            break
    lines = []
    while True:
        head, body = call('TRACE n=100000 since=%d' % seq, wait_s=60.0)
        body = [l for l in body if l.startswith('#')]
        if not body:
            break
        lines += body
        seq = int(body[-1][1:].split()[0])
    call('HOOK clear')
    call('PATCH clear')
    return lines


def parse_trace(lines):
    """-> gate {tick: $0A}, spawns [(tick, lane, type, ok)], pairs [(tick, side,
    queue_at)], up to a second load_stage: a lost life reloads the stage."""
    tick = 0
    gate = {}
    spawns = []
    pairs = []
    loads = 0
    for l in lines:
        m = TRACE_TAG.search(l)
        if not m:
            continue
        vals = re.findall(r'(\S+)=\$([0-9A-Fa-f]+)', l)
        v = {k: int(x, 16) for k, x in vals}
        tag = m.group(1)
        if tag == 'L':
            loads += 1
            if loads > 1:
                break
        elif tag == 'T':
            tick += 1
            gate[tick] = v.get('$000A', 0)
        elif tag == 'S':
            spawns.append([tick, v.get('$0064'), v.get('y'), False])
        elif tag == 'K' and spawns:
            spawns[-1][3] = True
        elif tag == 'Q':
            pairs.append((tick, v.get('$00A3'), v.get('$0028')))
    return gate, spawns, pairs


def verify(rom, s, play_ticks):
    h = rom.stage_header(s)
    first = h['roll99'] + 5
    lines = gear_run(s, play_ticks)
    gate, got, got_q = parse_trace(lines)
    if not gate:
        raise goz_rom.RomError('no trace: is Gearlynx the Debug build, and its agent up?')
    last = max(gate)
    fails = {(t, lane) for t, lane, typ, ok in got if not ok}
    sim = Sim(rom, s, gate=lambda t: gate.get(t, 0), fails=fails)
    ev = sim.run(ticks=last)
    want = [(e['tick'], e['lane'], e['type']) for e in ev if e['kind'] == 'spawn']
    have = [(t, lane, typ) for t, lane, typ, ok in got]
    want_q = [(e['tick'], side) for e in ev if e['kind'] == 'pair' for side in (0, 4)]
    have_q = [(t, side) for t, side, at in got_q]
    gated = sorted(t for t, g in gate.items() if g & 1)
    print('%s: %d ticks traced (the first drawn is %d), %d script spawns, %d failed, '
          'script stopped by $0A from tick %s' % (
              rom.stage_name(s), last, first, len(have), len(fails), gated[0] if gated else '-'))
    ok = True
    for name, a, b in (('spawns', want, have), ('tiles', want_q, have_q)):
        n = min(len(a), len(b))
        bad = next((i for i in range(n) if a[i] != b[i]), None)
        if bad is None and len(a) == len(b):
            print('  %-6s %d match' % (name, len(a)))
            continue
        ok = False
        i = bad if bad is not None else n
        print('  %-6s differ at #%d: timeline %s, Gearlynx %s (%d vs %d)' % (
            name, i, a[i] if i < len(a) else 'none', b[i] if i < len(b) else 'none', len(a), len(b)))
    return ok


# --- commands -----------------------------------------------------------------

def cmd_list(rom, a):
    print('\n'.join(listing(rom, rom.stage_by_name(a.stage))))


def cmd_timeline(rom, a):
    s = rom.stage_by_name(a.stage)
    sim = Sim(rom, s)
    first = rom.stage_header(s)['roll99'] + 5
    print('%s: tick 1 is the first pre-roll tick, %d the first drawn' % (rom.stage_name(s), first))
    print(' tick  L  at     what')
    for e in sim.run(ticks=a.ticks or 20000):
        if e['kind'] == 'pair' and not a.tiles:
            continue
        print(describe(rom, e))


def cmd_summary(rom, a):
    print('  S   name      ticks  spawns  lanes  portals')
    for s in range(goz_rom.STAGE_COUNT):
        ev = Sim(rom, s).run()
        sp = [e for e in ev if e['kind'] == 'spawn']
        lanes = sorted({e['lane'] for e in sp})
        dests = [rom.stage_name(v) for e in sp if e['type'] == 0x09
                 for o, v in e['pokes'] if o == 0x20]
        print(' $%02X  %-8s  %5d  %6d  %-5s  %s' % (
            s, rom.stage_name(s), ev[-1]['tick'], len(sp), ''.join(map(str, lanes)),
            ' '.join(dests)))


def cmd_verify(rom, a):
    s = rom.stage_by_name(a.stage)
    ticks = a.ticks or (Sim(rom, s).run()[-1]['tick'] + 20)
    if not verify(rom, s, ticks):
        sys.exit(1)


def main():
    ap = argparse.ArgumentParser(description='Read a GOZ stage pack.')
    ap.add_argument('--rom', default=goz_rom.DEFAULT_ROM)
    sub = ap.add_subparsers(dest='cmd', required=True)
    for name in ('list', 'timeline', 'verify'):
        p = sub.add_parser(name)
        p.add_argument('stage')
        if name != 'list':
            p.add_argument('--ticks', type=int)
        if name == 'timeline':
            p.add_argument('--tiles', action='store_true', help='also each tile pair')
    sub.add_parser('summary')
    a = ap.parse_args()
    try:
        globals()['cmd_' + a.cmd](goz_rom.Rom(a.rom), a)
    except goz_rom.RomError as e:
        sys.exit('goz_stage: %s' % e)


if __name__ == '__main__':
    main()
