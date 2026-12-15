#!/usr/bin/env python3
"""OURS. A stage laid out as the game would show it at a given tick: the
script's spawns where they launch, carried along by the scroll, and the
background tiles, in the stage's palette. No animation: what an actor's
AI does after its spawn is not shown.

    py -3.10 tools/goz_level.py [gui] [STAGE]     the viewer (tkinter)
    py -3.10 tools/goz_level.py png STAGE TICK OUT.png [--scale N]
    --rom PATH                                    another .lnx

THE VIEWER. The stage list on top; the view with rulers (a mark every
5 pixels, a longer one every 10, world Y down the left, screen X along
the top); the scroll bar and the tick under it; the ROM and its open
button at the bottom. Drag the bar, or Left/Right a tick, PgUp/PgDn 80
(a tile pair's period), Home/End; the wheel over the view moves 10
ticks a notch, Shift 40, Ctrl 1; type a tick and press Enter. The
pointer's world X/Y and the tick a spawn at that column launches are
on the status line; click a sprite for its event. A spawner (t$08) is
its child's picture in a yellow box.

THE MARKS. A portal (t$09) is labelled with its exit and what it does:
with +$21 set it parks when its X reaches $50 and stops the world and
the script ($0A := 7, $67A3), so the view holds it there; with +$21 0
it scrolls past. A dashed orange line is the column of each park's
tick, a red one the script's end: what lies right of them never
launches while the world waits (stage.txt 4, 6).

THE VIEW. Two screens wide (320 x 206 at --scale 3): the game screen is
the left 160 columns, framed; a spawn launches at X = $C8, 40 columns
past it (the dashed line); right of that, what has not spawned yet, at
the column it will launch from. World Y $9D-$16A - every spawn of every
stage - top to bottom; the camera follows the ship inside it.

THE TIME. TICK counts FUN_1766 calls as tools/goz_stage.py does, and
the picture is the world after that tick. A tick moves every actor 1
left (update_objects' walk, after FUN_1766 spawns, functions/actors.txt
4), so a spawn at tick t with X x0 is at x0 - (T - t + 1). A tile adds
1 back every second tick ($1750), so it moves half as fast, from its
pair's tick (FUN_190e runs after the walk); $FE frees the tiles there
are and lays five pairs $28 apart (stage.txt 5). $FB pokes into +$07
to +$0A move a spawn's X and Y; pokes into what draw reads change its
picture. The palette is the header's, then each $F1's, unfaded.

The run is the script on its own: a portal that parks in play stops it
($0A, stage.txt 6) and the view does not.
"""
import argparse
import base64
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import goz_gfx  # noqa: E402
import goz_path  # noqa: E402
import goz_rom  # noqa: E402
import goz_stage  # noqa: E402

SPAWNER = 0x08
PORTAL = 0x09
CLEARER = 0x22
PARK_X = 0x50
SCREEN_W = 160
VIEW_W = 2 * SCREEN_W
VIEW_TOP = 0x9D
VIEW_H = 0x16A - 0x9D + 1
GONE = -64
SPAWNER_RGB = (255, 255, 0)
MARK_RGB = dict(end=(255, 80, 80), park=(255, 160, 64))


def poked(value, pokes, lo, hi):
    """A 16-bit field with $FB pokes into its bytes +lo/+hi applied."""
    for o, v in pokes:
        k = o & 0x7F
        if k in (lo, hi):
            shift = 0 if k == lo else 8
            b = (value >> shift) & 0xFF
            b = b ^ v if o & 0x80 else v
            value = (value & ~(0xFF << shift)) | (b << shift)
    return value & 0xFFFF


def s16(v):
    return v - 0x10000 if v & 0x8000 else v


