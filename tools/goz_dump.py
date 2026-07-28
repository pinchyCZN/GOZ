#!/usr/bin/env python3
"""
Shared GOZ dump helpers for RE tooling.

Constants match goz_pc/goz.c (TYPE_TABLE, object pool). Used by:
  goz_disasm.py, goz_type.py, goz_pool.py, goz_xref.py,
  goz_path.py, goz_cart.py
"""
from __future__ import annotations

from pathlib import Path
from typing import Iterable, Iterator, Optional

# Guest RAM layout (ingame dumps)
TYPE_TABLE = 0x4314
POOL_BASE = 0x4450
POOL_END = 0x62C8
OBJ_SIZE = 0x27

# Common GoObj field offsets
OFF_CTL0 = 0x00
OFF_CTL1 = 0x01
OFF_TYPE = 0x02
OFF_NEXT = 0x03
OFF_SPRIMAGE = 0x05
OFF_X = 0x07
OFF_Y = 0x09
OFF_HSIZ = 0x0B
OFF_VSIZ = 0x0D
OFF_1B = 0x1B
OFF_1F = 0x1F
OFF_20 = 0x20
OFF_21 = 0x21
OFF_22 = 0x22
OFF_23 = 0x23
OFF_24 = 0x24

# ZP / routine names for disasm comments (high-confidence from port)
ZP_NAMES: dict[int, str] = {
    0x08: "frame",
    0x0A: "scroll_gate",
    0x10: "delay",
    0x11: "fire_armed",
    0x12: "fire_rof",
    0x13: "fade?",
    0x1D: "dock?",
    0x3D: "cur_obj_lo",
    0x3E: "cur_obj_hi",
    0x3F: "player_lo",
    0x40: "player_hi",
    0x46: "scratch",
    0x48: "spr_add_lo",
    0x49: "spr_add_hi",
    0x4A: "type_rec_lo",
    0x4B: "type_rec_hi",
    0x61: "hitlist_n",
    0x62: "dock_flag",
    0x65: "anti_cull",
    0x6A: "hit_class",
    0x6F: "score_gate",
    0x70: "pickup_0C",
    0x71: "pickup_0D",
    0x72: "pickup_0E",
    0x73: "pickup_0F",
    0xF6: "child_lo",
    0xF7: "child_hi",
}

JSR_NAMES: dict[int, str] = {
    0x117F: "FUN_117f Y-prox",
    0x1A0E: "FUN_1a0e pickup_gate",
    0x1A28: "FUN_1a28 pickup_claim",
    0x1AFE: "FUN_1afe add_Y",
    0x1B02: "FUN_1b02 add_X",
    0x1B19: "FUN_1b19 place_Y",
    0x1B1D: "FUN_1b1d place_X",
    0x1B34: "FUN_1b34 spawn",
    0x1B42: "FUN_1b42 spawn_before",
    0x1BAD: "FUN_1bad copy_xy",
    0x1C37: "FUN_1c37 pal_up",
    0x1C55: "FUN_1c55 pal_down",
    0x1C6F: "FUN_1c6f pen_write",
    0x1C98: "FUN_1c98 pen_read",
    0x1CAD: "FUN_1cad sfx",
    0x1FA0: "FUN_1fa0 rand",
    0x1F93: "FUN_1f93 die",
    0x1FC1: "FUN_1fc1 hit_kill_3031",
    0x1FC9: "FUN_1fc9 hit_kill_3058",
    0x1FE9: "FUN_1fe9 solid",
    0x1FFF: "FUN_1fff laser_hit",
    0x21AA: "FUN_21aa fire_rof",
    0x2269: "FUN_2269 score",
    0x2289: "FUN_2289 bump",
    0x2349: "FUN_2349 touch_player",
    0x23BA: "FUN_23ba find_type_fwd",
    0x23D4: "FUN_23d4 find_type_back",
    0x23EE: "FUN_23ee find_type_back07",
    0x262F: "FUN_262f path_vm",
    0x276E: "FUN_276e sprimage",
    0x2772: "FUN_2772 sprimage_$48",
    0x28ED: "goz_28ed spring_player",
    0x2F48: "FUN_2f48 spawn_t05",
    0x2F84: "FUN_2f84 hitlist",
    0x2F88: "FUN_2f88 hitlist_cap",
    0x3031: "FUN_3031 explode_bc1",
    0x3058: "FUN_3058 explode",
    0x31FC: "FUN_31fc breathe",
    0x3420: "FUN_3420 spawn_after",
    0x347D: "FUN_347d spawn_before",
    0x35F7: "FUN_35f7 free",
}


