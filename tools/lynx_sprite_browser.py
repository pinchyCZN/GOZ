#!/usr/bin/env python3
"""
Basic Atari Lynx sprite-data browser (tkinter).

Decodes Suzy packed/literal sprite pixel blocks (line offsets + packets).
SCB fields (palette, start quadrant, etc.) are not in the cart blobs — this
viewer guesses bpp/skip and uses synthetic palettes.

Usage:
  py -3 tools/lynx_sprite_browser.py
  py -3 tools/lynx_sprite_browser.py --dir tools/_gates_blobs

Keys:
  Up / Down     previous / next file
  Home / End    first / last file
  Left / Right  skip -1 / +1
  1 2 3 4       bits per pixel
  [ ]           scale down / up
  A             auto-guess bpp + skip
  L             toggle totally-literal mode
  P             cycle palette
  , .           previous / next sprite start within file
  R             reload current file
  Q / Esc       quit
"""
from __future__ import annotations

import argparse
import tkinter as tk
from pathlib import Path
from tkinter import ttk


# --- Lynx sprite decode ------------------------------------------------------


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


def decode_line_packed(data: bytes, start: int, end: int, bpp: int) -> list[int] | None:
    """Decode one packed/literal scanline → list of pen indices, or None on error."""
    br = BitReader(data, start, end)
    pixels: list[int] = []
    while True:
        literal = br.get(1)
        if literal is None:
            return None
        count = br.get(4)
        if count is None:
            return None
        if not literal and count == 0:
            return pixels
        count += 1
        if literal:
            for _ in range(count):
                v = br.get(bpp)
                if v is None:
                    return None
                pixels.append(v)
        else:
            v = br.get(bpp)
            if v is None:
                return None
            pixels.extend([v] * count)


def decode_line_literal(data: bytes, start: int, end: int, bpp: int) -> list[int]:
    """Totally-literal scanline: consume bits until line bytes run out."""
    br = BitReader(data, start, end)
    pixels: list[int] = []
    while True:
        v = br.get(bpp)
        if v is None:
            break
        pixels.append(v)
    # Hardware: trailing zero pen can mark end; drop a final 0 if present
    if pixels and pixels[-1] == 0:
        pixels.pop()
    return pixels


def decode_sprite(
    data: bytes,
    *,
    bpp: int = 4,
    skip: int = 0,
    literal: bool = False,
    max_lines: int = 512,
) -> dict:
    """
    Decode sprite pixel data starting at skip.

    Returns dict with:
      quadrants: list[list[list[int]]]  # [quad][line][pixel] pen indices
      consumed, ended, error, lines, pixels
    """
    i = skip
    quadrants: list[list[list[int]]] = [[]]
    lines = 0
    pixels = 0
    ended = False
    error: str | None = None

    while i < len(data) and lines < max_lines:
        off = data[i]
        if off == 0:
            ended = True
            i += 1
            break
        if off == 1:
            if quadrants[-1] or len(quadrants) == 1:
                quadrants.append([])
            i += 1
            continue
        next_i = i + off
        if next_i > len(data):
            error = f"line offset {off} past end at {i}"
            break
        if off == 2 and data[i + 1] == 0 and not literal:
            # empty scanline pad
            quadrants[-1].append([])
            lines += 1
            i = next_i
            continue
        if literal:
            row = decode_line_literal(data, i + 1, next_i, bpp)
        else:
            row = decode_line_packed(data, i + 1, next_i, bpp)
            if row is None:
                error = f"packet decode failed at {i:#x} offset={off}"
                break
        quadrants[-1].append(row)
        lines += 1
        pixels += len(row)
        i = next_i

    # drop trailing empty quadrant placeholder
    while len(quadrants) > 1 and not quadrants[-1]:
        quadrants.pop()

    return {
        "quadrants": quadrants,
        "consumed": i,
        "ended": ended,
        "error": error,
        "lines": lines,
        "pixels": pixels,
        "remain": len(data) - i,
    }


