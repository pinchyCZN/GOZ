# Gates of Zendocon -- PC port

A native Windows port of **Gates of Zendocon** (Atari Lynx, 1989), built
by reverse engineering the cart's 65C02 code and transcribing it into C,
with SDL2 for the window, input and sound.

The aim is the original game - its gameplay, timing, feel and content -
running as a PC program rather than inside an emulator. The port keeps
the guest's 64 KiB address space, so a RAM dump from the emulator loads
straight into it and the two can be compared tick by tick.

The analysis behind it is in `docs/`: the game's subsystems, its RAM
map and its data formats (`docs/README.txt` says how the notes are laid
out).

## Status

The port is mostly complete from a technical perspective: all 59 stages,
the dock, the enemies, scoring, sound and music run from the transcribed
game code, and the port is checked against Gearlynx recordings in
lockstep.

Still to do:

- The Lynx pause screen (not implemented)
- The boot copyright / title screen (not implemented)
- More code cleanup: the port still keeps the whole guest RAM image
  mirrored with C variables, and parts of the transcription read like
  the disassembly they came from
- Level editing: `tools/goz_level.py` is a level viewer today; an editor
  (script assembler and cart repacker) is the next step
- A web version

## Tools

- [Gearlynx](https://github.com/drhelius/Gearlynx) - the Lynx emulator by
  Ignacio Sanchez
- [pinchyCZN/gearlynx](https://github.com/pinchyCZN/gearlynx) - the fork
  used for this project: probes, an agent pipe and recording
- AI-assisted reverse engineering, documentation and port work

The Python tools in `tools/` (Python 3.10, standard library only):

| Tool | What it does |
|------|--------------|
| `build.py` | Build, run and stop the emulator and the port |
| `gearctl.py` | Drive the emulator's or the port's agent pipe (`tools/README-agent.txt`) |
| `goz_sync.py` | Record a session in Gearlynx, replay it into both programs and report where they part |
| `goz_golden.py` | Golden recordings: guest RAM after every tick, for checking the port without the emulator |
| `goz_pattern.py` | Make a test run from a start state and a synthesized input pattern |
| `goz_start.py` | Start any stage in Gearlynx directly, with the ship in a chosen state |
| `goz_cheats.py` | Test cheats for both programs (nodamage, godmode, ...) |
| `goz_rom.py` | Read the cart: its directory, stages, types and palettes |
| `goz_stage.py` | A stage's header and script as a listing and a tick-by-tick timeline |
| `goz_level.py` | Level viewer: a stage laid out as the game shows it at any tick |
| `goz_path.py` | Decode the path programs that move actors |
| `goz_gfx.py` | Draw the cart's sprites as the game does (shared renderer) |
| `goz_sprites.py` | The sprite catalogue of every type on every stage, as one HTML page |
| `goz_types.py` / `goz_type.py` | The entity type catalogue and its AI code |
| `goz_disasm.py` | 65C02 disassembler over guest RAM dumps |
| `goz_dump.py` / `goz_pool.py` / `goz_cart.py` | Dump helpers: the object pool, cart bytes |
| `goz_vram.py` | Render or diff the programs' screen captures |
| `goz_fnmap.py` | The port's function map: guest address, callers, callees, docs |
| `callers.py` / `calls.py` / `hwatch.py` / `portsym.py` | Tracing: who calls a guest routine, call counts, who wrote a variable, the port's symbols |
| `goz_maptest.py` | Offline check of the port's state map |
| `asciify.py` `checkrefs.py` `commentbudget.py` `commentcheck.py` `journalcheck.py` `tabify.py` `goz_scope.py` | Checks for the project's writing and code rules (`CLAUDE.md`) |

## How to build

- **Compiler:** Visual Studio 2017 (MSVC v141)
- **Platform:** Win32 (x86)
- Put the SDL2 headers and libraries under `goz_pc/SDL`
- Open and build `goz_pc/goz_pc.sln`, or from the repo root:

```
py -3.10 tools/build.py build port
```

## How to run

You need:

- the Visual C++ runtime matching the build
- `SDL2.dll` (on `PATH` or next to the exe)
- a Lynx ROM of the game (not included - provide your own legal dump)

The ROM path is read from `goz_pc.ini` next to the exe:

```ini
[GOZ]
rom=C:\games\gates.lnx
```

If that key is missing, empty, or the file fails to load, the program
looks for `gates.lnx` in the current directory.

The port cold-boots to the menu. A 64 KiB RAM dump given as the first
argument starts there instead (R reloads it).

## Controls

Press **F1** in the game for this list.

**Game (Lynx pad):**

| Key | Action |
|-----|--------|
| Arrow keys | D-pad (move) |
| Z | A (fire / menu confirm) |
| X | B (shield / menu alternate) |
| A | Option 1 (password from menu) |
| S | Option 2 |

**Host:**

| Key | Action |
|-----|--------|
| F1 | Hotkey help (the game waits until it is closed) |
| Space | Pause / resume (host freeze) |
| Esc | Quit |
| F | Toggle fullscreen |
| F2 | Toggle the whole playfield (two screens tall) / the screen |
| [ / ] | Slow down / speed up logic |
| G | Toggle godmode (starts off) |
| Left Shift (hold) | Force godmode off while held |
| H | Toggle damage staging |
| O | Cycle sprite overlay (none / ID / ID+rect) |
| U / I | Volume down / up |
| M | Mute |
| Numpad + / - (or = / -) | Stage select: the dock's next stage, or a stage's password on the password screen |
| 5 / 6 / 7 / 8 | Twin eye / sonic beam / vertical laser / hunter on or off for the next stage (password screen, menu or dock) |
| 1-4 | Load save slot `goz_saveN.bin` |
| Ctrl+1-4 | Save to slot |
| R | Reload dump (or cold boot if none) |
| Ctrl+R | Always cold boot to menu |

## License

This project is licensed under the **GNU General Public License v3.0**.
See [LICENSE](LICENSE) for the full text.

Third-party code (e.g. emulator sources, SDL) retains its own licenses.

## Disclaimer

Gates of Zendocon is a commercial Atari Lynx title, copyright its owners.
This project is not affiliated with or endorsed by them. The game ROM is
not included or redistributed here. This repository is for
preservation, study, and personal use with a ROM you legally own.