def repo_root() -> Path:
    return Path(__file__).resolve().parent.parent


def load_dump(path: str | Path) -> bytes:
    """Load a 64K (or larger) guest RAM dump. Paths may be relative to repo."""
    p = Path(path)
    if not p.is_file():
        alt = repo_root() / path
        if alt.is_file():
            p = alt
        else:
            # bare name → try repo root
            alt2 = repo_root() / Path(path).name
            if alt2.is_file():
                p = alt2
            else:
                raise FileNotFoundError(path)
    data = p.read_bytes()
    if len(data) < 0x1000:
        raise ValueError(f"{p}: dump too short ({len(data)} bytes)")
    return data


def u8(data: bytes, addr: int) -> int:
    return data[addr & 0xFFFF]


def u16(data: bytes, addr: int) -> int:
    a = addr & 0xFFFF
    return data[a] | (data[(a + 1) & 0xFFFF] << 8)


def parse_addr(s: str) -> int:
    """Parse hex address: '77BA', '0x77BA', '$77BA'."""
    s = s.strip().lower().replace("$", "")
    if s.startswith("0x"):
        s = s[2:]
    return int(s, 16) & 0xFFFF


def parse_type(s: str) -> int:
    """Parse type id: '4F', '0x4F', 't$4F', '79'."""
    s = s.strip().lower().replace("$", "").replace("t", "")
    if s.startswith("0x"):
        s = s[2:]
    return int(s, 16) & 0xFF


def type_rec_ptr(data: bytes, type_id: int, table: int = TYPE_TABLE) -> int:
    return u16(data, table + (type_id & 0xFF) * 2)


def type_info(data: bytes, type_id: int, table: int = TYPE_TABLE) -> dict:
    """
    Resolve type table entry.
    Record layout (common): +0/+1 SPRIMAGE, +2/+3 AI, then init/script bytes.
    """
    tid = type_id & 0xFF
    slot = table + tid * 2
    rec = type_rec_ptr(data, tid, table)
    info: dict = {
        "type": tid,
        "table_slot": slot,
        "rec": rec,
        "valid": False,
        "sprimage": None,
        "ai": None,
        "rec_bytes": b"",
    }
    if rec < 0x0100 or rec >= len(data) - 4:
        return info
    spr = u16(data, rec)
    ai = u16(data, rec + 2)
    # Heuristic: AI usually in cart/overlay banks
    if ai < 0x0100:
        return info
    info["valid"] = True
    info["sprimage"] = spr
    info["ai"] = ai
    # Read until $FF terminator or 48 bytes (init scripts often end in FF)
    end = min(rec + 48, len(data))
    chunk = bytes(data[rec:end])
    # Prefer cut at standalone FF after header (byte >= 8; after AI ptr)
    cut = min(32, len(chunk))
    for i in range(8, len(chunk)):
        if chunk[i] == 0xFF:
            cut = i + 1
            break
    info["rec_bytes"] = chunk[:cut]
    return info


def pool_iter(data: bytes, base: int = POOL_BASE, end: int = POOL_END, stride: int = OBJ_SIZE) -> Iterator[int]:
    for off in range(base, end, stride):
        if off + stride > len(data):
            break
        yield off


