#!/usr/bin/env python3
"""OURS. Test cheats: guest byte patches the agent tools put into
Gearlynx (README-agent: PATCH) and the port variable that does the same
thing in the port, which runs no guest code.

    py -3.10 tools/goz_cheats.py            list them

A cheat is on in a capture when its new bytes stand in start.bin;
tools/goz_pattern.py make --cheat writes them there, and goz_sync turns
on, in both programs, exactly the cheats a capture's start holds.

  godmode   $2381 SEC -> CLC: FUN_2349's hit exit reports a miss. No
            damage, but no pickups, portal entry or dock snap either.
            Port: g_godmode (FUN_2349).
  nodamage  $22CD INC $67 -> NOP NOP, in the hit body $2294: a touch
            still hits (blast, sound, knockback) but the ship never
            loses its shield or laser. A ship already at $67=2 still
            dies on a hit: that branch is before the INC. Port:
            g_damage_enable=0 (goz_player_bump_2294).

Adding one: its guest bytes here, and, for a patch of code, the port
variable that does the same - the port has no CPU to run patched code.
A patch of data (a pin, no old bytes) needs no port variable: the
bytes are applied to the port's RAM as they are.
"""
import sys

CHEATS = {
    'godmode': {'addr': 0x2381, 'old': '38', 'new': '18',
                'port': ('g_godmode', 1, 0)},
    'nodamage': {'addr': 0x22CD, 'old': 'E667', 'new': 'EAEA',
                 'port': ('g_damage_enable', 0, 1)},
}


class CheatError(Exception):
    pass


def parse(text):
    """Cheat names from 'a,b' ('' or None: none)."""
    names = [n.strip().lower() for n in (text or '').split(',') if n.strip()]
    for n in names:
        if n not in CHEATS:
            raise CheatError('cheat %r: one of %s' % (n, ', '.join(sorted(CHEATS))))
    return sorted(set(names))


def in_ram(ram):
    """The cheats whose new bytes stand in a 64 KiB RAM image."""
    out = []
    for name, c in sorted(CHEATS.items()):
        new = bytes.fromhex(c['new'])
        if ram[c['addr']:c['addr'] + len(new)] == new:
            out.append(name)
    return out


def gear_lines(names):
    """Gearlynx agent lines that make exactly `names` the patches held."""
    lines = ['PATCH clear']
    for n in names:
        c = CHEATS[n]
        line = 'PATCH add addr=%04X new=%s tag=%s' % (c['addr'], c['new'], n)
        if c.get('old'):
            line += ' old=%s' % c['old']
        lines.append(line)
    return lines


def port_values(names):
    """[(port variable, value)] for every cheat, on or off."""
    return [(c['port'][0], c['port'][1] if n in names else c['port'][2])
            for n, c in sorted(CHEATS.items()) if c.get('port')]


def main(argv):
    for n, c in sorted(CHEATS.items()):
        port = c.get('port')
        print('%-9s $%04X %s -> %s   port %s' % (
            n, c['addr'], c.get('old') or 'pin', c['new'],
            '%s=%d' % port[:2] if port else '-'))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
