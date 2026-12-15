#!/usr/bin/env python3
"""OURS. The type catalogue: every entity type of every stage, the guest
code that runs it, and the goz.c function that runs it in the port.

    py -3.10 tools/goz_types.py                 write docs/types.txt
    py -3.10 tools/goz_types.py --type 41       one type, to stdout
    py -3.10 tools/goz_types.py --stdout        the whole report, to stdout
    py -3.10 tools/goz_types.py --dumps DIR     other stage dumps

Input: one 64 KiB RAM dump per stage, captures/_stages/NAME.bin, made
by tools/goz_start.py --dump-all. A stage's type table ($4314 + type*2
-> record; record+0 sprite, +2 AI entry) is complete once $07C3 has
run, so a tick-1 dump holds every type the stage uses.

FAMILIES. An AI entry in the stage overlay ($6000 and up) is relocated
per stage, so two stages' copies of one routine differ in their
overlay addresses only. The fingerprint walks the code from the entry
- branches, overlay JSRs and JMPs - and writes each instruction with
its overlay operands replaced: a code target by the order the walk
first reached it, a data operand by "D". Engine addresses (below
$6000) and zero page stay literal. Equal fingerprints are one family:
the same code, wherever the stage put it. Data the code reads from
the overlay (tables, path scripts) is not in the fingerprint, so one
family can still behave differently per stage through its data.

PORT. FUN_165f in goz.c switches on the type id; a type's port
function is its case. Flags in the report:

    MISSING    no case: the port runs nothing for this type
    SPLIT      the case calls more than one function (t$4D: the dock
               and the menu install different code)
"""
import argparse
import glob
import hashlib
import os
import re
import sys

from goz_dump import _IMPL, _OP, _mode_size

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TYPE_TABLE = 0x4314
OVERLAY = 0x6000
TYPE_END = 0x9E          # $4314 + $9E*2 is the object pool
STEP_MAX = 4000


def instr(b, pc):
    """(opcode, size, mode, operand) at pc."""
    op = b[pc]
    if op in _IMPL or op not in _OP:
        return op, 1, None, None
    mode = _OP[op][1]
    size = _mode_size(mode)
    if size == 2:
        return op, 2, mode, b[(pc + 1) & 0xffff]
    return op, 3, mode, b[(pc + 1) & 0xffff] | b[(pc + 2) & 0xffff] << 8


def fingerprint(b, entry):
    """Relocation-free text of the code reachable from entry."""
    if entry < OVERLAY:
        return 'engine $%04X' % entry
    label = {}
    order = []
    work = [entry]
    steps = 0

    def lab(a):
        if a not in label:
            label[a] = len(label)
            work.append(a)
        return 'L%d' % label[a]

    label[entry] = 0
    out = []
    seen = set()
    while work and steps < STEP_MAX:
        pc = work.pop(0)
        while steps < STEP_MAX and pc not in seen and pc < 0x10000:
            seen.add(pc)
            steps += 1
            op, size, mode, opd = instr(b, pc)
            if pc in label:
                out.append('L%d:' % label[pc])
            if mode == 'rel':
                off = opd - 0x100 if opd >= 0x80 else opd
                tgt = (pc + 2 + off) & 0xffff
                out.append('%02x %s' % (op, lab(tgt)))
                if op == 0x80:
                    break
            elif size == 3:
                if opd >= OVERLAY and op in (0x20, 0x4c):
                    out.append('%02x %s' % (op, lab(opd)))
                elif opd >= OVERLAY and opd < 0xfc00:
                    out.append('%02x D' % op)
                else:
                    out.append('%02x %04x' % (op, opd))
                if op in (0x4c, 0x6c, 0x7c):
                    break
            else:
                out.append('%02x%s' % (op, '' if opd is None else ' %02x' % opd))
                if op in (0x60, 0x40, 0x00):
                    break
            pc += size
    return '\n'.join(out)


def stage_types(path):
    b = open(path, 'rb').read()
    out = {}
    for t in range(TYPE_END):
        rec = b[TYPE_TABLE + 2 * t] | b[TYPE_TABLE + 2 * t + 1] << 8
        if not 0x4000 <= rec < 0xa000:
            continue
        ai = b[rec + 2] | b[rec + 3] << 8
        spr = b[rec] | b[rec + 1] << 8
        out[t] = (rec, ai, spr, fingerprint(b, ai))
    return out


