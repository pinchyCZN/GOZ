#!/usr/bin/env python3
"""OURS. The function map: every function in goz.c's translation unit,
its guest address, size, callers and callees, the docs/functions file
that describes it, and the group (the future source file) it belongs to.

    py -3.10 tools/goz_fnmap.py                  the table and summaries
    py -3.10 tools/goz_fnmap.py --group ai       one group's rows
    py -3.10 tools/goz_fnmap.py --fn FUN_1b02    one function in full
    py -3.10 tools/goz_fnmap.py --dups 85        near-duplicate bodies
    py -3.10 tools/goz_fnmap.py --order audio    callee-first order
    py -3.10 tools/goz_fnmap.py --order all      the same for everything
    py -3.10 tools/goz_fnmap.py --out FILE       write instead of print

SOURCE. goz_pc/goz.c, plus every goz_pc file goz.c #includes that holds
function bodies (goz_base.c, goz_sound.c, ...). Functions in separately compiled .c files
are not in the map; calls to them are not edges.

GUEST ADDRESS. From the name (FUN_1b02, ai_box_7771, goz_1cc2) or the
header comment above the definition (Guest: FUN_xxxx, Guest $xxxx).
OURS in that header marks a host routine.

GROUPS. Decided by the first rule that applies, in this order; the
REASON column names it:

    file     the function is in a file goz.c #includes (FILE_GROUP)
    seed     SEEDS below, and every function FUN_165f dispatches (ai)
    docs     the function's address is in a table of exactly one
             docs/functions file
    mention  the function is named by exactly one docs/functions file
    callers  every caller is in one group (repeated until stable), so
             a helper follows its only users
    library  resident code two or more AIs call: the shared actor
             library (LIBRARY)
    overlay  a guest address at $6000 or above: stage overlay code (ai)
    near     a resident guest address: the group of the nearest docs-
             or mention-placed function below it, since the cart keeps
             each subsystem's code together
    host     OURS with none of the above
    ?        nothing applies

ORDER. Callee first: a function comes after every function it calls,
so it needs no prototype. Among functions free to go next, the lowest
guest address goes first (no address: after all that have one). A call
cycle cannot be ordered: some function must go before one it calls, and
that callee is marked PROTO and keeps a prototype. Of the cycle members
free to go next, the one that leaves the fewest prototypes goes (ties:
lowest address). For a group, only
calls inside the group count, and the report gives the goz.c lines the
group's file must be included between: after the last function it
calls outside the group, before the first one that calls into it.

A group is a proposal, not a decision; edit SEEDS or GROUP_OF_DOC to
move one, and the callers rule follows.
"""
import argparse
import collections
import difflib
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PORT = os.path.join(ROOT, 'goz_pc')
DOCS = os.path.join(ROOT, 'docs', 'functions')
OVERLAY = 0x6000

FILE_GROUP = {
    'goz_base.c': 'base',
    'goz_sound.c': 'audio',
    'goz_cart.c': 'cart',
    'goz_actors.c': 'actors',
    'goz_enemies.c': 'ai',
}

SEEDS = {
    'script': ('cart_script_vm', 'FUN_1766'),
    'walk': ('update_objects', 'FUN_165f', 'FUN_1662', 'FUN_1729'),
    'hostiles': ('blast_kind2',),
    'audio': ('goz_music_tick', 'goz_audio_tick', 'FUN_3a58'),
    'frame': ('FUN_40ca', 'FUN_40e8'),
    'ship': ('ai_player_7402', 'ai_weapon_738a', 'ai_part_7376', 'ai_shield_71b3',
             'ai_shot_7053', 'ai_part_6f3d',
             'ai_hunter_63d5', 'ai_vlaser_653f', 'ai_sonic_65ec', 'ai_twin_6681',
             'ai_container_1e', 'FUN_1a0e', 'FUN_1a28', 'goz_242a'),
    'screens': ('ai_menu_pin_74fd', 'ai_menu_digit_9e7f', 'ai_dock_hud_7fb2',
                'ai_the_end_7cca'),
    'dock': ('ai_park_753c', 'ai_elevator_8100', 'ai_pilot_8171', 'ai_electric_81d1',
             'ai_warn_863b'),
    'ending': ('ai_sign_67a3', 'goz_portal_enter_from_sign', 'goz_sign_spawn_touch_child',
               'ai_gate_7a77', 'ai_suit_77a4', 'ai_ending_27', 'ai_ending_28',
               'ai_ending_79', 'ai_ending_7b', 'ai_ending_7e', 'ai_ending_80',
               'ai_ending_81', 'goz_3182', 'goz_31fc', 'goz_3128'),
    'stage': ('ai_hold_89d2', 'ai_queue_1750', 'ai_song_arm_stub', 'goz_music_arm'),
}

