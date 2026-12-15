"""Offline check of the state map (goz_pc/goz_map.h, port_plan D2/D3).

    py -3.10 tools/goz_maptest.py            every dump; exit 0 = pass
    py -3.10 tools/goz_maptest.py --map      print the map table
    py -3.10 tools/goz_maptest.py --unmapped zero-page DAT_ bytes the map
                                             does not cover yet
    --exe PATH                               test that build, not Debug

Needs neither Gearlynx nor a running port: it runs the port's exe as
`goz_pc.exe --maptest DUMP...`, which checks that no guest byte is in two
map entries, and that game_unpack then game_pack gives back each dump and
game_peek reads it.
Dumps: captures/_stages/*.bin and the canonical dump_*.bin.

Here it also checks the sources: an owned byte (g_game, g_actor_pool) has
no DAT_ macro in goz_ram.h, and goz_pc/*.c|h names no owned address as a
literal g_ram index or base (g_ram[0xNN], g_ram[(u8)(0xNN + i)], Ghidra's
g_ram[(ushort)(byte)(i + 0xNN)]) nor through RAM() outside the pool and
the stage pack, the two RAM() routes - code that reads g_ram there sees
only the copy game_pack last wrote.

Run it after any change to goz_map.h or goz_ram.h, before the replay
regression. Build first (tools/build.py build port).
"""
import glob
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, 'goz_pc', 'Debug', 'goz_pc.exe')
SRC = os.path.join(ROOT, 'goz_pc')
RAM_H = os.path.join(SRC, 'goz_ram.h')
POOL_BASE, POOL_END = 0x4450, 0x62C8


def read(path):
    with open(path, encoding='latin-1') as f:
        return f.read()


def map_table(exe):
    out = subprocess.run([exe, '--map'], capture_output=True, text=True)
    rows = []
    for line in out.stdout.splitlines():
        p = line.split()
        rows.append((p[0], int(p[1][1:], 16), int(p[2]), int(p[4]), p[5] == 'owned'))
    return out.stdout, rows


def covered(rows, owned_only):
    s = set()
    for _, addr, width, count, owned in rows:
        if owned or not owned_only:
            s.update(range(addr, addr + width * count))
    return s


def stale_check(rows):
    """No raw name or literal index reaches an owned byte."""
    owned = covered(rows, True)
    bad = 0
    for m in re.finditer(r'^#define DAT_00([0-9a-f]{2}) \(\*\(([\w ]+) \*\)', read(RAM_H), re.M):
        a = int(m.group(1), 16)
        if owned.intersection(range(a, a + (2 if 'short' in m.group(2) else 1))):
            print('goz_ram.h: DAT_00%s names an owned byte' % m.group(1))
            bad += 1
    lit = re.compile(r'(?:g_ram\[|RAM\()(?:\s*\(\w+\))*\s*\(?\s*0x([0-9a-fA-F]{1,4})\s*[\]\)+]'
                     r'|g_ram\[\(\w+\)\(byte\)\(\w+ \+ 0x([0-9a-fA-F]{1,2})\)\]')
    routed = set(range(POOL_BASE, POOL_END)) | covered(
        [r for r in rows if r[0].startswith('stage.')], True)
    for path in sorted(glob.glob(os.path.join(SRC, '*.[ch]'))):
        for n, line in enumerate(read(path).split('\n'), 1):
            for m in lit.finditer(line):
                a = int(m.group(1) or m.group(2), 16)
                if a in owned and not (m.group(0).startswith('RAM(') and a in routed):
                    print('%s:%d: %s reaches an owned byte'
                          % (os.path.basename(path), n, m.group(0)))
                    bad += 1
    return bad


def unmapped(rows):
    mapped = covered(rows, False)
    for m in re.finditer(r'^#define DAT_00([0-9a-f]{2}) \(\*\(([\w ]+) \*\)', read(RAM_H), re.M):
        a = int(m.group(1), 16)
        size = 2 if 'short' in m.group(2) else 1
        if not mapped.intersection(range(a, a + size)):
            print('$%02X DAT_00%s %s' % (a, m.group(1), m.group(2)))


def main():
    exe = EXE
    if '--exe' in sys.argv:
        exe = sys.argv[sys.argv.index('--exe') + 1]
    if not os.path.exists(exe):
        sys.exit('goz_maptest: build the port first: %s' % exe)
    text, rows = map_table(exe)
    if '--map' in sys.argv:
        print(text, end='')
        return 0
    if '--unmapped' in sys.argv:
        unmapped(rows)
        return 0
    dumps = sorted(glob.glob(os.path.join(ROOT, 'captures', '_stages', '*.bin')))
    dumps += sorted(glob.glob(os.path.join(ROOT, 'dump_*.bin')))
    bad = stale_check(rows)
    r = subprocess.run([exe, '--maptest'] + dumps)
    if bad or r.returncode:
        print('goz_maptest: FAIL')
        return 1
    print('goz_maptest: pass')
    return 0


if __name__ == '__main__':
    sys.exit(main())
