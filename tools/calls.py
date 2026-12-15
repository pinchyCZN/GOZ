#!/usr/bin/env python3
"""OURS. How many times each goz.c function ran in the port, by name and
guest address. tools/README-agent.txt 8.3.

    py -3.10 tools/calls.py step [N] [--by count|addr] [--all]
    py -3.10 tools/calls.py on | off | clear | list [--by count|addr]

step clears the counts, counts N ticks (default 1, STEP ticks=N) and
lists them; counting stops again after. list shows what has been
counted since the last clear while CALLS was on. --by addr sorts by
guest address instead of by count; --all lists functions with no guest
address in their name too (OURS helpers in goz.c).

goz.c alone is compiled with /Gh, so only its functions are counted; a
call that the compiler inlined or that goz.c makes into another file is
not. The Win32 Debug build only.

The port must be running with its agent (gearctl.py --port launch). RUN
THIS FROM POWERSHELL - the sandboxed Bash cannot see \\\\.\\pipe\\.
"""
import re
import sys

import gearctl
import portsym

PORT = gearctl.PIPES['port']


class CallsError(Exception):
    pass


def send(line):
    return gearctl.send(line, pipe=PORT)


def call(line):
    head, body = send(line)
    if not head.startswith('OK'):
        raise CallsError(head)
    return head, body


def guest_of(name):
    """The guest address a port function's name carries, or None."""
    m = re.search(r'(?:^FUN_|_)([0-9a-f]{4})$', name)
    return int(m.group(1), 16) if m else None


def named_counts(syms, body):
    """{function name: calls} from CALLS list's body lines."""
    out = {}
    for line in body:
        m = re.match(r'ra=([0-9a-f]+) n=(\d+)', line)
        if m:
            sym, _ = syms.at(int(m.group(1), 16))
            name = sym.name if sym else m.group(1)
            out[name] = out.get(name, 0) + int(m.group(2))
    return out


def show(head, counts, by, everything):
    rows = [(n, name, guest_of(name)) for name, n in counts.items()]
    if not everything:
        rows = [r for r in rows if r[2] is not None]
    if by == 'addr':
        rows.sort(key=lambda r: (r[2] if r[2] is not None else 0x10000, r[1]))
    else:
        rows.sort(key=lambda r: (-r[0], r[1]))
    print(head)
    for n, name, guest in rows:
        print('%8d  %-34s %s' % (n, name, '$%04x' % guest if guest is not None else ''))
    hidden = len(counts) - len(rows)
    if hidden:
        print('(%d functions without a guest address; --all lists them)' % hidden)


def main(argv):
    if not argv or argv[0] in ('-h', '--help'):
        print(__doc__)
        return 0
    verb, args = argv[0], argv[1:]
    by = args[args.index('--by') + 1] if '--by' in args else 'count'
    everything = '--all' in args
    try:
        syms = portsym.attach(send)
        if verb == 'step':
            nums = [a for a in args if a.isdigit()]
            call('CALLS on clear')
            try:
                head, _ = call('STEP ticks=%d' % (int(nums[0]) if nums else 1))
            finally:
                call('CALLS off')
            print(head)
            head, body = call('CALLS list')
            show(head, named_counts(syms, body), by, everything)
        elif verb in ('on', 'off', 'clear'):
            print(call('CALLS %s' % verb)[0])
        elif verb == 'list':
            head, body = call('CALLS list')
            show(head, named_counts(syms, body), by, everything)
        else:
            raise CallsError('unknown: %s - see --help' % verb)
    except gearctl.NoAgent as e:
        print('calls: %s' % e)
        return 2
    except (CallsError, portsym.SymError) as e:
        print('calls: %s' % e)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