def score_decode(info: dict) -> float:
    if info["error"] or info["lines"] < 2:
        return 0.0
    score = min(1.0, info["lines"] / 16.0)
    if info["ended"]:
        score = min(1.0, score + 0.2)
    if len(info["quadrants"]) > 1:
        score = min(1.0, score + 0.1)
    if info["pixels"] >= 8:
        score = min(1.0, score + 0.1)
    return score


def auto_guess(data: bytes, start: int = 0) -> tuple[int, int, bool]:
    """Return (bpp, skip, literal) best guess from start offset within file."""
    best = (0.0, 4, 0, False)
    blob = data[start:]
    for skip in (0, 1, 2, 4, 8, 16):
        if skip >= len(blob):
            continue
        for bpp in (4, 3, 2, 1):
            for lit in (False, True):
                info = decode_sprite(blob, bpp=bpp, skip=skip, literal=lit)
                sc = score_decode(info)
                if lit:
                    sc *= 0.85  # prefer packed when tied
                if sc > best[0]:
                    best = (sc, bpp, skip, lit)
    return best[1], best[2], best[3]


# --- Rasterize ---------------------------------------------------------------

# Pen 0 is transparent in normal sprites; show as dark checker or void.
PALETTES = {
    "gray": [(i * 17, i * 17, i * 17) for i in range(16)],
    "lynx": [
        (0, 0, 0),
        (34, 34, 68),
        (68, 34, 34),
        (34, 68, 34),
        (102, 68, 34),
        (68, 68, 102),
        (136, 102, 68),
        (170, 170, 170),
        (68, 68, 68),
        (34, 102, 170),
        (170, 34, 34),
        (34, 170, 34),
        (204, 170, 34),
        (102, 102, 170),
        (204, 136, 102),
        (255, 255, 255),
    ],
    "neon": [
        (0, 0, 0),
        (0, 0, 128),
        (128, 0, 0),
        (0, 128, 0),
        (128, 128, 0),
        (128, 0, 128),
        (0, 128, 128),
        (192, 192, 192),
        (64, 64, 64),
        (0, 0, 255),
        (255, 0, 0),
        (0, 255, 0),
        (255, 255, 0),
        (255, 0, 255),
        (0, 255, 255),
        (255, 255, 255),
    ],
}
PALETTE_NAMES = list(PALETTES.keys())


