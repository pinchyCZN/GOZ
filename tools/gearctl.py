#!/usr/bin/env python3
"""OURS. Drive the GOZ agents: Gearlynx's, or the port's with --port.
CLAUDE.md rule 11.

    py -3.10 tools/gearctl.py launch [--state FILE] [--rom FILE] [--show]
    py -3.10 tools/gearctl.py --port launch [--ram FILE] [--sound]
    py -3.10 tools/gearctl.py --port GOZ
    py -3.10 tools/gearctl.py --port get g_godmode 'g_ram[0x69]' [--len N]
    py -3.10 tools/gearctl.py --port set g_godmode 0 g_audio_volume 0
    py -3.10 tools/gearctl.py STATUS
    py -3.10 tools/gearctl.py STEP n=60
    py -3.10 tools/gearctl.py READ addr=1fe9 len=16 [--dump]
    py -3.10 tools/gearctl.py WATCH add addr=0062 when=changed log=a,pc
    py -3.10 tools/gearctl.py SCREEN path=out.png vram=out.vram
    py -3.10 tools/gearctl.py quit             QUIT, then wait for the exit

Anything that is not a subcommand here is sent as one line: VERB and
its key=value words. tools/README-agent.txt lists the verbs. The reply
is printed; the exit status is 0 for OK, 1 for ERR, 2 for no agent.

A RELATIVE PATH IN path=, vram=, script= OR rom= IS MADE ABSOLUTE HERE,
against this shell's directory. The emulator's working directory is its
exe's, so a relative path sent as-is lands in Gearlynx_src/.

launch is `tools/build.py run gear', which refuses a stale exe, then
waits for the pipe and sends PAUSE and RESET, so the emulator is held -
in debug mode - at the same seeded power-on every time. --state loads
a save state after. The window opens minimized and without the focus
(build.py run --min) unless --show. A Gearlynx already answering on the
pipe is left alone: launch refuses rather than start a second one.

--port talks to the port's Debug build on \\\\.\\pipe\\goz_port instead.
Its launch runs `tools/build.py run port', holds it and cold-boots it
(RESET), or loads --ram, a 64 KiB dump such as Gearlynx's DUMPRAM. It
sets g_audio_volume to 0 unless --sound; the port does not save it.
Its get and set read and write the port's C globals by name, through
tools/portsym.py and PEEK/POKE; set prints each value back. get prints
at most 256 bytes of an array or struct unless --len says more.

RUN THIS FROM POWERSHELL. The sandboxed Bash cannot see \\\\.\\pipe\\.
"""
import os
import subprocess
import sys
import time

PIPES = {'gear': r'\\.\pipe\gearlynx_goz', 'port': r'\\.\pipe\goz_port'}
PIPE = PIPES['gear']
TARGET = 'gear'
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
PATH_KEYS = ('path=', 'vram=', 'script=', 'rom=')


class NoAgent(Exception):
    pass


def connect(wait_s, pipe=None):
    """The pipe, retrying while it is busy or not up yet."""
    pipe = pipe or PIPE
    end = time.time() + wait_s
    while True:
        try:
            return open(pipe, 'r+b', buffering=0)
        except OSError as e:
            if time.time() >= end:
                raise NoAgent('no agent on %s (%s) - is its Debug build '
                              'running? py -3.10 tools/gearctl.py [--port] launch'
                              % (pipe, e))
            time.sleep(0.2)


def read_reply(f):
    """The head line, then the lines=N body lines it announces."""
    buf = b''
    while b'\n' not in buf:
        chunk = f.read(65536)
        if not chunk:
            raise NoAgent('the agent hung up')
        buf += chunk
    head, _, rest = buf.partition(b'\n')
    head = head.decode('ascii', 'replace')
    want = 0
    for word in head.split():
        if word.startswith('lines='):
            want = int(word[6:])
    while rest.count(b'\n') < want:
        chunk = f.read(65536)
        if not chunk:
            raise NoAgent('the agent hung up mid-reply')
        rest += chunk
    body = rest.decode('ascii', 'replace').split('\n')[:want]
    return head, body


def send(line, wait_s=2.0, pipe=None):
    f = connect(wait_s, pipe)
    try:
        f.write((line.strip() + '\n').encode('ascii'))
        return read_reply(f)
    finally:
        f.close()


def absolute(words):
    out = []
    for w in words:
        for k in PATH_KEYS:
            if w.lower().startswith(k) and len(w) > len(k):
                v = w[len(k):].strip('"')
                w = '%s"%s"' % (k, os.path.abspath(v))
        out.append(w)
    return out


def hexdump(head, body):
    addr = 0
    for word in head.split():
        if word.startswith('addr=$'):
            addr = int(word[6:], 16)
    data = bytes.fromhex(body[0]) if body else b''
    for i in range(0, len(data), 16):
        row = data[i:i + 16]
        print('$%04x  %-48s %s' % (addr + i, ' '.join('%02x' % b for b in row),
                                   ''.join(chr(b) if 32 <= b < 127 else '.'
                                           for b in row)))


