#!/usr/bin/env python3
"""OURS. Start any stage in Gearlynx directly, with the ship in a chosen
state, through the agent pipe - no menu, no dock, no savestate.

    py -3.10 tools/goz_start.py STAGE [--lives N] [--damage 0|1|2]
                                [--weapons twin,sonic,vlaser,hunter|all]
                                [--score N] [--ticks N] [--warm]
    py -3.10 tools/goz_start.py --list
    py -3.10 tools/goz_start.py --dump-all DIR [--ticks N]
    py -3.10 tools/goz_start.py --library [--stages A,B] [ship state]

STAGE is a password (XTNT), FINAL for the last stage $39, SECRET for
TRYX's hidden exit $37, ENDING for the ending $05 (none has a password;
their table entries give blank digits $0B), or a stage index (17, $11).
Gearlynx is left
held at the main loop's tick pc ($0515), ready for STEP, INPUT or
goz_sync record start.

HOW. The boot sequence is the entry point:

    $0509  LDX #$FF / TXS
    $050C  JSR $0765     new game: lives $82=4, weapons $70-$73 and
                         damage $67 cleared, stage $2F=4, templates
    $050F  JSR $0C4B     menu and password entry      <- skipped
    $0512  JSR $07C3     load stage $2F, spawn the ship and its weapons
    $0515  main loop

The tool resets Gearlynx (or, with --warm, sets PC=$0509 at the next
tick), runs to $050F, writes the stage and the ship state, sets
PC=$0512 and runs to $0515. $07C3 builds the ship from $67 and spawns
one weapon per nonzero $70-$73 flag, so the state written here is the
state the stage starts with. A reset start is deterministic: RESET
reseeds Gearlynx (README-agent 2).

Ship state:
    --lives    $82 (new game: 4)
    --damage   $67: 0 full ship, 1 shield lost, 2 shield and laser lost
    --weapons  $70 t$0C twin eye, $71 t$0D sonic beam, $72 t$0E
               vertical laser, $73 t$0F hunter
    --score    $32-$35, BCD, $32 lowest

Not the same as arriving through the dock: the dock ($0DE7) also adds
its stage bonus to the score, an extra life on stages $0B/$2F/$30/$31
($0FC2), and leaves its clamp and scratch bytes ($89-$8B, $0368-$036B).
The password digits $74-$7F are written here as the dock would.

--dump-all starts every stage in turn and writes DIR/NAME.bin (64 KiB
RAM) after --ticks ticks (default 1). $07C3 installs the stage's whole
type table, so a tick-1 dump already holds every type the stage uses
(the same set as a dump taken later in play). captures/_stages/ is
where tools/goz_types.py looks for them.

--library builds the start-state library: for every stage (or
--stages), Gearlynx's state and RAM at the tick pc of the stage's
first tick, in goz_sync's capture form:

    captures/_starts/CONFIG/name/start.state   Gearlynx STATE save
    captures/_starts/CONFIG/name/start.bin     its 64 KiB RAM (DUMPRAM)
    captures/_starts/CONFIG/name/start.txt     stage and ship state

CONFIG names the ship state, so loadouts never share a directory:
"base" is the new game's (4 lives, full ship, no weapons, score 0);
any other is its non-default parts in a fixed order, joined by "_":
w-twin+hunter or w-all, d1 or d2, l9, s12500 - e.g. w-all_d2. Every
field is written explicitly, base included, so start.txt is the whole
truth. A reset start is deterministic (README-agent 3.2), so rebuilding
an entry reproduces it. Every start clears Gearlynx's PATCHes first and
is refused if its RAM still holds a test cheat's bytes
(tools/goz_cheats.py) - which then can only be the Debug menu's GOZ god
mode, left ticked.
"""
import argparse
import os
import sys

import gearctl
import goz_cheats

