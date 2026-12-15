#!/usr/bin/env python3
# copied from spin tools/commentbudget.py (itself from rupture)
"""Comment budget for hand-written code. See README-commentbudget.txt.

    py -3.10 tools/commentbudget.py            the working tree diff
    py -3.10 tools/commentbudget.py --reduce   a REDUCTION pass: comment
                                               must go DOWN
    py -3.10 tools/commentbudget.py --blocks   every oversized comment block
    py -3.10 tools/commentbudget.py --inline   only the in-body rule
    py -3.10 tools/commentbudget.py --selftest prove the in-body rule fires

THE IN-BODY RULE IS ABSOLUTE AND IS NOT A BUDGET. A comment indented
inside the body of a function we WROTE - anything under tools/, any
Gearlynx code, and any port function whose header says OURS or names
no guest origin - is refused however short it is and however much code
sits beside it. A three-line fix carrying a paragraph is the failure
this exists to stop, and a ratio cannot catch it: the paragraph is
legal as soon as the fix is long enough.

Where the explanation goes instead is the function's OWN header
comment, or the notes. Two things are exempt, both because they cannot
live anywhere else: a provenance marker (ORIGIN, OURS, FUN_xxxx), and
the body of a TRANSCRIBED function - one whose header names its guest
origin (ORIGIN, FUN_xxxx, Guest $xxxx, or a name like ai_box_7771) -
where a note about the original's 6502 is pinned to the line it
describes.

THE DEFAULT GATE PERMITS GROWTH AND THAT IS DELIBERATE: net comment
may not exceed net code, so a change that adds code may explain it.
--reduce requires the net to be NEGATIVE and ignores the code delta.

TWO REPOSITORIES ARE READ. N:/DEV/GOZ, and Gearlynx_src/, which is its
own repository and is gitignored here. Both are measured against their
last commit. UNTRACKED files are counted as wholly added: spin's copy
read only `git diff', so a new file was invisible to it until somebody
committed it - which is exactly when it is too late to object.
"""
import argparse
import os
import re
import subprocess
import sys

import goz_scope

MAX_BLOCK = 12          # lines in one /* */ or // run
ROOT = goz_scope.ROOT
CODE_EXT = ('.c', '.h', '.cpp', '.py')

# tools/ is under the in-body rule but NOT the ratio: a tool's
# docstring is its only documentation and has nowhere else to go.
SKIP = ('tools/', 'decomp/', 'goz_pc/SDL/',
        'Gearlynx_src/platforms/shared/dependencies/',
        'Gearlynx_src/tests/', 'Gearlynx_src/platforms/windows/')
INLINE_SKIP = ('decomp/', 'goz_pc/SDL/',
               'Gearlynx_src/platforms/shared/dependencies/',
               'Gearlynx_src/tests/', 'Gearlynx_src/platforms/windows/')

ORIGIN_RX = re.compile(r'\bORIGIN\b|\bFUN_[0-9A-Fa-f]{4}\b'
                       r'|\b[Gg]uest\b[^\n]*\$[0-9A-Fa-f]{2,4}')
OURS_RX = re.compile(r'\bOURS\b')
NAME_RX = re.compile(r'\b(FUN_[0-9A-Fa-f]{4}|\w+_[0-9A-Fa-f]{4})\s*\(')
PROV_LINE = re.compile(r'^(/\*|\*|//|#)\s*(ORIGIN|OURS|FUN_[0-9A-Fa-f]{4})\b')


def ours(path):
    p = path.replace('\\', '/')
    return p.endswith(CODE_EXT) and not p.startswith(SKIP)


def authored(path):
    p = path.replace('\\', '/')
    return p.endswith(CODE_EXT) and not p.startswith(INLINE_SKIP)


C_DIRECTIVES = ('define', 'include', 'if', 'ifdef', 'ifndef', 'else',
                'elif', 'endif', 'undef', 'pragma', 'error', 'line')


def directive(t):
    """The word after a leading '#', or '' - a C preprocessor test.

    A '#' LINE IS NOT ALWAYS A COMMENT. Read as Python commentary, every
    #define in a .c file would count as comment.
    """
    w = t[1:].lstrip().split('(')[0].split()
    return w[0] if w else ''


def is_comment(line):
    """A comment line in C or Python.

    A BARE LEADING STAR IS NOT ENOUGH. "*ou = x;" is a dereference,
    while a block comment's continuation is "* " or a star alone.
    A Python docstring is not detected, so the gate under-counts
    Python comment; --blocks partly covers it.
    A TRAILING COMMENT IS CODE. "N(x, u8, 0x29) /* why */" ends in */
    like a block's last line, but code comes before its /*.
    """
    t = line.strip()
    if t.startswith('#'):
        return directive(t) not in C_DIRECTIVES
    if t.startswith(('/*', '//', '*/')):
        return True
    if t.endswith('*/'):
        return '/*' not in t
    return t == '*' or t.startswith('* ')


