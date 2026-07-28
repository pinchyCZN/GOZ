#!/usr/bin/env python3
"""
Cross-reference scan in a GOZ RAM dump (LDA #imm / JSR abs / abs refs).

Usage:
  py tools/goz_xref.py dump_ingame_trax.bin --lda 60
  py tools/goz_xref.py dump_ingame_trax.bin --lda 60 --jsr 1B42
  py tools/goz_xref.py dump_ingame_trax.bin --addr 33CC
  py tools/goz_xref.py dump_ingame_trax.bin --jsr 1FC9 --from 6000 --to A000
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from goz_dump import JSR_NAMES, decode_one, load_dump, parse_addr  # noqa: E402


def main() -> int:
    ap = argparse.ArgumentParser(description="GOZ code xref scanner")
    ap.add_argument("dump", help="RAM dump path")
    ap.add_argument("--lda", help="Find LDA #$xx (imm)")
    ap.add_argument("--ldx", help="Find LDX #$xx")
    ap.add_argument("--ldy", help="Find LDY #$xx")
    ap.add_argument("--jsr", help="Find JSR $xxxx")
    ap.add_argument("--jmp", help="Find JMP $xxxx")
    ap.add_argument("--addr", help="Find absolute operand == $xxxx (any abs-mode op)")
    ap.add_argument("--from", dest="start", default="6000", help="Scan start (default $6000)")
    ap.add_argument("--to", dest="end", default="A000", help="Scan end exclusive (default $A000)")
    ap.add_argument("--limit", type=int, default=80, help="Max hits to print")
    args = ap.parse_args()

    if not any([args.lda, args.ldx, args.ldy, args.jsr, args.jmp, args.addr]):
        ap.error("provide at least one of --lda/--ldx/--ldy/--jsr/--jmp/--addr")

    data = load_dump(args.dump)
    start = parse_addr(args.start)
    end = min(parse_addr(args.end), len(data))

    want_lda = parse_addr(args.lda) & 0xFF if args.lda else None
    want_ldx = parse_addr(args.ldx) & 0xFF if args.ldx else None
    want_ldy = parse_addr(args.ldy) & 0xFF if args.ldy else None
    want_jsr = parse_addr(args.jsr) if args.jsr else None
    want_jmp = parse_addr(args.jmp) if args.jmp else None
    want_abs = parse_addr(args.addr) if args.addr else None

    hits = 0
    pc = start
    while pc < end and hits < args.limit:
        op = data[pc]
        # Fast path patterns before full decode
        matched = False
        note = ""

        if want_lda is not None and op == 0xA9 and pc + 1 < end and data[pc + 1] == want_lda:
            matched = True
            note = f"LDA #${want_lda:02X}"
        elif want_ldx is not None and op == 0xA2 and pc + 1 < end and data[pc + 1] == want_ldx:
            matched = True
            note = f"LDX #${want_ldx:02X}"
        elif want_ldy is not None and op == 0xA0 and pc + 1 < end and data[pc + 1] == want_ldy:
            matched = True
            note = f"LDY #${want_ldy:02X}"
        elif want_jsr is not None and op == 0x20 and pc + 2 < end:
            tgt = data[pc + 1] | (data[pc + 2] << 8)
            if tgt == want_jsr:
                matched = True
                note = f"JSR ${tgt:04X}"
                if tgt in JSR_NAMES:
                    note += f"  ; {JSR_NAMES[tgt]}"
        elif want_jmp is not None and op == 0x4C and pc + 2 < end:
            tgt = data[pc + 1] | (data[pc + 2] << 8)
            if tgt == want_jmp:
                matched = True
                note = f"JMP ${tgt:04X}"
        elif want_abs is not None and pc + 2 < end:
            # absolute operand in 3-byte ops (not perfect but useful)
            mn, size, _c, tgt = decode_one(data, pc)
            if size == 3 and tgt == want_abs:
                matched = True
                note = mn

        if matched:
            # show a little context via decode
            mn, size, comment, _ = decode_one(data, pc)
            raw = " ".join(f"{data[pc + i]:02X}" for i in range(size) if pc + i < len(data))
            cmt = f"  ; {comment}" if comment else ""
            print(f"{pc:04X}: {raw:<12s} {mn:<22s}{cmt}")
            hits += 1
            pc += max(size, 1)
            continue

        # advance by decoded size to stay aligned when possible
        _mn, size, _c, _t = decode_one(data, pc)
        pc += max(size, 1)

    if hits == 0:
        print("(no hits)")
    elif hits >= args.limit:
        print(f"... truncated at --limit {args.limit}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
