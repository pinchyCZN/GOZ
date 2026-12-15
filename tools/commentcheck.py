#!/usr/bin/env python
# copied from spin tools/commentcheck.py (itself from rupture)
"""Comment-anchor integrity for our C. CLAUDE.md rule 9.3.

    py -3.10 tools/commentcheck.py            every finding
    py -3.10 tools/commentcheck.py --count    just the totals
    py -3.10 tools/commentcheck.py --selftest prove each rule fires
    py -3.10 tools/commentcheck.py FILE ...   just those files

journalcheck.py polices what a comment SAYS. This polices where it
SITS:

  orphaned        a block comment with nothing attached under it,
                  because something was inserted between the comment
                  and the thing it described
  stacked         two block comments in a row at file scope, which is
                  how a second explanation gets bolted onto a first
                  instead of replacing it
  no-provenance   a port function whose header says neither where in
                  the guest it came from nor that it is OURS (rule 10)

PROVENANCE IN GOZ IS ANY OF: ORIGIN, a Ghidra name (FUN_xxxx), or the
word Guest/guest with a $xxxx address, in the comment run directly
above the definition - or a function NAME carrying the address
(FUN_0699, ai_box_7771). Those are the forms goz.c already uses. OURS marks a
routine with no counterpart in the cart. Gearlynx files are wholly
ours and are not asked for one.

The address checks spin has (dead-origin, bare-address) need a Ghidra
symbol export, which GOZ does not have yet; see CLAUDE.md rule 10.
"""
import io
import os
import re
import sys

import goz_scope

ORIGIN_RX = re.compile(r'\bORIGIN\b|\bFUN_[0-9A-Fa-f]{4}\b'
                       r'|\b[Gg]uest\b[^\n]*\$[0-9A-Fa-f]{2,4}')
OURS_RX = re.compile(r'\bOURS\b')
NAME_RX = re.compile(r'^FUN_[0-9A-Fa-f]{4}$|_[0-9A-Fa-f]{4}$')

RULE = re.compile(r'[-=]{3,}')


def is_divider(text):
    """A one-line /* ---- section ---- */ marker, not an explanation.

    IT MUST ACTUALLY CARRY A RULE. Accepting any short one-line
    comment lets the real accretion - two plain comments stacked -
    through unnoticed.
    """
    t = text.strip()
    if '\n' in t or not t.startswith('/*') or not t.endswith('*/'):
        return False
    return bool(RULE.search(t[2:-2]))


def blocks(lines):
    """Yield (start, end, text) for every /* ... */ block at column 0."""
    i = 0
    while i < len(lines):
        if lines[i].startswith('/*'):
            j = i
            while j < len(lines) and '*/' not in lines[j]:
                j += 1
            yield (i, min(j, len(lines) - 1),
                   '\n'.join(lines[i:j + 1]))
            i = j + 1
        else:
            i += 1


def next_code_line(lines, after):
    k = after + 1
    while k < len(lines) and not lines[k].strip():
        k += 1
    return k if k < len(lines) else None


FUNC = re.compile(r'^[A-Za-z_][A-Za-z0-9_ \t*&:<>,~]*?\b(~?[A-Za-z_]\w*)\s*\(')
KEYWORDS = ('if', 'while', 'for', 'switch', 'return', 'sizeof')


def definitions(lines):
    """Yield (line_index, name) for every function DEFINITION.

    A declarator at column 0 whose own line or one of the next few
    opens a brace before any semicolon. GOZ puts the brace both on the
    signature line and alone below it.
    """
    for i, ln in enumerate(lines):
        if not ln or ln[0].isspace() or ln.startswith(('/*', '*', '#', '//')):
            continue
        m = FUNC.match(ln)
        if not m or m.group(1) in KEYWORDS:
            continue
        if '=' in ln.split('(')[0]:
            continue
        j = i
        found = False
        while j < len(lines) and j - i <= 4:
            code = lines[j].split('//')[0]
            if ';' in code:
                break
            if '{' in code:
                found = True
                break
            j += 1
        if found:
            yield i, m.group(1)