def is_provenance(t):
    """An ORIGIN, OURS or FUN_xxxx marker line is METADATA, not commentary.

    Rule 10 requires one on every port function. A line the project
    mandates cannot also be penalised for existing. Only the marker's
    OWN line is exempt; prose continuing under it counts normally.
    """
    return bool(PROV_LINE.match(t))


def git(repo, *args):
    return subprocess.run(['git'] + list(args), cwd=repo,
                          capture_output=True, text=True,
                          errors='replace').stdout


REPOS = (('', ROOT), (goz_scope.GEAR + '/', os.path.join(ROOT, goz_scope.GEAR)))


def untracked():
    """[(repo-relative path, lines)] for untracked code files."""
    res = []
    for prefix, repo in REPOS:
        if not os.path.isdir(os.path.join(repo, '.git')):
            continue
        for p in git(repo, 'ls-files', '--others',
                     '--exclude-standard').splitlines():
            path = prefix + p
            if not path.endswith(CODE_EXT):
                continue
            try:
                with open(os.path.join(repo, p), encoding='utf-8',
                          errors='replace') as fh:
                    res.append((path, fh.read().splitlines()))
            except OSError:
                pass
    return res


def diff_text():
    """[(repo prefix, git diff -U0 text)] for both repositories."""
    out = []
    for prefix, repo in REPOS:
        if os.path.isdir(os.path.join(repo, '.git')):
            out.append((prefix, git(repo, 'diff', '-U0')))
    return out


def added_with_lines():
    """[(path, line number in the new file, text)] for added lines."""
    res = []
    for prefix, text in diff_text():
        path, n = None, 0
        for line in text.splitlines():
            if line.startswith('+++ '):
                path = prefix + line[6:] if line.startswith('+++ b/') else None
            elif line.startswith('@@'):
                m = re.search(r'\+(\d+)', line)
                n = int(m.group(1)) if m else 0
            elif line.startswith('+') and not line.startswith('+++'):
                if path and authored(path):
                    res.append((path, n, line[1:]))
                n += 1
    for path, lines in untracked():
        if authored(path):
            for n, l in enumerate(lines, 1):
                res.append((path, n, l))
    return res


ACCESS = ('public:', 'protected:', 'private:')


def is_data_definition(line):
    """Does this column-zero line open DATA rather than a function?

    A struct's field comments and a table's row comments document a
    layout and have nowhere else to live. A table's opening line has
    an = before any bracket, where a function has its parameters.
    """
    t = line.strip()
    if t.startswith(('typedef', 'struct', 'class', 'union', 'enum',
                     'static struct', 'static const struct')):
        return True
    return '=' in t.split('(')[0]


def opens_data(lines, idx):
    i = min(idx, len(lines) - 1)
    while i >= 0:
        l = lines[i]
        if (l.strip() and not l[:1].isspace()
                and not l.lstrip().startswith(('/*', '*', '//', '#'))
                and l.strip() not in ACCESS):
            return is_data_definition(l)
        i -= 1
    return False


def ends_macro(lines, idx):
    """Is this the last line of a multi-line #define body?

    Every other line of the body ends in a backslash, so is_comment never
    sees it; a row comment on the last line is the same row comment.
    """
    return idx > 0 and lines[idx - 1].rstrip().endswith('\\')


def enclosing_marker(lines, idx):
    """'ORIGIN' or 'OURS' for the function containing line idx, else None.

    IT HAS TO FIND THE DEFINITION FIRST. A transcribed body may carry
    guest addresses of its own against single lines, so the nearest
    marker ABOVE a line is often one of those. Walking up to the
    definition - column zero, not a comment - and reading the run
    above THAT tells a function we wrote from one we transcribed.
    """
    i = min(idx, len(lines) - 1)
    while i >= 0:
        l = lines[i]
        if (l.strip() and not l[:1].isspace()
                and not l.lstrip().startswith(('/*', '*', '//', '#'))):
            break
        i -= 1
    while i >= 0 and lines[i].strip() == '{':
        i -= 1
    if i < 0:
        return None
    sig = lines[i]
    j = i - 1
    while j >= 0 and not lines[j].strip():
        j -= 1
    run = []
    while j >= 0 and is_comment(lines[j]):
        run.append(lines[j])
        j -= 1
    text = '\n'.join(run)
    if OURS_RX.search(text):
        return 'OURS'
    if ORIGIN_RX.search(text) or NAME_RX.search(sig):
        return 'ORIGIN'
    return None