GROUP_OF_DOC = {}

LIBRARY = 'actors'

DEF = re.compile(r'^(?:static\s+)?(?:inline\s+)?[A-Za-z_][\w\s\*]*?\b([A-Za-z_]\w*)\s*\(([^;{]*)\)\s*$')
KW = {'if', 'while', 'for', 'switch', 'return', 'sizeof'}
CALL = re.compile(r'\b([A-Za-z_]\w*)\s*\(')
INCLUDE = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.M)
TABLE_ROW = re.compile(r'^\s*\|\s*\$([0-9A-Fa-f]{4})\s*\|([^|]*)\|')


def name_addr(name):
    m = re.search(r'(?:^FUN_|_)([0-9a-f]{4})$', name)
    return int(m.group(1), 16) if m else None


def header_above(lines, i):
    """The comment block (and // lines) directly above line i."""
    j = i - 1
    while j >= 0 and lines[j].strip() == '':
        j -= 1
        if i - j > 2:
            return ''
    out = []
    while j >= 0:
        s = lines[j].strip()
        if s.startswith('//'):
            out.insert(0, s)
            j -= 1
        elif s.endswith('*/'):
            k = j
            while k >= 0 and '/*' not in lines[k]:
                k -= 1
            out[:0] = [l.strip() for l in lines[max(k, 0):j + 1]]
            j = k - 1
        else:
            break
    return '\n'.join(out)


HDR_ADDR = (
    r'\b[Gg]uest:?\s+(?:FUN_|LAB_|\$)([0-9A-Fa-f]{4})\b',
    r'\b[Gg]uest\s+t\$[0-9A-Fa-f]{2}\s+@\s*\$([0-9A-Fa-f]{4})\b',
    r'^//\s*(?:FUN_|LAB_)([0-9A-Fa-f]{4})\b',
    r'^/?\*+\s*(?:FUN_|LAB_)([0-9A-Fa-f]{4})\b',
    r'\b(?:FUN_|LAB_)([0-9A-Fa-f]{4})\s+\(\$[0-9A-Fa-f]{4}\)',
)


def header_addr(hdr):
    """The function's own guest address from its header, not one it cites."""
    for pat in HDR_ADDR:
        m = re.search(pat, hdr, re.M)
        if m:
            return int(m.group(1), 16)
    return None


def parse_file(path, funcs):
    lines = open(path, encoding='utf-8', errors='replace').read().replace('\r\n', '\n').split('\n')
    rel = os.path.relpath(path, PORT)
    i = 0
    while i < len(lines):
        l = lines[i]
        m = DEF.match(l)
        nxt = lines[i + 1].strip() if i + 1 < len(lines) else ''
        nxt2 = lines[i + 2].strip() if i + 2 < len(lines) else ''
        if (m and m.group(1) not in KW and not l.startswith((' ', '\t', '#'))
                and (l.rstrip().endswith('{') or nxt == '{' or (nxt == '' and nxt2 == '{'))):
            name = m.group(1)
            j = i
            while '{' not in lines[j]:
                j += 1
            depth, k = 0, j
            while True:
                depth += lines[k].count('{') - lines[k].count('}')
                if depth == 0:
                    break
                k += 1
            hdr = header_above(lines, i)
            addr = name_addr(name)
            if addr is None:
                addr = header_addr(hdr)
            funcs[name] = {
                'name': name, 'file': rel, 'line': i + 1, 'len': k - i + 1,
                'body': '\n'.join(lines[j:k + 1]), 'addr': addr,
                'ours': bool(re.search(r'\bOURS\b', hdr)),
            }
            i = k + 1
            continue
        i += 1


def load_funcs():
    funcs = collections.OrderedDict()
    main = os.path.join(PORT, 'goz.c')
    parse_file(main, funcs)
    for inc in INCLUDE.findall(open(main, encoding='utf-8', errors='replace').read()):
        p = os.path.join(PORT, inc)
        if inc.endswith(('.c', '.h')) and os.path.isfile(p):
            before = len(funcs)
            parse_file(p, funcs)
            if len(funcs) == before:
                continue
    names = set(funcs)
    for f in funcs.values():
        f['calls'] = sorted({c for c in CALL.findall(f['body']) if c in names and c != f['name']})
        f['callers'] = []
    for f in funcs.values():
        for c in f['calls']:
            funcs[c]['callers'].append(f['name'])
    return funcs


