#!/usr/bin/env python3
"""Validate Lynx sprite pixel-data structure (offset chain + packed packets)."""
from __future__ import annotations

from pathlib import Path


class BitReader:
    def __init__(self, data: bytes, start: int, end: int):
        self.data = data
        self.pos = start
        self.end = end
        self.bitbuf = 0
        self.bitsleft = 0

    def get(self, n: int) -> int | None:
        while self.bitsleft < n:
            if self.pos >= self.end:
                return None
            self.bitbuf = (self.bitbuf << 8) | self.data[self.pos]
            self.pos += 1
            self.bitsleft += 8
        self.bitsleft -= n
        return (self.bitbuf >> self.bitsleft) & ((1 << n) - 1)


def decode_line_packets(data: bytes, start: int, end: int, bpp: int) -> tuple[bool, int]:
    """Return (ok, pixel_count) for a packed (non-totally-literal) scanline."""
    br = BitReader(data, start, end)
    pixels = 0
    while True:
        literal = br.get(1)
        if literal is None:
            return False, pixels
        count = br.get(4)
        if count is None:
            return False, pixels
        # packed header 0b00000 = end of line (literal 0b10000 is 1 pixel)
        if not literal and count == 0:
            return True, pixels
        count += 1
        if literal:
            for _ in range(count):
                if br.get(bpp) is None:
                    return False, pixels
                pixels += 1
        else:
            if br.get(bpp) is None:
                return False, pixels
            pixels += count
    return True, pixels


def walk_sprite(data: bytes, bpp: int = 4, max_lines: int = 256):
    """Walk offset chain; validate each line's packet stream for given bpp."""
    i = 0
    lines = 0
    quadrants = 0
    bad = 0
    pixels = 0
    ended = False
    while i < len(data) and lines < max_lines:
        off = data[i]
        if off == 0:
            ended = True
            i += 1
            break
        if off == 1:
            quadrants += 1
            i += 1
            continue
        next_i = i + off
        if next_i > len(data):
            bad += 1
            break
        # payload is bytes after offset, length off-1
        ok, pix = decode_line_packets(data, i + 1, next_i, bpp)
        if not ok and pix == 0 and off == 2 and data[i + 1] == 0:
            # empty line pad (offset 2, data 00) — OK
            ok = True
        if not ok:
            bad += 1
            break
        pixels += pix
        lines += 1
        i = next_i
    consumed = i
    return {
        "lines": lines,
        "quadrants": quadrants,
        "bad": bad,
        "pixels": pixels,
        "consumed": consumed,
        "remain": len(data) - consumed,
        "ended": ended,
        "bpp": bpp,
        "ok": bad == 0 and lines >= 2 and (ended or consumed >= len(data) * 0.85),
    }


def best_sprite_parse(data: bytes):
    best = None
    for skip in (0, 1, 2, 4, 8, 16):
        if skip >= len(data):
            continue
        for bpp in (4, 3, 2, 1):
            info = walk_sprite(data[skip:], bpp=bpp)
            info["skip"] = skip
            score = 0.0
            if info["bad"]:
                score = 0.0
            else:
                score = min(1.0, info["lines"] / 16.0)
                if info["ended"]:
                    score = min(1.0, score + 0.2)
                if info["quadrants"]:
                    score = min(1.0, score + 0.1)
                if info["pixels"] >= 8:
                    score = min(1.0, score + 0.1)
                # leftover after clean end is common (multi-sprite / trailer)
                if info["ended"] and info["remain"] > 0:
                    score = min(1.0, score + 0.05)
            if best is None or score > best["score"] or (
                score == best["score"] and info["pixels"] > best["pixels"]
            ):
                best = {**info, "score": score}
    return best


def code_density(data: bytes) -> float:
    ops = {
        0xA9, 0xA2, 0xA0, 0x85, 0x8D, 0x20, 0x4C, 0x60,
        0xD0, 0xF0, 0x10, 0x30, 0xB0, 0x90, 0x18, 0x38,
        0xC9, 0xE8, 0xCA, 0xB1, 0x91, 0xBD, 0x9D,
    }
    n = min(64, len(data))
    if n < 16:
        return 0.0
    return sum(1 for b in data[:n] if b in ops) / n


def main() -> None:
    root = Path(__file__).resolve().parents[1]
    folder = root / "tools" / "_gates_blobs"
    rows = []
    for p in sorted(folder.glob("file_*.bin")):
        data = p.read_bytes()
        info = best_sprite_parse(data)
        c65 = code_density(data)
        rows.append((info["score"], c65, info, p.name, len(data)))

    rows.sort(key=lambda r: (r[0], -r[1], r[2]["pixels"]), reverse=True)

    print("Validated Lynx sprite-pixel candidates (packet decode):")
    print(
        f"{'sc':>4} {'c65':>4} {'bpp':>3} {'sk':>2} {'ln':>3} {'q':>2} "
        f"{'pix':>5} {'end':>3} {'rem':>5} name"
    )
    shown = 0
    for sc, c65, info, name, nbytes in rows:
        if sc < 0.5 and shown >= 40:
            break
        if sc < 0.35:
            continue
        print(
            f"{sc:4.2f} {c65:4.2f} {info['bpp']:3d} {info['skip']:2d} "
            f"{info['lines']:3d} {info['quadrants']:2d} {info['pixels']:5d} "
            f"{'Y' if info['ended'] else 'N':>3} {info['remain']:5d} {name}"
        )
        shown += 1

    print("\nKnown files:")
    for pattern in ("file_000_", "file_001_", "file_021_", "file_060_", "file_117_", "file_159_"):
        for sc, c65, info, name, nbytes in rows:
            if name.startswith(pattern):
                print(
                    f"  {name}: score={sc:.2f} bpp={info['bpp']} skip={info['skip']} "
                    f"lines={info['lines']} pix={info['pixels']} ended={info['ended']} "
                    f"c6502={c65:.2f}"
                )
                break

    strong = [r for r in rows if r[0] >= 0.7 and r[1] < 0.2]
    mid = [r for r in rows if 0.5 <= r[0] < 0.7]
    print(f"\nTotals {len(rows)}: strong_sprite(score>=0.7 & low code)={len(strong)}, mid={len(mid)}")
    print("Strong sample:")
    for sc, c65, info, name, nbytes in strong[:15]:
        print(f"  {sc:.2f} bpp{info['bpp']} L{info['lines']} Q{info['quadrants']} P{info['pixels']} {name}")


if __name__ == "__main__":
    main()
