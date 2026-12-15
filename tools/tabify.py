#!/usr/bin/env python
"""OURS. Leading-space indentation -> TABS. CLAUDE.md rule 8.

    py -3.10 tools/tabify.py --check         report lines indented with spaces
    py -3.10 tools/tabify.py --fix           convert every tab-indented file
    py -3.10 tools/tabify.py --fix FILE ...  convert just those
    py -3.10 tools/tabify.py --selftest      prove the check and the fix

WHICH FILES is goz_scope.tab_files(): the port (goz_pc/, not its SDL/
copy) and the Gearlynx directories we create fresh. Upstream Gearlynx,
and our older Gearlynx files written in its style, keep upstream's
four spaces and are never touched.

THE GOZ STYLE IS TABS ALL THE WAY. A continuation line is indented one
more TAB than its statement, not aligned with spaces under an open
parenthesis. That is what goz_pc/ already does, and it is why this is
not spin's tabify: spin aligns continuations with spaces, so its
converter would rewrite about 500 correct lines here, and it reads a
braceless if body after a wrapped condition as a continuation.

A line is BAD when its leading whitespace has a space before a tab, or
four or more spaces anywhere in it. Up to three spaces after the tabs
are fine alignment (" * " under a block comment's opener, a one-space
nudge in a table) and are kept. Lines inside a block comment and blank
lines are never touched.

THE FIX CANNOT MOVE ANYTHING: the leading whitespace is expanded at
four columns and rewritten as width//4 tabs plus width%4 spaces, so
every line expands back to exactly what it was. That is checked anyway
and nothing is written if it fails. Line endings are kept per file.
"""
import os
import sys

import goz_scope

TAB = 4
OPTIONS = ('--check', '--fix', '--selftest')


def files(args):
    if args:
        return [goz_scope.rel(a) for a in args]
    return goz_scope.tab_files()


def split_lead(line):
    i = 0
    while i < len(line) and line[i] in ' \t':
        i += 1
    return line[:i], line[i:]


def bad_lead(lead):
    return ' \t' in lead or '    ' in lead


def comment_state(line, in_comment):
    """in_comment after this line. Quotes are not parsed: a /* inside a
    string literal would confuse it, and the fix is still lossless."""
    i = 0
    while i < len(line):
        if in_comment:
            j = line.find('*/', i)
            if j < 0:
                return True
            in_comment = False
            i = j + 2
        else:
            j = line.find('/*', i)
            k = line.find('//', i)
            if j < 0 or (0 <= k < j):
                return False
            in_comment = True
            i = j + 2
    return in_comment


def convert(text):
    """(new text, [line numbers that were bad])."""
    out, bad = [], []
    in_comment = False
    for n, line in enumerate(text.split('\n'), 1):
        was = in_comment
        in_comment = comment_state(line, in_comment)
        lead, body = split_lead(line)
        if was or not body or not bad_lead(lead):
            out.append(line)
            continue
        w = len(lead.expandtabs(TAB))
        out.append('\t' * (w // TAB) + ' ' * (w % TAB) + body)
        bad.append(n)
    return '\n'.join(out), bad


def lossless(a, b):
    x, y = a.split('\n'), b.split('\n')
    return len(x) == len(y) and all(
        p.expandtabs(TAB) == q.expandtabs(TAB) for p, q in zip(x, y))


def read(path):
    raw = open(os.path.join(goz_scope.ROOT, path), 'rb').read()
    raw = raw.decode('latin-1')
    nl = '\r\n' if '\r\n' in raw else '\n'
    return raw.replace('\r\n', '\n'), nl


def selftest():
    src = '\n'.join((
        'void f(void)',
        '{',
        '\tif (a &&',
        '\t\tb)',
        '\t\treturn;',
        '    x = 1;',
        '\t    y = 2;',
        '  \tz = 3;',
        '\t /* aligned */',
        '/*',
        '    indented comment text',
        ' */',
        '}'))
    new, bad = convert(src)
    ok = bad == [6, 7, 8] and lossless(src, new)
    want = ['\tx = 1;', '\t\ty = 2;', '\tz = 3;']
    ok = ok and [new.split('\n')[i - 1] for i in bad] == want
    print('selftest %s (flagged %s)' % ('ok' if ok else 'FAILED', bad))
    return 0 if ok else 1


def main(argv):
    unknown = [a for a in argv if a.startswith('-') and a not in OPTIONS]
    if unknown or not any(a in OPTIONS for a in argv):
        sys.exit('tabify.py: give one of %s' % ' '.join(OPTIONS))
    if '--selftest' in argv:
        return selftest()
    fix = '--fix' in argv
    total = 0
    for p in files([a for a in argv if not a.startswith('--')]):
        text, nl = read(p)
        new, bad = convert(text)
        if not bad:
            continue
        total += len(bad)
        if not lossless(text, new):
            print('%s: REFUSED - conversion would move text' % p)
            continue
        if fix:
            with open(os.path.join(goz_scope.ROOT, p), 'wb') as fh:
                fh.write(new.replace('\n', nl).encode('latin-1'))
            print('%s: converted %d line(s)' % (p, len(bad)))
        else:
            print('%s: %d space-indented line(s), first at %d'
                  % (p, len(bad), bad[0]))
    print('\n%d line(s) %s.' % (total, 'converted' if fix else 'to convert'))
    return 1 if total and not fix else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
