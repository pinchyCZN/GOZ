#!/usr/bin/env python3
"""OURS. Record a play session in Gearlynx, then replay it into Gearlynx
and the port in lockstep, a tick at a time, and report where they part.

    py -3.10 tools/goz_sync.py record start NAME [--screens | --reset]
    py -3.10 tools/goz_sync.py record stop [NAME]
    py -3.10 tools/goz_sync.py run NAME [--ticks N] [--resync] [--all]
                                        [--types T,..] [--skip-types T,..]
                                        [--mask LO-HI ...] [--quiet]
                                        [--no-calls] [--alias NAME=HEX ...]
    py -3.10 tools/goz_sync.py goto NAME TICK

A capture is a directory, captures/NAME/ (gitignored):

    start.state  Gearlynx's state at a tick boundary
    start.bin    its 64 KiB RAM there, what the port loads
    input.txt    "TICK KEYS" whenever the keys change - the INPUT
                 script format, counted in ticks from start
    run/         what run leaves behind (below)

RECORD. start holds Gearlynx, steps it to the next tick boundary, saves
start.state and start.bin, hooks the tick pc ($0515) to log $FCB0 and
$FCB1 and the player's pad reads to log $FCB0, and lets it run: play
with the keyboard. stop holds it again and turns the hooks' trace lines
into input.txt. The hooks' tag is goz_sync:NAME, so stop finds the
recording's name in Gearlynx itself and needs no NAME; one recording
runs at a time, and a NAME is at most 14 characters (letters, digits, -
and _).

--screens records with the tick pcs $0515, $0F9D, $0FAE and $0C9D
(below), so a pass of a screen loop (game over, dock, intros, fades:
FUN_0f9d; menu and password: FUN_0fae, its own copy of the pass) is a
tick as well as a pass of play; start.txt keeps the list ("tick pcs
0515,0F9D,0FAE,0C9D") and every replay sets Gearlynx's TICK from it.
A capture without the line ticks at $0515 alone.

--reset is --screens from power-on: Gearlynx is RESET with every cheat
off and run to the menu's first pass ($0FAE, stage 4), and start.txt
says "host menu", which tells the port (LOADRAM host=, goz_test) the
screen loop its start.bin is in - RAM does not hold it. The menu, the
spaceman's portal intro, the brain, the dock and the first stage are
then one recording. In the screen loops the keys are what the menu and
the intros read ($0C70, $0C84, $0CAF, $0CCD) where they read them.

$0C9D is the menu's wait for every key up after A or B, a tight loop
with no pass; the port's JOY_REL phase is one iteration of it a tick.
Replay changes keys only at a tick, so the wait is a tick pc, but the
recording hook there logs only the iteration that sees the keys up: a
held wait replays as no iterations, which neither program can tell.

A tick's keys are what the game READ, not what the pad held at the
tick's top: Gearlynx changes the pad between frames, and the player's
reads come a frame or two after $0515 on most ticks. The direction
bits (4-7) come from the read at $2DCF, the A, B and option bits (0-3)
from the one at $2E27; a tick without that read keeps the $0515 bits,
and $FCB1 is always $0515's. The fire check at $2EF2 reads $FCB0 again
later in some ticks; where its A bit is not the tick's, input.txt's
header counts the tick as split, since replay holds one value for the
whole tick. Do not pause the game or load a state while recording. The
trace ring holds 131072 lines, about 30 minutes of play at ~3 a tick.

RUN. Gearlynx loads start.state, the port loads start.bin, the test
cheats whose bytes stand in start.bin are turned on in both and every
other one off (tools/goz_cheats.py; the port's own default has god mode
on, which makes every touch test miss), and each tick
both get the tick's keys and STEP ticks=1. Then both GOZ reports
(goz_report.c, in both programs) and both RAM dumps are compared, with
the ranges of goz_pc/goz_noise.h masked, and every frame buffer
Gearlynx's VIDBAS/DISPADR pointed at. The first tick that differs is reported field by field and
the run stops. --all keeps going without touching either program;
--resync instead loads Gearlynx's RAM into the port after every
differing tick, so each later report is ONE TICK of port logic from
identical RAM - the mode for finding bugs past the first one.
--resync clears the port's dock state machines on every load
(goz_load_dump), so it is not a test of docking.

THE PORT KEEPS SOME HARDWARE REGISTERS IN C. Guest RAM is g_ram
(goz_pc/goz_ram.h), but goz.c's DAT_xxxx globals for Suzy and Mikey
registers that goz_sync_to_ram and goz_sync_from_ram do not copy are
read by name (tools/portsym.py) every tick. Where goz.c uses only the
DAT_ global, its value replaces the port dump's stale byte before the
compare. Where goz.c also reads g_ram[] at that address, the byte
differs only if neither copy matches Gearlynx, and the report shows
both. Every load - start, --resync, goto - writes Gearlynx's bytes
into those globals as well as g_ram, so both copies start equal.

CALLS. Both programs count calls each tick (README-agent 8.3): the port
per goz.c function, Gearlynx per guest pc, and apart the pcs its AI
dispatch JMP ($2D) at $165F lands on. A port function is compared with
Gearlynx's count at the guest address its name carries (FUN_1662 ->
$1662; for an ai_ function in the stage overlay only its dispatch
landings, since other code may run through that address), plus the dispatch
landings at the AI entry, in the start's type table, of every type
FUN_165f's switch runs it for. The name's address no longer counts for
a function when another function's type has its AI entry there
(ai_column_7f96 in NERB, whose $7F96 is the dragon's). --alias
NAME=HEX adds an address: a type the stage loads after the start
lands where the start's table does not say. An entry that is a JMP
stub to the name's address is not counted - that address's count has the
call already - and an address with its own FUN_xxxx belongs to that
function, not to a wrapper named for it (ai_pipe_1fe9 calls FUN_1fe9).
A function at $6000 and up (the stage overlay) that the port ran and
Gearlynx never entered is listed as reached elsewhere - another stage's
overlay put it at a different address - and is not a difference. One
the port never ran whose address Gearlynx executed is listed as other
overlay code at the address. CALL_NOISE is left out, as NOISE is from
RAM. A tick whose only difference is in its calls is reported but does
not stop the run or resync; the summary counts those ticks. --no-calls
skips it.

A death, dock or portal sequence runs its own loop and never reaches
the tick pc: when Gearlynx stops producing ticks, the run ends there
and reports what it compared.

--types 67,01 compares only pool objects of those types (hex; the
player is $01); --skip-types leaves those out. A slot counts as its
type in either program. RAM outside the pool is always compared; the
free-slot count ($36, GOZ free= and objs=) is not, since a filtered-out
object being freed changes it.

At the stopping tick run/ holds:

    pre.state  pre.bin       both programs' start of that tick
    gear.bin   port.bin      their RAM after it (port.bin with its
                             C copies in)
    gear.goz   port.goz      their GOZ reports after it

which is the place to look with WATCH: STATE load pre.state in
Gearlynx, LOADRAM pre.bin in the port, INPUT hold= the tick's keys,
STEP ticks=1 in each.

GOTO brings Gearlynx (only) to the start of TICK of the replay and
leaves it held there, and loads its RAM into the port if one is up.

Gearlynx must already be running with its agent (the build from MSVC is
fine); the port is launched if its agent does not answer. RUN THIS FROM
POWERSHELL - the sandboxed Bash cannot see \\\\.\\pipe\\.
"""
import os
import re
import shutil
import subprocess
import sys
import time

