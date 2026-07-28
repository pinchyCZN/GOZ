#!/usr/bin/env python3
"""
65C02 disassembler for GOZ guest RAM dumps.

Usage:
  py tools/goz_disasm.py dump_ingame_trax.bin 77BA
  py tools/goz_disasm.py dump_ingame_trax.bin 77BA --end 7830
  py tools/goz_disasm.py dump_ingame_trax.bin 77BA --max 0x80
  py tools/goz_disasm.py dump_ingame_trax.bin 77BA --rts
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

# Allow `py tools/goz_disasm.py` without installing a package
sys.path.insert(0, str(Path(__file__).resolve().parent))

from goz_dump import disassemble, load_dump, parse_addr  # noqa: E402


def main() -> int:
    ap = argparse.ArgumentParser(description="Disassemble 65C02 from a GOZ RAM dump")
    ap.add_argument("dump", help="Path to dump (e.g. dump_ingame_trax.bin)")
    ap.add_argument("start", help="Start address hex (77BA / 0x77BA / $77BA)")
    ap.add_argument("--end", help="End address (exclusive), hex")
    ap.add_argument("--max", default="0x100", help="Max bytes if --end omitted (default 0x100)")
    ap.add_argument("--rts", action="store_true", help="Stop at first RTS")
    args = ap.parse_args()

    data = load_dump(args.dump)
    start = parse_addr(args.start)
    end = parse_addr(args.end) if args.end else None
    max_bytes = parse_addr(args.max)

    lines = disassemble(data, start, end=end, max_bytes=max_bytes, stop_rts=args.rts)
    for line in lines:
        print(line)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