def pool_list_iter(
    data: bytes,
    head: int = POOL_BASE,
    end: int = POOL_END,
    max_nodes: int = 256,
) -> Iterator[int]:
    """
    Walk the live object list via +3/+4 next pointers from pool head.
    Matches update_objects traversal (unlike stride pool_iter).
    """
    cur = head & 0xFFFF
    seen: set[int] = set()
    for _ in range(max_nodes):
        if cur in seen or cur < POOL_BASE or cur >= end:
            break
        if cur + OBJ_SIZE > len(data):
            break
        seen.add(cur)
        yield cur
        nxt = u16(data, cur + OFF_NEXT)
        # Guest free mark: next-hi $FF
        if (nxt >> 8) == 0xFF:
            break
        cur = nxt


def obj_fields(data: bytes, off: int) -> dict:
    t = u8(data, off + OFF_TYPE)
    return {
        "addr": off,
        "ctl0": u8(data, off + OFF_CTL0),
        "ctl1": u8(data, off + OFF_CTL1),
        "type": t,
        "next": u16(data, off + OFF_NEXT),
        "sprimage": u16(data, off + OFF_SPRIMAGE),
        "x": u16(data, off + OFF_X),
        "y": u16(data, off + OFF_Y),
        "hsiz": u16(data, off + OFF_HSIZ),
        "vsiz": u16(data, off + OFF_VSIZ),
        "f1f": u8(data, off + OFF_1F),
        "f20": u8(data, off + OFF_20),
        "f21": u8(data, off + OFF_21),
        "f22": u8(data, off + OFF_22),
        "f23": u8(data, off + OFF_23),
        "f24": u8(data, off + OFF_24),
        "freed": u8(data, off + 4) == 0xFF,
    }


def format_obj(o: dict, verbose: bool = False) -> str:
    line = (
        f"  @{o['addr']:04X} t=${o['type']:02X} ctl={o['ctl0']:02X} "
        f"+1F={o['f1f']:02X} +20={o['f20']:02X} +21={o['f21']:02X} "
        f"xy={o['x']:04X},{o['y']:04X}"
    )
    if verbose:
        line += (
            f" img={o['sprimage']:04X} hs={o['hsiz']:04X} vs={o['vsiz']:04X} "
            f"+22={o['f22']:02X} +23={o['f23']:02X} +24={o['f24']:02X} "
            f"next={o['next']:04X}"
        )
    return line


# ---------------------------------------------------------------------------
# Cart stream / spawn scripts (stage preload VM — not FUN_262f obj path)
# ---------------------------------------------------------------------------

def decode_stream_script(data: bytes, start: int, limit: int = 0x400) -> list[tuple[int, str, str]]:
    """
    Best-effort decode of cart/stream spawn scripts.
    Ops: FF end, FB STA/XOR zp, FC, FD queue…FF, FE?, else type+Y+delay.
    Returns list of (addr, kind, detail).
    """
    i = start & 0xFFFF
    end = min(len(data), start + limit)
    ops: list[tuple[int, str, str]] = []
    while i < end:
        at = i
        op = data[i]
        i += 1
        if op == 0xFF:
            ops.append((at, "FF", "end"))
            break
        if op == 0xFB:
            if i >= end:
                ops.append((at, "FB", "truncated"))
                break
            a = data[i]
            i += 1
            if i >= end:
                ops.append((at, "FB", "truncated"))
                break
            val = data[i]
            i += 1
            if a & 0x80:
                ops.append((at, "FB", f"XOR ${a & 0x7F:02X} ^= ${val:02X}"))
            else:
                note = "  ; park/scroll" if a == 0x0A else ""
                ops.append((at, "FB", f"STA ${a:02X} = ${val:02X}{note}"))
            continue
        if op == 0xFD:
            vals: list[int] = []
            while i < end:
                v = data[i]
                i += 1
                vals.append(v)
                if v == 0xFF:
                    break
            ops.append((at, "FD", "queue " + " ".join(f"{v:02X}" for v in vals)))
            continue
        if op == 0xFC:
            ops.append((at, "FC", "set $0B"))
            continue
        if op == 0xFE:
            ops.append((at, "FE", "?"))
            continue
        if op >= 0xF0:
            ops.append((at, f"{op:02X}", "special"))
            continue
        if i + 1 >= end:
            ops.append((at, "SP", f"type=${op:02X} truncated"))
            break
        y = data[i]
        delay = data[i + 1]
        i += 2
        ops.append((at, "SP", f"type=${op:02X} y=${y:02X} delay=${delay:02X}"))
    return ops