def dispatched(funcs):
    """The functions FUN_165f's switch calls: the AI entries."""
    f = funcs.get('FUN_165f')
    if not f:
        return set()
    return {c for c in re.findall(r'\b(\w+)\(\);', f['body']) if c in funcs}


def docs_homes():
    """{guest addr: {doc}} from entry tables, {doc: text} for name mentions."""
    by_addr = collections.defaultdict(set)
    text = {}
    for fn in sorted(os.listdir(DOCS)):
        if not fn.endswith('.txt'):
            continue
        doc = fn[:-4]
        t = open(os.path.join(DOCS, fn), encoding='utf-8', errors='replace').read()
        text[doc] = t
        for line in t.split('\n'):
            m = TABLE_ROW.match(line)
            if m:
                by_addr[int(m.group(1), 16)].add(doc)
    return by_addr, text


def assign(funcs):
    by_addr, text = docs_homes()
    for f in funcs.values():
        f['docs'] = sorted(d for d, t in text.items() if re.search(r'\b%s\b' % re.escape(f['name']), t)
                           or (f['addr'] is not None and f['addr'] in by_addr.get(f['addr'], ())))
        tab = by_addr.get(f['addr'], set()) if f['addr'] is not None else set()
        f['docs'] = sorted(set(f['docs']) | tab)
        f['tabled'] = sorted(tab)
        f['group'] = None
        f['why'] = ''

    def put(f, g, why):
        f['group'], f['why'] = g, why

    for f in funcs.values():
        if f['file'] in FILE_GROUP:
            put(f, FILE_GROUP[f['file']], 'file')
    for g, names in SEEDS.items():
        for n in names:
            if n in funcs and funcs[n]['group'] is None:
                put(funcs[n], g, 'seed')
    for n in dispatched(funcs):
        if funcs[n]['group'] is None and n not in ('cur_actor',):
            put(funcs[n], 'ai', 'seed')
    for f in funcs.values():
        if f['group'] is None and len(f['tabled']) == 1:
            d = f['tabled'][0]
            put(f, GROUP_OF_DOC.get(d, d), 'docs')
    for f in funcs.values():
        if f['group'] is None and len(f['docs']) == 1:
            d = f['docs'][0]
            put(f, GROUP_OF_DOC.get(d, d), 'mention')

    def follow_callers():
        changed = True
        while changed:
            changed = False
            for f in funcs.values():
                if f['group'] is not None or not f['callers']:
                    continue
                gs = {funcs[c]['group'] for c in f['callers']}
                if len(gs) == 1 and None not in gs:
                    put(f, gs.pop(), 'callers')
                    changed = True

    follow_callers()
    for f in funcs.values():
        if (f['group'] is None and f['addr'] is not None and f['addr'] < OVERLAY
                and sum(funcs[c]['group'] == 'ai' for c in f['callers']) >= 2):
            put(f, LIBRARY, 'library')
    for f in funcs.values():
        if f['group'] is None and f['addr'] is not None and f['addr'] >= OVERLAY:
            put(f, 'ai', 'overlay')
    anchors = sorted((f['addr'], f['group'], f['name']) for f in funcs.values()
                     if f['why'] in ('docs', 'mention') and f['addr'] is not None and f['addr'] < OVERLAY)
    for f in funcs.values():
        if f['group'] is None and f['addr'] is not None:
            below = [p for p in anchors if p[0] <= f['addr']]
            if below:
                put(f, below[-1][1], 'near %s' % below[-1][2])
    follow_callers()
    for f in funcs.values():
        if f['group'] is None:
            put(f, 'host', 'host') if f['ours'] or f['addr'] is None else put(f, '?', '?')


def fmt_addr(a):
    return '$%04X' % a if a is not None else '-'


def caller_note(funcs, f):
    cs = f['callers']
    if not cs:
        return 'no callers'
    if len(cs) == 1:
        return 'only ' + cs[0]
    gs = collections.Counter(funcs[c]['group'] for c in cs)
    return '%d: %s' % (len(cs), ' '.join('%s %d' % kv for kv in sorted(gs.items(), key=lambda kv: (-kv[1], kv[0]))))


