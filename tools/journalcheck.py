# copied from spin tools/journalcheck.py (itself from rupture)
"""Find dev-journal writing in the notes and the code. CLAUDE.md rule 9.

    py -3.10 tools/journalcheck.py           report every hit
    py -3.10 tools/journalcheck.py --count   just the totals

Rule 9 says documents and comments record WHAT THE CODE DOES, not the
search that found it. That rule was broken in every session of the
projects it came from anyway, which is why it needs a check rather
than another paragraph.

THE TEST A SENTENCE HAS TO PASS: does it describe the GAME (or the
port), or does it describe the history of our work on it? A reader
who has never seen a previous session should not be able to tell that
there were any.

    banned      "this was named poll_input for several sessions"
                "ANSWERED: $1FE9 is the pipe hazard"
                "the first trace missed them"
                "that cost four wrong names"

    fine        "poll_input reads $FCB0 once per frame"
                "$1FE9 is the pipe hazard"
                "a breakable never calls $1FE9"

The two forms carry the same fact. The banned ones also carry us.

ANSWERED and RESOLVED get their own category because they are the most
common form: an open question that has been answered should be
DELETED and its fact moved into the body, not annotated in place.
Rule 9, "correct in place; never append".

WHAT IS STILL ALLOWED is the marked trap - one sentence saying an
approach looks right and is wrong, stated as a fact about the problem.

CLAUDE.md IS EXEMPT. A rule needs its rationale, and "this cost three
renames of one symbol" is what stops the next person undoing it. That
licence does not extend to anything else.

WHAT IS READ is goz_scope: the notes (game_notes.txt, port_plan.txt,
README.md, docs/), the port's C, and
the Gearlynx files that are ours. Upstream Gearlynx is not our prose.
"""
import io
import os
import re
import sys

import goz_scope

# CLAUDE.md states the rule, so it quotes the banned forms in order to
# ban them. README-commentbudget.txt does the same.
EXEMPT = ('CLAUDE.md', 'README-commentbudget.txt')

PATTERNS = [
    ('answered-in-place', r'^\s*o?\s*(ANSWERED|RESOLVED)\b'),
    ('our-sessions', r'(several|previous|earlier|another|this|last|one)\s+'
                     r'session|sessions\b'),
    ('naming-history', r'was (first )?(named|recorded|called|read)\b'
                       r'|were (first )?(named|recorded)\b'
                       r'|used to (say|carry|be)\b'
                       r'|stood here\b|no longer carr'),
    ('self-correction', r'\bA CORRECTION\b|was overstated\b'
                        r'|was wrong\b|got .{0,12}wrong\b'
                        r'|recorded backwards\b|recorded the other way\b'),
    ('what-it-cost', r'cost (a|one|two|three|four|five|several|the next)\b'
                     r'|threw away\b|wasted a\b'),
    ('first-person', r'\b(we|I) (first|then|now|had|have|were|was|found|'
                     r'checked|tried|missed|assumed|guessed)\b'),
    ('the-search', r'survey missed|was invisible|stayed invisible'
                   r'|turned out to be\b|it emerged\b|went looking\b'),
    ('how-we-found-it', r'what happened when|not a hypothetical'
                       r'|first transcribed|when this was'),
    # Measured in relic and rupture against their whole docs/; the
    # ones that fired on legitimate prose - any form of "confirms",
    # "proves", "settles" - were dropped, because a statement ABOUT
    # the evidence is not a diary entry.
    ('temporal', r'\b(initially|originally|at first|subsequently'
                 r'|previously|formerly|hitherto|until now)\b'),
    ('now-narrative', r'\b(is|are|has|have|was|were) now\b'
                      r'|\bnow (reads|shows|says|carries|names|stands)\b'),
    ('editorial', r'\b(interestingly|surprisingly|notably|curiously'
                  r'|as it happens|it turns out|worth noting'
                  r'|it should be noted)\b'),
    ('findings-log', r'^\s*FINDINGS LOG\b'),
    ('leftover-marker', r'\b(TODO|FIXME|XXX|HACK)\b'),
]
COMPILED = [(n, re.compile(p, re.I)) for n, p in PATTERNS]


def files(argv):
    named = [a for a in argv if not a.startswith('--')]
    if named:
        return [goz_scope.rel(a) for a in named]
    return goz_scope.doc_files() + goz_scope.code_files()


def main(argv):
    count_only = '--count' in argv
    total, by_kind, nfiles = 0, {}, 0
    for p in files(argv):
        if os.path.basename(p) in EXEMPT:
            continue
        hits = []
        full = os.path.join(goz_scope.ROOT, p)
        with io.open(full, encoding='ascii', errors='replace') as fh:
            for n, line in enumerate(fh, 1):
                for kind, rx in COMPILED:
                    if rx.search(line):
                        hits.append((n, kind, line.rstrip()))
                        by_kind[kind] = by_kind.get(kind, 0) + 1
                        break
        if hits:
            nfiles += 1
            total += len(hits)
            if not count_only:
                print('%s' % p)
                for n, kind, line in hits:
                    print('  %4d  %-18s %s'
                          % (n, kind, line.strip()[:70]))
    print('')
    print('%d journal-style line(s) in %d file(s)' % (total, nfiles))
    for kind, n in sorted(by_kind.items(), key=lambda kv: -kv[1]):
        print('   %-18s %d' % (kind, n))
    if total:
        print('')
        print('Rewrite each as a fact about the game, or delete it.')
        print('An ANSWERED open question should be removed and its fact')
        print('moved into the body - rule 9, correct in place.')
    return 1 if total else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
