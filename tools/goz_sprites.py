#!/usr/bin/env python3
"""OURS. The type catalogue with pictures: each entity type's sprite as a
spawn would first draw it, on every stage, as one HTML page.

    py -3.10 tools/goz_sprites.py                write docs/sprites.html
    py -3.10 tools/goz_sprites.py --type 41      one type's cards, to stdout
    py -3.10 tools/goz_sprites.py --out FILE     somewhere else
    py -3.10 tools/goz_sprites.py --dumps DIR    other stage dumps

Input: the tick-1 stage dumps of tools/goz_start.py --dump-all
(captures/_stages/NAME.bin), the cart (tools/goz_rom.py), and goz.c,
for the port function each type runs (tools/goz_types.py). The slot
and the picture are tools/goz_gfx.py's.

A TYPE IS ONE CART FILE (goz_gfx.py). Every type $10-$97 a stage dump
holds matches its file byte for byte after $1A58's relocation, so a
type's template and images are the same on every stage; only the
palette differs.
A stage's load ($07C3) does not load every type it uses: a spawn of an
absent type loads it then ($345D -> $1A45; BRAN t$5F, STAB t$21/$35,
TENT t$1E), and the dock and menu types are never in a stage. Types
$10-$97 that no stage dump holds are drawn from their cart file with a
grey ramp for a palette.

COLOURS are the stage palette's fade TARGET at $0300 (green) / $0310
(blue hi, red lo nibble): the tick-1 working bank $0320 is still
black, mid fade-in.

WHAT A PICTURE IS NOT. The image at spawn only: an AI that picks its
frame on its first tick shows its template frame, or none. A type
whose slot is SKIP (CTL1 bit 2), whose SPRIMAGE is 0 or the blank stub
$14D8, or whose image decodes to nothing gets a "no image" card. One
slot only: objects built from several slots (segments, mirrored
halves, columns) show one part. Pens the game animates show their
spawn value.

Cards: one per type; inside it one picture per distinct image, with
the stages it is on.
"""
import argparse
import base64
import glob
import hashlib
import html
import os
import sys

import goz_rom
import goz_types
from goz_gfx import BLANK_STUB, GREY, SCALE, draw, load_type, palette, png, spawn_slot

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CART_TYPES = range(0x10, 0x98)


def collect(dump_dir):
    """{type: {key: entry}}; key is the picture's hash, or a no-image reason."""
    out = {}
    base = None
    for path in sorted(glob.glob(os.path.join(dump_dir, '*.bin'))):
        name = os.path.splitext(os.path.basename(path))[0].upper()
        b = open(path, 'rb').read()
        base = base or b
        add(out, b, palette(b), name, range(goz_types.TYPE_END))
    rom = goz_rom.Rom()
    for t in CART_TYPES:
        if t not in out:
            add(out, load_type(base, rom, t), GREY, 'cart only', [t])
    return out


def add(out, b, pal, name, types):
    """Draw each of types as spawned in dump b; file it under out."""
    for t in types:
        obj, rec = spawn_slot(b, t)
        if obj is None:
            continue
        img = obj[5] | obj[6] << 8
        px = draw(b, obj)
        if px is None:
            why = ('SKIP' if obj[1] & 4 else 'no SPRIMAGE' if img == 0 else
                   'blank $14D8' if img == BLANK_STUB else 'decodes empty')
            key, data, size = 'none:' + why, None, None
        else:
            data, size = png(px, pal)
            key = hashlib.sha1(data).hexdigest()[:10]
        e = out.setdefault(t, {}).setdefault(key, {
            'png': data, 'size': size, 'stages': [], 'img': set(), 'ctl': set()})
        e['stages'].append(name)
        e['img'].add(img)
        e['ctl'].add((obj[0], obj[1]))


CSS = """
:root { --bg: #f4f4f2; --card: #ffffff; --ink: #1d1d1b; --mute: #6b6b66;
  --line: #ddddd8; --chk1: #e9e9e6; --chk2: #d6d6d2; }
@media (prefers-color-scheme: dark) { :root { --bg: #161615; --card: #20201f;
  --ink: #ececea; --mute: #9a9a95; --line: #343432; --chk1: #2a2a29; --chk2: #353533; } }
* { box-sizing: border-box; }
body { margin: 0; padding: 16px; background: var(--bg); color: var(--ink);
  font: 14px/1.4 system-ui, sans-serif; }
h1 { font-size: 20px; margin: 0 0 4px; }
p.lead { color: var(--mute); margin: 0 0 16px; max-width: 70ch; }
.filter { margin: 0 0 16px; }
.filter input { font: inherit; padding: 6px 8px; width: min(320px, 100%);
  border: 1px solid var(--line); border-radius: 6px; background: var(--card); color: var(--ink); }
.grid { display: grid; gap: 12px; grid-template-columns: repeat(auto-fill, minmax(260px, 1fr)); }
.card { background: var(--card); border: 1px solid var(--line); border-radius: 8px; padding: 10px; }
.card h2 { font: 600 18px/1.2 ui-monospace, monospace; margin: 0; }
.card .fn { font: 12px ui-monospace, monospace; color: var(--mute); word-break: break-all; }
.pics { display: flex; flex-wrap: wrap; gap: 10px; margin-top: 8px; }
figure { margin: 0; }
.chk { display: inline-block; padding: 4px; border-radius: 4px;
  background: repeating-conic-gradient(var(--chk1) 0 25%, var(--chk2) 0 50%) 0 0 / 12px 12px; }
.chk img { display: block; image-rendering: pixelated; max-width: 100%; }
figcaption { font: 11px/1.3 ui-monospace, monospace; color: var(--mute); max-width: 240px; margin-top: 3px; }
.none { font: 12px ui-monospace, monospace; color: var(--mute); border: 1px dashed var(--line);
  border-radius: 4px; padding: 10px 8px; }
"""