def annotate_obj_path_vm(data: bytes, start: int, limit: int = 0x80) -> list[str]:
    """
    Linear annotate FUN_262f-style path bytes (hi-nibble family).
    Not a full simulator — labels op classes from goz.c path_vm_op.
    """
    lines: list[str] = []
    i = 0
    end = min(limit, len(data) - start)
    while i < end:
        at = (start + i) & 0xFFFF
        op = data[at]
        fam = (op >> 4) & 0x0E
        if fam in (0x00, 0x02):
            # sprimage addend: op + next byte
            if i + 1 >= end:
                lines.append(f"{at:04X}: {op:02X}           SPRIMAGE-add truncated")
                break
            lo = data[at + 1]
            lines.append(
                f"{at:04X}: {op:02X} {lo:02X}        SPRIMAGE add hi=${op & 0x3F:02X} lo=${lo:02X}"
            )
            i += 2
        elif fam in (0x04, 0x06):
            # dx, dy, then advance — consume 1+2 bytes after op for dx/dy then index
            if i + 3 >= end:
                lines.append(f"{at:04X}: {op:02X}           MOVE truncated")
                break
            dx, dy, nxt = data[at + 1], data[at + 2], data[at + 3]
            lines.append(
                f"{at:04X}: {op:02X} {dx:02X} {dy:02X} {nxt:02X}  "
                f"MOVE dx=${dx:02X} dy=${dy:02X} count={op & 0x3F} next_idx=${nxt:02X}"
            )
            i += 4
        elif fam == 0x08:
            lines.append(f"{at:04X}: {op:02X}           FLAGS tweak")
            i += 1
        elif fam in (0x0A, 0x0C):
            if i + 1 >= end:
                lines.append(f"{at:04X}: {op:02X}           WAIT truncated")
                break
            nxt = data[at + 1]
            lines.append(
                f"{at:04X}: {op:02X} {nxt:02X}        WAIT/tilt count={op & 0x1F} next_idx=${nxt:02X}"
            )
            i += 2
        elif fam == 0x0E:
            if i + 1 >= end:
                lines.append(f"{at:04X}: {op:02X}           GOTO truncated")
                break
            dest = data[at + 1]
            cond = op & 0x1F
            lines.append(
                f"{at:04X}: {op:02X} {dest:02X}        GOTO/branch dest=${dest:02X} cond={cond}"
            )
            i += 2
        else:
            lines.append(f"{at:04X}: {op:02X}           DB?")
            i += 1
        if op == 0xFF:
            break
    return lines


# ---------------------------------------------------------------------------
# Cart (gates.lnx)
# ---------------------------------------------------------------------------

LNX_HEADER = 64


def load_cart(path: str | Path | None = None) -> tuple[Path, bytes]:
    """Load cart ROM bytes (LNX header stripped). Default: repo gates.lnx."""
    if path is None:
        p = repo_root() / "gates.lnx"
    else:
        p = Path(path)
        if not p.is_file():
            alt = repo_root() / path
            p = alt if alt.is_file() else repo_root() / Path(path).name
    raw = p.read_bytes()
    if len(raw) >= 4 and raw[0:4] == b"LYNX":
        return p, raw[LNX_HEADER:]
    return p, raw


def cart_find(cart: bytes, needle: bytes, max_hits: int = 20) -> list[int]:
    """Return file offsets into cart payload (post-header) of needle matches."""
    hits: list[int] = []
    i = 0
    while len(hits) < max_hits:
        j = cart.find(needle, i)
        if j < 0:
            break
        hits.append(j)
        i = j + 1
    return hits


# ---------------------------------------------------------------------------
# 65C02 disassembler
# ---------------------------------------------------------------------------

# (mnemonic_fmt, size) — fmt uses {imm},{zp},{abs},{rel}
# size 1/2/3; branches use rel computed at decode time