import calls
import gearctl
import goz_cheats
import goz_types
import portsym

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
CAPTURES = os.path.join(ROOT, 'captures')
GEAR = gearctl.PIPES['gear']
PORT = gearctl.PIPES['port']
TICK_PC = 0x0515
SCREEN_TICK_PCS = (0x0515, 0x0F9D, 0x0FAE, 0x0C9D)
KEY_UP_PCS = (0x0C9D,)
MENU_PC = 0x0FAE
SCREEN_READ_PCS = (0x0C70, 0x0C84, 0x0CAF, 0x0CCD)
DIR_PC = 0x2DCF
BUTTON_PC = 0x2E27
FIRE_PC = 0x2EF2
TAG = 'goz_sync'
NAME_MAX = 14
RING = 131072

KEYS = (('up', 0x40, 0), ('down', 0x80, 0), ('left', 0x10, 0), ('right', 0x20, 0),
        ('a', 0x01, 0), ('b', 0x02, 0), ('opt1', 0x08, 0), ('opt2', 0x04, 0),
        ('pause', 0, 0x01))

def read_noise():
    """goz_pc/goz_noise.h's list: [(lo, hi, why)]."""
    src = open(os.path.join(ROOT, 'goz_pc', 'goz_noise.h'), encoding='latin-1').read()
    return [(int(lo, 16), int(hi, 16), why) for lo, hi, why in
            re.findall(r'N\((0x[0-9a-fA-F]+), (0x[0-9a-fA-F]+), "([^"]*)"\)', src)]


NOISE = read_noise()
FB_BYTES = 8160

OVERLAY = 0x6000
CALL_NOISE = [(0x3700, 0x40ff, 'music and sound engine: per video frame in the guest')]

POOL_BASE, OBJ_SIZE, POOL_END = 0x4450, 0x27, 0x62c8
OBJ_FIELDS = {0x00: 'ctl0', 0x01: 'ctl1', 0x02: 'type', 0x03: 'next', 0x04: 'next+1',
              0x05: 'img', 0x06: 'img+1', 0x07: 'x', 0x08: 'x+1', 0x09: 'y',
              0x0a: 'y+1', 0x0b: 'hsize', 0x0c: 'hsize+1', 0x0d: 'vsize',
              0x0e: 'vsize+1', 0x1f: 'st'}


class SyncError(Exception):
    pass


def port_source():
    """goz.c's text with each goz_pc file it #includes spliced in, so code
    moved into an included file (goz_actors.c) still counts as goz.c's."""
    base = os.path.join(ROOT, 'goz_pc')

    def expand(m):
        p = os.path.join(base, m.group(1))
        return open(p, encoding='latin-1').read() if os.path.isfile(p) else m.group(0)

    src = open(os.path.join(base, 'goz.c'), encoding='latin-1').read()
    return re.sub(r'^#include "([^"]+\.c)"[^\n]*$', expand, src, flags=re.M)