class Level:
    """Stage s's script run once, as things to draw at any tick."""

    def __init__(self, rom, s, types=None):
        self.rom = rom
        self.s = s
        self.types = types or goz_gfx.Types(rom)
        self.walks = rom.resident(goz_path.BUILTIN, goz_path.BUILTIN_END - goz_path.BUILTIN)
        self.header = rom.stage_header(s)
        ev = goz_stage.Sim(rom, s).run()
        self.end = ev[-1]['tick'] if ev else 0
        self.spawns = [e for e in ev if e['kind'] == 'spawn' and e['ok']]
        self.palettes = [(e['tick'], e['palette']) for e in ev if e['kind'] == 'palette']
        self.clears = []
        for e in self.spawns:
            if e['type'] == PORTAL and self.types.slot(PORTAL, e['pokes'])[0x21]:
                self.clears.append((e['tick'], 1 << 30))
            elif e['type'] == CLEARER:
                self.clears.append((e['tick'], e['tick'] + 3))
        restarts = [e['tick'] for e in ev if e['kind'] == 'restart']
        self.tiles = []
        for e in ev:
            if e['kind'] != 'pair':
                continue
            gone = min([r for r in restarts if r > e['tick']] or [None])
            for t in e['tiles']:
                if t is not None:
                    self.tiles.append(dict(t, tick=e['tick'], shift=e['shift'], gone=gone))

    def palette_at(self, tick):
        p = self.header['palette']
        for t, n in self.palettes:
            if t <= tick:
                p = n
        return p

    def items(self, tick):
        """What to draw after `tick`, back to front: dicts of kind (tile,
        actor, spawner), type (a spawner's: its child's), x, y (screen),
        pokes, flip, future, and the event."""
        out = []
        for t in self.tiles:
            if t['tick'] > tick or (t['gone'] is not None and t['gone'] <= tick):
                continue
            n = tick - t['tick']
            x = t['x'] + t['shift'] - n + n // 2
            if not self.culled(t['type'], (), t['flip'], x, t['y']):
                out.append(dict(kind='tile', type=t['type'], x=x, y=t['y'] - VIEW_TOP,
                                pokes=(), flip=t['flip'], future=False, event=t))
        for e in self.spawns:
            x0 = s16(poked(goz_stage.SPAWN_X, e['pokes'], 0x07, 0x08))
            y = s16(poked(e['y'], e['pokes'], 0x09, 0x0A))
            future = e['tick'] > tick
            x = x0 - (tick - e['tick'] + 1)
            item = dict(kind='actor', type=e['type'], x=x, y=y - VIEW_TOP,
                        pokes=e['pokes'], flip=None, future=future, event=e)
            if e['type'] == SPAWNER:
                sp = self.spawner(e)
                if not future:
                    if tick >= sp['end']:
                        continue
                    if sp['still']:
                        item['x'] = x0
                    elif self.culled(SPAWNER, e['pokes'], None, x, y):
                        continue
                item.update(kind='spawner', type=sp['child'], pokes=(), spawner=sp)
            elif e['type'] == PORTAL:
                item['portal'] = pt = self.portal(e, x0)
                if pt['park'] is not None and tick >= pt['park']:
                    item['x'] = PARK_X
                elif not future and self.culled(PORTAL, e['pokes'], None, x, y):
                    continue
            elif not future and self.culled(e['type'], e['pokes'], None, x, y):
                continue
            if item['x'] < VIEW_W:
                out.append(item)
        return out

    def culled(self, t, pokes, flip, x, y):
        """FUN_1662's test (functions/actors.txt 8) on t's box at x, y."""
        obj = self.types.slot(t, pokes, flip)
        if obj is None:
            return x < GONE
        e8, e9, ea, eb = obj[0x1B:0x1F]
        if obj[0] & 0x20:
            e9, eb = eb, e9
        if obj[0] & 0x10:
            e8, ea = ea, e8
        return (y - e8 >= 0x16C or y + ea < 0x98 or
                x + e9 < -5 or x - eb >= 0xDC)

    def portal(self, e, x0):
        """A t$09's mode +$1F, its destination +$20 (None when the script
        gives none), and the tick it parks at X = $50 and stops the world:
        only with +$21 set ($67A3), else None - it scrolls past."""
        obj = self.types.slot(PORTAL, e['pokes'])
        dest = obj[0x20] if any((o & 0x7F) == 0x20 for o, _ in e['pokes']) else None
        park = e['tick'] + x0 - PARK_X - 1 if obj[0x21] else None
        return dict(mode=obj[0x1F], dest=dest, park=park)

    def portal_label(self, pt):
        if pt['dest'] is None:
            return 'portal, mode $%02X' % pt['mode']
        name = self.rom.stage_name(pt['dest']) if pt['dest'] < goz_rom.STAGE_COUNT \
            else '$%02X' % pt['dest']
        return 'exit to %s%s' % (name, ', parks at tick %d' % pt['park']
                                 if pt['park'] is not None else ', passes by')

    def marks(self, tick):
        """Vertical lines at the columns of the script's end and of each
        world stop: (x, label, kind). A column x holds what launches at
        tick T + x - $C7."""
        out = [(goz_stage.SPAWN_X - 1 - tick + self.end,
                'script end, tick %d: a life lost unless an exit stops it' % self.end, 'end')]
        for e in self.spawns:
            if e['type'] == PORTAL:
                x0 = s16(poked(goz_stage.SPAWN_X, e['pokes'], 0x07, 0x08))
                pt = self.portal(e, x0)
                if pt['park'] is not None:
                    out.append((goz_stage.SPAWN_X - 1 - tick + pt['park'],
                                'portal parks, tick %d: the world and script stop' % pt['park'],
                                'park'))
        return [m for m in out if 0 <= m[0] < VIEW_W]

    def spawner(self, e):
        """A t$08's child, its end tick, and whether its walk holds it
        still against the scroll (functions/hostiles.txt 2, 3). It ends
        early on $0A bit 1: a parking portal sets it from its spawn on,
        NEAR's t$22 for 3 ticks (stage.txt 6)."""
        obj = self.types.slot(SPAWNER, e['pokes'])
        c20, c21, c22, c23, c24, _, c26 = obj[0x20:0x27]
        period = (c21 + c26 if c24 & 0x80 else c21) + 1
        n = ((c23 - c20) & 0xFF) + 1
        ops = goz_path.reach(lambda i: self.walks[i] if i < len(self.walks) else None,
                             [obj[0x1A]])
        still = any(text.startswith('move') for _, text in ops.values())
        end = e['tick'] + c22 + (n - 1) * period
        for lo, hi in self.clears:
            if hi >= e['tick']:
                end = min(end, max(lo, e['tick']) + 1)
        return dict(child=obj[0x1F], end=end, period=period, children=n,
                    random=bool(c24 & 0x80), still=still)


