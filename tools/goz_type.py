#!/usr/bin/env python3
"""
Resolve GOZ type-table entries and optionally disassemble AI.

Usage:
  py tools/goz_type.py dump_ingame_trax.bin 4F
  py tools/goz_type.py dump_ingame_trax.bin 4F --dis
  py tools/goz_type.py dump_ingame_trax.bin --range 4F-68
  py tools/goz_type.py dump_ingame_trax.bin --range 60-66 --dis
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from goz_dump import (  # noqa: E402
    TYPE_TABLE,
    disassemble,
    load_dump,
    parse_addr,
    parse_type,
    type_info,
)


def parse_range(s: str) -> list[int]:
    s = s.strip().lower().replace("$", "").replace("t", "")
    if "-" in s:
        a, b = s.split("-", 1)
        lo, hi = parse_type(a), parse_type(b)
        if hi < lo:
            lo, hi = hi, lo
        return list(range(lo, hi + 1))
    return [parse_type(x) for x in s.split(",") if x.strip()]


def main() -> int:
    ap = argparse.ArgumentParser(description="GOZ type table lookup")
    ap.add_argument("dump", help="RAM dump path")
    ap.add_argument("type", nargs="?", help="Type id (4F / t$4F)")
    ap.add_argument("--range", help="Range or list: 4F-68 or 4F,60,63")
    ap.add_argument("--dis", action="store_true", help="Disassemble AI")
    ap.add_argument("--max", default="0x80", help="Disasm max bytes (default 0x80)")
    ap.add_argument("--table", default=None, help="Override type table base (default $4314)")
    args = ap.parse_args()

    if not args.type and not args.range:
        ap.error("provide a type or --range")

    data = load_dump(args.dump)
    max_bytes = parse_addr(args.max)
    if args.table:
        # monkey-patch via keyword — type_info accepts table=
        table = parse_addr(args.table)
    else:
        table = TYPE_TABLE

    types = parse_range(args.range) if args.range else [parse_type(args.type)]
    for i, tid in enumerate(types):
        if i:
            print()
        # re-bind table for this call
        info = type_info(data, tid, table=table)
        print(
            f"t${info['type']:02X}  table@${info['table_slot']:04X}  "
            f"rec=${info['rec']:04X}"
        )
        if not info["valid"]:
            print("  (invalid / unloaded type slot)")
            continue
        print(f"  SPRIMAGE=${info['sprimage']:04X}  AI=${info['ai']:04X}")
        print(f"  rec: {info['rec_bytes'].hex(' ')}")
        if args.dis:
            print(f"=== AI ${info['ai']:04X} ===")
            for line in disassemble(data, info["ai"], max_bytes=max_bytes):
                print(line)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