def c_only(src):
    """DAT_ globals goz.c declares but neither goz_sync_to_ram nor
    goz_sync_from_ram copies: the port's dump of them may be stale."""
    decl = set(int(m, 16) for m in re.findall(
        r'^(?:u8|s8|u16|s16|byte|char|ushort|short)\s+_?DAT_([0-9a-f]{4})\s*;', src, re.M))
    synced = set()
    for name in ('goz_sync_to_ram', 'goz_sync_from_ram'):
        i = src.index('\nvoid %s(void)\n{' % name)
        body = src[i:src.index('\n}\n', i)]
        synced |= set(int(m, 16) for m in re.findall(r'g_ram\[0x([0-9a-f]+)\]', body))
    return decl - synced


class CVars:
    """The c_only() globals goz.c uses, read and written by name. live is
    'c' when goz.c uses only DAT_xxxx, 'both' when it also reads g_ram[]
    there. One that goz.c never uses is left out: g_ram is all there is."""

    def __init__(self, syms):
        src = port_source()
        code = portsym.strip_comments(src)
        self.vars = []
        for a in sorted(c_only(src)):
            name = 'DAT_%04x' % a
            v = syms.by_name.get(name)
            if not v or v[0].kind != 'int' or not v[0].scalar():
                continue
            if len(re.findall(r'\b%s\b' % name, code)) < 2:
                continue
            direct = re.search(r'g_ram\[(?:\(ushort\))?\s*0x0*%x\s*\]' % a, code, re.I)
            self.vars.append((a, v[0], 'both' if direct else 'c'))
        self.clusters = []
        for var in sorted(self.vars, key=lambda v: v[1].addr):
            s = var[1]
            if self.clusters and s.addr - self.clusters[-1][1] < 512:
                self.clusters[-1][1] = max(self.clusters[-1][1], s.addr + s.size)
                self.clusters[-1][2].append(var)
            else:
                self.clusters.append([s.addr, s.addr + s.size, [var]])

    def _peek(self, lo, hi):
        _, body = call(PORT, 'PEEK addr=%08x len=%d' % (lo, hi - lo))
        return bytes.fromhex(body[0])

    def read(self):
        """{guest addr: (byte, Sym, live)} - the port's C copies."""
        out = {}
        for lo, hi, members in self.clusters:
            data = self._peek(lo, hi)
            for a, s, live in members:
                for i in range(s.size):
                    out[a + i] = (data[s.addr - lo + i], s, live)
        return out

    def write(self, ram):
        """Set every C copy from a 64 KiB dump; the port must be held."""
        for lo, hi, members in self.clusters:
            data = bytearray(self._peek(lo, hi))
            for a, s, _ in members:
                data[s.addr - lo:s.addr - lo + s.size] = ram[a:a + s.size]
            call(PORT, 'POKE addr=%08x hex=%s' % (lo, data.hex()))

    @staticmethod
    def apply(ga, pa, cv):
        """The port dump with its C copies in, and a note per address."""
        pa, notes = bytearray(pa), {}
        for a, (b, s, live) in cv.items():
            if live == 'c':
                pa[a] = b
                notes[a] = '(C %s)' % s.name
            elif pa[a] != ga[a]:
                if b == ga[a]:
                    pa[a] = b
                else:
                    notes[a] = '(C %s=$%02x, g_ram=$%02x)' % (s.name, b, pa[a])
        return pa, notes


class CallCounts:
    """Which Gearlynx pcs each port goz.c function is compared with."""

    def __init__(self, syms, aliases, ram):
        src = port_source()
        cases = dispatch_cases(src, ram)
        owner = {a: n for n, addrs in cases.items() for a in addrs}
        self.addrs = {}
        for name, v in syms.by_name.items():
            ga = calls.guest_of(name)
            if not v[0].func or v[0].obj != 'goz' or ga is None:
                continue
            if any(lo <= ga <= hi for lo, hi, _ in CALL_NOISE):
                continue
            own = set() if owner.get(ga, name) != name else {ga}
            self.addrs[name] = own | cases.get(name, set())
        routines = {calls.guest_of(n) for n in self.addrs if n.startswith('FUN_')}
        for name, addrs in self.addrs.items():
            if not name.startswith('FUN_'):
                addrs -= routines
        self.addrs = {n: a for n, a in self.addrs.items() if a}
        for name, addr in aliases:
            if name not in self.addrs:
                raise SyncError('--alias %s: not a goz.c function with a guest address' % name)
            self.addrs[name].add(addr)

    def start(self):
        call(GEAR, 'CALLS on clear')
        call(PORT, 'CALLS on clear')

    def stop(self):
        call(GEAR, 'CALLS off')
        call(PORT, 'CALLS off')

    @staticmethod
    def landings(addrs, own, ram):
        """The cases whose dispatch landings count: not own, whose plain
        count is taken, nor a JMP stub to own, already counted there."""
        return {a for a in addrs if a != own and not (
            own in addrs and ram[a] == 0x4c and (ram[a + 1] | ram[a + 2] << 8) == own)}

    def take(self, syms, ram):
        """Both programs' counts since the last take, as report lines,
        and how many functions differ. ram is Gearlynx's, for the stubs."""
        _, body = call(GEAR, 'CALLS list')
        call(GEAR, 'CALLS clear')
        gear, disp = {}, {}
        for line in body:
            w = words(line)
            if 'pc' in w:
                gear[int(w['pc'], 16)] = int(w['n'])
            elif 'disp' in w:
                disp[int(w['disp'], 16)] = int(w['n'])
        _, body = call(PORT, 'CALLS list')
        call(PORT, 'CALLS clear')
        port = calls.named_counts(syms, body)
        out, other, reused, ndiff = [], [], [], 0
        for name in sorted(self.addrs, key=lambda n: calls.guest_of(n)):
            pn = port.get(name, 0)
            own = calls.guest_of(name)
            src = disp if own >= OVERLAY and name.startswith('ai_') else gear
            gn = src.get(own, 0) if own in self.addrs[name] else 0
            gn += sum(disp.get(a, 0) for a in self.landings(self.addrs[name], own, ram))
            if pn == gn:
                continue
            where = ' '.join('$%04x' % a for a in sorted(self.addrs[name]))
            if gn == 0 and min(self.addrs[name]) >= OVERLAY:
                other.append('%s %d' % (name, pn))
                continue
            if pn == 0 and min(self.addrs[name]) >= OVERLAY:
                reused.append('%s %d' % (name, gn))
                continue
            ndiff += 1
            out.append('  call %-28s gear=%-4d port=%-4d %s' % (name, gn, pn, where))
        if other:
            out.append('  (reached elsewhere: %s)' % ', '.join(other))
        if reused:
            out.append('  (other overlay code at the address: %s)' % ', '.join(reused))
        return out, ndiff