def in_header_block(lines, idx):
    """Is this comment line part of a block that starts at column 0?"""
    i = min(idx, len(lines) - 1)
    while i >= 0 and is_comment(lines[i]):
        if lines[i].strip() and not lines[i][:1].isspace():
            return True
        i -= 1
    return False


def read_lines(path):
    try:
        with open(os.path.join(ROOT, path), encoding='utf-8',
                  errors='replace') as fh:
            return fh.read().splitlines()
    except OSError:
        return []


def report_inline():
    bad = 0
    cache = {}
    for path, n, text in added_with_lines():
        if not is_comment(text) or not text[:1].isspace():
            continue
        if is_provenance(text.strip()):
            continue
        if path not in cache:
            cache[path] = read_lines(path)
        lines = cache[path]
        if in_header_block(lines, n - 1):
            continue
        if opens_data(lines, n - 1) or ends_macro(lines, n - 1):
            continue
        if (not goz_scope.is_gear(path)
                and enclosing_marker(lines, n - 1) == 'ORIGIN'):
            continue
        print('%s:%d  in-body comment: %s' % (path, n, text.strip()))
        bad += 1
    if bad:
        print('\n%d in-body comment line(s) in code we wrote. Put it in '
              'the function header or the notes, or delete it.' % bad)
    return bad


def diff_lines():
    """{path: (added, removed)} for hand-written code, both repos."""
    d = {}
    for prefix, text in diff_text():
        path = None
        for line in text.splitlines():
            if line.startswith('+++ '):
                p = prefix + line[6:] if line.startswith('+++ b/') else None
                path = p if p and ours(p) else None
                if path:
                    d.setdefault(path, ([], []))
            elif not path:
                continue
            elif line.startswith('+') and not line.startswith('+++'):
                d[path][0].append(line[1:])
            elif line.startswith('-') and not line.startswith('---'):
                d[path][1].append(line[1:])
    for path, lines in untracked():
        if ours(path):
            d[path] = (lines, [])
    return d


def blocks(text):
    """Yield (start_line, length) for each run of comment lines."""
    run = 0
    start = 0
    for n, line in enumerate(text.splitlines(), 1):
        if is_comment(line):
            if not run:
                start = n
            run += 1
        else:
            if run:
                yield start, run
            run = 0
    if run:
        yield start, run


def counts(lines):
    """Comment and code line counts. A provenance marker is neither."""
    body = [l for l in lines if not is_provenance(l.strip())]
    c = sum(1 for l in body if is_comment(l))
    k = sum(1 for l in body if l.strip() and not is_comment(l))
    return c, k


def report_diff(reduce_mode=False):
    """The ratio gate, per file and in total.

    The counts are NET, so replacing a long comment with a short one
    counts as the reduction it is rather than the addition it
    contains. A HEADER IS MEASURED ON THE TOTAL, NOT ON ITSELF: its
    code is a signature and its comment the contract.
    """
    bad = 0
    tc = tk = 0
    touched = 0
    for path, (add, rem) in sorted(diff_lines().items()):
        ac, ak = counts(add)
        rc, rk = counts(rem)
        c, k = ac - rc, ak - rk
        tc += c
        tk += k
        if not (ac or ak or rc or rk):
            continue
        if ac or rc:
            touched += 1
        if reduce_mode:
            over = (ac or rc) and c >= 0
            flag = '  GREW' if over else ''
        else:
            over = c > max(k, 0)
            flag = '  OVER' if over else ''
        print('%-48s comment %+4d  code %+4d%s' % (path, c, k, flag))
        if over:
            if path.endswith('.h'):
                print('%-48s   ^ header, counted in the total only' % '')
            else:
                bad += 1
    if tc or tk:
        print('%-48s comment %+4d  code %+4d' % ('TOTAL', tc, tk))
    if reduce_mode:
        if touched and tc >= 0:
            print('\na reduction pass must REMOVE comment and this one is '
                  '%+d - shorten a block or move it to the notes' % tc)
            bad += 1
    elif tc > max(tk, 0):
        print('\nthis change adds more comment than code - move the '
              'explanation to the notes and leave a one-line pointer')
        bad += 1
    return bad


def report_blocks():
    n = 0
    for rel in goz_scope.code_files():
        if not ours(rel):
            continue
        with open(os.path.join(ROOT, rel), encoding='utf-8',
                  errors='replace') as fh:
            text = fh.read()
        for start, length in blocks(text):
            if length > MAX_BLOCK:
                print('%s:%d  %d-line block' % (rel, start, length))
                n += 1
    if n:
        print('\n%d block(s) over %d lines' % (n, MAX_BLOCK))
    return 0            # advisory: the tree is full of them already


