#!/usr/bin/env python3
"""
List (and optionally dump) Epyx-style file directory entries in an Atari Lynx .lnx cart.
"""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path


LNX_HEADER_SIZE = 64
DEFAULT_DIR_OFFSET = 0x200
MAX_ENTRIES = 256
ENCRYPTED_BLOCK_SIZE = 50


def read_u16_le(data: bytes, offset: int) -> int:
    return struct.unpack_from("<H", data, offset)[0]


def parse_lnx_header(data: bytes) -> dict:
    if len(data) < LNX_HEADER_SIZE:
        raise ValueError(f"File too small for LNX header ({len(data)} bytes)")
    magic = data[0:4]
    if magic != b"LYNX":
        raise ValueError(f"Not a Handy .lnx file (magic={magic!r})")
    page0 = read_u16_le(data, 0x04)
    page1 = read_u16_le(data, 0x06)
    version = read_u16_le(data, 0x08)
    name = data[0x0A:0x2A].split(b"\x00", 1)[0].decode("ascii", errors="replace")
    manuf = data[0x2A:0x3A].split(b"\x00", 1)[0].decode("ascii", errors="replace")
    return {
        "page_size_bank0": page0,
        "page_size_bank1": page1,
        "version": version,
        "name": name,
        "manufacturer": manuf,
    }


def parse_entry(raw: bytes, dir_base: int, index: int, page_size: int) -> dict | None:
    off = dir_base + index * 8
    if off + 8 > len(raw):
        return None

    page, offset, flag, dest, length = struct.unpack_from("<BHBHH", raw, off)
    blob = bytes(raw[off : off + 8])

    if blob == b"\x00" * 8:
        return None
    if length == 0 and page == 0 and offset == 0:
        return None

    file_off = page * page_size + offset
    file_end = file_off + length
    notes: list[str] = []

    if file_off >= len(raw):
        notes.append("START_PAST_EOF")
    elif file_end > len(raw):
        notes.append("TRUNCATED")
    if dest == 0:
        notes.append("dest=0")
    if flag not in (0x00, 0x88):
        notes.append(f"flag={flag:02X}")

    preview = ""
    if file_off < len(raw) and length > 0:
        n = min(8, length, len(raw) - file_off)
        preview = raw[file_off : file_off + n].hex(" ")

    return {
        "index": index,
        "page": page,
        "offset": offset,
        "flag": flag,
        "dest": dest,
        "length": length,
        "file_off": file_off,
        "file_end": file_end,
        "preview": preview,
        "notes": ",".join(notes),
    }


def parse_directory(raw: bytes, dir_offset: int, page_size: int) -> list[dict]:
    if page_size <= 0:
        raise ValueError(f"Invalid page size: {page_size}")
    if dir_offset >= len(raw):
        raise ValueError(f"Directory offset 0x{dir_offset:X} past end of cart")

    entries: list[dict] = []
    first_file_off: int | None = None

    for i in range(MAX_ENTRIES):
        # Epyx directory sits before the first file payload
        if first_file_off is not None and dir_offset + (i + 1) * 8 > first_file_off:
            break

        ent = parse_entry(raw, dir_offset, i, page_size)
        if ent is None:
            break
        if ent["length"] == 0:
            break
        if ent["file_off"] >= len(raw):
            break

        entries.append(ent)
        if first_file_off is None:
            first_file_off = ent["file_off"]

    return entries


def print_table(entries: list[dict]) -> None:
    hdr = (
        f"{'#':>3}  {'page':>4}  {'off':>6}  {'flag':>4}  {'dest':>6}  "
        f"{'len':>6}  {'cart_off':>8}  {'end':>8}  {'preview':<23}  notes"
    )
    print(hdr)
    print("-" * len(hdr))
    for e in entries:
        print(
            f"{e['index']:3d}  "
            f"{e['page']:4X}  "
            f"{e['offset']:6X}  "
            f"{e['flag']:4X}  "
            f"{e['dest']:6X}  "
            f"{e['length']:6X}  "
            f"{e['file_off']:8X}  "
            f"{e['file_end']:8X}  "
            f"{e['preview']:<23}  "
            f"{e['notes']}"
        )


def entry_blob(raw: bytes, entry: dict) -> bytes:
    start = entry["file_off"]
    end = min(entry["file_end"], len(raw))
    if start >= len(raw):
        return b""
    return raw[start:end]