def dispatch_cases(src, ram=None):
    """{function: {AI entries}}: for each type FUN_165f's switch runs
    one function for, that type's AI entry in ram's type table. An entry
    two functions share belongs to neither."""
    if ram is None:
        return {}
    by_addr = {}
    for t, fns in goz_types.port_dispatch(src).items():
        a = type_ai(ram, t)
        if a is not None and len(fns) == 1:
            by_addr.setdefault(a, set()).add(fns[0])
    out = {}
    for a, names in by_addr.items():
        if len(names) == 1:
            out.setdefault(names.pop(), set()).add(a)
    return out


def type_ai(ram, t):
    """Type t's AI entry in a RAM image's type table, or None."""
    rec = ram[0x4314 + 2 * t] | ram[0x4315 + 2 * t] << 8
    if not 0x4000 <= rec < 0xa000:
        return None
    return ram[rec + 2] | ram[rec + 3] << 8


def call(pipe, line, wait_s=5.0):
    head, body = gearctl.send(line, wait_s=wait_s, pipe=pipe)
    if not head.startswith('OK'):
        who = 'gear' if pipe == GEAR else 'port'
        raise SyncError('%s: %s -> %s' % (who, line, head))
    return head, body


def words(head):
    """key=value words of a reply head."""
    out = {}
    for w in head.split():
        if '=' in w:
            k, _, v = w.partition('=')
            out[k] = v
    return out


def keys_text(fcb0, fcb1):
    names = [n for n, j, s in KEYS if (j and fcb0 & j) or (s and fcb1 & s)]
    return ','.join(names) or '-'


def cap_dir(name, make=False):
    d = os.path.join(CAPTURES, name)
    if make:
        os.makedirs(d, exist_ok=True)
    elif not os.path.isdir(d):
        raise SyncError('no capture %s' % d)
    return d


def hold_gear():
    call(GEAR, 'PAUSE')


def capture_tick_pcs(d):
    """The capture's tick pcs: start.txt's "tick pcs" line, else $0515."""
    p = os.path.join(d, 'start.txt')
    if os.path.exists(p):
        for line in open(p):
            if line.startswith('tick pcs '):
                return [int(x, 16) for x in line.split()[2].split(',')]
    return [TICK_PC]


def tick_max(d):
    """Frames a tick may take: 120 in play, where a longer one is a death,
    dock or portal; a --screens capture also waits through a stage load."""
    return 1800 if len(capture_tick_pcs(d)) > 1 else 120


def gear_tick_pcs(pcs):
    call(GEAR, 'TICK pc=%s' % ','.join('%04X' % pc for pc in pcs))


def to_boundary():
    """Gearlynx held at the start of a tick."""
    head, _ = call(GEAR, 'STEP ticks=1 max=120', wait_s=30)
    if words(head).get('stop') != 'done':
        raise SyncError('no tick boundary (is the game in play?): %s' % head)


# ---- record ---------------------------------------------------------

def recordings():
    """{name: [hook ids]} for the recording hooks Gearlynx holds."""
    out = {}
    for line in call(GEAR, 'HOOK list')[1]:
        tag = words(line).get('tag', '')
        if tag.startswith(TAG + ':'):
            out.setdefault(tag[len(TAG) + 1:], []).append(words(line)['id'])
    return out