def table(funcs, rows):
    out = ['%-6s %-30s %-20s %5s  %-10s %-22s %-20s %s' % (
        'guest', 'function', 'where', 'lines', 'group', 'reason', 'docs', 'callers')]
    for f in rows:
        out.append('%-6s %-30s %-20s %5d  %-10s %-22s %-20s %s' % (
            fmt_addr(f['addr']), f['name'], '%s:%d' % (f['file'], f['line']), f['len'],
            f['group'], f['why'][:22], ','.join(f['docs'])[:20] or '-', caller_note(funcs, f)))
    return out


def order(f):
    return (f['group'], f['addr'] if f['addr'] is not None else 0x10000, f['name'])


def summary(funcs):
    out = ['', 'GROUPS', '%-10s %6s %7s   %s' % ('group', 'funcs', 'lines', 'reasons')]
    by = collections.defaultdict(list)
    for f in funcs.values():
        by[f['group']].append(f)
    for g in sorted(by):
        fs = by[g]
        why = collections.Counter(f['why'].split()[0] for f in fs)
        out.append('%-10s %6d %7d   %s' % (g, len(fs), sum(f['len'] for f in fs),
                                         ' '.join('%s %d' % kv for kv in sorted(why.items()))))
    out.append('%-10s %6d %7d' % ('total', len(funcs), sum(f['len'] for f in funcs.values())))
    edges = collections.Counter()
    for f in funcs.values():
        for c in f['calls']:
            if funcs[c]['group'] != f['group']:
                edges[(f['group'], funcs[c]['group'])] += 1
    out += ['', 'CALLS BETWEEN GROUPS (caller -> callee: edges)']
    for (a, b), n in sorted(edges.items(), key=lambda kv: (kv[0][0], -kv[1], kv[0][1])):
        out.append('   %-10s -> %-10s %4d' % (a, b, n))
    shared = [f for f in funcs.values() if len({funcs[c]['group'] for c in f['callers']}) > 1]
    out += ['', 'CALLED FROM MORE THAN ONE GROUP (%d; these need a prototype every caller sees)' % len(shared)]
    for f in sorted(shared, key=lambda f: -len(f['callers'])):
        out.append('   %-28s %-10s %s' % (f['name'], f['group'], caller_note(funcs, f)))
    return out


def norm(body):
    return re.sub(r'/\*.*?\*/|//[^\n]*', '', body, flags=re.S).split()


def dups(funcs, pct):
    out = ['NEAR-DUPLICATE BODIES (>= %d%% similar, at least 12 tokens)' % pct]
    toks = {n: norm(f['body']) for n, f in funcs.items()}
    names = [n for n in funcs if len(toks[n]) >= 12]
    hits = []
    for i, a in enumerate(names):
        for b in names[i + 1:]:
            la, lb = len(toks[a]), len(toks[b])
            if min(la, lb) * 100 < pct * max(la, lb):
                continue
            sm = difflib.SequenceMatcher(None, toks[a], toks[b], autojunk=False)
            if sm.real_quick_ratio() * 100 < pct or sm.quick_ratio() * 100 < pct:
                continue
            r = sm.ratio() * 100
            if r >= pct:
                hits.append((r, a, b))
    for r, a, b in sorted(hits, reverse=True):
        out.append('   %3d%%  %-28s %-28s %4d/%d lines' % (r, a, b, funcs[a]['len'], funcs[b]['len']))
    if not hits:
        out.append('   none')
    return out


def cycles(edges):
    """{node: component id}: nodes that call each other share an id."""
    index, low, stack, on, comp = {}, {}, [], set(), {}
    for root in edges:
        if root in index:
            continue
        work = [(root, iter(edges[root]))]
        index[root] = low[root] = len(index)
        stack.append(root)
        on.add(root)
        while work:
            v, it = work[-1]
            w = next(it, None)
            if w is not None:
                if w not in index:
                    index[w] = low[w] = len(index)
                    stack.append(w)
                    on.add(w)
                    work.append((w, iter(edges[w])))
                elif w in on:
                    low[v] = min(low[v], index[w])
                continue
            work.pop()
            if work:
                low[work[-1][0]] = min(low[work[-1][0]], low[v])
            if low[v] == index[v]:
                while True:
                    w = stack.pop()
                    on.discard(w)
                    comp[w] = v
                    if w == v:
                        break
    return comp


