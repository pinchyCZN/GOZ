#!/usr/bin/env python3
"""
Scan GOZ object pool in a RAM dump.

Usage:
  py tools/goz_pool.py dump_ingame_trax.bin
  py tools/goz_pool.py dump_ingame_trax.bin --types 4F,60,63,66
  py tools/goz_pool.py dump_ingame_trax.bin --types 4F --verbose
  py tools/goz_pool.py dump_ingame_trax.bin --counts
  py tools/goz_pool.py dump_ingame_trax.bin --list
  py tools/goz_pool.py dump_ingame_trax.bin --list --types 4F,60
"""
from __future__ import annotations

import argparse
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from goz_dump import (  # noqa: E402
    format_obj,
    load_dump,
    obj_fields,
    parse_type,
    pool_iter,
    pool_list_iter,
)


def parse_types(s: str) -> set[int]:
    out = set()
    for part in s.replace("$", "").replace("t", "").split(","):
        part = part.strip()
        if part:
            out.add(parse_type(part))
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description="GOZ object pool scanner")
    ap.add_argument("dump", help="RAM dump path")
    ap.add_argument("--types", help="Comma list of types to show (default: all non-zero)")
    ap.add_argument("--verbose", "-v", action="store_true", help="Extra fields")
    ap.add_argument("--counts", action="store_true", help="Print type histogram only")
    ap.add_argument("--include-freed", action="store_true", help="Include +4=$FF slots")
    ap.add_argument(
        "--list",
        action="store_true",
        help="Walk live list via +3/+4 next ptrs (update_objects order)",
    )
    args = ap.parse_args()

    data = load_dump(args.dump)
    want = parse_types(args.types) if args.types else None
    counts: Counter[int] = Counter()
    shown = 0

    it = pool_list_iter(data) if args.list else pool_iter(data)
    mode = "list" if args.list else "stride"
    if args.list and not args.counts:
        print(f"(walk mode: {mode})")

    for off in it:
        o = obj_fields(data, off)
        if o["freed"] and not args.include_freed and not args.list:
            continue
        counts[o["type"]] += 1
        if args.counts:
            continue
        if want is not None and o["type"] not in want:
            continue
        if want is None and o["type"] == 0 and not args.list:
            continue
        print(format_obj(o, verbose=args.verbose))
        shown += 1

    if args.counts:
        print(f"type counts ({mode}):")
        for t, n in sorted(counts.items()):
            if n:
                print(f"  ${t:02X}: {n}")
    elif want is not None and shown == 0:
        print("(no matching live objects)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