def to_menu():
    """Gearlynx reset, cheats off, held at the menu's first pass ($0FAE)."""
    call(GEAR, 'PATCH clear')
    call(GEAR, 'RESET')
    head, _ = call(GEAR, 'RUN_TO pc=%04X max=1800' % MENU_PC, wait_s=60)
    if words(head).get('reached') == '0' or words(head).get('pc') != '$%04x' % MENU_PC:
        raise SyncError('the menu ($%04X) was not reached after RESET: %s' % (MENU_PC, head))
    head, _ = call(GEAR, 'GOZ')
    if words(head).get('stage') != '$04':
        raise SyncError('at $%04X but stage $2F is not 4 (the menu): %s' % (MENU_PC, head))


def record_start(name, screens=False, reset=False):
    if not re.fullmatch(r'[A-Za-z0-9_-]{1,%d}' % NAME_MAX, name):
        raise SyncError('NAME is 1-%d letters, digits, - or _' % NAME_MAX)
    other = [n for n in recordings() if n != name]
    if other:
        raise SyncError('recording %s is running - record stop first' % other[0])
    d = cap_dir(name, make=True)
    screens = screens or reset
    pcs = list(SCREEN_TICK_PCS) if screens else [TICK_PC]
    hold_gear()
    call(GEAR, 'INPUT stop')
    gear_tick_pcs(pcs)
    if reset:
        to_menu()
    else:
        to_boundary()
    call(GEAR, 'STATE save path="%s"' % os.path.join(d, 'start.state'))
    call(GEAR, 'DUMPRAM path="%s"' % os.path.join(d, 'start.bin'))
    for hooks in recordings().values():
        for hook in hooks:
            call(GEAR, 'HOOK del id=%s' % hook)
    head, _ = call(GEAR, 'STATUS')
    seq = int(words(head).get('seq', 0))
    for pc in pcs:
        call(GEAR, 'HOOK add pc=%04x%s log=$fcb0,$fcb1 max=1000000 tag=%s:%s'
             % (pc, ' when=$fcb0==0' if pc in KEY_UP_PCS else '', TAG, name))
    if screens:
        with open(os.path.join(d, 'start.txt'), 'w', newline='\n') as f:
            f.write('tick pcs %s\n' % ','.join('%04X' % pc for pc in pcs))
            if reset:
                f.write('host menu\nmade by goz_sync.py record start --reset\n')
    for pc in (DIR_PC, BUTTON_PC, FIRE_PC) + (SCREEN_READ_PCS if screens else ()):
        call(GEAR, 'HOOK add pc=%04x log=$fcb0 max=1000000 tag=%s:%s' % (pc, TAG, name))
    with open(os.path.join(d, 'record.txt'), 'w') as f:
        f.write('seq %d\n' % seq)
    call(GEAR, 'CONTINUE')
    print('recording %s from seq %d - play in Gearlynx, then:' % (d, seq))
    print('    py -3.10 tools/goz_sync.py record stop')


def record_stop(name=None):
    live = recordings()
    if name is None:
        if not live:
            raise SyncError('no recording is running in Gearlynx (its hook is gone '
                            'if Gearlynx was restarted)')
        if len(live) > 1:
            raise SyncError('several recordings are running: %s - name one'
                            % ' '.join(sorted(live)))
        name = next(iter(live))
    elif name not in live:
        raise SyncError('%s is not recording%s' % (
            name, ' - running: %s' % ' '.join(sorted(live)) if live else ''))
    tag = '%s:%s' % (TAG, name)
    d = cap_dir(name)
    pcs = capture_tick_pcs(d)
    seq0 = int(open(os.path.join(d, 'record.txt')).read().split()[1])
    hold_gear()
    head, _ = call(GEAR, 'STATUS')
    n = int(words(head).get('seq', 0)) - seq0
    for hook in live[name]:
        call(GEAR, 'HOOK del id=%s' % hook)
    if n > RING:
        raise SyncError('%d trace lines since start, the ring holds %d - the start of '
                        'the recording is lost; record a shorter session' % (n, RING))
    _, body = call(GEAR, 'TRACE n=%d since=%d' % (n, seq0), wait_s=120)
    rows = []
    for l in body:
        w = words(l)
        if not l.startswith('#') or w.get('tag') != tag:
            continue
        pc, v = int(w['pc'][1:], 16), int(w['$fcb0'][1:], 16)
        if pc in pcs:
            rows.append({'f': int(w['f']), 'top': v, 'sw': int(w['$fcb1'][1:], 16), 'fire': []})
        elif rows and pc == FIRE_PC:
            rows[-1]['fire'].append(v)
        elif rows:
            rows[-1].setdefault(pc, v)
    if not rows:
        raise SyncError('no ticks recorded - was the game in play?')
    out, last, split = [], None, 0
    for t, r in enumerate(rows):
        j = r.get(DIR_PC, r['top']) & 0xf0 | r.get(BUTTON_PC, r['top']) & 0x0f
        j = next((r[pc] for pc in SCREEN_READ_PCS if pc in r), j)
        split += any((v ^ j) & 1 for v in r['fire'])
        k = keys_text(j, r['sw'])
        if k != last:
            out.append('%d %s' % (t, k))
            last = k
    with open(os.path.join(d, 'input.txt'), 'w') as f:
        f.write('# goz_sync record: %d ticks, frames %d-%d, %d split\n'
                % (len(rows), rows[0]['f'], rows[-1]['f'], split))
        f.write('\n'.join(out) + '\n')
        f.write('%d end\n' % len(rows))
    print('%s: %d ticks, %d key changes, %d split' % (os.path.join(d, 'input.txt'), len(rows), len(out), split))


