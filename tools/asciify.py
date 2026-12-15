#!/usr/bin/env python3
# copied from spin tools/asciify.py (itself from rupture)
"""
asciify.py -- enforce the plain-ASCII rule. CLAUDE.md rule 7.

Every byte in a document, source file, comment or tool we author must
be <= 0x7F, and no control character but TAB may appear.

Usage:
    py -3.10 tools/asciify.py --check [PATH ...]   report, exit 1 if any
    py -3.10 tools/asciify.py --fix   [PATH ...]   transliterate in place
    py -3.10 tools/asciify.py --check --width P    also 80/120 columns
    py -3.10 tools/asciify.py --fix --wrap P       also rewrap .txt prose

With no PATH, walks the notes, docs/, tools/, the port, our Gearlynx
files (goz_scope), CLAUDE.md and .claude/.

THE RFC DOCUMENTS - docs/**/*.txt (docs/README.txt 1) - always get the
width check and the table checks: every | row as wide as the border
above it, and no +---+ rule doubled onto a +===+ one. Every other file
gets them only with --width, and rewrapping only with --wrap. RFC_EXEMPT
names the docs/ files that are not RFC documents. The ASCII rule is not
opt-in.

A FILE THAT IS NOT UTF-8 IS REPORTED, NOT SKIPPED. The copy this came
from skipped it, which let a cp1252 file full of 0x96 dashes pass a
--check run silently.

XLAT is keyed by codepoint integer, not by character. That is
deliberate: this file must itself pass --check, so it may not contain
a literal non-ASCII byte anywhere, table included.

Exempt from rewrapping (but NOT from the ASCII rule):
    - fenced code blocks
    - table rows (first non-space character is '|')
    - indented blocks of 4+ spaces
"""
import argparse
import os
import sys

import goz_scope

PROSE_COLS = 80
TAB_WIDTH = 4
TABLE_COLS = 120

SKIP_DIRS = goz_scope.SKIP_DIRS | {"node_modules", "_gates_blobs"}

TEXT_EXT = {".md", ".txt", ".py", ".c", ".h", ".cpp", ".hpp",
            ".json", ""}

# Files exempt from the plain-ASCII rule. Nothing qualifies; add a
# name here only with a reason, never to silence a report.
EXEMPT = set()

# Codepoint -> ASCII replacement. Extend deliberately; an unmapped
# character is reported, never guessed at.
XLAT = {
    0x2014: " - ",   # em dash
    0x2013: "-",     # en dash
    0x2018: "'",     # left single quotation mark
    0x2019: "'",     # right single quotation mark
    0x201C: '"',     # left double quotation mark
    0x201D: '"',     # right double quotation mark
    0x2026: "...",   # horizontal ellipsis
    0x2192: "->",    # rightwards arrow
    0x2190: "<-",    # leftwards arrow
    0x2194: "<->",   # left right arrow
    0x21D2: "=>",    # rightwards double arrow
    0x00D7: "x",     # multiplication sign
    0x00F7: "/",     # division sign
    0x2264: "<=",    # less-than or equal to
    0x2265: ">=",    # greater-than or equal to
    0x2260: "!=",    # not equal to
    0x2248: "~=",    # almost equal to
    0x00B1: "+/-",   # plus-minus sign
    0x03C0: "pi",    # greek small letter pi
    0x00B2: "^2",    # superscript two
    0x00B3: "^3",    # superscript three
    0x2208: "in",    # element of
    0x00B0: " deg",  # degree sign
    0x00B5: "u",     # micro sign
    0x2714: "[ok]",  # heavy check mark
    0x2713: "[ok]",  # check mark
    0x2718: "[X]",   # heavy ballot x
    0x2717: "[X]",   # ballot x
    0x2022: "*",     # bullet
    0x00A0: " ",     # no-break space
    0x2011: "-",     # non-breaking hyphen
    0xFEFF: "",      # zero width no-break space (BOM)
    # box drawing -> ASCII art
    0x2500: "-", 0x2501: "-",
    0x2502: "|", 0x2503: "|",
    0x250C: "+", 0x250F: "+",
    0x2510: "+", 0x2513: "+",
    0x2514: "+", 0x2517: "+",
    0x2518: "+", 0x251B: "+",
    0x251C: "+", 0x2523: "+",
    0x2524: "+", 0x252B: "+",
    0x252C: "+", 0x2533: "+",
    0x2534: "+", 0x253B: "+",
    0x253C: "+", 0x254B: "+",
    0x2550: "=", 0x2551: "|",
    0x2588: "#", 0x2591: ".",
    0x2592: ":", 0x2593: "%",
}


