#!/usr/bin/env python3
"""
Decode GOZ scripts: cart/stream spawn VM, or FUN_262f object path bytes.

Usage:
  py tools/goz_path.py dump_ingame_trax.bin 7900
  py tools/goz_path.py dump_ingame_nerb.bin --type 2D --off 10
  py tools/goz_path.py dump_ingame_nerb.bin --type 2D --off 10 --obj-vm
  py tools/goz_path.py gates.lnx 1A00 --cart --max 0x100
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from goz_dump import (  # noqa: E402
    annotate_obj_path_vm,
    decode_stream_script,
    load_cart,
    load_dump,
    parse_addr,
    parse_type,
    type_info,
)


def main() -> int:
    ap = argparse.ArgumentParser(description="GOZ path / stream script decoder")
    ap.add_argument("source", help="RAM dump path, or LNX with --cart")
    ap.add_argument("addr", nargs="?", help="Script start address (hex)")
    ap.add_argument("--type", help="Resolve start from type record + --off")
    ap.add_argument("--off", default="10", help="Byte offset into type record (default $10)")
    ap.add_argument("--obj-vm", action="store_true", help="Annotate FUN_262f obj path VM")
    ap.add_argument("--cart", action="store_true", help="Read bytes from cart ROM payload")
    ap.add_argument("--max", default="0x200", help="Max bytes to decode")
    args = ap.parse_args()

    max_bytes = parse_addr(args.max)

    if args.cart:
        _p, data = load_cart(args.source)
    else:
        data = load_dump(args.source)

    if args.type:
        tid = parse_type(args.type)
        # type table lives in RAM dumps
        ram = data if not args.cart else load_dump(
            # fall back: same basename without requiring cart for type resolve
            args.source
        )
        try:
            if args.cart:
                # --type needs a RAM dump; require non-cart source for table
                print("--type needs a RAM dump (omit --cart, or pass dump as source)")
                return 1
            info = type_info(ram, tid)
        except Exception:
            info = type_info(data, tid)
        if not info["valid"]:
            print(f"t${tid:02X}: invalid type slot")
            return 1
        off = parse_addr(args.off)
        start = (info["rec"] + off) & 0xFFFF
        print(f"t${info['type']:02X} rec=${info['rec']:04X} +${off:02X} -> script@${start:04X}")
    elif args.addr:
        start = parse_addr(args.addr)
    else:
        ap.error("provide addr or --type")

    if args.obj_vm:
        print(f"=== obj path VM @${start:04X} ===")
        for line in annotate_obj_path_vm(data, start, limit=max_bytes):
            print(line)
    else:
        print(f"=== stream script @${start:04X} ===")
        ops = decode_stream_script(data, start, limit=max_bytes)
        for at, kind, detail in ops:
            print(f"{at:04X}: [{kind}] {detail}")
        if not ops:
            print("(empty)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
