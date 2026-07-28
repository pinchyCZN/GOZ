#!/usr/bin/env python3
"""
Find / compare guest dump bytes against gates.lnx cart payload.

Usage:
  py tools/goz_cart.py find dump_ingame_trax.bin 77BA
  py tools/goz_cart.py find dump_ingame_trax.bin 77BA --len 48
  py tools/goz_cart.py compare dump_ingame_trax.bin 7920 --len 64
  py tools/goz_cart.py find dump_ingame_trax.bin 77BA --cart path/to/gates.lnx
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from goz_dump import (  # noqa: E402
    LNX_HEADER,
    cart_find,
    load_cart,
    load_dump,
    parse_addr,
    repo_root,
)


def main() -> int:
    ap = argparse.ArgumentParser(description="GOZ cart find / compare")
    ap.add_argument("cmd", choices=("find", "compare"), help="find needle in cart, or compare equality")
    ap.add_argument("dump", help="RAM dump path")
    ap.add_argument("addr", help="Guest address in dump (hex)")
    ap.add_argument("--len", default="0x20", help="Byte length as hex (default 0x20)")
    ap.add_argument("--cart", default=None, help="LNX path (default repo gates.lnx)")
    ap.add_argument("--limit", type=int, default=20, help="Max cart hits to print")
    args = ap.parse_args()

    data = load_dump(args.dump)
    addr = parse_addr(args.addr)
    length = parse_addr(args.len)
    if addr + length > len(data):
        print(f"dump too short for ${addr:04X}+${length:X}")
        return 1

    needle = bytes(data[addr : addr + length])
    cart_path, cart = load_cart(args.cart)
    print(f"cart: {cart_path}  payload={len(cart)} bytes (header stripped)")
    print(f"needle dump[${addr:04X}..${addr + length - 1:04X}] ({length} bytes):")
    print(" ", needle.hex(" "))

    hits = cart_find(cart, needle, max_hits=args.limit)

    if args.cmd == "find":
        if not hits:
            # try shorter prefixes
            for n in (length // 2, 16, 8):
                if n < 8 or n >= length:
                    continue
                sub = needle[:n]
                sub_hits = cart_find(cart, sub, max_hits=5)
                if sub_hits:
                    print(f"(no full match; first {n} bytes at:)")
                    for h in sub_hits:
                        print(f"  cart+${h:06X}  (file offset ${h + LNX_HEADER:06X})")
                    break
            else:
                print("(no hits)")
            return 0
        print(f"hits: {len(hits)}")
        for h in hits:
            print(f"  cart+${h:06X}  (file offset ${h + LNX_HEADER:06X})")
        return 0

    # compare
    if not hits:
        print("COMPARE: no cart match for needle")
        return 1
    print(f"COMPARE: OK - dump matches cart at {len(hits)} location(s)")
    for h in hits[:5]:
        print(f"  cart+${h:06X}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