_IMPL = {
    0x00: ("BRK", 1),
    0x18: ("CLC", 1),
    0x38: ("SEC", 1),
    0x58: ("CLI", 1),
    0x78: ("SEI", 1),
    0xB8: ("CLV", 1),
    0xD8: ("CLD", 1),
    0xF8: ("SED", 1),
    0xEA: ("NOP", 1),
    0x40: ("RTI", 1),
    0x60: ("RTS", 1),
    0x08: ("PHP", 1),
    0x28: ("PLP", 1),
    0x48: ("PHA", 1),
    0x68: ("PLA", 1),
    0xDA: ("PHX", 1),
    0xFA: ("PLX", 1),
    0x5A: ("PHY", 1),
    0x7A: ("PLY", 1),
    0xAA: ("TAX", 1),
    0x8A: ("TXA", 1),
    0xA8: ("TAY", 1),
    0x98: ("TYA", 1),
    0xBA: ("TSX", 1),
    0x9A: ("TXS", 1),
    0xCA: ("DEX", 1),
    0xE8: ("INX", 1),
    0x88: ("DEY", 1),
    0xC8: ("INY", 1),
    0x1A: ("INC A", 1),
    0x3A: ("DEC A", 1),
    0x0A: ("ASL A", 1),
    0x4A: ("LSR A", 1),
    0x2A: ("ROL A", 1),
    0x6A: ("ROR A", 1),
    0xCB: ("WAI", 1),
    0xDB: ("STP", 1),
}