def compose_rgba(
    quadrants: list[list[list[int]]],
    palette: list[tuple[int, int, int]],
    *,
    show_transparent: bool = True,
) -> tuple[int, int, bytes]:
    """
    Lay out up to 4 quadrants around a hotspot (counter-clockwise from Q0).

    Q0: +H +V (right, down) — image grows down-right from center
    Q1: -H +V (left, down)
    Q2: -H -V (left, up)
    Q3: +H -V (right, up)
    """
    # Measure extents
    max_w = [0, 0, 0, 0]
    max_h = [0, 0, 0, 0]
    for qi, q in enumerate(quadrants[:4]):
        max_h[qi] = len(q)
        max_w[qi] = max((len(row) for row in q), default=0)

    left = max(max_w[1], max_w[2])
    right = max(max_w[0], max_w[3])
    up = max(max_h[2], max_h[3])
    down = max(max_h[0], max_h[1])
    width = max(1, left + right)
    height = max(1, up + down)
    ox, oy = left, up  # hotspot

    # RGB buffer + alpha-ish: use bg for transparent pen 0
    bg = (24, 24, 28) if show_transparent else palette[0]
    buf = bytearray(width * height * 3)
    for i in range(0, len(buf), 3):
        buf[i : i + 3] = bytes(bg)

    def put_pixel(x: int, y: int, pen: int) -> None:
        if pen == 0 and show_transparent:
            return
        if not (0 <= x < width and 0 <= y < height):
            return
        r, g, b = palette[pen & 15]
        o = (y * width + x) * 3
        buf[o : o + 3] = bytes((r, g, b))

    def blit_quad(qi: int, rows: list[list[int]]) -> None:
        for ly, row in enumerate(rows):
            for lx, pen in enumerate(row):
                if qi == 0:  # +x +y
                    put_pixel(ox + lx, oy + ly, pen)
                elif qi == 1:  # -x +y
                    put_pixel(ox - 1 - lx, oy + ly, pen)
                elif qi == 2:  # -x -y
                    put_pixel(ox - 1 - lx, oy - 1 - ly, pen)
                else:  # +x -y
                    put_pixel(ox + lx, oy - 1 - ly, pen)

    for qi, q in enumerate(quadrants[:4]):
        blit_quad(qi, q)

    # If more than 4 quads (unusual), stack extras below
    extra_y = height
    for q in quadrants[4:]:
        qw = max((len(r) for r in q), default=0)
        qh = len(q)
        if qw == 0 or qh == 0:
            continue
        new_h = extra_y + qh + 2
        new_w = max(width, qw)
        new_buf = bytearray(new_w * new_h * 3)
        for i in range(0, len(new_buf), 3):
            new_buf[i : i + 3] = bytes(bg)
        for y in range(height):
            for x in range(width):
                s = (y * width + x) * 3
                d = (y * new_w + x) * 3
                new_buf[d : d + 3] = buf[s : s + 3]
        for ly, row in enumerate(q):
            for lx, pen in enumerate(row):
                if pen == 0 and show_transparent:
                    continue
                r, g, b = palette[pen & 15]
                o = ((extra_y + ly) * new_w + lx) * 3
                new_buf[o : o + 3] = bytes((r, g, b))
        buf, width, height = new_buf, new_w, new_h
        extra_y = height

    return width, height, bytes(buf)


def ppm_photo(width: int, height: int, rgb: bytes, scale: int) -> tk.PhotoImage:
    """Build a PhotoImage from RGB bytes in memory (no temp file).

    Windows Tcl/Tk rejects base64 binary PPM via data=; row put() is portable.
    """
    img = tk.PhotoImage(width=width, height=height)
    # put() wants one row: "{#rrggbb #rrggbb ...}"
    for y in range(height):
        o = y * width * 3
        row = " ".join(
            f"#{rgb[o + x * 3]:02x}{rgb[o + x * 3 + 1]:02x}{rgb[o + x * 3 + 2]:02x}"
            for x in range(width)
        )
        img.put("{" + row + "}", to=(0, y))
    if scale > 1:
        img = img.zoom(scale, scale)
    return img


# --- UI ----------------------------------------------------------------------


