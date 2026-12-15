#!/usr/bin/env python3
"""OURS. Make a goz_sync capture from a start-state library entry and a
synthesized input pattern - a test run nobody has to play.

    py -3.10 tools/goz_pattern.py make STYX [--config base] [--pattern sweep]
                                  [--ticks N] [--cheat godmode,nodamage]
                                  [--name NAME]
    py -3.10 tools/goz_pattern.py show [--pattern sweep] [--ticks N]
    py -3.10 tools/goz_sync.py run NAME

make copies captures/_starts/CONFIG/stage/ (tools/goz_start.py
--library) to captures/NAME/ and writes input.txt from the pattern; the
default NAME is stage-pattern, then the library config unless it is
base, then - and each cheat's initial: styx-sweep-n, styx-sweep-w-all-n.
show prints the input.txt instead.

--cheat loads the start into Gearlynx, PATCHes the cheats' bytes in
(tools/goz_cheats.py says what each does) and saves the state and RAM
again, so the capture's start holds them; goz_sync turns on, in both
programs, the cheats a start holds.

PATTERNS. A pattern is a pure function of the tick, so a capture is
rebuilt exactly from its name and the script. Stages advance on their
own; the pattern only has to cover the playfield and the weapons.

  sweep  vertical  up 50, down 80, up 30   (160-tick period)
         sideways  left 30, right 45, none 15  (90-tick period)
         The two periods differ, so their phases walk through every
         corner and edge of the field over the run.
         b         4 ticks on / 4 off; held ticks 200-239 of every 300
                   (weapons that act on a held B)
         a         shield, ticks 350-365 of every 400
         540 ticks by default.
  weapons  a 168-tick cycle for the weapons and the shield (a tick is
         about 1/12 s; the game reads the keys once a tick):
           0-23    b tapped 1 on / 1 off  presses at the fastest rate
           24-35   b 2 on / 2 off, 36-47 3 on / 3 off
           48-107  b held                 held fire and charge
           108-111 nothing                release edge
           112-155 a held, moving         shield on, drain, contact
           156-163 a and b                shield while firing
           164-167 nothing                recharge starts
         Every third cycle 112-155 taps a 1 on / 2 off instead: each
         switch-on costs $14 of $AE and only ~4 comes back between
         taps, so the shield energy runs down to empty.
         Outside the shield phase the ship drifts: 10 ticks of one
         direction in every 40 (up, left, down, right), so the weapons
         rather than the position decide what gets hit; in it the ship
         moves up/down and sideways to run into things shielded.
         720 ticks (4 cycles, one drain) by default.
  idle   no keys

Key names are goz_sync's (README-agent 6: up down left right a b).
"""
import argparse
import os
import re
import shutil
import sys

import gearctl
import goz_cheats
import goz_start

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CAPTURES = os.path.join(ROOT, 'captures')

class PatternError(Exception):
    pass