def port_dispatch(src):
    """{type: [functions]} from FUN_165f's switch on the type id."""
    i = src.index('\nvoid FUN_165f(void)\n')
    body = src[i:src.index('\n}\n', i)]
    out, pending = {}, []
    for line in body.split('\n'):
        pending += [int(c, 16) for c in re.findall(r'case 0x([0-9a-fA-F]{2}):', line)]
        for fn in re.findall(r'\b(\w+)\(\);', line):
            for t in pending:
                if fn not in out.setdefault(t, []):
                    out[t].append(fn)
        if re.search(r'\bbreak;', line):
            pending = []
    return out


def build(dump_dir):
    stages = {}
    for p in sorted(glob.glob(os.path.join(dump_dir, '*.bin'))):
        stages[os.path.splitext(os.path.basename(p))[0].upper()] = stage_types(p)
    src = open(os.path.join(ROOT, 'goz_pc', 'goz.c'), encoding='latin-1').read()
    handlers = port_dispatch(src)
    types = {}
    for name, tt in stages.items():
        for t, (rec, ai, spr, fp) in tt.items():
            fam = types.setdefault(t, {}).setdefault(fp, [])
            fam.append((name, ai, spr))
    return stages, types, handlers


def report_type(t, fams, handlers):
    lines = []
    ranked = sorted(fams.items(), key=lambda kv: -len(kv[1]))
    hit = handlers.get(t, [])
    how = 'case' if hit else 'MISSING'
    if len(hit) > 1:
        how += ' SPLIT'
    for i, (fp, members) in enumerate(ranked):
        addrs = sorted({a for _, a, _ in members})
        tag = chr(ord('A') + i) if i < 26 else '#%d' % i
        h = hashlib.sha1(fp.encode()).hexdigest()[:8]
        lines.append('  %s %s  %-24s %-12s %d stage%s' % (
            tag, h, ','.join(hit) or '-', how, len(members), '' if len(members) == 1 else 's'))
        by_addr = {}
        for name, a, _ in members:
            by_addr.setdefault(a, []).append(name)
        for a in addrs:
            lines.append('      $%04X  %s' % (a, ' '.join(by_addr[a])))
    head = 't$%02X  %d famil%s' % (t, len(fams), 'y' if len(fams) == 1 else 'ies')
    return [head] + lines


def main(argv):
    ap = argparse.ArgumentParser(description='GOZ type catalogue.')
    ap.add_argument('--dumps', default=os.path.join(ROOT, 'captures', '_stages'))
    ap.add_argument('--type')
    ap.add_argument('--stdout', action='store_true')
    a = ap.parse_args(argv)
    stages, types, handlers = build(a.dumps)
    if not stages:
        print('goz_types: no dumps in %s (tools/goz_start.py --dump-all)' % a.dumps,
              file=sys.stderr)
        return 1
    if a.type:
        t = int(a.type.lstrip('$t'), 16)
        print('\n'.join(report_type(t, types.get(t, {}), handlers)))
        return 0
    fams = sum(len(v) for v in types.values())
    flags = {'MISSING': 0, 'SPLIT': 0}
    body = []
    for t in sorted(types):
        block = report_type(t, types[t], handlers)
        for k in flags:
            flags[k] += k in block[1]
        body += block + ['']
    multi = sum(1 for v in types.values() if len(v) > 1)
    out = [
        'GOZ type catalogue - generated by tools/goz_types.py; do not edit.',
        'Its header says what a family and each flag mean.',
        '',
        '%d stages, %d types, %d families; %d types have more than one family.' % (
            len(stages), len(types), fams, multi),
        'MISSING %d   SPLIT %d' % (flags['MISSING'], flags['SPLIT']),
        '',
        'Per type: family letter, fingerprint hash, port function, how the',
        'port reaches it, then each guest address and the stages there.',
        '',
    ] + body
    text = '\n'.join(out).rstrip() + '\n'
    if a.stdout:
        sys.stdout.write(text)
    else:
        path = os.path.join(ROOT, 'docs', 'types.txt')
        open(path, 'w', newline='\n').write(text)
        print('%s: %s' % (path, out[3]))
        print(out[4])
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
