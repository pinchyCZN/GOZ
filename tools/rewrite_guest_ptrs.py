#!/usr/bin/env python3
"""Rewrite goz.c guest pointer casts to index g_ram[]. Run once from repo."""
from __future__ import annotations

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PATH = ROOT / "goz_pc" / "goz.c"
text = PATH.read_text(encoding="utf-8", errors="replace")
orig = text


def replace_star_cast(src: str, typename: str) -> str:
    """*(TYPE *)(EXPR) -> g_ram[(ushort)(EXPR)]  (paren-balanced EXPR)."""
    token = f"*({typename} *)("
    out = []
    i = 0
    while True:
        j = src.find(token, i)
        if j < 0:
            out.append(src[i:])
            break
        out.append(src[i:j])
        # parse EXPR with paren depth starting after opening (
        k = j + len(token)
        depth = 1
        while k < len(src) and depth:
            c = src[k]
            if c == "(":
                depth += 1
            elif c == ")":
                depth -= 1
            k += 1
        expr = src[j + len(token) : k - 1]
        out.append(f"g_ram[(ushort)({expr})]")
        i = k
    return "".join(out)


# Order: longer type names first
for tn in ("undefined1", "undefined", "byte", "char"):
    text = replace_star_cast(text, tn)

# GUEST_PTR macro body (replace definition)
text = text.replace(
    "#define GUEST_PTR(addr) ((byte *)(ushort)(addr))",
    "#define GUEST_PTR(addr) (&g_ram[(ushort)(addr)])",
)

# CONCAT11 pointer assigns for overlay guest ptrs
text = re.sub(
    r"=\s*\(undefined1 \*\)CONCAT11\(",
    r"= &g_ram[(ushort)CONCAT11(",
    text,
)
text = re.sub(
    r"=\s*\(char \*\)CONCAT11\(",
    r"= &g_ram[(ushort)CONCAT11(",
    text,
)
# Close extra bracket: &g_ram[(ushort)CONCAT11(a, b)]  — original was (undefined1*)CONCAT11(a,b)
# After sub we have: = &g_ram[(ushort)CONCAT11(a, b)
# Need one more ] before following ;
# Pattern: &g_ram[(ushort)CONCAT11( ... )
# Find those and ensure closing ]

def fix_gram_concat(src: str) -> str:
    key = "&g_ram[(ushort)CONCAT11("
    out = []
    i = 0
    while True:
        j = src.find(key, i)
        if j < 0:
            out.append(src[i:])
            break
        out.append(src[i:j])
        k = j + len(key)
        depth = 1
        while k < len(src) and depth:
            c = src[k]
            if c == "(":
                depth += 1
            elif c == ")":
                depth -= 1
            k += 1
        # k at char after matching ) of CONCAT11(...)
        out.append(src[j:k] + "]")
        i = k
    return "".join(out)


text = fix_gram_concat(text)

if text == orig:
    print("No changes?")
else:
    PATH.write_text(text, encoding="utf-8", newline="\n")
    print("Wrote", PATH)
    print("delta bytes", len(text) - len(orig))

# sanity counts
print("remaining *(byte *)(", text.count("*(byte *)("))
print("remaining *(undefined1 *)(", text.count("*(undefined1 *)("))
print("g_ram[(ushort)", text.count("g_ram[(ushort)"))
print("GUEST_PTR def ok", "&g_ram[(ushort)(addr)]" in text)