def sweep(t):
    keys = []
    v = t % 160
    keys.append('up' if v < 50 or v >= 130 else 'down')
    h = t % 90
    if h < 30:
        keys.append('left')
    elif h < 75:
        keys.append('right')
    if (t // 4) % 2 == 0 or 200 <= t % 300 < 240:
        keys.append('b')
    if 350 <= t % 400 < 366:
        keys.append('a')
    return keys


WEAPON_CYCLE = 168
DRIFT = ('up', 'left', 'down', 'right')


def weapons(t):
    cycle, p = divmod(t, WEAPON_CYCLE)
    keys = []
    if (p < 24 and p % 2 == 0 or 24 <= p < 36 and (p - 24) % 4 < 2
            or 36 <= p < 48 and (p - 36) % 6 < 3 or 48 <= p < 108 or 156 <= p < 164):
        keys.append('b')
    if 112 <= p < 156:
        q = p - 112
        if cycle % 3 != 2 or q % 3 == 0:
            keys.append('a')
        keys.append('up' if q < 22 else 'down')
        keys.append('right' if (q // 11) % 2 == 0 else 'left')
    elif 156 <= p < 164:
        keys.append('a')
    elif t % 40 < 10:
        keys.append(DRIFT[(t // 40) % 4])
    return keys


def idle(t):
    return []


PATTERNS = {'sweep': sweep, 'weapons': weapons, 'idle': idle}
DEFAULT_TICKS = {'sweep': 540, 'weapons': 720, 'idle': 540}
ORDER = ('up', 'down', 'left', 'right', 'a', 'b')


def script(pattern, ticks):
    """input.txt text: a line wherever the keys change, then the end."""
    fn = PATTERNS[pattern]
    out = ['# goz_pattern %s, %d ticks' % (pattern, ticks)]
    last = None
    for t in range(ticks):
        keys = ','.join(k for k in ORDER if k in fn(t)) or '-'
        if keys != last:
            out.append('%d %s' % (t, keys))
            last = keys
    out.append('%d end' % ticks)
    return '\n'.join(out) + '\n'


def call(line, wait_s=30.0):
    head, body = gearctl.send(line, wait_s=wait_s)
    if not head.startswith('OK'):
        raise PatternError('%s -> %s' % (line, head))
    return head, body


def make(stage, config, pattern, ticks, cheats, name):
    n = goz_start.stage_index(stage)
    sname = goz_start.stage_name(n).lower()
    src = os.path.join(CAPTURES, '_starts', config, sname)
    if not os.path.isfile(os.path.join(src, 'start.state')):
        raise PatternError('no library entry %s (goz_start.py --library)' % src)
    name = name or '%s-%s%s%s' % (sname, pattern, '' if config == 'base' else '-' + config,
                                  '-' + ''.join(c[0] for c in cheats) if cheats else '')
    if not re.fullmatch(r'[A-Za-z0-9_+-]+', name):
        raise PatternError('NAME %s: letters, digits, _ + or - only' % name)
    d = os.path.join(CAPTURES, name)
    os.makedirs(d, exist_ok=True)
    for f in ('start.state', 'start.bin', 'start.txt'):
        shutil.copy(os.path.join(src, f), d)
    if cheats:
        call('PAUSE')
        call('INPUT stop')
        call('STATE load path="%s"' % os.path.join(d, 'start.state'))
        for line in goz_cheats.gear_lines(cheats):
            head, _ = call(line)
            if 'waiting' in head:
                raise PatternError('%s: memory there is not the old bytes' % line)
        call('STATE save path="%s"' % os.path.join(d, 'start.state'))
        call('DUMPRAM path="%s"' % os.path.join(d, 'start.bin'))
        call('PATCH clear')
        if goz_cheats.in_ram(open(os.path.join(d, 'start.bin'), 'rb').read()) != cheats:
            raise PatternError('start.bin does not hold the cheats %s' % ','.join(cheats))
    with open(os.path.join(d, 'input.txt'), 'w', newline='\n') as f:
        f.write(script(pattern, ticks))
    with open(os.path.join(d, 'start.txt'), 'a', newline='\n') as f:
        f.write('library %s/%s\npattern %s, %d ticks\ncheats %s\n' % (
            config, sname, pattern, ticks, ','.join(cheats) or 'none'))
    return name


def main(argv):
    ap = argparse.ArgumentParser(description='Synthesized-input goz_sync captures.')
    ap.add_argument('cmd', choices=('make', 'show'))
    ap.add_argument('stage', nargs='?')
    ap.add_argument('--config', default='base')
    ap.add_argument('--pattern', default='sweep', choices=sorted(PATTERNS))
    ap.add_argument('--ticks', type=int)
    ap.add_argument('--cheat')
    ap.add_argument('--name')
    a = ap.parse_args(argv)
    if a.ticks is None:
        a.ticks = DEFAULT_TICKS[a.pattern]
    try:
        if a.cmd == 'show':
            sys.stdout.write(script(a.pattern, a.ticks))
            return 0
        if not a.stage:
            ap.error('make needs a STAGE')
        name = make(a.stage, a.config, a.pattern, a.ticks, goz_cheats.parse(a.cheat), a.name)
        print('captures/%s - py -3.10 tools/goz_sync.py run %s' % (name, name))
        return 0
    except (PatternError, goz_cheats.CheatError, goz_start.StartError, gearctl.NoAgent) as e:
        print('goz_pattern: %s' % e, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