# op -> (name, mode) mode: imm, zp, zpx, zpy, abs, absx, absy, ind, indx, indy, zpi, rel, acc already in _IMPL
_OP = {
    # LDA
    0xA9: ("LDA", "imm"),
    0xA5: ("LDA", "zp"),
    0xB5: ("LDA", "zpx"),
    0xAD: ("LDA", "abs"),
    0xBD: ("LDA", "absx"),
    0xB9: ("LDA", "absy"),
    0xA1: ("LDA", "indx"),
    0xB1: ("LDA", "indy"),
    0xB2: ("LDA", "zpi"),
    # LDX/LDY
    0xA2: ("LDX", "imm"),
    0xA6: ("LDX", "zp"),
    0xB6: ("LDX", "zpy"),
    0xAE: ("LDX", "abs"),
    0xBE: ("LDX", "absy"),
    0xA0: ("LDY", "imm"),
    0xA4: ("LDY", "zp"),
    0xB4: ("LDY", "zpx"),
    0xAC: ("LDY", "abs"),
    0xBC: ("LDY", "absx"),
    # STA/STX/STY/STZ
    0x85: ("STA", "zp"),
    0x95: ("STA", "zpx"),
    0x8D: ("STA", "abs"),
    0x9D: ("STA", "absx"),
    0x99: ("STA", "absy"),
    0x81: ("STA", "indx"),
    0x91: ("STA", "indy"),
    0x92: ("STA", "zpi"),
    0x86: ("STX", "zp"),
    0x96: ("STX", "zpy"),
    0x8E: ("STX", "abs"),
    0x84: ("STY", "zp"),
    0x94: ("STY", "zpx"),
    0x8C: ("STY", "abs"),
    0x64: ("STZ", "zp"),
    0x74: ("STZ", "zpx"),
    0x9C: ("STZ", "abs"),
    0x9E: ("STZ", "absx"),
    # ALU
    0x69: ("ADC", "imm"),
    0x65: ("ADC", "zp"),
    0x75: ("ADC", "zpx"),
    0x6D: ("ADC", "abs"),
    0x7D: ("ADC", "absx"),
    0x79: ("ADC", "absy"),
    0x61: ("ADC", "indx"),
    0x71: ("ADC", "indy"),
    0x72: ("ADC", "zpi"),
    0xE9: ("SBC", "imm"),
    0xE5: ("SBC", "zp"),
    0xF5: ("SBC", "zpx"),
    0xED: ("SBC", "abs"),
    0xFD: ("SBC", "absx"),
    0xF9: ("SBC", "absy"),
    0xE1: ("SBC", "indx"),
    0xF1: ("SBC", "indy"),
    0xF2: ("SBC", "zpi"),
    0x29: ("AND", "imm"),
    0x25: ("AND", "zp"),
    0x35: ("AND", "zpx"),
    0x2D: ("AND", "abs"),
    0x3D: ("AND", "absx"),
    0x39: ("AND", "absy"),
    0x21: ("AND", "indx"),
    0x31: ("AND", "indy"),
    0x32: ("AND", "zpi"),
    0x09: ("ORA", "imm"),
    0x05: ("ORA", "zp"),
    0x15: ("ORA", "zpx"),
    0x0D: ("ORA", "abs"),
    0x1D: ("ORA", "absx"),
    0x19: ("ORA", "absy"),
    0x01: ("ORA", "indx"),
    0x11: ("ORA", "indy"),
    0x12: ("ORA", "zpi"),
    0x49: ("EOR", "imm"),
    0x45: ("EOR", "zp"),
    0x55: ("EOR", "zpx"),
    0x4D: ("EOR", "abs"),
    0x5D: ("EOR", "absx"),
    0x59: ("EOR", "absy"),
    0x41: ("EOR", "indx"),
    0x51: ("EOR", "indy"),
    0x52: ("EOR", "zpi"),
    0xC9: ("CMP", "imm"),
    0xC5: ("CMP", "zp"),
    0xD5: ("CMP", "zpx"),
    0xCD: ("CMP", "abs"),
    0xDD: ("CMP", "absx"),
    0xD9: ("CMP", "absy"),
    0xC1: ("CMP", "indx"),
    0xD1: ("CMP", "indy"),
    0xD2: ("CMP", "zpi"),
    0xE0: ("CPX", "imm"),
    0xE4: ("CPX", "zp"),
    0xEC: ("CPX", "abs"),
    0xC0: ("CPY", "imm"),
    0xC4: ("CPY", "zp"),
    0xCC: ("CPY", "abs"),
    0x24: ("BIT", "zp"),
    0x2C: ("BIT", "abs"),
    0x34: ("BIT", "zpx"),
    0x3C: ("BIT", "absx"),
    0x89: ("BIT", "imm"),
    # RMW
    0x06: ("ASL", "zp"),
    0x16: ("ASL", "zpx"),
    0x0E: ("ASL", "abs"),
    0x1E: ("ASL", "absx"),
    0x46: ("LSR", "zp"),
    0x56: ("LSR", "zpx"),
    0x4E: ("LSR", "abs"),
    0x5E: ("LSR", "absx"),
    0x26: ("ROL", "zp"),
    0x36: ("ROL", "zpx"),
    0x2E: ("ROL", "abs"),
    0x3E: ("ROL", "absx"),
    0x66: ("ROR", "zp"),
    0x76: ("ROR", "zpx"),
    0x6E: ("ROR", "abs"),
    0x7E: ("ROR", "absx"),
    0xE6: ("INC", "zp"),
    0xF6: ("INC", "zpx"),
    0xEE: ("INC", "abs"),
    0xFE: ("INC", "absx"),
    0xC6: ("DEC", "zp"),
    0xD6: ("DEC", "zpx"),
    0xCE: ("DEC", "abs"),
    0xDE: ("DEC", "absx"),
    0x14: ("TRB", "zp"),
    0x1C: ("TRB", "abs"),
    0x04: ("TSB", "zp"),
    0x0C: ("TSB", "abs"),
    # branches / jumps
    0x10: ("BPL", "rel"),
    0x30: ("BMI", "rel"),
    0x50: ("BVC", "rel"),
    0x70: ("BVS", "rel"),
    0x90: ("BCC", "rel"),
    0xB0: ("BCS", "rel"),
    0xD0: ("BNE", "rel"),
    0xF0: ("BEQ", "rel"),
    0x80: ("BRA", "rel"),
    0x20: ("JSR", "abs"),
    0x4C: ("JMP", "abs"),
    0x6C: ("JMP", "ind"),
    0x7C: ("JMP", "absxind"),
}