def default_paths():
    out = ["CLAUDE.md", "tools", ".claude"]
    out += goz_scope.doc_files() + goz_scope.code_files()
    return [p for p in out if os.path.exists(os.path.join(goz_scope.ROOT, p))]


def transliterate(text):
    """Return (ascii_text, unmapped) -- unmapped is a set of leftover chars."""
    out = []
    unmapped = set()
    for ch in text:
        cp = ord(ch)
        if cp <= 0x7F:
            out.append(ch)
        elif cp in XLAT:
            out.append(XLAT[cp])
        else:
            unmapped.add(ch)
            out.append("?")
    return "".join(out), unmapped


def is_table(line):
    s = line.lstrip()
    return s.startswith("|") or s.startswith("+-") or s.startswith("+=")


RFC_EXEMPT = {"docs/types.txt", "docs/notes.txt"}


def is_rfc(rel):
    return (rel.startswith("docs/") and rel.endswith(".txt")
            and rel not in RFC_EXEMPT)


def is_border(line):
    s = line.strip()
    return (s.startswith("+") and s.endswith("+")
            and len(s) > 1 and set(s) <= set("+-="))


def is_row(line):
    s = line.strip()
    return s.startswith("|") and s.endswith("|") and len(s) > 1


def misaligned(lines):
    """(lineno, width, border width) of every | row whose right edge
    does not meet the border above it. A blank line ends a table.

    EDITING A CELL WITHOUT REPADDING THE ROW is the easiest mistake in
    the format to make and the hardest to see in a diff.
    """
    want = None
    for i, line in enumerate(lines, 1):
        if is_border(line):
            want = len(line.expandtabs(TAB_WIDTH))
        elif is_row(line):
            got = len(line.expandtabs(TAB_WIDTH))
            if want is not None and got != want:
                yield i, got, want
        elif not line.strip():
            want = None


def doubled_rules(lines):
    """lineno of every +---+ rule directly above a +===+ of its shape:
    a header underlined twice, which every alignment check passes."""
    for i, line in enumerate(lines):
        nxt = lines[i + 1] if i + 1 < len(lines) else ""
        if (is_border(line) and is_border(nxt) and "-" in line
                and "=" in nxt and line.replace("-", "=") == nxt):
            yield i + 1


def wrappable(line):
    s = line.strip()
    if not s or is_table(line):
        return False
    if line.startswith("    ") or line.startswith("\t"):
        return False
    if s.startswith(("#", "===", "---", "***", "|")):
        return False
    return True


def hanging_indent(line):
    """Indent that continuation lines of this line should get."""
    stripped = line.lstrip()
    indent = line[: len(line) - len(stripped)]
    if stripped.startswith("> "):
        return indent, indent + "> "
    for marker in ("- ", "* ", "+ "):
        if stripped.startswith(marker):
            return indent, indent + "  "
    i = 0
    while i < len(stripped) and stripped[i].isdigit():
        i += 1
    if i and stripped[i : i + 2] == ". ":
        return indent, indent + " " * (i + 2)
    return indent, indent


def wrap_one(line, width):
    indent, hang = hanging_indent(line)
    words = line.split()
    if not words:
        return [line]
    lines = []
    cur = indent + words[0]
    for w in words[1:]:
        if len(cur) + 1 + len(w) > width:
            lines.append(cur)
            cur = hang + w
        else:
            cur = cur + " " + w
    lines.append(cur)
    return lines


def rewrap(text, width=PROSE_COLS):
    """Rewrap prose; leave code fences, tables and indented blocks alone."""
    out = []
    in_fence = False
    para = []

    def flush():
        if not para:
            return
        indent, _ = hanging_indent(para[0])
        joined = " ".join(p.strip() for p in para)
        out.extend(wrap_one(indent + joined, width))
        del para[:]

    for line in text.split("\n"):
        if line.lstrip().startswith("```"):
            flush()
            in_fence = not in_fence
            out.append(line)
            continue
        if in_fence or not wrappable(line):
            flush()
            out.append(line)
            continue
        s = line.lstrip()
        if para and (s.startswith(("- ", "* ", "+ ", "> ")) or s[:1].isdigit()):
            flush()
        para.append(line)
    flush()
    return "\n".join(out)


