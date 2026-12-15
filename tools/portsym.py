#!/usr/bin/env python3
"""OURS. Name the port's host memory: goz_pc/Debug/goz_pc.map, plus each
global's C declaration for its type. tools/README-agent.txt 8.1.

    py -3.10 tools/portsym.py NAME...          address, size, type, object
    py -3.10 tools/portsym.py --at HEX...      the symbol holding an address
    py -3.10 tools/portsym.py --list REGEX     every symbol whose name matches

A NAME is a C global or static as written in the source, with optional
parts:

    g_godmode               the whole variable
    g_ram[0x69]             one element; the index is in elements
    g_ram+0x69              a byte offset
    s_tick#agent_cmd        the static in agent_cmd.obj, when the name
                            is defined in more than one file
    0x46d038                an address; --at names it

The Debug link has ASLR off (CLAUDE.md rule 2), so a map address is the
live address. load() refuses a map older than the exe; check_live()
refuses a running port that is not that exe. gearctl.py --port get and
set use both.

A DAT_xxxx in goz_pc/goz_ram.h is not a variable but a name for guest RAM:
it resolves to g_ram + $xxxx with the macro's type.

The map gives an address and no type. The type comes from the variable's
file-scope declaration in goz_pc/*.c|h; a variable declared some other
way (a struct, a function pointer, a local static) gets the gap to the
next symbol as its size, which is a bound, not an end, and prints as hex.
"""
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SRC = os.path.join(ROOT, 'goz_pc')
EXE = os.path.join(SRC, 'Debug', 'goz_pc.exe')
MAP = os.path.join(SRC, 'Debug', 'goz_pc.map')

# The map and the exe are written by the same link a few ms apart.
STALE_S = 2.0

# C type -> (size, signed, struct format); 'f'/'d' are floats.
BASE = {}
for names, size, signed in (
        ('char,signed char,s8,Sint8,int8_t', 1, True),
        ('unsigned char,byte,u8,bool,Uint8,uint8_t,BYTE',
         1, False),
        ('short,short int,s16,Sint16,int16_t', 2, True),
        ('unsigned short,ushort,u16,Uint16,uint16_t,WORD', 2, False),
        ('int,long,long int,LONG,s32,Sint32,int32_t,BOOL,SDL_bool', 4, True),
        ('unsigned,unsigned int,unsigned long,DWORD,u32,Uint32,uint32_t,size_t,'
         'SDL_AudioDeviceID', 4, False),
        ('long long,__int64,Sint64,int64_t', 8, True),
        ('unsigned long long,unsigned __int64,Uint64,uint64_t', 8, False)):
    for n in names.split(','):
        BASE[n] = (size, signed)
FLOATS = {'float': 4, 'double': 8}
INT_FMT = {1: 'b', 2: 'h', 4: 'i', 8: 'q'}
QUALIFIERS = {'static', 'extern', 'const', 'volatile', 'register'}


class SymError(Exception):
    pass


class Sym:
    """One resolved name: addr and size in bytes; elem is the element size
    of an array, kind is int, float, ptr or raw."""

    def __init__(self, name, addr, size, obj, ctype='?', kind='raw',
                 signed=False, elem=None, func=False):
        self.name, self.addr, self.size, self.obj = name, addr, size, obj
        self.ctype, self.kind, self.signed = ctype, kind, signed
        self.elem, self.func = elem, func

    def scalar(self):
        return self.kind in ('int', 'float', 'ptr') and self.elem is None

    def decode(self, data):
        """The value of data (self.size bytes) as text."""
        if self.scalar() and len(data) == self.size:
            if self.kind == 'float':
                return '%g' % struct.unpack('<' + 'fd'[self.size == 8], data)[0]
            v = int.from_bytes(data, 'little', signed=self.signed)
            if self.kind == 'ptr':
                return '0x%08x' % v
            return '%d (0x%0*x)' % (v, self.size * 2, v & ((1 << self.size * 8) - 1))
        return data.hex()

    def encode(self, text):
        """The bytes for VALUE text; ints take 0x, floats take a point."""
        if not self.scalar():
            raise SymError('%s is not a scalar (%s) - give an element or use POKE'
                           % (self.name, self.ctype))
        if self.kind == 'float':
            return struct.pack('<' + 'fd'[self.size == 8], float(text))
        try:
            v = int(text, 0)
        except ValueError:
            raise SymError('%s: %r is not an integer' % (self.name, text))
        bits = self.size * 8
        lo = -(1 << bits - 1) if self.signed else 0
        hi = (1 << bits) - 1
        if not lo <= v <= hi:
            raise SymError('%s: %d does not fit %s' % (self.name, v, self.ctype))
        return (v & hi).to_bytes(self.size, 'little')

    def __str__(self):
        shape = self.ctype
        if self.elem:
            shape += '[%d]' % (self.size // self.elem)
        return '%-24s %08x %6d  %-16s %s' % (self.name, self.addr, self.size,
                                             shape, self.obj)


def strip_comments(text):
    text = re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)
    return re.sub(r'//[^\n]*', '', text)