JS = """
const box = document.getElementById('q');
box.addEventListener('input', () => {
  const q = box.value.trim().toLowerCase();
  for (const c of document.querySelectorAll('.card'))
    c.hidden = q !== '' && !c.dataset.k.includes(q);
});
"""


def card(t, entries, fns):
    pics = []
    keys = sorted(entries, key=lambda k: (k.startswith('none:'), -len(entries[k]['stages'])))
    for k in keys:
        e = entries[k]
        imgs = ' '.join('$%04X' % a for a in sorted(e['img']))
        stages = ' '.join(e['stages'])
        if e['png'] is None:
            pics.append('<figure><div class="none">%s</div><figcaption>%s<br>%s</figcaption></figure>' % (
                html.escape(k[5:]), imgs, stages))
            continue
        w, h = e['size']
        pics.append('<figure><div class="chk"><img alt="t$%02X" width="%d" height="%d" '
                    'src="data:image/png;base64,%s"></div><figcaption>%dx%d %s<br>%s</figcaption></figure>' % (
                        t, w * SCALE, h * SCALE, base64.b64encode(e['png']).decode('ascii'),
                        w, h, imgs, stages))
    allstages = ' '.join(sorted({s for e in entries.values() for s in e['stages']}))
    key = ('t$%02x %s %s' % (t, ' '.join(fns), allstages)).lower()
    return ('<section class="card" data-k="%s"><h2>t$%02X</h2><div class="fn">%s</div>'
            '<div class="pics">%s</div></section>' % (
                html.escape(key), t, html.escape(', '.join(fns) or 'no port function'), ''.join(pics)))


def port_functions(dump_dir):
    """{type: [port functions]}: FUN_165f's case for each type."""
    _, _, handlers = goz_types.build(dump_dir)
    return {t: sorted(fns) for t, fns in handlers.items()}


def page(found, fns, nstages):
    pics = sum(1 for es in found.values() for k in es if not k.startswith('none:'))
    cards = ''.join(card(t, found[t], fns.get(t, [])) for t in sorted(found))
    return ('<!doctype html><html lang="en"><head><meta charset="utf-8">'
            '<meta name="viewport" content="width=device-width, initial-scale=1">'
            '<title>GOZ Type Sprites</title><style>%s</style></head><body>'
            '<h1>Gates of Zendocon - entity types</h1>'
            '<p class="lead">%d types over %d stages, %d distinct spawn images. Each picture is the '
            'slot a spawn builds from the type record, drawn in the stage palette; caption: size, '
            'SPRIMAGE, stages. Generated by tools/goz_sprites.py.</p>'
            '<div class="filter"><input id="q" placeholder="filter: t$41, tentacle, XTNT"></div>'
            '<div class="grid">%s</div><script>%s</script></body></html>\n') % (
                CSS, len(found), nstages, pics, cards, JS)


def main(argv):
    ap = argparse.ArgumentParser(description='GOZ type sprite catalogue.')
    ap.add_argument('--dumps', default=os.path.join(ROOT, 'captures', '_stages'))
    ap.add_argument('--out', default=os.path.join(ROOT, 'docs', 'sprites.html'))
    ap.add_argument('--type')
    a = ap.parse_args(argv)
    nstages = len(glob.glob(os.path.join(a.dumps, '*.bin')))
    if not nstages:
        print('goz_sprites: no dumps in %s (tools/goz_start.py --dump-all)' % a.dumps,
              file=sys.stderr)
        return 1
    found = collect(a.dumps)
    fns = port_functions(a.dumps)
    if a.type:
        t = int(a.type.lstrip('$t'), 16)
        for k, e in found.get(t, {}).items():
            print('t$%02X %-24s %-9s img %s ctl %s  %s' % (
                t, k, '%dx%d' % e['size'] if e['size'] else '-',
                ' '.join('$%04X' % x for x in sorted(e['img'])),
                ' '.join('%02X/%02X' % c for c in sorted(e['ctl'])), ' '.join(e['stages'])))
        return 0
    open(a.out, 'w', newline='\n', encoding='ascii').write(page(found, fns, nstages))
    pics = sum(1 for es in found.values() for k in es if not k.startswith('none:'))
    blank = sum(1 for es in found.values() if all(k.startswith('none:') for k in es))
    print('%s: %d types, %d pictures, %d types with no image at spawn' % (
        a.out, len(found), pics, blank))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
