#!/usr/bin/env python3
"""OURS. Who enters a guest routine in Gearlynx: every JSR, JMP and
relative branch to it, hooked for N ticks, each named by the port
function it sits in. tools/README-agent.txt 8.4.

    py -3.10 tools/callers.py ADDR [ADDR...] [--ticks 1]

Gearlynx's RAM is searched for JSR ADDR, JMP ADDR and any Bcc/BRA whose
target is ADDR; each site found and ADDR itself are hooked, Gearlynx
runs --ticks ticks (STEP ticks=N), and the hits print per site with $3D
(the current object) at each. A byte pattern in data can look like a
call; a hooked site that never runs costs nothing. Entries no site
explains - a fall-through from the instruction before ADDR, or JMP
(vector) - print as "other".

A site's port function is the goz.c function with the greatest guest
address at or below it (FUN_xxxx, ai_name_xxxx), from goz_pc.map: a
good guess, not a proof - check the DISASM. Gearlynx runs on from where
it is held: goz_sync.py goto NAME TICK puts it at a replay tick first.

RUN THIS FROM POWERSHELL - the sandboxed Bash cannot see \\\\.\\pipe\\.
"""
import os
import re
import sys
import tempfile

import calls
import gearctl
import portsym

GEAR = gearctl.PIPES['gear']
BRANCHES = (0x10, 0x30, 0x50, 0x70, 0x80, 0x90, 0xb0, 0xd0, 0xf0)
HOOK_MAX = 30


class CallersError(Exception):
    pass


def call(line, wait_s=5.0):
    head, body = gearctl.send(line, wait_s=wait_s, pipe=GEAR)
    if not head.startswith('OK'):
        raise CallersError('%s -> %s' % (line, head))
    return head, body


def sites_of(ram, target):
    """{site pc: 'JSR'|'JMP'|'Bxx'} for every instruction that can enter target."""
    out = {}
    lo, hi = target & 0xff, target >> 8
    for op, name in ((0x20, 'JSR'), (0x4c, 'JMP')):
        i = ram.find(bytes([op, lo, hi]))
        while i >= 0:
            out[i] = name
            i = ram.find(bytes([op, lo, hi]), i + 1)
    for pc in range(max(0, target - 129), min(0xfffe, target + 127)):
        if ram[pc] in BRANCHES:
            off = ram[pc + 1] - 256 if ram[pc + 1] > 127 else ram[pc + 1]
            if pc + 2 + off == target:
                out[pc] = 'BRA' if ram[pc] == 0x80 else 'Bcc'
    return out


def port_names():
    """[(guest addr, port function)] sorted, from the map; [] without one."""
    try:
        syms = portsym.Symbols()
    except portsym.SymError:
        return []
    out = []
    for name, v in syms.by_name.items():
        ga = calls.guest_of(name)
        if v[0].func and v[0].obj == 'goz' and ga is not None:
            out.append((ga, name))
    return sorted(out)


def owner(names, pc):
    best = None
    for ga, name in names:
        if ga > pc:
            break
        best = name
    return best or '?'


def main(argv):
    if not argv or argv[0] in ('-h', '--help'):
        print(__doc__)
        return 0
    ticks = 1
    if '--ticks' in argv:
        i = argv.index('--ticks')
        ticks = int(argv[i + 1])
        del argv[i:i + 2]
    try:
        targets = [int(a.replace('$', ''), 16) for a in argv]
    except ValueError:
        print('callers: ADDR is hex, e.g. 2772')
        return 1
    names = port_names()
    ids = []
    try:
        path = os.path.join(tempfile.gettempdir(), 'callers_ram.bin')
        call('DUMPRAM path="%s"' % path)
        with open(path, 'rb') as f:
            ram = f.read()
        plan = []
        for t in targets:
            plan.append((t, t, 'entry'))
            for pc, kind in sorted(sites_of(ram, t).items()):
                plan.append((t, pc, kind))
        if len(plan) > HOOK_MAX:
            raise CallersError('%d sites - more than %d hooks; give fewer ADDRs'
                               % (len(plan), HOOK_MAX))
        head, _ = call('STATUS')
        seq = int(re.search(r'\bseq=(\d+)', head).group(1))
        for t, pc, kind in plan:
            head, _ = call('HOOK add pc=%04x log=$3d,$3e max=100000 tag=callers' % pc)
            ids.append(re.search(r'\bid=(\d+)', head).group(1))
        head, _ = call('STEP ticks=%d max=120' % ticks, wait_s=60)
        print(head)
        _, body = call('TRACE since=%d n=8192' % seq)
        hits = {}
        for line in body:
            m = re.search(r'X pc=\$([0-9a-f]{4}).*\$3d=\$([0-9a-f]{2}) \$3e=\$([0-9a-f]{2})', line)
            if m and 'tag=callers' in line:
                pc = int(m.group(1), 16)
                hits.setdefault(pc, []).append(m.group(3) + m.group(2))
        for t in targets:
            entries = len(hits.get(t, []))
            print('$%04x (%s): %d entries in %d tick(s)' % (t, owner(names, t), entries, ticks))
            explained = 0
            for tt, pc, kind in plan:
                if tt != t or pc == t:
                    continue
                n = len(hits.get(pc, []))
                if n:
                    explained += n
                    objs = sorted(set(hits[pc]))
                    print('  %5d x %s at $%04x  in %-24s obj $%s' % (
                        n, kind, pc, owner(names, pc), ' $'.join(objs[:6])
                        + (' ...' if len(objs) > 6 else '')))
            if entries > explained:
                print('  %5d x other (fall-through, JMP (vector), or a site outside RAM)'
                      % (entries - explained))
    except gearctl.NoAgent as e:
        print('callers: %s' % e)
        return 2
    except CallersError as e:
        print('callers: %s' % e)
        return 1
    finally:
        for i in ids:
            try:
                gearctl.send('HOOK del id=%s' % i, pipe=GEAR)
            except gearctl.NoAgent:
                break
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