def dump_filename(entry: dict) -> str:
    # file_XXX_destYYYY_offZZZZZZ_lenLLLL.bin
    return (
        f"file_{entry['index']:03d}"
        f"_dest{entry['dest']:04X}"
        f"_off{entry['file_off']:05X}"
        f"_len{entry['length']:04X}.bin"
    )


def dump_entries(raw: bytes, entries: list[dict], out_dir: Path) -> tuple[int, int]:
    """Write blobs to out_dir. Returns (written_count, skipped_count)."""
    out_dir = out_dir.expanduser().resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    written = 0
    skipped = 0
    for e in entries:
        blob = entry_blob(raw, e)
        if not blob:
            print(f"skip #{e['index']:03d}: empty / past EOF", file=sys.stderr)
            skipped += 1
            continue
        path = out_dir / dump_filename(e)
        path.write_bytes(blob)
        written += 1
        if len(blob) != e["length"]:
            print(
                f"warn #{e['index']:03d}: wrote {len(blob)} of {e['length']} bytes -> {path.name}",
                file=sys.stderr,
            )
    return written, skipped


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(
        description="List and optionally dump Epyx directory files from an Atari Lynx .lnx ROM."
    )
    ap.add_argument(
        "rom",
        nargs="?",
        default="gates.lnx",
        help="Path to .lnx file (default: gates.lnx)",
    )
    ap.add_argument(
        "--dir-offset",
        type=lambda s: int(s, 0),
        default=DEFAULT_DIR_OFFSET,
        help=f"Directory offset in raw cart (default: 0x{DEFAULT_DIR_OFFSET:X})",
    )
    ap.add_argument(
        "--dump",
        action="store_true",
        help="Write each directory file blob to --out",
    )
    ap.add_argument(
        "--out",
        metavar="DIR",
        help="Output folder for --dump (required with --dump). "
        "Relative paths like . or ..\\blobs are allowed.",
    )
    args = ap.parse_args(argv)

    if args.dump and not args.out:
        ap.error("--out DIR is required when using --dump")
    if args.out and not args.dump:
        ap.error("--out was set without --dump")

    path = Path(args.rom)
    if not path.is_file():
        print(f"error: file not found: {path}", file=sys.stderr)
        return 1

    data = path.read_bytes()
    try:
        hdr = parse_lnx_header(data)
    except ValueError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    raw = data[LNX_HEADER_SIZE:]
    page_size = hdr["page_size_bank0"] or 512
    enc_blocks = (256 - raw[0]) & 0xFF if raw else 0
    enc_bytes = enc_blocks * ENCRYPTED_BLOCK_SIZE

    print(f"File:         {path.resolve()}")
    print(f"Size:         {len(data)} (header {LNX_HEADER_SIZE} + cart {len(raw)})")
    print(f"Title:        {hdr['name']!r} / {hdr['manufacturer']!r}")
    print(f"LNX version:  {hdr['version']}")
    print(f"Page size:    bank0={page_size}  bank1={hdr['page_size_bank1']}")
    print(f"Boot marker:  raw[0]=0x{raw[0]:02X}  enc_blocks={enc_blocks}  enc_bytes~={enc_bytes}")
    print(f"Directory:    raw+0x{args.dir_offset:X}")
    print()

    try:
        entries = parse_directory(raw, args.dir_offset, page_size)
    except ValueError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    if not entries:
        print("No directory entries found.", file=sys.stderr)
        return 2

    print_table(entries)

    total_len = sum(e["length"] for e in entries)
    with_dest = sum(1 for e in entries if e["dest"] != 0)
    bad = sum(
        1
        for e in entries
        if "START_PAST_EOF" in e["notes"] or "TRUNCATED" in e["notes"]
    )

    print()
    print(
        f"Summary: {len(entries)} entries, "
        f"{total_len} bytes referenced ({total_len:#X}), "
        f"{with_dest} with dest!=0, "
        f"{bad} truncated/past-EOF"
    )

    if args.dump:
        out_dir = Path(args.out)
        written, skipped = dump_entries(raw, entries, out_dir)
        print()
        print(f"Dump: wrote {written} file(s) to {out_dir.expanduser().resolve()}")
        if skipped:
            print(f"Dump: skipped {skipped} empty/invalid entr(y/ies)", file=sys.stderr)

    return 0


if __name__ == "__main__":
    sys.exit(main())
