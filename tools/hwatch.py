#!/usr/bin/env python3
"""OURS. The port's HWATCH by name: which port function wrote a C global
or a g_ram byte, and so which guest routine. tools/README-agent.txt 8.2.

    py -3.10 tools/hwatch.py add NAME [w] [--len 1|2|4]
    py -3.10 tools/hwatch.py del SLOT | clear | list
    py -3.10 tools/hwatch.py hits [SLOT]
    py -3.10 tools/hwatch.py log [--since SEQ] [--n 200] [--last]
    py -3.10 tools/hwatch.py step [N] [--last]

NAME is a portsym.py name: DAT_00da (goz_ram.h names guest RAM, so this is
g_ram[0xda]), g_godmode, s_tick#agent_cmd.
w watches writes only, and records each value written; without it reads
hit too and no value is kept. The length is the variable's size when that
is 1, 2 or 4 bytes and aligned to it, else give --len.

hits lists each instruction that hit a slot once, with its count, the
tick range and the last value it wrote. log lists hits in order; --last
keeps only the last hit per tick per slot - the writer that left the
value the tick ends with. step runs N ticks (STEP ticks=N) and prints the
log of just those ticks.

Every instruction address prints as FUNCTION+0xOFF ($xxxx), the $xxxx
taken from the function's name (FUN_1662, ai_blast_8b3b) when it has
one. The address is the instruction AFTER the access.

The port must be running with its agent (gearctl.py --port launch). RUN
THIS FROM POWERSHELL - the sandboxed Bash cannot see \\\\.\\pipe\\.
"""
import re
import sys

import gearctl
import portsym

PORT = gearctl.PIPES['port']


class HwError(Exception):
    pass


def send(line):
    return gearctl.send(line, pipe=PORT)


def call(line):
    head, body = send(line)
    if not head.startswith('OK'):
        raise HwError(head)
    return head, body


def words(text):
    return dict(w.split('=', 1) for w in text.split() if '=' in w)


class Namer:
    """Names for host addresses: the symbol holding each, cached."""

    def __init__(self, syms):
        self.syms = syms
        self.cache = {}
        self.ram = {v[0].addr: n for n, v in syms.by_name.items() if v[0].obj == 'goz_ram'}

    def code(self, addr):
        if addr not in self.cache:
            sym, off = self.syms.at(addr)
            if not sym:
                self.cache[addr] = '%08x' % addr
            else:
                m = re.search(r'(?:^FUN_|_)([0-9a-f]{4})$', sym.name)
                guest = ' ($%s)' % m.group(1) if m else ''
                self.cache[addr] = '%s+0x%x%s' % (sym.name, off, guest)
        return self.cache[addr]

    def data(self, addr):
        if addr in self.ram:
            return self.ram[addr]
        sym, off = self.syms.at(addr)
        if not sym:
            return '%08x' % addr
        if sym.elem and off % sym.elem == 0:
            return '%s[0x%x]' % (sym.name, off // sym.elem)
        return sym.name if off == 0 else '%s+0x%x' % (sym.name, off)


def slots(namer):
    """{slot: name} for the slots in use."""
    _, body = call('HWATCH list')
    out = {}
    for line in body:
        w = words(line)
        out[int(w['slot'])] = namer.data(int(w['addr'], 16))
    return out


def cmd_add(syms, namer, args):
    length = None
    if '--len' in args:
        i = args.index('--len')
        length = int(args[i + 1])
        del args[i:i + 2]
    names = [a for a in args if a != 'w']
    if len(names) != 1:
        raise HwError('add NAME [w] [--len 1|2|4]')
    sym = syms.lookup(names[0])
    n = length or sym.size
    if n not in (1, 2, 4) or sym.addr % n:
        raise HwError('%s is %d bytes at %08x - give --len 1, 2 or 4 (aligned)'
                      % (sym.name, sym.size, sym.addr))
    head, _ = call('HWATCH add addr=%08x len=%d%s' % (sym.addr, n, ' w' if 'w' in args else ''))
    w = words(head)
    print('slot %s: %s @%08x len=%d %s' % (w['slot'], sym.name, sym.addr, n,
                                           'writes' if 'w' in args else 'reads+writes'))


def cmd_hits(namer, args):
    head, body = call('HWATCH hits' + (' slot=%s' % args[0] if args else ''))
    writes = False
    for line in body:
        w = words(line)
        if line.startswith('slot='):
            writes = ' w ' in line
            print('slot %s %s: %s hits, %s sites%s' % (
                w['slot'], namer.data(int(w['addr'], 16)), w['hits'], w['sites'],
                '' if w['dropped'] == '0' else ', %s dropped' % w['dropped']))
        else:
            print('  %6s x  ticks %-11s v=%-10s %s' % (
                w['n'], w['ticks'], '$' + w['v'] if writes else '-',
                namer.code(int(w['ra'], 16))))


def print_log(namer, body, last):
    names = slots(namer)
    rows = [words(line) for line in body]
    if last:
        keep = {}
        for r in rows:
            keep[(r['tick'], r['slot'])] = r
        rows = sorted(keep.values(), key=lambda r: int(r['seq']))
    for r in rows:
        print('%7s tick %-5s %-16s v=$%-8s %s' % (
            r['seq'], r['tick'], names.get(int(r['slot']), 'slot ' + r['slot']), r['v'],
            namer.code(int(r['ra'], 16))))


def cmd_log(namer, args):
    since, n, last = None, 200, '--last' in args
    if '--since' in args:
        since = int(args[args.index('--since') + 1])
    if '--n' in args:
        n = int(args[args.index('--n') + 1])
    line = 'HWATCH log n=%d' % n + (' since=%d' % since if since is not None else '')
    _, body = call(line)
    print_log(namer, body, last)


def cmd_step(namer, args):
    nums = [a for a in args if a.isdigit()]
    ticks = int(nums[0]) if nums else 1
    head, _ = call('HWATCH list')
    seq = int(words(head)['seq'])
    head, _ = call('STEP ticks=%d' % ticks)
    print(head)
    _, body = call('HWATCH log since=%d' % seq)
    print_log(namer, body, '--last' in args)


def main(argv):
    if not argv or argv[0] in ('-h', '--help'):
        print(__doc__)
        return 0
    verb, args = argv[0], argv[1:]
    try:
        syms = portsym.attach(send)
        namer = Namer(syms)
        if verb == 'add':
            cmd_add(syms, namer, args)
        elif verb == 'del' and args:
            call('HWATCH del slot=%s' % args[0])
        elif verb == 'clear':
            call('HWATCH clear')
        elif verb == 'list':
            for s, name in sorted(slots(namer).items()):
                print('slot %d: %s' % (s, name))
        elif verb == 'hits':
            cmd_hits(namer, args)
        elif verb == 'log':
            cmd_log(namer, args)
        elif verb == 'step':
            cmd_step(namer, args)
        else:
            raise HwError('unknown: %s - see --help' % verb)
    except gearctl.NoAgent as e:
        print('hwatch: %s' % e)
        return 2
    except (HwError, portsym.SymError) as e:
        print('hwatch: %s' % e)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