# THE FIXTURE'S COMMENT MARKERS ARE ASSEMBLED, NOT WRITTEN, so this
# tool's own test data does not read as comments in a diff.
_C, _E = '/' + '*', '*' + '/'
TEST_C = '\n'.join((
    '%s OURS. A thing we wrote. %s' % (_C, _E),
    'static void ours_fn(void)',
    '{',
    '\t%s an explanation that should not be here %s' % (_C, _E),
    '\tx = 1;',
    '}',
    '',
    '%s' % _C,
    ' * load_stage - what the original does, at length.',
    ' * Guest: FUN_07c3 ($07c3).',
    ' %s' % _E,
    '// FUN_07c3',
    'void load_stage(void)',
    '{',
    '\t%s the original shifts first, which matters %s' % (_C, _E),
    '\ty = 2;',
    '}',
    '',
    'void ai_box_7771(void) {',
    '\t%s a note on the guest arithmetic %s' % (_C, _E),
    '}',
    ''))


def selftest():
    """Prove each arm of the in-body rule fires, and each exemption."""
    lines = TEST_C.split('\n')
    bad = 0
    cases = (
        (3, 'OURS', False, 'body of a function we wrote'),
        (14, 'ORIGIN', False, 'body of a transcription (FUN_)'),
        (19, 'ORIGIN', False, 'body of ai_box_7771 (name)'),
        (0, None, True, 'the OURS header itself'),
        (9, None, True, 'continuation of a Guest header'),
    )
    for idx, want_mark, want_hdr, what in cases:
        hdr = in_header_block(lines, idx)
        mark = None if hdr else enclosing_marker(lines, idx)
        ok = (mark == want_mark and hdr == want_hdr)
        print('%-36s marker=%-6s header=%-5s %s'
              % (what, mark, hdr, 'ok' if ok else 'FAILED'))
        if not ok:
            bad += 1
    data = ['typedef struct {', '\tu8 x;      /* a field */', '} T;']
    ok = opens_data(data, 1)
    print('%-36s %s' % ('a struct field comment is spared',
                        'ok' if ok else 'FAILED'))
    bad += 0 if ok else 1
    rows = ['#define L(N) \\', '\tN(a, u8, 1) \\', '\tN(b, u8, 2) /* a row */']
    body = ['\tx = 1;', '\ty = 2; /* a note */']
    ok = ends_macro(rows, 2) and not ends_macro(body, 1)
    print('%-36s %s' % ('a #define list row comment is spared',
                        'ok' if ok else 'FAILED'))
    bad += 0 if ok else 1
    pre = (('#define EA_HOLD 200L', False), ('#include "goz.h"', False),
           ('#endif', False), ('# a python comment', True), ('#', True))
    ok = all(is_comment(t) == want for t, want in pre)
    print('%-36s %s' % ('a #define is code, # is comment',
                        'ok' if ok else 'FAILED'))
    bad += 0 if ok else 1
    ok = not any(is_comment(d) for d in ('\t*ou = x >> 10;', '\t*p++ = c;'))
    print('%-36s %s' % ('a dereference is not a comment',
                        'ok' if ok else 'FAILED'))
    bad += 0 if ok else 1
    ok = (not is_comment('\tN(c, s8, 0x86)    /* the cursor */')
          and is_comment('\t * of the block */') and is_comment('/* one line */'))
    print('%-36s %s' % ('a trailing comment is code',
                        'ok' if ok else 'FAILED'))
    bad += 0 if ok else 1
    ok = is_provenance('// FUN_07c3') and not is_provenance('/* a note */')
    print('%-36s %s' % ('a // FUN_ line is provenance',
                        'ok' if ok else 'FAILED'))
    bad += 0 if ok else 1
    flagged = [i for i in range(len(lines))
               if is_comment(lines[i]) and lines[i][:1].isspace()
               and not in_header_block(lines, i)
               and enclosing_marker(lines, i) != 'ORIGIN'
               and not is_provenance(lines[i].strip())]
    if flagged != [3]:
        print('rule flagged %s, expected [3]  FAILED' % flagged)
        bad += 1
    else:
        print('%-36s %s' % ('rule flags exactly the one line', 'ok'))
    print('\n%s' % ('selftest FAILED' if bad else 'selftest ok'))
    return bad


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--blocks', action='store_true')
    ap.add_argument('--reduce', action='store_true',
                    help='net comment must be NEGATIVE')
    ap.add_argument('--inline', action='store_true',
                    help='only the in-body rule')
    ap.add_argument('--selftest', action='store_true',
                    help='prove the in-body rule fires')
    a = ap.parse_args()
    if a.selftest:
        sys.exit(1 if selftest() else 0)
    if a.blocks:
        sys.exit(report_blocks())
    if a.inline:
        sys.exit(1 if report_inline() else 0)
    sys.exit(1 if report_diff(a.reduce) + report_inline() else 0)


if __name__ == '__main__':
    main()