class SpriteBrowser(tk.Tk):
    def __init__(self, folder: Path):
        super().__init__()
        self.title("Lynx sprite browser")
        self.geometry("960x640")
        self.minsize(720, 480)
        self.configure(bg="#1a1a1e")

        self.folder = folder
        self.files = sorted(folder.glob("*.bin"))
        if not self.files:
            self.files = sorted(folder.glob("*"))
            self.files = [p for p in self.files if p.is_file()]

        self.index = 0
        self.bpp = tk.IntVar(value=4)
        self.skip = tk.IntVar(value=0)
        self.scale = tk.IntVar(value=4)
        self.literal = tk.BooleanVar(value=False)
        self.palette_i = 0
        self.sprite_start = 0  # byte offset for multi-sprite browse
        self._photo: tk.PhotoImage | None = None
        self.data = b""

        self._build()
        # Root + canvas handle keys; listbox has its own nav binds (return "break")
        self.bind("<KeyPress>", self._on_key)
        self.canvas.bind("<KeyPress>", self._on_key)
        self.listbox.bind("<Up>", lambda e: self._nav_key(-1))
        self.listbox.bind("<Down>", lambda e: self._nav_key(1))
        self.listbox.bind("<Home>", lambda e: self._nav_key_abs(0))
        self.listbox.bind("<End>", lambda e: self._nav_key_abs(len(self.files) - 1))
        for seq in (
            "<Left>",
            "<Right>",
            "<Key-1>",
            "<Key-2>",
            "<Key-3>",
            "<Key-4>",
            "<bracketleft>",
            "<bracketright>",
            "<Key-a>",
            "<Key-A>",
            "<Key-l>",
            "<Key-L>",
            "<Key-p>",
            "<Key-P>",
            "<comma>",
            "<period>",
            "<Key-r>",
            "<Key-R>",
            "<Escape>",
            "<Key-q>",
            "<Key-Q>",
        ):
            self.listbox.bind(seq, self._on_key)
        self.canvas.focus_set()
        if self.files:
            self._load_index(0, auto=True)
        else:
            self.status.set(f"No files in {folder}")

    def _build(self) -> None:
        style = ttk.Style(self)
        try:
            style.theme_use("clam")
        except tk.TclError:
            pass
        style.configure("TFrame", background="#1a1a1e")
        style.configure("TLabel", background="#1a1a1e", foreground="#d8d8de")
        style.configure("TCheckbutton", background="#1a1a1e", foreground="#d8d8de")

        root = ttk.Frame(self, padding=8)
        root.pack(fill=tk.BOTH, expand=True)

        left = ttk.Frame(root)
        left.pack(side=tk.LEFT, fill=tk.Y)
        ttk.Label(left, text="Files").pack(anchor=tk.W)
        self.listbox = tk.Listbox(
            left,
            width=42,
            height=28,
            bg="#121216",
            fg="#c8c8d0",
            selectbackground="#3a5080",
            activestyle="none",
            font=("Consolas", 9),
            exportselection=False,
        )
        self.listbox.pack(fill=tk.Y, expand=True)
        sb = ttk.Scrollbar(left, command=self.listbox.yview)
        sb.pack(side=tk.RIGHT, fill=tk.Y)
        self.listbox.configure(yscrollcommand=sb.set)
        for p in self.files:
            self.listbox.insert(tk.END, p.name)
        self.listbox.bind("<<ListboxSelect>>", self._on_list_select)

        right = ttk.Frame(root)
        right.pack(side=tk.LEFT, fill=tk.BOTH, expand=True, padx=(10, 0))

        ctrl = ttk.Frame(right)
        ctrl.pack(fill=tk.X)
        ttk.Label(ctrl, text="bpp").grid(row=0, column=0, sticky=tk.W)
        for i, b in enumerate((1, 2, 3, 4)):
            ttk.Radiobutton(
                ctrl, text=str(b), value=b, variable=self.bpp, command=self._redraw
            ).grid(row=0, column=1 + i, padx=2)

        ttk.Label(ctrl, text="skip").grid(row=0, column=5, padx=(12, 2))
        self.skip_spin = ttk.Spinbox(
            ctrl, from_=0, to=256, width=5, textvariable=self.skip, command=self._redraw
        )
        self.skip_spin.grid(row=0, column=6)
        self.skip.trace_add("write", lambda *_: self._redraw())

        ttk.Label(ctrl, text="scale").grid(row=0, column=7, padx=(12, 2))
        self.scale_spin = ttk.Spinbox(
            ctrl, from_=1, to=16, width=4, textvariable=self.scale, command=self._redraw
        )
        self.scale_spin.grid(row=0, column=8)
        self.scale.trace_add("write", lambda *_: self._redraw())

        ttk.Checkbutton(
            ctrl, text="literal", variable=self.literal, command=self._redraw
        ).grid(row=0, column=9, padx=(12, 0))

        btns = ttk.Frame(right)
        btns.pack(fill=tk.X, pady=4)
        ttk.Button(btns, text="Auto (A)", command=self._auto).pack(side=tk.LEFT, padx=2)
        ttk.Button(btns, text="Palette (P)", command=self._cycle_palette).pack(
            side=tk.LEFT, padx=2
        )
        ttk.Button(btns, text="Prev sprite (,)", command=lambda: self._nudge_sprite(-1)).pack(
            side=tk.LEFT, padx=2
        )
        ttk.Button(btns, text="Next sprite (.)", command=lambda: self._nudge_sprite(1)).pack(
            side=tk.LEFT, padx=2
        )

        self.info = tk.StringVar(value="")
        ttk.Label(right, textvariable=self.info, wraplength=560).pack(anchor=tk.W, pady=4)

        canvas_frame = ttk.Frame(right)
        canvas_frame.pack(fill=tk.BOTH, expand=True)
        self.canvas = tk.Canvas(canvas_frame, bg="#0c0c10", highlightthickness=0)
        self.canvas.pack(fill=tk.BOTH, expand=True)
        self.canvas_img_id = self.canvas.create_image(8, 8, anchor=tk.NW)

        self.status = tk.StringVar(value="")
        ttk.Label(right, textvariable=self.status).pack(anchor=tk.W, pady=(4, 0))

        help_txt = (
            "Up/Down file  |  Left/Right skip  |  1-4 bpp  |  [/] scale  |  "
            "A auto  |  L literal  |  P palette  |  ,/. sprite  |  Esc quit"
        )
        ttk.Label(right, text=help_txt, foreground="#888").pack(anchor=tk.W)

    def _nav_key(self, delta: int) -> str:
        self._load_index(self.index + delta, auto=True)
        return "break"

    def _nav_key_abs(self, idx: int) -> str:
        self._load_index(idx, auto=True)
        return "break"

    def _on_key(self, event: tk.Event) -> str | None:
        # Ignore typing into spinboxes
        w = event.widget
        if isinstance(w, (ttk.Spinbox, tk.Spinbox, ttk.Entry, tk.Entry)):
            return None
        key = event.keysym
        if key == "Up":
            return self._nav_key(-1)
        if key == "Down":
            return self._nav_key(1)
        if key == "Home":
            return self._nav_key_abs(0)
        if key == "End":
            return self._nav_key_abs(len(self.files) - 1)
        if key == "Left":
            self.skip.set(max(0, int(self.skip.get()) - 1))
        elif key == "Right":
            self.skip.set(int(self.skip.get()) + 1)
        elif key in ("1", "2", "3", "4"):
            self.bpp.set(int(key))
            self._redraw()
        elif key == "bracketleft":
            self.scale.set(max(1, int(self.scale.get()) - 1))
        elif key == "bracketright":
            self.scale.set(min(16, int(self.scale.get()) + 1))
        elif key in ("a", "A"):
            self._auto()
        elif key in ("l", "L"):
            self.literal.set(not self.literal.get())
            self._redraw()
        elif key in ("p", "P"):
            self._cycle_palette()
        elif key == "comma":
            self._nudge_sprite(-1)
        elif key == "period":
            self._nudge_sprite(1)
        elif key in ("r", "R"):
            self._load_index(self.index, auto=False)
        elif key in ("Escape", "q", "Q"):
            self.destroy()
        return None

    def _on_list_select(self, _event=None) -> None:
        sel = self.listbox.curselection()
        if not sel:
            return
        self._load_index(int(sel[0]), auto=True)

    def _load_index(self, idx: int, *, auto: bool) -> None:
        if not self.files:
            return
        self.index = max(0, min(len(self.files) - 1, idx))
        path = self.files[self.index]
        self.data = path.read_bytes()
        self.sprite_start = 0
        self.listbox.selection_clear(0, tk.END)
        self.listbox.selection_set(self.index)
        self.listbox.see(self.index)
        if auto:
            bpp, skip, lit = auto_guess(self.data, 0)
            self.bpp.set(bpp)
            self.skip.set(skip)
            self.literal.set(lit)
        self._redraw()

    def _auto(self) -> None:
        bpp, skip, lit = auto_guess(self.data, self.sprite_start)
        self.bpp.set(bpp)
        self.skip.set(skip)
        self.literal.set(lit)
        self._redraw()

    def _cycle_palette(self) -> None:
        self.palette_i = (self.palette_i + 1) % len(PALETTE_NAMES)
        self._redraw()

    def _nudge_sprite(self, direction: int) -> None:
        if not self.data:
            return
        if direction > 0:
            # jump to byte after current decode end
            abs_skip = self.sprite_start + self.skip.get()
            info = decode_sprite(
                self.data,
                bpp=self.bpp.get(),
                skip=abs_skip,
                literal=self.literal.get(),
            )
            nxt = info["consumed"]
            if nxt >= len(self.data) or info["lines"] == 0:
                self.status.set("No further sprite data in file")
                return
            self.sprite_start = nxt
            self.skip.set(0)
            bpp, skip, lit = auto_guess(self.data, self.sprite_start)
            self.bpp.set(bpp)
            self.skip.set(skip)
            self.literal.set(lit)
        else:
            # coarse: step sprite_start back toward 0
            if self.sprite_start <= 0:
                self.sprite_start = 0
                self.status.set("Already at start of file")
                return
            # walk from 0 chaining sprites until previous
            pos = 0
            prev = 0
            while True:
                bpp, skip, lit = auto_guess(self.data, pos)
                info = decode_sprite(
                    self.data, bpp=bpp, skip=pos + skip, literal=lit
                )
                end = info["consumed"]
                if end >= self.sprite_start or info["lines"] == 0:
                    break
                prev = pos
                pos = end
                if pos <= prev:
                    break
            self.sprite_start = prev
            bpp, skip, lit = auto_guess(self.data, self.sprite_start)
            self.bpp.set(bpp)
            self.skip.set(skip)
            self.literal.set(lit)
        self._redraw()

    def _redraw(self) -> None:
        if not self.files:
            return
        try:
            bpp = int(self.bpp.get())
            skip = int(self.skip.get())
            scale = int(self.scale.get())
        except (tk.TclError, ValueError):
            return
        bpp = max(1, min(4, bpp))
        skip = max(0, skip)
        scale = max(1, min(16, scale))

        abs_skip = self.sprite_start + skip
        if abs_skip >= len(self.data):
            self.info.set("Skip past end of file")
            return

        info = decode_sprite(
            self.data, bpp=bpp, skip=abs_skip, literal=self.literal.get()
        )
        pal_name = PALETTE_NAMES[self.palette_i]
        w, h, rgb = compose_rgba(info["quadrants"], PALETTES[pal_name])
        self._photo = ppm_photo(w, h, rgb, scale)
        self.canvas.itemconfigure(self.canvas_img_id, image=self._photo)
        self.canvas.configure(scrollregion=(0, 0, w * scale + 16, h * scale + 16))

        path = self.files[self.index]
        qn = len(info["quadrants"])
        err = f"  ERR={info['error']}" if info["error"] else ""
        self.info.set(
            f"{path.name}  ({self.index + 1}/{len(self.files)})  "
            f"{len(self.data)} bytes\n"
            f"start={self.sprite_start} skip={skip} abs={abs_skip}  "
            f"bpp={bpp} literal={self.literal.get()} palette={pal_name}\n"
            f"lines={info['lines']} pixels={info['pixels']} quads={qn} "
            f"ended={info['ended']} consumed={info['consumed']} "
            f"remain={info['remain']}{err}"
        )
        self.status.set(f"{self.folder}")


def main() -> None:
    ap = argparse.ArgumentParser(description="Lynx sprite data browser")
    ap.add_argument(
        "--dir",
        type=Path,
        default=Path(__file__).resolve().parent / "_gates_blobs",
        help="folder of dumped .bin files",
    )
    args = ap.parse_args()
    folder = args.dir.resolve()
    if not folder.is_dir():
        raise SystemExit(f"Not a directory: {folder}")
    app = SpriteBrowser(folder)
    app.mainloop()


if __name__ == "__main__":
    main()