def _mode_size(mode: str) -> int:
    return {
        "imm": 2,
        "zp": 2,
        "zpx": 2,
        "zpy": 2,
        "zpi": 2,
        "indx": 2,
        "indy": 2,
        "rel": 2,
        "abs": 3,
        "absx": 3,
        "absy": 3,
        "ind": 3,
        "absxind": 3,
    }[mode]


def decode_one(data: bytes, pc: int) -> tuple[str, int, str, Optional[int]]:
    """
    Decode one instruction at pc.
    Returns (mnemonic, size, comment, branch_or_jsr_target).
    """
    if pc >= len(data):
        return ("???", 1, "", None)

    op = data[pc]
    comment = ""
    target: Optional[int] = None

    if op in _IMPL:
        return (_IMPL[op][0], 1, "", None)

    if op not in _OP:
        return (f"DB ${op:02X}", 1, "", None)

    name, mode = _OP[op]
    size = _mode_size(mode)

    def b1() -> int:
        return data[(pc + 1) & 0xFFFF] if pc + 1 < len(data) else 0

    def b2() -> int:
        if pc + 2 >= len(data):
            return b1()
        return data[pc + 1] | (data[pc + 2] << 8)

    if mode == "imm":
        mn = f"{name} #${b1():02X}"
    elif mode == "zp":
        zp = b1()
        mn = f"{name} ${zp:02X}"
        if zp in ZP_NAMES:
            comment = ZP_NAMES[zp]
    elif mode == "zpx":
        mn = f"{name} ${b1():02X},X"
    elif mode == "zpy":
        mn = f"{name} ${b1():02X},Y"
    elif mode == "zpi":
        mn = f"{name} (${b1():02X})"
    elif mode == "indx":
        mn = f"{name} (${b1():02X},X)"
    elif mode == "indy":
        zp = b1()
        mn = f"{name} (${zp:02X}),Y"
        if zp in ZP_NAMES:
            comment = ZP_NAMES[zp]
    elif mode == "abs":
        abs_ = b2()
        mn = f"{name} ${abs_:04X}"
        target = abs_
        if name == "JSR" and abs_ in JSR_NAMES:
            comment = JSR_NAMES[abs_]
        elif name == "JMP" and abs_ in JSR_NAMES:
            comment = JSR_NAMES[abs_]
        elif abs_ in ZP_NAMES and abs_ < 0x100:
            comment = ZP_NAMES[abs_]
    elif mode == "absx":
        mn = f"{name} ${b2():04X},X"
    elif mode == "absy":
        mn = f"{name} ${b2():04X},Y"
    elif mode == "ind":
        mn = f"{name} (${b2():04X})"
    elif mode == "absxind":
        mn = f"{name} (${b2():04X},X)"
    elif mode == "rel":
        off = b1()
        if off >= 0x80:
            off -= 0x100
        target = (pc + 2 + off) & 0xFFFF
        mn = f"{name} ${target:04X}"
    else:
        mn = f"{name} ???"
        size = 1

    return (mn, size, comment, target)


def disassemble(
    data: bytes,
    start: int,
    end: Optional[int] = None,
    max_bytes: int = 0x100,
    stop_rts: bool = False,
) -> list[str]:
    """Disassemble [start, end) or up to max_bytes. Optionally stop after first RTS."""
    start &= 0xFFFF
    if end is None:
        end = min(start + max_bytes, len(data))
    else:
        end = min(end & 0xFFFF, len(data))

    lines: list[str] = []
    pc = start
    while pc < end:
        mn, size, comment, _tgt = decode_one(data, pc)
        # Clamp size to remaining buffer
        if pc + size > len(data):
            size = 1
            mn = f"DB ${data[pc]:02X}"
            comment = "truncated"
        raw = " ".join(f"{data[pc + i]:02X}" for i in range(size))
        cmt = f"  ; {comment}" if comment else ""
        lines.append(f"{pc:04X}: {raw:<12s} {mn:<22s}{cmt}")
        pc += size
        if stop_rts and mn == "RTS":
            break
    return lines