def preceding_comment(lines, at):
    """The comment run - block and // lines - directly above `at`."""
    k = at - 1
    while k >= 0 and not lines[k].strip():
        k -= 1
    end = k
    while k >= 0:
        t = lines[k].strip()
        if t.startswith('//'):
            k -= 1
            continue
        if t.startswith(('/*', '*')):
            while k >= 0 and not lines[k].lstrip().startswith('/*'):
                k -= 1
            k -= 1
            continue
        break
    return '\n'.join(lines[k + 1:end + 1])


def marker(text):
    if OURS_RX.search(text):
        return 'OURS'
    if ORIGIN_RX.search(text):
        return 'ORIGIN'
    return None


def check(path, want_provenance=True):
    rel = path.replace(os.sep, '/')
    full = os.path.join(goz_scope.ROOT, path)
    lines = io.open(full, encoding='ascii', errors='replace').read()
    lines = lines.replace('\r\n', '\n').split('\n')
    out = []

    for start, end, text in blocks(lines):
        if start == 0 or is_divider(text):
            continue
        k = next_code_line(lines, end)
        if k is None:
            out.append((start + 1, 'orphaned',
                        'block comment at end of file, attached to nothing'))
        elif lines[k].startswith('/*'):
            out.append((start + 1, 'stacked',
                        'block comment followed by another block comment'))

    if want_provenance and path.endswith(('.c', '.cpp')):
        for at, name in definitions(lines):
            if NAME_RX.search(name):
                continue
            if marker(preceding_comment(lines, at)) is None:
                out.append((at + 1, 'no-provenance',
                            '%s() names no guest origin and is not OURS'
                            % name))
    return rel, out


FIXTURES = [
    ('orphaned', """\
/* a header, which is allowed to stand alone */

#include "x.h"

/* Guest $07C3 - this sat on a function that moved */
"""),
    ('stacked', """\
/* a header */

/* one explanation */
/* a second bolted on beside it */
void f(void);
"""),
    ('no-provenance', """\
/* a header */

/* does a thing, says nothing of where it came from */
void f(void)
{
}
"""),
    ('clean', """\
/* a header */

/* ---- a divider ------------------------------------------- */

/*
 * load_stage - reset world state. Guest: FUN_07c3 ($07c3).
 */
// FUN_07c3
void load_stage(void)
{
}

/* OURS. Host frame pacing. */
static void pace(void) {
}

void FUN_0699(void)
{
}

/*
 * ai_pipe_1fe9 - guest t$73/$74 JMP $1FE9.
 */
void ai_pipe_1fe9(void)
{
}
"""),
]


def selftest():
    """Prove each rule fires, because a silent checker is not trusted."""
    import tempfile
    bad = 0
    for want, text in FIXTURES:
        fd, path = tempfile.mkstemp(suffix='.c')
        os.close(fd)
        io.open(path, 'w', encoding='ascii').write(text)
        try:
            _rel, hits = check(path)
        finally:
            os.remove(path)
        kinds = sorted(set(k for _l, k, _m in hits))
        ok = (not hits) if want == 'clean' else (want in kinds)
        print('  %-14s -> %-28s %s'
              % (want, ','.join(kinds) if kinds else '(nothing)',
                 'ok' if ok else 'FAILED'))
        if not ok:
            bad += 1
    print()
    print('selftest: %s' % ('every rule fires' if not bad
                            else '%d rule(s) did not' % bad))
    return 1 if bad else 0


def main(argv):
    if '--selftest' in argv:
        return selftest()
    count_only = '--count' in argv
    named = [a for a in argv[1:] if not a.startswith('--')]
    paths = [goz_scope.rel(a) for a in named] or goz_scope.code_files()
    total, by_kind, nfiles = 0, {}, 0
    for path in paths:
        rel, hits = check(path, want_provenance=not goz_scope.is_gear(path))
        if not hits:
            continue
        nfiles += 1
        if not count_only:
            print(rel)
        for line, kind, msg in hits:
            total += 1
            by_kind[kind] = by_kind.get(kind, 0) + 1
            if not count_only:
                print('  %5d  %-14s %s' % (line, kind, msg))
    print()
    print('%d finding(s) in %d file(s)' % (total, nfiles))
    for kind in sorted(by_kind):
        print('   %-14s %d' % (kind, by_kind[kind]))
    if total:
        print()
        print('A comment must sit against the thing it describes, and a')
        print('port function must say where it came from - rules 9.3, 10.')
    return 1 if total else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