def load_input(d):
    """[(tick, keys)], end tick."""
    steps, end = [], None
    for line in open(os.path.join(d, 'input.txt')):
        line = line.split('#')[0].split()
        if len(line) != 2:
            continue
        if line[1] == 'end':
            end = int(line[0])
        else:
            steps.append((int(line[0]), line[1]))
    return steps, end


def keys_at(steps, tick):
    k = '-'
    for t, keys in steps:
        if t > tick:
            break
        k = keys
    return k


# ---- the port ---------------------------------------------------------

def port_up():
    try:
        gearctl.send('STATUS', wait_s=0.3, pipe=PORT)
        return True
    except gearctl.NoAgent:
        return False


def ensure_port():
    if port_up():
        return
    r = subprocess.run([sys.executable, os.path.join(HERE, 'build.py'), 'run', 'port'])
    if r.returncode:
        raise SyncError('could not start the port')
    gearctl.send('STATUS', wait_s=20.0, pipe=PORT)


def hold_port():
    """The port paused and muted, whoever started it."""
    call(PORT, 'PAUSE')
    call(PORT, 'MUTE')


def port_send(line):
    return gearctl.send(line, pipe=PORT)


_SYMS = []


def port_syms():
    """The port's symbols, checked live once per run (README-agent 8.1)."""
    try:
        if not _SYMS:
            _SYMS.append(portsym.attach(port_send))
    except portsym.SymError as e:
        raise SyncError('port: %s' % e)
    return _SYMS[0]


def port_set(name, value):
    try:
        portsym.set_value(port_syms(), port_send, name, value)
    except portsym.SymError as e:
        raise SyncError('port %s: %s' % (name, e))


def capture_host(d):
    """The screen loop the capture starts in (start.txt "host"), or None."""
    p = os.path.join(d, 'start.txt')
    if os.path.exists(p):
        for line in open(p):
            if line.startswith('host '):
                return line.split()[1]
    return None


def port_load(path, cvars, host=None):
    """LOADRAM a dump, and its bytes into the C copies too."""
    call(PORT, 'LOADRAM path="%s"%s' % (path, ' host=%s' % host if host else ''))
    with open(path, 'rb') as f:
        cvars.write(f.read())


# ---- comparing --------------------------------------------------------

def goz(pipe):
    head, body = call(pipe, 'GOZ')
    h = {k: v for k, v in words(head).items() if k not in ('tick', 'frame', 'lines')}
    objs = {}
    for line in body:
        w = words(line)
        if 'slot' in w:
            objs[int(w['slot'])] = w
    return h, objs, [head] + body


def goz_diff(a, b, keep):
    out = []
    ha, oa, _ = a
    hb, ob, _ = b
    for k in ha:
        if keep.on and k in ('free', 'objs'):
            continue
        if ha.get(k) != hb.get(k):
            out.append('  %-6s gear=%s port=%s' % (k, ha.get(k), hb.get(k)))
    for s in sorted(set(oa) | set(ob)):
        types = set(int(o[s]['t'][1:], 16) for o in (oa, ob) if s in o)
        if not keep.types(types):
            continue
        if s not in ob:
            out.append('  slot=%03d t=%s only in gear' % (s, oa[s].get('t')))
        elif s not in oa:
            out.append('  slot=%03d t=%s only in port' % (s, ob[s].get('t')))
        else:
            for k in oa[s]:
                if oa[s][k] != ob[s].get(k):
                    out.append('  slot=%03d t=%s %-5s gear=%s port=%s'
                               % (s, oa[s].get('t'), k, oa[s][k], ob[s].get(k)))
    return out


def where(a, notes):
    if a in notes:
        return notes[a]
    if POOL_BASE <= a < POOL_END:
        s, o = divmod(a - POOL_BASE, OBJ_SIZE)
        return 'slot=%03d +%02x %s' % (s, o, OBJ_FIELDS.get(o, ''))
    return ''


def ram_diff(ga, pa, mask, keep):
    out = []
    for a in range(0x10000):
        if ga[a] != pa[a] and not mask[a]:
            if POOL_BASE <= a < POOL_END and keep.on:
                b = a - (a - POOL_BASE) % OBJ_SIZE
                if not keep.types({ga[b + 2], pa[b + 2]}):
                    continue
            out.append(a)
    return out


class Keep:
    """--types / --skip-types: which pool objects are compared."""

    def __init__(self, only, skip):
        self.only, self.skip = only, skip
        self.on = bool(only or skip)

    def types(self, ts):
        if self.only and not ts & self.only:
            return False
        return not (self.skip and ts <= self.skip)


def type_set(text):
    return set(int(t.replace('$', ''), 16) for t in text.split(',') if t)


def ram_lines(ga, pa, addrs, limit=40, notes=None):
    out = ['  $%04x gear=$%02x port=$%02x %s' % (a, ga[a], pa[a], where(a, notes or {}))
           for a in addrs[:limit]]
    if len(addrs) > limit:
        out.append('  ... %d more' % (len(addrs) - limit))
    return out