def _defines(texts):
    out = {}
    for text in texts:
        for m in re.finditer(r'^#define\s+(\w+)\s+([^\n]+)$', text, re.M):
            out[m.group(1)] = m.group(2).strip()
    return out


def _eval_dim(expr, defines, depth=0):
    """An array dimension as an int, or None."""
    for name in set(re.findall(r'[A-Za-z_]\w*', expr)):
        if name in defines and depth < 4:
            v = _eval_dim(defines[name], defines, depth + 1)
            if v is None:
                return None
            expr = re.sub(r'\b%s\b' % name, str(v), expr)
    expr = re.sub(r'(0x[0-9a-fA-F]+|\d+)[uUlL]+', r'\1', expr)
    if not expr.strip() or not re.fullmatch(r'[0-9a-fA-Fx+\-*/() ]+', expr):
        return None
    try:
        return int(eval(expr.replace('/', '//'), {'__builtins__': {}}))
    except Exception:
        return None


def _declarations(src=SRC):
    """{name: [(file stem, ctype, ptr, dims, extern)]} from file-scope
    declarations."""
    paths = [os.path.join(src, f) for f in sorted(os.listdir(src))
             if f.endswith(('.c', '.h'))]
    texts = {}
    for p in paths:
        with open(p, encoding='latin-1') as f:
            texts[p] = strip_comments(f.read())
    defines = _defines(texts.values())
    out = {}
    for p, text in texts.items():
        stem = os.path.splitext(os.path.basename(p))[0]
        depth = 0
        stmt = ''
        for line in text.split('\n'):
            if depth == 0 and not stmt and (not line or line[0] in ' \t#{}'):
                depth += line.count('{') - line.count('}')
                continue
            if depth:
                depth += line.count('{') - line.count('}')
                continue
            stmt += ' ' + line
            if '(' in stmt.split('=')[0]:
                stmt = ''
                depth += line.count('{') - line.count('}')
                continue
            if ';' not in stmt and '=' not in stmt and '{' not in stmt:
                continue
            depth += line.count('{') - line.count('}')
            head = stmt.split(';')[0]
            stmt = ''
            if head.lstrip().startswith(('typedef', 'struct', 'enum', 'union')):
                continue
            pieces = _top_commas(head)
            first = re.match(r'\s*((?:\w+\s+)*?\w+)\s*(\**\s*\w+\s*(?:\[[^\]]*\])*)\s*$',
                             pieces[0].split('=')[0])
            if not first:
                continue
            words = first.group(1).split()
            extern = 'extern' in words
            ctype = ' '.join(w for w in words if w not in QUALIFIERS)
            for i, piece in enumerate(pieces):
                decl = first.group(2) if i == 0 else piece.split('=')[0]
                m = re.fullmatch(r'\s*(\**)\s*(\w+)\s*((?:\[[^\]]*\])*)\s*', decl)
                if not m:
                    continue
                dims = [_eval_dim(d, defines)
                        for d in re.findall(r'\[([^\]]*)\]', m.group(3))]
                out.setdefault(m.group(2), []).append(
                    (stem, ctype, bool(m.group(1)), dims, extern))
    return out


RAM_TYPES = {'unsigned char': ('byte', 1, False), 'char': ('char', 1, True),
             'unsigned short': ('ushort', 2, False), 'short': ('short', 2, True)}


def _ram_names(src, g_ram):
    """[(name, Sym)] for goz_ram.h's DAT_xxxx: guest RAM named in g_ram."""
    path = os.path.join(src, 'goz_ram.h')
    if not os.path.exists(path):
        return []
    out = []
    with open(path, encoding='latin-1') as f:
        for m in re.finditer(r'^#define\s+(\w+)\s+\(\*\(([\w ]+?)\s*\*\)&g_ram\[0x([0-9a-fA-F]+)\]\)',
                             f.read(), re.M):
            name, ctype, addr = m.group(1), m.group(2), int(m.group(3), 16)
            t, size, signed = RAM_TYPES.get(ctype, ('byte', 1, False))
            out.append((name, Sym(name, g_ram + addr, size, 'goz_ram', t, 'int', signed)))
    return out