def iter_files(paths, expanded=False):
    """Named files are yielded whatever their extension; files found by
    expanding a directory are filtered to TEXT_EXT."""
    if not paths and not expanded:
        paths = default_paths()
    for p in paths:
        full = os.path.join(goz_scope.ROOT, p)
        if os.path.basename(p) in EXEMPT:
            continue
        if os.path.isdir(full):
            if os.path.basename(p) in SKIP_DIRS:
                continue
            kids = [os.path.join(p, x) for x in sorted(os.listdir(full))]
            for f in iter_files(kids, expanded=True):
                yield f
        elif os.path.isfile(full):
            if expanded and os.path.splitext(p)[1].lower() not in TEXT_EXT:
                continue
            yield p


def read_text(p):
    """(text, None) for UTF-8, or (None, first bad offset) for anything else."""
    raw = open(os.path.join(goz_scope.ROOT, p), "rb").read()
    try:
        return raw.decode("utf-8"), None
    except UnicodeDecodeError as e:
        return None, e.start


def check(paths, width_too=False):
    """Report every violation; 1 if there were any.

    A control character is <= 0x7F and passes the byte test, but
    corrupts a document as thoroughly, so it is reported too. CR is
    a line ending and is not.
    """
    bad = 0
    for p in iter_files(paths):
        rel = p.replace("\\", "/")
        text, at = read_text(p)
        if text is None:
            print("%s: not UTF-8 (byte offset %d) - re-save it as ASCII"
                  % (rel, at))
            bad += 1
            continue
        lines = [l.rstrip("\r") for l in text.split("\n")]
        rfc = is_rfc(rel)
        if rfc:
            for i, got, want in misaligned(lines):
                print("%s:%d: table row is %d cols, its border is %d"
                      % (rel, i, got, want))
                bad += 1
            for i in doubled_rules(lines):
                print("%s:%d: +---+ rule doubled onto a +===+ rule" % (rel, i))
                bad += 1
        for i, line in enumerate(lines, 1):
            odd = sorted({c for c in line if ord(c) > 0x7F})
            if odd:
                cps = " ".join("U+%04X" % ord(c) for c in odd)
                print("%s:%d: non-ASCII %s" % (rel, i, cps))
                bad += 1
            ctrl = sorted({c for c in line
                           if ord(c) < 0x20 and ord(c) not in (9, 13)})
            if ctrl:
                cps = " ".join("U+%04X" % ord(c) for c in ctrl)
                print("%s:%d: control character %s" % (rel, i, cps))
                bad += 1
            if width_too or rfc:
                limit = TABLE_COLS if is_table(line) else PROSE_COLS
                width = len(line.expandtabs(TAB_WIDTH))
                if width > limit:
                    print("%s:%d: %d cols (limit %d)" % (rel, i, width, limit))
                    bad += 1
    print("\n%d violation(s)." % bad)
    return 1 if bad else 0


def fix(paths, wrap=False):
    """Transliterate in place, keeping each file's own line endings.

    newline="" matters: a universal-newlines read written back with
    LF endings turns a few character substitutions into a whole-file
    CRLF->LF diff.
    """
    changed = 0
    for p in iter_files(paths):
        full = os.path.join(goz_scope.ROOT, p)
        try:
            with open(full, encoding="utf-8", newline="") as fh:
                text = fh.read()
        except UnicodeDecodeError:
            print("%s: not UTF-8 - not touched, convert it by hand" % p)
            continue
        new, unmapped = transliterate(text)
        if unmapped:
            cps = " ".join("U+%04X" % ord(c) for c in sorted(unmapped))
            print("%s: UNMAPPED %s -- wrote '?', add to XLAT" % (p, cps))
        if wrap and os.path.splitext(p)[1].lower() in (".md", ".txt"):
            new = rewrap(new)
        if new != text:
            with open(full, "w", encoding="ascii", newline="") as fh:
                fh.write(new)
            print("fixed %s" % p.replace("\\", "/"))
            changed += 1
    print("\n%d file(s) changed." % changed)
    return 0


def main():
    ap = argparse.ArgumentParser(description="Enforce plain ASCII.")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--fix", action="store_true")
    ap.add_argument("--wrap", action="store_true",
                    help="with --fix: rewrap .txt/.md prose to 80 columns")
    ap.add_argument("--width", action="store_true",
                    help="with --check: also enforce 80/120 columns")
    ap.add_argument("paths", nargs="*")
    a = ap.parse_args()
    if a.fix:
        return fix(a.paths, wrap=a.wrap)
    return check(a.paths, width_too=a.width)


if __name__ == "__main__":
    sys.exit(main())