STAGES = {
    'BASE': 0x04, 'ZORT': 0x06, 'STAR': 0x07, 'NERB': 0x08, 'TREY': 0x09,
    'BRAN': 0x0A, 'RAZE': 0x0B, 'ROXX': 0x0C, 'YARB': 0x0D, 'BETA': 0x0E,
    'ANEX': 0x0F, 'BYTE': 0x10, 'XTNT': 0x11, 'TENT': 0x12, 'BOXX': 0x13,
    'STAB': 0x14, 'STYX': 0x15, 'NEST': 0x16, 'NEXA': 0x17, 'ZEBA': 0x18,
    'SEBB': 0x19, 'ROXY': 0x1A, 'SZZZ': 0x1B, 'TRAX': 0x1C, 'EBYX': 0x1D,
    'TRYX': 0x1E, 'RATT': 0x1F, 'ZAXX': 0x20, 'SNEX': 0x21, 'TERA': 0x22,
    'XRXS': 0x23, 'EYES': 0x24, 'YARR': 0x25, 'NEAT': 0x26, 'SRYX': 0x27,
    'ZYRB': 0x28, 'NYET': 0x29, 'STAX': 0x2A, 'XRAY': 0x2B, 'NYXX': 0x2C,
    'ZEST': 0x2D, 'ZYBX': 0x2E, 'BARE': 0x2F, 'BREX': 0x30, 'BROT': 0x31,
    'SNAX': 0x32, 'ZETA': 0x33, 'NEAR': 0x34, 'BOTZ': 0x35, 'STOB': 0x36,
    'SSSS': 0x3A, 'FINAL': 0x39, 'SECRET': 0x37, 'ENDING': 0x05,
}
WEAPONS = {'twin': 0, 'sonic': 1, 'vlaser': 2, 'hunter': 3}
PW_TABLE = 0x0FC6
TICK_PC = 0x0515
LIBRARY = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                       'captures', '_starts')
NEW_GAME = {'lives': 4, 'damage': 0, 'weapons': frozenset(), 'score': 0}


class StartError(Exception):
    pass


def call(line, wait_s=10.0):
    head, body = gearctl.send(line, wait_s=wait_s)
    if not head.startswith('OK'):
        raise StartError('%s -> %s' % (line, head))
    return head, body


def write(addr, data):
    call('WRITE addr=%04X hex=%s' % (addr, bytes(data).hex()))


def read(addr, n=1):
    _, body = call('READ addr=%04X len=%d' % (addr, n))
    return bytes.fromhex(''.join(body).replace(' ', ''))


def stage_index(text):
    t = text.strip().upper()
    if t in STAGES:
        return STAGES[t]
    try:
        n = int(t[1:], 16) if t.startswith('$') else int(t, 0)
    except ValueError:
        raise StartError('unknown stage %r (--list shows them)' % text)
    if n not in STAGES.values():
        raise StartError('stage $%02X has no password' % n)
    return n


def stage_name(n):
    return next(k for k, v in STAGES.items() if v == n)


def bcd(n):
    if not 0 <= n <= 99999999:
        raise StartError('--score is 0..99999999')
    s = '%08d' % n
    return [int(s[i:i + 2], 16) for i in (6, 4, 2, 0)]


def start(stage, lives=None, damage=None, weapons=None, score=None,
          ticks=0, warm=False, setup=None):
    """Leave Gearlynx at the tick pc of `stage`, `ticks` ticks in. setup()
    runs just before load_stage, for hooks that must see the load."""
    call('PAUSE')
    call('INPUT stop')
    call('PATCH clear')
    if warm:
        call('STEP ticks=1')
        call('SETREG name=PC value=0509')
        call('SETREG name=S value=FF')
    else:
        call('RESET')
    call('RUN_TO pc=050F max=3000', wait_s=60.0)
    write(0x2F, [stage])
    for a in (0x80, 0x84, 0x87):
        write(a, [stage])
    b0, b1 = read(PW_TABLE + 2 * stage, 2)
    digits = [b1 & 0x0F, b1 >> 4, b0 & 0x0F, b0 >> 4]
    write(0x74, digits + digits + digits)
    if lives is not None:
        write(0x82, [lives])
    if damage is not None:
        write(0x67, [damage])
    if weapons is not None:
        write(0x70, [1 if i in weapons else 0 for i in range(4)])
    if score is not None:
        write(0x32, bcd(score))
    if setup:
        setup()
    call('SETREG name=PC value=0512')
    call('RUN_TO pc=%04X max=3000' % TICK_PC, wait_s=60.0)
    no_cheats()
    if ticks:
        call('STEP ticks=%d' % ticks, wait_s=120.0)
    head, _ = call('GOZ type=FF')
    return head


def no_cheats():
    """Refuse a start that holds a test cheat's bytes: with every PATCH
    cleared, only the Debug menu's GOZ god mode can still write one."""
    for name, c in goz_cheats.CHEATS.items():
        new = bytes.fromhex(c['new'])
        if read(c['addr'], len(new)) == new:
            raise StartError('the start holds the %s cheat; untick Debug > GOZ god mode in '
                             'Gearlynx' % name)