def launch_port(args):
    ram = None
    sound = False
    rest = list(args)
    while rest:
        a = rest.pop(0)
        if a == '--ram' and rest:
            ram = os.path.abspath(rest.pop(0))
        elif a == '--sound':
            sound = True
        else:
            sys.exit('gearctl --port launch [--ram FILE] [--sound]')
    try:
        send('STATUS', wait_s=0.5)
        sys.exit('gearctl: a port agent is already running - quit it first')
    except NoAgent:
        pass
    r = subprocess.run([sys.executable, os.path.join(HERE, 'build.py'), 'run', 'port'])
    if r.returncode:
        sys.exit(r.returncode)
    send('STATUS', wait_s=20.0)
    print(send('PAUSE')[0])
    print(send('LOADRAM path="%s"' % ram if ram else 'RESET')[0])
    if not sound:
        import portsym
        try:
            portsym.set_value(portsym.attach(send), send, 'g_audio_volume', 0)
            print('g_audio_volume = 0 (--sound keeps it)')
        except portsym.SymError as e:
            print('gearctl: volume left on: %s' % e)
    return 0


def launch(args):
    state = rom = None
    show = False
    rest = list(args)
    while rest:
        a = rest.pop(0)
        if a == '--state' and rest:
            state = os.path.abspath(rest.pop(0))
        elif a == '--rom' and rest:
            rom = os.path.abspath(rest.pop(0))
        elif a == '--show':
            show = True
        else:
            sys.exit('gearctl launch [--state FILE] [--rom FILE] [--show]')
    try:
        send('STATUS', wait_s=0.5)
        sys.exit('gearctl: an agent is already running - quit it first')
    except NoAgent:
        pass
    cmd = [sys.executable, os.path.join(HERE, 'build.py'), 'run', 'gear']
    if not show:
        cmd.append('--min')
    if rom:
        cmd += ['--', rom]
    r = subprocess.run(cmd)
    if r.returncode:
        sys.exit(r.returncode)
    head, _ = send('STATUS', wait_s=20.0)
    for _ in range(100):
        if 'state=' in head and 'state=empty' not in head:
            break
        time.sleep(0.1)
        head, _ = send('STATUS')
    print(send('PAUSE')[0])
    print(send('RESET')[0])
    if state:
        print(send('STATE load path="%s"' % state)[0])
    return 0


def quit_agent():
    head, _ = send('QUIT')
    print(head)
    end = time.time() + 10
    while time.time() < end:
        try:
            send('STATUS', wait_s=0.1)
        except NoAgent:
            subprocess.run([sys.executable, os.path.join(HERE, 'build.py'),
                            'stop', TARGET], capture_output=True)
            return 0
        time.sleep(0.2)
    print('gearctl: still running after QUIT')
    return 1


def sym_cmd(argv):
    """--port get NAME... [--len N] | --port set NAME VALUE...."""
    import portsym
    verb, args = argv[0], argv[1:]
    length = None
    if '--len' in args:
        i = args.index('--len')
        length = int(args[i + 1], 0)
        del args[i:i + 2]
    if not args or (verb == 'set' and len(args) % 2):
        sys.exit('gearctl --port get NAME... [--len N] | set NAME VALUE...')
    try:
        syms = portsym.attach(send)
        if verb == 'set':
            pairs = [(syms.lookup(n), v) for n, v in zip(args[::2], args[1::2])]
            for sym, v in [(sym, sym.encode(v)) for sym, v in pairs]:
                portsym.poke(sym, v, send)
            specs = [sym for sym, _ in pairs]
        else:
            specs = [syms.lookup(n) for n in args]
        for sym in specs:
            n = length or (sym.size if sym.scalar() else min(sym.size, 256))
            data = portsym.peek(sym, send, n)
            more = '' if n >= sym.size or length else ' ... of %d' % sym.size
            print('%s = %s%s    %s @%08x %s' % (
                sym.name, sym.decode(data) if n == sym.size else data.hex(),
                more, sym.ctype, sym.addr, sym.obj))
    except portsym.SymError as e:
        print('gearctl: %s' % e)
        return 1
    return 0


def main(argv):
    global PIPE, TARGET
    if argv and argv[0] == '--port':
        TARGET = 'port'
        PIPE = PIPES['port']
        argv = argv[1:]
    if not argv or argv[0] in ('-h', '--help'):
        print(__doc__)
        return 0
    try:
        if argv[0] == 'launch':
            return launch_port(argv[1:]) if TARGET == 'port' else launch(argv[1:])
        if argv[0] == 'quit':
            return quit_agent()
        if argv[0] in ('get', 'set'):
            if TARGET != 'port':
                sys.exit('gearctl: get and set are --port only - READ/WRITE for Gearlynx')
            return sym_cmd(argv)
        dump = '--dump' in argv
        words = absolute([a for a in argv if a != '--dump'])
        head, body = send(' '.join(words))
    except NoAgent as e:
        print('gearctl: %s' % e)
        return 2
    if dump and head.startswith('OK READ'):
        print(head)
        hexdump(head, body)
    else:
        print(head)
        for line in body:
            print(line)
    return 0 if head.startswith('OK') else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
