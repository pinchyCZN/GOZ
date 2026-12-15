#!/usr/bin/env python3
# copied from spin tools/checkrefs.py (itself from rupture)
"""OURS. Check that every cross-reference between the docs resolves.
docs/README.txt 4.

    py -3.10 tools/checkrefs.py        from the repo root

A reference is written relative to docs/ wherever it appears -
functions/dock.txt, data.txt - so it reads the same from every file. A
"docs/" prefix is allowed, for files outside docs/. Only a-z0-9_ names
are matched, so a template placeholder written as <name>.txt is
invisible to this check. Exit 1 if any reference does not resolve.
"""
import io
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOCS = os.path.join(ROOT, 'docs')
SCAN = [DOCS, os.path.join(ROOT, 'CLAUDE.md'), os.path.join(ROOT, 'README.md')]

PAT = re.compile(r'(?<![\w/.])(?:docs/)?'
                 r'((?:functions/[a-z0-9_]+|data|overview|README|types)\.txt)')


def files():
    for top in SCAN:
        if os.path.isfile(top):
            yield top
            continue
        for root, _dirs, names in os.walk(top):
            for n in names:
                if n.endswith('.txt'):
                    yield os.path.join(root, n)


def main():
    bad = tot = 0
    for p in files():
        text = io.open(p, encoding='ascii', errors='replace').read()
        for n, line in enumerate(text.split('\n'), 1):
            for m in PAT.finditer(line):
                tot += 1
                if not os.path.exists(os.path.join(DOCS, m.group(1))):
                    print('%s:%d: %s does not exist'
                          % (os.path.relpath(p, ROOT), n, m.group(1)))
                    bad += 1
    print('%d reference(s), %d broken.' % (tot, bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