def build_mask(extra):
    mask = bytearray(0x10000)
    for lo, hi, _ in NOISE:
        mask[lo:hi + 1] = b'\1' * (hi - lo + 1)
    for lo, hi in extra:
        mask[lo:hi + 1] = b'\1' * (hi - lo + 1)
    return mask


def mask_framebuffers(mask, seen):
    _, body = call(GEAR, 'READ addr=fc08 len=2')
    vid = bytes.fromhex(body[0])
    _, body = call(GEAR, 'READ addr=fd94 len=2')
    disp = bytes.fromhex(body[0])
    for base in (vid[0] | vid[1] << 8, disp[0] | disp[1] << 8):
        if base not in seen:
            seen.add(base)
            end = min(0x10000, base + FB_BYTES)
            mask[base:end] = b'\1' * (end - base)


def parse_range(text):
    lo, _, hi = text.replace('$', '').partition('-')
    return int(lo, 16), int(hi or lo, 16)


# ---- run --------------------------------------------------------------

def start_both(d):
    hold_gear()
    call(GEAR, 'INPUT stop')
    call(GEAR, 'STATE load path="%s"' % os.path.join(d, 'start.state'))
    gear_tick_pcs(capture_tick_pcs(d))
    ensure_port()
    hold_port()
    call(PORT, 'INPUT stop')
    cvars = CVars(port_syms())
    names = capture_cheats(d)
    gear_cheats(names)
    port_load(os.path.join(d, 'start.bin'), cvars, capture_host(d))
    port_cheats(names)
    return cvars


def capture_cheats(d):
    """The cheats a capture's start holds (tools/goz_cheats.py)."""
    return goz_cheats.in_ram(open(os.path.join(d, 'start.bin'), 'rb').read())


def gear_cheats(names):
    """Gearlynx's PATCH list as exactly `names`, so a cheat of one run
    is never left on for the next."""
    for line in goz_cheats.gear_lines(names):
        call(GEAR, line)


def port_cheats(names):
    """Each cheat's port variable on or off. The port's G key and the
    agent can leave one changed, so every one is set."""
    for var, value in goz_cheats.port_values(names):
        port_set(var, value)
    print('cheats in both: %s' % (', '.join(names) or 'none'))