def _top_commas(text):
    parts, depth, cur = [], 0, ''
    for ch in text:
        if ch in '{([':
            depth += 1
        elif ch in '})]':
            depth -= 1
        if ch == ',' and depth == 0:
            parts.append(cur)
            cur = ''
        else:
            cur += ch
    return parts + [cur]


class Symbols:
    """The map's publics and statics, sorted by address."""

    def __init__(self, map_path=MAP, exe_path=EXE, src=SRC):
        if not os.path.exists(map_path):
            raise SymError('no %s - the Debug link writes it (/MAP); build the port'
                           % map_path)
        if os.path.exists(exe_path) and \
                os.path.getmtime(map_path) < os.path.getmtime(exe_path) - STALE_S:
            raise SymError('%s is older than %s - relink the port' % (map_path, exe_path))
        self.base = None
        self.by_name = {}
        self.rows = []
        with open(map_path, encoding='latin-1') as f:
            for line in f:
                m = re.match(r'\s*Preferred load address is ([0-9a-f]+)', line)
                if m:
                    self.base = int(m.group(1), 16)
                    continue
                m = re.match(r'\s*[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{8})'
                             r'\s+(f\s+)?(?:i\s+)?(\S+)\s*$', line)
                if not m:
                    continue
                raw, addr = m.group(1), int(m.group(2), 16)
                if addr == 0:
                    continue
                name = raw[1:] if raw.startswith('_') else raw
                name = re.sub(r'@\d+$', '', name)
                obj = m.group(4)
                if obj.startswith('<'):
                    obj = ''
                elif obj.endswith('.obj') and ':' not in obj:
                    obj = obj[:-4]
                self.rows.append((addr, name, obj, bool(m.group(3))))
        self.rows.sort()
        addrs = sorted(set(r[0] for r in self.rows))
        nxt = dict(zip(addrs, addrs[1:] + [addrs[-1]]))
        decls = _declarations(src)
        for addr, name, obj, func in self.rows:
            sym = self._typed(name, addr, nxt[addr] - addr, obj, func, decls)
            self.by_name.setdefault(name, []).append(sym)
        ram = self.by_name.get('g_ram')
        if ram:
            for name, sym in _ram_names(src, ram[0].addr):
                self.by_name.setdefault(name, [sym])

    @staticmethod
    def _typed(name, addr, gap, obj, func, decls):
        if func:
            return Sym(name, addr, gap, obj, 'function', func=True)
        cands = decls.get(name, [])
        own = [d for d in cands if d[0] == obj] or             sorted(cands, key=lambda d: d[4])
        for stem, ctype, ptr, dims, _ in own:
            if ptr:
                size, kind, signed = 4, 'ptr', False
                ctype += ' *'
            elif ctype in BASE:
                size, signed = BASE[ctype]
                kind = 'int'
            elif ctype in FLOATS:
                size, kind, signed = FLOATS[ctype], 'float', True
            else:
                continue
            if not obj:
                obj = stem
            if dims:
                if None in dims:
                    return Sym(name, addr, gap, obj, ctype, kind, signed, size)
                count = 1
                for d in dims:
                    count *= d
                return Sym(name, addr, size * count, obj, ctype, kind, signed, size)
            return Sym(name, addr, size, obj, ctype, kind, signed)
        return Sym(name, addr, gap, obj)

    def lookup(self, spec):
        """A Sym for NAME[#obj][[index]][+off] or an address."""
        m = re.fullmatch(r'\s*(\w+)(?:#(\w+))?\s*(?:\[\s*(\w+)\s*\])?\s*'
                         r'(?:\+\s*(\w+))?\s*', spec)
        if not m:
            raise SymError('%r is not NAME[#obj][[index]][+off]' % spec)
        name, obj, index, off = m.groups()
        if re.fullmatch(r'0x[0-9a-fA-F]+', name):
            addr = int(name, 16)
            return Sym('0x%08x' % addr, addr, 1, '', 'byte', 'int')
        syms = self.by_name.get(name)
        if not syms:
            close = [n for n in self.by_name if name.lower() in n.lower()][:8]
            raise SymError('%s is not in the map%s' % (
                name, ' - near: ' + ' '.join(close) if close else ''))
        if obj:
            syms = [s for s in syms if s.obj == obj]
            if not syms:
                raise SymError('%s#%s: no such object' % (name, obj))
        if len(set(s.addr for s in syms)) > 1:
            raise SymError('%s is in %s - add #obj' % (
                name, ', '.join(s.obj or '?' for s in syms)))
        sym = syms[0]
        if index is not None:
            if not sym.elem:
                raise SymError('%s is not an array of known type' % name)
            i = int(index, 0)
            if not 0 <= i < sym.size // sym.elem:
                raise SymError('%s[%d] is past its %d elements'
                               % (name, i, sym.size // sym.elem))
            return Sym('%s[%s]' % (name, index), sym.addr + i * sym.elem,
                       sym.elem, sym.obj, sym.ctype, sym.kind, sym.signed)
        if off is not None:
            o = int(off, 0)
            if not 0 <= o < sym.size:
                raise SymError('%s+%s is past its %d bytes' % (name, off, sym.size))
            return Sym('%s+%s' % (name, off), sym.addr + o, 1, sym.obj,
                       'byte', 'int')
        return sym

    def at(self, addr):
        """(Sym, offset) for the symbol at or below addr, or (None, 0)."""
        best = None
        for row in self.rows:
            if row[0] > addr:
                break
            best = row
        if not best:
            return None, 0
        sym = self.by_name[best[1]][0]
        for s in self.by_name[best[1]]:
            if s.addr == best[0]:
                sym = s
        return sym, addr - sym.addr


def check_live(syms, send):
    """Raise unless the port answering send() is the exe this map describes.
    send(line) -> (head, body lines), gearctl.send's shape."""
    head, _ = send('STATUS')
    m = re.search(r'\bbase=([0-9a-f]+)', head)
    if not m:
        raise SymError('the port STATUS has no base= - it predates PEEK; rebuild it')
    base = int(m.group(1), 16)
    if base != syms.base:
        raise SymError('the port loaded at %08x, the map says %08x - is ASLR back on?'
                       % (base, syms.base))
    with open(EXE, 'rb') as f:
        img = f.read(0x400)
    pe = struct.unpack_from('<I', img, 0x3c)[0]
    disk = img[pe + 8:pe + 12]
    head, body = send('PEEK addr=%08x len=4' % (base + pe + 8))
    if not head.startswith('OK') or bytes.fromhex(body[0]) != disk:
        raise SymError('the running port is not %s - quit it and relaunch' % EXE)


def attach(send):
    """Symbols for the port answering send(), checked live."""
    syms = Symbols()
    check_live(syms, send)
    return syms


def get_value(syms, send, name):
    """A scalar's value as an int (or float)."""
    sym = syms.lookup(name)
    if not sym.scalar():
        raise SymError('%s is not a scalar (%s)' % (name, sym.ctype))
    data = peek(sym, send)
    if sym.kind == 'float':
        return struct.unpack('<' + 'fd'[sym.size == 8], data)[0]
    return int.from_bytes(data, 'little', signed=sym.signed)


def set_value(syms, send, name, value):
    sym = syms.lookup(name)
    poke(sym, sym.encode(str(value)), send)


def peek(sym, send, length=None):
    head, body = send('PEEK addr=%08x len=%d' % (sym.addr, length or sym.size))
    if not head.startswith('OK'):
        raise SymError(head)
    return bytes.fromhex(body[0])


def poke(sym, data, send):
    head, _ = send('POKE addr=%08x hex=%s' % (sym.addr, data.hex()))
    if not head.startswith('OK'):
        raise SymError(head)


def main(argv):
    if not argv or argv[0] in ('-h', '--help'):
        print(__doc__)
        return 0
    try:
        syms = Symbols()
        if argv[0] == '--at':
            for a in argv[1:]:
                sym, off = syms.at(int(a, 16))
                print('%s %s+0x%x' % (a, sym.name if sym else '?', off))
        elif argv[0] == '--list':
            rx = re.compile(argv[1] if len(argv) > 1 else '.')
            for name in sorted(syms.by_name):
                if rx.search(name):
                    for s in syms.by_name[name]:
                        print(s)
        else:
            for spec in argv:
                print(syms.lookup(spec))
    except SymError as e:
        print('portsym: %s' % e)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