def render(level, tick, scale=goz_gfx.SCALE):
    """The view after `tick` as filtered RGBA rows and (w, h), scaled. A
    spawner is its child's picture in a box."""
    pal = goz_gfx.palette_rgb(level.rom, level.palette_at(tick))
    w, h = VIEW_W, VIEW_H
    img = [[pal[0]] * w for _ in range(h)]

    def put(x, y, c):
        if 0 <= x < w and 0 <= y < h:
            img[y][x] = c

    for it in level.items(tick):
        px = level.types.pens(it['type'], it['pokes'], it['flip']) or {}
        for (dx, dy), pen in px.items():
            c = pal[pen]
            put(it['x'] + dx, it['y'] + dy, tuple(v // 3 for v in c) if it['future'] else c)
        if it['kind'] == 'spawner':
            xs = [dx for dx, _ in px] or [0]
            ys = [dy for _, dy in px] or [0]
            x0, x1 = it['x'] + min(xs) - 1, it['x'] + max(xs) + 1
            y0, y1 = it['y'] + min(ys) - 1, it['y'] + max(ys) + 1
            for x in range(x0, x1 + 1):
                put(x, y0, SPAWNER_RGB)
                put(x, y1, SPAWNER_RGB)
            for y in range(y0, y1 + 1):
                put(x0, y, SPAWNER_RGB)
                put(x1, y, SPAWNER_RGB)
    frame = (200, 200, 200)
    marks = [(x, MARK_RGB[kind]) for x, _, kind in level.marks(tick)]
    for y in range(h):
        img[y][SCREEN_W] = frame
        if y % 4 < 2:
            img[y][goz_stage.SPAWN_X] = frame
        if y % 6 < 4:
            for x, c in marks:
                img[y][x] = c
    raw = bytearray()
    for row in img:
        line = bytearray(b'\0')
        for c in row:
            line += (bytes(c) + b'\xff') * scale
        raw += bytes(line) * scale
    return bytes(raw), (w * scale, h * scale)


def cmd_png(rom, a):
    s = rom.stage_by_name(a.stage)
    level = Level(rom, s)
    raw, (w, h) = render(level, a.tick, a.scale)
    open(a.out, 'wb').write(goz_gfx.png_rgba(raw, w, h))
    items = level.items(a.tick)
    count = lambda k: sum(1 for i in items if i['kind'] == k and not i['future'])
    print('%s tick %d of %d: %d actors, %d spawners, %d to come, %d tiles, palette %d -> %s' % (
        rom.stage_name(s), a.tick, level.end, count('actor'), count('spawner'),
        sum(1 for i in items if i['future']), count('tile'), level.palette_at(a.tick), a.out))
    return 0


S = goz_gfx.SCALE
RULER_L = 44
RULER_T = 34
PAGE = goz_stage.TILE_PERIOD
COLOURS = dict(bg='#1b1b1d', ruler='#2a2a2e', mark='#9a9aa0', text='#d0d0d4',
               frame='#e0e0e0', spawn='#e0e0e0', spawner='#ffff00', pick='#00e0ff',
               portal='#7fffa0', park='#ffa040', end='#ff5050')


def describe_item(level, it):
    """One line about a view item, for the viewer's status."""
    rom = level.rom
    e = it['event']
    if it['kind'] == 'tile':
        return 'tile t$%02X%s from the pair at tick %d (queue byte %d)' % (
            it['type'], ' flip %d' % it['flip'] if it['flip'] else '', e['tick'], e['q'])
    text = 'tick ' + goz_stage.describe(rom, e).lstrip()
    if it['kind'] == 'spawner':
        sp = it['spawner']
        text += ' | spawner: t$%02X x%d, %s%d ticks apart, until tick %d%s' % (
            sp['child'], sp['children'], 'up to ' if sp['random'] else '', sp['period'],
            sp['end'], '' if sp['still'] else ', scrolling')
    if 'portal' in it:
        text += ' | ' + level.portal_label(it['portal'])
    return text


class Viewer:
    """OURS. The tkinter window over a Level."""

    def __init__(self, tk, rom_path, stage):
        import tkinter.ttk as ttk
        self.tk, self.ttk = tk, ttk
        self.root = tk.Tk()
        self.root.title('GOZ level view')
        self.root.configure(bg=COLOURS['bg'])
        self.rom = self.level = None
        self.photos = {}
        self.hits = {}
        self.tick = 1

        top = ttk.Frame(self.root, padding=(6, 6, 6, 0))
        top.pack(fill='x')
        ttk.Label(top, text='Stage').pack(side='left')
        self.stage_var = tk.StringVar()
        self.stage_box = ttk.Combobox(top, textvariable=self.stage_var, state='readonly', width=14)
        self.stage_box.pack(side='left', padx=6)
        self.stage_box.bind('<<ComboboxSelected>>', lambda e: self.pick_stage())
        self.head_var = tk.StringVar()
        ttk.Label(top, textvariable=self.head_var).pack(side='left', padx=6)

        w = RULER_L + VIEW_W * S
        h = RULER_T + VIEW_H * S
        self.canvas = tk.Canvas(self.root, width=w, height=h, bg=COLOURS['bg'],
                                highlightthickness=0)
        self.canvas.pack(padx=6, pady=6)
        self.canvas.bind('<Motion>', self.hover)
        self.canvas.bind('<Button-1>', self.click)
        self.canvas.bind('<MouseWheel>', self.wheel)

        self.bar = ttk.Scrollbar(self.root, orient='horizontal', command=self.scroll)
        self.bar.pack(fill='x', padx=6)

        row = ttk.Frame(self.root, padding=(6, 4))
        row.pack(fill='x')
        ttk.Label(row, text='Tick').pack(side='left')
        self.tick_var = tk.StringVar()
        entry = ttk.Entry(row, textvariable=self.tick_var, width=8)
        entry.pack(side='left', padx=6)
        entry.bind('<Return>', lambda e: self.typed_tick())
        self.of_var = tk.StringVar()
        ttk.Label(row, textvariable=self.of_var).pack(side='left')
        self.hover_var = tk.StringVar()
        ttk.Label(row, textvariable=self.hover_var).pack(side='right')

        self.info_var = tk.StringVar(value='click a sprite for its event')
        ttk.Label(self.root, textvariable=self.info_var, padding=(6, 0)).pack(fill='x')

        bottom = ttk.Frame(self.root, padding=6)
        bottom.pack(fill='x', side='bottom')
        ttk.Label(bottom, text='ROM').pack(side='left')
        self.rom_var = tk.StringVar()
        ttk.Entry(bottom, textvariable=self.rom_var, state='readonly').pack(
            side='left', fill='x', expand=True, padx=6)
        ttk.Button(bottom, text='...', width=3, command=self.browse).pack(side='left')

        for key, d in (('<Left>', -1), ('<Right>', 1), ('<Prior>', -PAGE), ('<Next>', PAGE)):
            self.root.bind(key, lambda e, d=d: self.key_step(e, d))
        self.root.bind('<Home>', lambda e: self.key_step(e, None, 1))
        self.root.bind('<End>', lambda e: self.key_step(e, None, self.last_tick()))
        self.rulers()
        self.load_rom(rom_path, stage)

    # --- the ROM and the stage ---------------------------------------------

    def load_rom(self, path, stage=None):
        try:
            rom = goz_rom.Rom(path)
            names = ['$%02X %s' % (s, rom.stage_name(s)) for s in range(goz_rom.STAGE_COUNT)]
        except (OSError, goz_rom.RomError, ValueError, IndexError) as err:
            from tkinter import messagebox
            messagebox.showerror('GOZ level view', 'Cannot read %s:\n%s' % (path, err))
            return
        self.rom, self.types = rom, goz_gfx.Types(rom)
        self.photos.clear()
        self.rom_var.set(os.path.abspath(path))
        self.stage_box['values'] = names
        s = rom.stage_by_name(stage) if stage else 4
        self.stage_box.current(s)
        self.pick_stage()

    def browse(self):
        from tkinter import filedialog
        path = filedialog.askopenfilename(
            title='Open a Gates of Zendocon cart',
            initialdir=os.path.dirname(self.rom_var.get() or goz_rom.DEFAULT_ROM),
            filetypes=[('Lynx cart', '*.lnx'), ('All files', '*.*')])
        if path:
            self.load_rom(path)

    def pick_stage(self):
        s = self.stage_box.current()
        self.level = Level(self.rom, s, self.types)
        h = self.level.header
        self.head_var.set('%d ticks, palette %d, $98=$%02X, $99=$%02X, types %s' % (
            self.level.end, h['palette'], h['y98'], h['roll99'],
            ' '.join('$%02X' % t for t in h['types'])))
        self.of_var.set('of %d (script end)' % self.level.end)
        self.set_tick(1)

    # --- the tick ------------------------------------------------------------

    def last_tick(self):
        return self.level.end + VIEW_W if self.level else 1

    def set_tick(self, tick):
        self.tick = max(1, min(self.last_tick(), tick))
        self.tick_var.set(str(self.tick))
        span = self.last_tick() - 1 + SCREEN_W
        first = (self.tick - 1) / span
        self.bar.set(first, first + SCREEN_W / span)
        self.draw()

    def scroll(self, how, n, unit=None):
        if how == 'moveto':
            span = self.last_tick() - 1 + SCREEN_W
            self.set_tick(1 + round(float(n) * span))
        else:
            self.set_tick(self.tick + int(n) * (PAGE if unit == 'pages' else 1))

    def typed_tick(self):
        try:
            self.set_tick(int(self.tick_var.get(), 0))
        except ValueError:
            self.tick_var.set(str(self.tick))

    def key_step(self, event, d, to=None):
        if isinstance(event.widget, (self.tk.Entry, self.ttk.Entry)) and event.keysym in ('Left', 'Right', 'Home', 'End'):
            return None
        self.set_tick(to if to is not None else self.tick + d)
        return 'break'

    # --- drawing -------------------------------------------------------------

    def rulers(self):
        c = self.canvas
        col = COLOURS
        w, h = RULER_L + VIEW_W * S, RULER_T + VIEW_H * S
        c.create_rectangle(0, 0, w, RULER_T, fill=col['ruler'], width=0, tags='ruler')
        c.create_rectangle(0, 0, RULER_L, h, fill=col['ruler'], width=0, tags='ruler')
        for x in range(0, VIEW_W + 1, 5):
            px = RULER_L + x * S
            n = 8 if x % 10 == 0 else 4
            c.create_line(px, RULER_T - n, px, RULER_T, fill=col['mark'], tags='ruler')
            if x % 20 == 0:
                c.create_text(px + 2, 2, text=str(x), anchor='nw', fill=col['text'],
                              font=('Consolas', 8), tags='ruler')
        for wy in range(-(-VIEW_TOP // 5) * 5, VIEW_TOP + VIEW_H, 5):
            py = RULER_T + (wy - VIEW_TOP) * S
            n = 8 if wy % 10 == 0 else 4
            c.create_line(RULER_L - n, py, RULER_L, py, fill=col['mark'], tags='ruler')
            if wy % 20 == 0:
                c.create_text(RULER_L - 10, py, text=str(wy), anchor='e', fill=col['text'],
                              font=('Consolas', 8), tags='ruler')

    def picture(self, it, pal_n):
        """(PhotoImage, x, y offset) for an item, cached; None if blank."""
        drawn = tuple((o, v) for o, v in it['pokes'] if (o & 0x7F) in goz_gfx.DRAWN)
        key = (it['type'], drawn, it['flip'], pal_n, it['future'])
        if key not in self.photos:
            px = self.types.pens(it['type'], it['pokes'], it['flip'])
            if not px:
                self.photos[key] = None
            else:
                pal = goz_gfx.palette_rgb(self.rom, pal_n)
                if it['future']:
                    pal = [tuple(v // 3 for v in c) for c in pal]
                data, _ = goz_gfx.png(px, pal, S)
                photo = self.tk.PhotoImage(data=base64.b64encode(data).decode('ascii'))
                self.photos[key] = (photo, min(x for x, _ in px), min(y for _, y in px))
        return self.photos[key]

    def draw(self):
        c = self.canvas
        col = COLOURS
        c.delete('scene')
        self.hits = {}
        if not self.level:
            return
        pal_n = self.level.palette_at(self.tick)
        r, g, b = goz_gfx.palette_rgb(self.rom, pal_n)[0]
        x1, y1 = RULER_L + VIEW_W * S, RULER_T + VIEW_H * S
        c.create_rectangle(RULER_L, RULER_T, x1, y1, fill='#%02x%02x%02x' % (r, g, b),
                           width=0, tags='scene')
        for it in self.level.items(self.tick):
            pic = self.picture(it, pal_n)
            if pic is None:
                if it['kind'] != 'spawner':
                    continue
                photo, ox, oy = None, 0, 0
            else:
                photo, ox, oy = pic
            px = RULER_L + (it['x'] + ox) * S
            py = RULER_T + (it['y'] + oy) * S
            if photo is not None:
                i = c.create_image(px, py, image=photo, anchor='nw', tags='scene')
                self.hits[i] = it
            if it['kind'] == 'spawner':
                pw = photo.width() if photo else 3 * S
                ph = photo.height() if photo else 3 * S
                i = c.create_rectangle(px - 2, py - 2, px + pw + 1, py + ph + 1,
                                       outline=col['spawner'], tags='scene')
                self.hits[i] = it
            if 'portal' in it:
                self.label(px, py - 3, self.level.portal_label(it['portal']), col['portal'],
                           'sw')
        for k, (x, text, kind) in enumerate(sorted(self.level.marks(self.tick))):
            mx = RULER_L + x * S
            c.create_line(mx, RULER_T, mx, y1, fill=col[kind], width=2, dash=(8, 4),
                          tags='scene')
            right = x > VIEW_W // 2
            self.label(mx - 4 if right else mx + 4, y1 - 4 - 16 * k, text, col[kind],
                       'se' if right else 'sw')
        sx = RULER_L + SCREEN_W * S
        c.create_line(sx, RULER_T, sx, y1, fill=col['frame'], width=2, tags='scene')
        lx = RULER_L + goz_stage.SPAWN_X * S
        c.create_line(lx, RULER_T, lx, y1, fill=col['spawn'], dash=(4, 4), tags='scene')
        c.tag_raise('ruler')
        c.create_text(lx, RULER_T - 9, text='launch: tick %d' % self.tick, anchor='s',
                      fill=col['spawner'], font=('Consolas', 9), tags='scene')
        c.create_text(sx, RULER_T - 9, text='screen edge', anchor='s',
                      fill=col['frame'], font=('Consolas', 9), tags='scene')

    def label(self, x, y, text, colour, anchor):
        """Text on a dark plate, so it reads over any sprite."""
        c = self.canvas
        t = c.create_text(x, y, text=text, anchor=anchor, fill=colour,
                          font=('Consolas', 9), tags='scene')
        x0, y0, x1, y1 = c.bbox(t)
        plate = c.create_rectangle(x0 - 2, y0, x1 + 2, y1, fill=COLOURS['bg'], width=0,
                                   tags='scene')
        c.tag_lower(plate, t)

    # --- the pointer ---------------------------------------------------------

    def wheel(self, event):
        """10 ticks a notch; Shift 40, Ctrl 1. Down moves on."""
        step = 1 if event.state & 0x4 else 40 if event.state & 0x1 else 10
        notches = -event.delta // 120 if event.delta else 0
        if notches:
            self.set_tick(self.tick + notches * step)

    def hover(self, event):
        x = (event.x - RULER_L) // S
        y = (event.y - RULER_T) // S
        if not (0 <= x < VIEW_W and 0 <= y < VIEW_H) or not self.level:
            self.hover_var.set('')
            return
        wy = VIEW_TOP + y
        self.hover_var.set('x %d  y %d ($%03X)  a spawn here launched at tick %d' % (
            x, wy, wy, self.tick + x - goz_stage.SPAWN_X + 1))

    def click(self, event):
        found = [i for i in self.canvas.find_overlapping(event.x - 1, event.y - 1,
                                                         event.x + 1, event.y + 1)
                 if i in self.hits]
        if not found:
            self.info_var.set('')
            return
        self.canvas.delete('pick')
        i = found[-1]
        x0, y0, x1, y1 = self.canvas.bbox(i)
        self.canvas.create_rectangle(x0, y0, x1, y1, outline=COLOURS['pick'],
                                     tags=('scene', 'pick'))
        self.info_var.set(describe_item(self.level, self.hits[i]))

    def run(self):
        self.root.mainloop()


def cmd_gui(a):
    import tkinter
    Viewer(tkinter, a.rom, getattr(a, 'stage', None)).run()
    return 0


def main():
    ap = argparse.ArgumentParser(description='GOZ level view.')
    ap.add_argument('--rom', default=goz_rom.DEFAULT_ROM)
    sub = ap.add_subparsers(dest='cmd')
    p = sub.add_parser('gui')
    p.add_argument('stage', nargs='?')
    p = sub.add_parser('png')
    p.add_argument('stage')
    p.add_argument('tick', type=int)
    p.add_argument('out')
    p.add_argument('--scale', type=int, default=goz_gfx.SCALE)
    a = ap.parse_args()
    if a.cmd in (None, 'gui'):
        return cmd_gui(a)
    return cmd_png(goz_rom.Rom(a.rom), a) or 0


if __name__ == '__main__':
    sys.exit(main())