def run(name, args):
    d = cap_dir(name)
    steps, end = load_input(d)
    ticks, resync, keep, quiet, extra = end, False, False, False, []
    only, skip, use_calls, aliases = set(), set(), True, []
    rest = list(args)
    while rest:
        a = rest.pop(0)
        if a == '--ticks':
            ticks = int(rest.pop(0))
        elif a == '--resync':
            resync = True
        elif a == '--all':
            keep = True
        elif a == '--quiet':
            quiet = True
        elif a == '--mask':
            extra.append(parse_range(rest.pop(0)))
        elif a == '--types':
            only = type_set(rest.pop(0))
        elif a == '--skip-types':
            skip = type_set(rest.pop(0))
        elif a == '--no-calls':
            use_calls = False
        elif a == '--alias':
            name, _, addr = rest.pop(0).partition('=')
            aliases.append((name, int(addr.replace('$', ''), 16)))
        else:
            raise SyncError('unknown option %s' % a)
    if ticks is None:
        raise SyncError('input.txt has no end line; give --ticks')
    out = os.path.join(d, 'run')
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    tmp = {k: os.path.join(out, '_%s' % k) for k in
           ('gear.bin', 'port.bin', 'pre.bin', 'pre.state')}

    sel = Keep(only, skip)
    if sel.on:
        extra.append((0x0036, 0x0036))
    mask = build_mask(extra)
    seen = set()
    cvars = start_both(d)
    mask_framebuffers(mask, seen)
    call(PORT, 'DUMPRAM path="%s"' % tmp['port.bin'])
    start = open(os.path.join(d, 'start.bin'), 'rb').read()
    loaded = open(tmp['port.bin'], 'rb').read()
    bad = ram_diff(start, loaded, mask, Keep(set(), set()))
    if bad:
        print('the port changed the dump on LOADRAM (%d bytes):' % len(bad))
        print('\n'.join(ram_lines(start, loaded, bad, 20)))
    shutil.copy(os.path.join(d, 'start.bin'), tmp['pre.bin'])
    counts = CallCounts(port_syms(), aliases, start) if use_calls else None
    if counts:
        counts.start()

    held, diverged, call_only, t0 = None, [], [], time.time()
    for tick in range(ticks):
        keys = keys_at(steps, tick)
        if keys != held:
            call(GEAR, 'INPUT hold=%s' % keys)
            call(PORT, 'INPUT hold=%s' % keys)
            held = keys
        call(GEAR, 'STATE save path="%s"' % tmp['pre.state'])
        head, _ = call(GEAR, 'STEP ticks=1 max=%d' % tick_max(d), wait_s=60)
        if words(head).get('stop') == 'no-tick':
            print('tick %d: Gearlynx left the main loop (a death, dock or portal '
                  'sequence) - the capture ends here' % tick)
            tick -= 1
            break
        if words(head).get('stop') != 'done':
            raise SyncError('tick %d: Gearlynx did not finish a tick: %s' % (tick, head))
        call(PORT, 'STEP ticks=1')
        mask_framebuffers(mask, seen)
        call(GEAR, 'DUMPRAM path="%s"' % tmp['gear.bin'])
        call(PORT, 'DUMPRAM path="%s"' % tmp['port.bin'])
        ga = open(tmp['gear.bin'], 'rb').read()
        pa, notes = CVars.apply(ga, open(tmp['port.bin'], 'rb').read(), cvars.read())
        g, p = goz(GEAR), goz(PORT)
        gd, rd = goz_diff(g, p, sel), ram_diff(ga, pa, mask, sel)
        cd, nc = counts.take(port_syms(), ga) if counts else ([], 0)
        if nc and not (gd or rd):
            call_only.append(tick)
            if not quiet:
                print('tick %d keys=%s: RAM matches, %d functions ran a different number'
                      ' of times' % (tick, keys, nc))
                print('\n'.join(cd))
        if gd or rd:
            first = gd[0] if gd else ram_lines(ga, pa, rd, 1, notes)[0]
            diverged.append((tick, keys, len(gd), len(rd), nc, first.strip()))
            if not diverged[1:] or not quiet:
                print('tick %d keys=%s: %d GOZ fields, %d RAM bytes, %d calls differ'
                      % (tick, keys, len(gd), len(rd), nc))
                print('\n'.join(gd + ram_lines(ga, pa, rd, notes=notes) + cd))
            if len(diverged) == 1:
                shutil.copy(tmp['pre.bin'], os.path.join(out, 'pre.bin'))
                shutil.copy(tmp['pre.state'], os.path.join(out, 'pre.state'))
                shutil.copy(tmp['gear.bin'], os.path.join(out, 'gear.bin'))
                with open(os.path.join(out, 'port.bin'), 'wb') as f:
                    f.write(pa)
                with open(os.path.join(out, 'gear.goz'), 'w') as f:
                    f.write('\n'.join(g[2]) + '\n')
                with open(os.path.join(out, 'port.goz'), 'w') as f:
                    f.write('\n'.join(p[2]) + '\n')
                with open(os.path.join(out, 'tick.txt'), 'w') as f:
                    f.write('tick %d keys %s\n' % (tick, keys))
            if resync:
                port_load(tmp['gear.bin'], cvars)
            elif not keep:
                break
        shutil.copy(tmp['gear.bin'], tmp['pre.bin'])
    if counts:
        counts.stop()
    for k in tmp:
        if os.path.exists(tmp[k]):
            os.remove(tmp[k])
    secs = time.time() - t0
    n = tick + 1
    if call_only:
        print('%d ticks matched in RAM but not in calls, first at tick %d'
              % (len(call_only), call_only[0]))
    if not diverged:
        print('%d ticks, no RAM or GOZ difference (%.1f s)' % (n, secs))
        return 0
    print('%d ticks run, %d differ, first at tick %d (%.1f s); run/ holds that tick'
          % (n, len(diverged), diverged[0][0], secs))
    if len(diverged) > 1:
        for tick, keys, ng, nr, nc, first in diverged:
            print('  tick %5d %-12s goz=%-3d ram=%-4d calls=%-3d %s'
                  % (tick, keys, ng, nr, nc, first))
    return 1


def goto(name, tick):
    d = cap_dir(name)
    steps, _ = load_input(d)
    hold_gear()
    call(GEAR, 'INPUT stop')
    call(GEAR, 'STATE load path="%s"' % os.path.join(d, 'start.state'))
    gear_tick_pcs(capture_tick_pcs(d))
    names = capture_cheats(d)
    gear_cheats(names)
    held = None
    for t in range(tick):
        keys = keys_at(steps, t)
        if keys != held:
            call(GEAR, 'INPUT hold=%s' % keys)
            held = keys
        head, _ = call(GEAR, 'STEP ticks=1 max=%d' % tick_max(d), wait_s=60)
        if words(head).get('stop') != 'done':
            raise SyncError('tick %d: %s' % (t, head))
    keys = keys_at(steps, tick)
    call(GEAR, 'INPUT hold=%s' % keys)
    print('Gearlynx held at the start of tick %d; its keys: %s' % (tick, keys))
    if port_up():
        path = os.path.join(d, 'goto.bin')
        call(GEAR, 'DUMPRAM path="%s"' % path)
        hold_port()
        port_load(path, CVars(port_syms()))
        call(PORT, 'INPUT hold=%s' % keys)
        port_cheats(names)
        print('the port loaded the same RAM (%s)' % path)
    return 0


def main(argv):
    try:
        if len(argv) in (3, 4) and argv[0] == 'record' and argv[1] == 'start' and (
                len(argv) == 3 or argv[3] in ('--screens', '--reset')):
            record_start(argv[2], screens=len(argv) == 4, reset=argv[3:] == ['--reset'])
            return 0
        if len(argv) in (2, 3) and argv[0] == 'record' and argv[1] == 'stop':
            record_stop(argv[2] if len(argv) == 3 else None)
            return 0
        if len(argv) >= 2 and argv[0] == 'run':
            return run(argv[1], argv[2:])
        if len(argv) == 3 and argv[0] == 'goto':
            return goto(argv[1], int(argv[2]))
    except (SyncError, gearctl.NoAgent) as e:
        print('goz_sync: %s' % e)
        return 2
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
