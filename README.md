# Gates of Zendocon -- PC port

Decompile of **Gates of Zendocon** (Atari Lynx) and conversion to C, adapted to run on Windows with SDL2.

This is a work-in-progress reverse-engineering / port project: the goal is a playable native PC build that preserves gameplay and feel, not a ROM wrapper.

## Tools

- [Ghidra](https://ghidra-sre.org/) (decompilation / analysis)
- [GearLynx](https://github.com/drhelius/GearLynx) (original emulator by Ignacio Sanchez)
- [pinchyCZN/gearlynx](https://github.com/pinchyCZN/gearlynx) (modified fork used for GOZ reverse engineering / probes)
- AI-assisted cleanup and port scaffolding

## Status / TODO

Still has a somewhat "emulatorish" feel: a full 64KB guest RAM image is kept and mirrored with C variables.

**Gameplay polish still needed:**

- Enemy / wall interactions (wall bounce not quite accurate)
- Gravitation toward the sucker enemy (not implemented)
- Portal entrance transition fade (not quite accurate)
- Lynx pause screen (not implemented)
- Boot copyright / title screen (not implemented)
- Refactor `FUN_165f`: type-based AI dispatch with collision/overlay exceptions (drop most hardcoded AI PCs)

**Host features:**

- Rewind (like GearLynx) -- not implemented yet
- Save states can sometimes reload into a wonky state and softlock

**Framerate:**

Retail feel is approximately:

| Mode        | ~FPS |
|-------------|------|
| Menu        | 20   |
| In-game easy| 12   |
| In-game hard| 20   |

Matching this automatically everywhere is still in progress.

**Future idea:** run game physics at 60 FPS with subpixel movement on a higher-resolution screen.

## How to build

- **Compiler:** MSVC 2017
- **Platform:** Win32 only (for now)
- Place SDL2 headers and libs under `goz_pc/SDL`
- Open / build the Visual Studio project under `goz_pc/`

## How to run

Requirements:

- Visual C++ runtime (matching the build)
- `SDL2.dll` (on `PATH` or next to the exe)
- Lynx ROM (not included -- provide your own legal dump)

ROM path is read from `goz_pc.ini` next to the exe (`[GOZ]` / `rom`). Example:

```ini
[GOZ]
rom=C:\games\gates.lnx
```

If that key is missing, empty, or the file fails to load, the program looks for `gates.lnx` in the current working directory.

### Controls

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
| G | Toggle godmode |
| Left Shift (hold) | Force godmode off while held |
| H | Toggle damage staging |
| O | Cycle sprite overlay (none / ID / ID+rect) |
| U / I | Volume down / up |
| M | Mute |
| Numpad + / - (or = / -) | Dock stage select |
| 1-4 | Load save slot `goz_saveN.bin` |
| Ctrl+1-4 | Save to slot |
| R | Reload dump (or cold boot if none) |
| Ctrl+R | Always cold boot to menu |

## License

This project is licensed under the **GNU General Public License v3.0**.
See [LICENSE](LICENSE) for the full text.

Third-party code (e.g. emulator sources, SDL) retains its own licenses.
The original game ROM is copyright its owners and is **not** redistributed here.

## Disclaimer

Gates of Zendocon is a commercial Atari Lynx title. This repository is for preservation, study, and personal use with a ROM you legally own.