def parse_weapons(text):
    if text is None:
        return None
    if text.lower() == 'all':
        return set(WEAPONS.values())
    if text.lower() == 'none':
        return set()
    out = set()
    for w in text.split(','):
        if w.strip().lower() not in WEAPONS:
            raise StartError('weapon %r: one of %s, all, none' % (w, ', '.join(WEAPONS)))
        out.add(WEAPONS[w.strip().lower()])
    return out


def config_name(cfg):
    """The library directory name of a ship state (header: --library)."""
    parts = []
    if cfg['weapons'] != NEW_GAME['weapons']:
        w = sorted(cfg['weapons'])
        parts.append('w-' + ('all' if len(w) == 4 else '+'.join(
            k for k, v in sorted(WEAPONS.items(), key=lambda kv: kv[1]) if v in w)))
    if cfg['damage'] != NEW_GAME['damage']:
        parts.append('d%d' % cfg['damage'])
    if cfg['lives'] != NEW_GAME['lives']:
        parts.append('l%d' % cfg['lives'])
    if cfg['score'] != NEW_GAME['score']:
        parts.append('s%d' % cfg['score'])
    return '_'.join(parts) or 'base'


def library(cfg, stages):
    """Write captures/_starts/CONFIG/name/ for each stage index."""
    root = os.path.join(LIBRARY, config_name(cfg))
    for n in stages:
        name = stage_name(n)
        d = os.path.join(root, name.lower())
        os.makedirs(d, exist_ok=True)
        head = start(n, cfg['lives'], cfg['damage'], cfg['weapons'], cfg['score'])
        call('STATE save path="%s"' % os.path.join(d, 'start.state'))
        call('DUMPRAM path="%s"' % os.path.join(d, 'start.bin'))
        with open(os.path.join(d, 'start.txt'), 'w', newline='\n') as f:
            f.write('stage %s $%02X\nlives %d\ndamage %d\nweapons %s\nscore %d\n'
                    'made tools/goz_start.py --library, reset start, held at the tick pc\n' % (
                        name, n, cfg['lives'], cfg['damage'],
                        ','.join(k for k, v in sorted(WEAPONS.items(), key=lambda kv: kv[1])
                                 if v in cfg['weapons']) or 'none', cfg['score']))
        print('%s  %s' % (os.path.relpath(d, os.path.dirname(LIBRARY)), head))
    return root


def main(argv):
    ap = argparse.ArgumentParser(description='Start a GOZ stage in Gearlynx.')
    ap.add_argument('stage', nargs='?')
    ap.add_argument('--lives', type=int)
    ap.add_argument('--damage', type=int, choices=(0, 1, 2))
    ap.add_argument('--weapons')
    ap.add_argument('--score', type=int)
    ap.add_argument('--ticks', type=int)
    ap.add_argument('--warm', action='store_true')
    ap.add_argument('--list', action='store_true')
    ap.add_argument('--dump-all', metavar='DIR')
    ap.add_argument('--library', action='store_true')
    ap.add_argument('--stages')
    a = ap.parse_args(argv)
    try:
        if a.list:
            for k, v in sorted(STAGES.items(), key=lambda kv: kv[1]):
                print('%2d  $%02X  %s' % (v, v, k))
            return 0
        if a.lives is not None and not 0 <= a.lives <= 9:
            raise StartError('--lives is 0..9')
        if a.library:
            cfg = dict(NEW_GAME)
            for k, v in (('lives', a.lives), ('damage', a.damage), ('score', a.score),
                         ('weapons', parse_weapons(a.weapons))):
                if v is not None:
                    cfg[k] = v
            if cfg['score'] != 0:
                bcd(cfg['score'])
            stages = ([stage_index(s) for s in a.stages.split(',')] if a.stages else
                      sorted(STAGES.values()))
            root = library(cfg, stages)
            print('%d stage(s) in %s' % (len(stages), root))
            return 0
        if a.dump_all:
            os.makedirs(a.dump_all, exist_ok=True)
            for name, n in sorted(STAGES.items(), key=lambda kv: kv[1]):
                head = start(n, ticks=a.ticks if a.ticks is not None else 1)
                path = os.path.abspath(os.path.join(a.dump_all, name.lower() + '.bin'))
                call('DUMPRAM path=%s' % path)
                print('%s  %s' % (name, head))
            return 0
        if not a.stage:
            ap.error('a STAGE, --list or --dump-all')
        n = stage_index(a.stage)
        head = start(n, a.lives, a.damage, parse_weapons(a.weapons), a.score,
                     a.ticks or 0, a.warm)
        print('%s ($%02X)  %s' % (stage_name(n), n, head))
        return 0
    except (StartError, gearctl.NoAgent) as e:
        print('goz_start: %s' % e, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