def order_nodes(wait, key):
    """[(node, needs_proto)]: each node after the nodes it waits on, so
    none needs a prototype. Only a call cycle forces a node out before a
    callee; that callee is used before its definition and needs_proto. Of
    the cycle members free to go next, the one that leaves the fewest
    prototypes in the greedy rest goes (ties: lowest key)."""
    comp = cycles(wait)
    nodes = list(wait)

    def free(done):
        return [n for n in nodes if n not in done
                and all(c in done or comp[c] == comp[n] for c in wait[n])]

    def run(done, first):
        done, fwd = set(done), set()
        n = first
        while True:
            fwd |= wait[n] - done
            done.add(n)
            if len(done) == len(nodes):
                return fwd
            ready = [m for m in nodes if m not in done and wait[m] <= done]
            n = min(ready or free(done), key=key)

    done, seq, fwd = set(), [], set()
    while len(done) < len(nodes):
        ready = [n for n in nodes if n not in done and wait[n] <= done]
        if ready:
            n = min(ready, key=key)
        else:
            n = min(free(done), key=lambda c: (len(fwd | run(done, c)), key(c)))
        fwd |= wait[n] - done - {n}
        seq.append(n)
        done.add(n)
    return [(n, n in fwd) for n in seq]


def callee_first(funcs, names):
    """[(name, needs_proto)] with each function after its callees in names."""
    key = lambda n: (funcs[n]['addr'] if funcs[n]['addr'] is not None else 0x10000, n)
    return order_nodes({n: {c for c in funcs[n]['calls'] if c in names} for n in names}, key)


def ordering(funcs, group):
    names = set(funcs) if group == 'all' else {n for n, f in funcs.items() if f['group'] == group}
    if not names:
        sys.exit('goz_fnmap: no group %s' % group)
    seq = callee_first(funcs, names)
    out = ['CALLEE-FIRST ORDER: %s (%d functions, %d PROTO)' % (
        group, len(seq), sum(p for _, p in seq))]
    for i, (n, proto) in enumerate(seq, 1):
        f = funcs[n]
        out.append('%4d  %-6s %-30s %-20s %s' % (i, fmt_addr(f['addr']), n, '%s:%d' % (f['file'], f['line']),
                                                'PROTO' if proto else ''))
    if group != 'all':
        main = [f for f in funcs.values() if f['file'] == 'goz.c' and f['name'] not in names]
        callees = [f for f in main if any(f['name'] in funcs[n]['calls'] for n in names)]
        callers = [f for f in main if any(c in names for c in f['calls'])]
        after = max(callees, key=lambda f: f['line']) if callees else None
        before = min(callers, key=lambda f: f['line']) if callers else None
        out.append('')
        out.append('include after  %s' % ('goz.c:%d %s' % (after['line'], after['name']) if after else '-'))
        out.append('include before %s' % ('goz.c:%d %s' % (before['line'], before['name']) if before else '-'))
    return out


def one(funcs, n):
    f = funcs[n]
    out = table(funcs, [f])
    out.append('calls:   ' + (' '.join(f['calls']) or '-'))
    out.append('callers: ' + (' '.join('%s(%s)' % (c, funcs[c]['group']) for c in sorted(f['callers'])) or '-'))
    return out


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--group')
    ap.add_argument('--fn')
    ap.add_argument('--dups', type=int, nargs='?', const=85)
    ap.add_argument('--order')
    ap.add_argument('--out')
    a = ap.parse_args(argv)
    funcs = load_funcs()
    assign(funcs)
    if a.order:
        lines = ordering(funcs, a.order)
    elif a.fn:
        if a.fn not in funcs:
            sys.exit('goz_fnmap: no function %s' % a.fn)
        lines = one(funcs, a.fn)
    elif a.dups is not None:
        lines = dups(funcs, a.dups)
    else:
        rows = sorted((f for f in funcs.values() if not a.group or f['group'] == a.group), key=order)
        lines = table(funcs, rows)
        if not a.group:
            lines += summary(funcs)
    text = '\n'.join(lines) + '\n'
    if a.out:
        open(a.out, 'w', encoding='ascii', errors='replace', newline='\n').write(text)
        print('goz_fnmap: %d lines -> %s' % (len(lines), a.out))
    else:
        sys.stdout.write(text)


if __name__ == '__main__':
    main(sys.argv[1:])
