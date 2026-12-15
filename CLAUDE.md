# GOZ - Gates of Zendecon: Atari Lynx reverse engineering and PC port

**`README.md` is what this project is. This file is the rules for
working in it.** It is the one document exempt from rule 9's journal
ban - a rule needs its rationale.

The rules are adopted from `n:/DEV/PCDEMOS/spin` (which took them from
rupture and relic). The rule numbers are cited by the tools, so do not
renumber them.

## Project context

Reverse engineering **Gates of Zendecon** (Atari Lynx, 65C02) well
enough to build a **modern PC port** that preserves gameplay, feel and
content - not a ROM wrapper. Evidence comes from the guest code (the
`tools/` disassemblers over RAM dumps), Gearlynx's traces and golden
recordings, the cart's assets and the emulator's behaviour.

**Two git repositories, one working tree:**

```
N:/DEV/GOZ/                 this repo: the port, tools, notes
  goz_pc/                   the PC port (C, SDL2, MSVC x86)
    goz.c                   the transcription - guest code as C
    goz_pc.c video.c        the host: window, input, pacing, audio out
    audio.c config.c
  tools/                    Python tools; tools/README-*.txt
  decomp/GOZ.gpr            the old Ghidra project - retired, not used
  docs/                     the analysis: data.txt, functions/*.txt,
                            overview.txt; docs/README.txt says how
  game_notes.txt            passwords, cheats, Gear breakpoints, keys
  port_plan.txt             strategy and phases only
Gearlynx_src/               the emulator fork - ITS OWN git repo,
                            gitignored here; mostly upstream code
gearlynx/                   a prebuilt upstream Gearlynx; not ours
```

**The port's memory model is the guest's.** `goz.c` keeps the whole
guest address space in `g_ram[0x10000]`, and `DAT_xxxx` is
`g_ram[0xxxxx]`. A 64 KiB dump from the emulator loads straight into
the port (`goz_load_dump`), so the same address means the same thing in
both programs. Everything in rule 11 builds on that.

## Hard rules

### 1. Git is read-only

Enforced in `.claude/settings.json`, in BOTH repositories. Read
commands (`status`, `log`, `diff`, `show`, `blame`, `ls-files`,
`grep`, ...) are allowed. Everything that mutates a repo, an index, a
working tree or a remote is denied. `git -C` is denied outright -
`cd` into `Gearlynx_src/` instead, so the same rules match.

**Commits, branches and pushes are the user's job, never the agent's.**
When a change is ready to commit, say so and stop.

> This is a guardrail against accident, not a security sandbox. Do not
> route around it - no `sh -c`, no aliases, no helper script that
> shells out to git. If a git write is genuinely needed, ask for it.

A working-tree change is the only copy of itself until the user
commits it. To undo something, make targeted edits - never reach for a
git command to do it.

### 2. MSVC project files: source entries only

`*.sln`, `*.vcxproj`, `*.vcxproj.filters`, `*.vcxproj.user`,
`*.props` and `*.targets` are read-only, with ONE exception: **adding
or removing a source file's `ClCompile`/`ClInclude` entry** (and its
`.filters` line) when a change creates or deletes that file. Every
other setting - defines, include paths, libraries, toolsets, output
directories - is the user's to change. Ask. The agent changes one only
when the user's own message tells it to and names the setting, and
then changes that setting and nothing else.

Prefer changing source, or documenting a build note, over touching a
project.

Settings the tools depend on - do not revert them:

| Setting | Where | Needed by |
|---|---|---|
| `/DYNAMICBASE:NO` (ASLR off) | `goz_pc`, every config | map addresses are the live addresses |
| `/MAP` | `goz_pc`, Debug | symbol names for the port's host memory |
| `/Gh` on `goz.c` only | `goz_pc`, Debug Win32 | `_penter` call counts (`agent_calls.c`) |

### 3. The guest code is the source of truth, and its identity is kept

**Ghidra is retired: do not use it, start it or ask for it.** The
guest code is read with the Python tools in `tools/`, which work on
the same RAM the game runs in: `goz_disasm.py` and `goz_type.py` over a
64 KiB dump (a stage dump in `captures/_stages/`, a golden record from
`goz_golden.py dump`, or a DUMPRAM), `goz_cart.py` for the cart. A
stage overlay is only in a dump of that stage. `decomp/GOZ.gpr` and the
Ghidra names in the code and docs stay as history; nothing reads them.

The project uses no MCP server; `.claude/settings.json` denies the old
`mcp__ghidra` tools. The emulator and the port are driven by Python CLI
tools in `tools/`, never by MCP: their state lives in the running
program, and an MCP server would need a session restart for every
change to it.

**A rename never drops the guest identity.** When `FUN_xxxx`,
`LAB_xxxx` or `DAT_xxxx` gets a readable name, keep at least one of
these at the definition, permanently (prefer both):

```c
/*
 * load_stage - reset world state and spawn/load the current stage.
 * Guest: FUN_07c3 ($07c3).
 */
// FUN_07c3
void load_stage(void)
```

Guest RAM, dumps, Gear traces and the cart are addressed by `$xxxx`;
a friendly name alone loses the link. `FUN_xxxx` in a comment is a
REFERENCE, not a stale name - do not "fix" it to some other name. A renamed `DAT_xxxx` keeps its `$xxxx` in a field or block
comment. Local labels keep the guest address when they are a known
entry (`// LAB_0501`). Call sites may use the new name alone.

After a rename, fix the name where docs/ uses it (`grep -r FUN_xxxx
docs/`); the guest label stays beside it.

### 4. Where findings go

`docs/README.txt` 4 is the full table; the short form:

- **`goz_pc/goz.c`** and the files it `#include`s (`goz_base.c`,
  `goz_sound.c`, `goz_cart.c`, `goz_actors.c`, `goz_enemies.c`) -
  one routine's contract: rename it, keep the guest identity (rule 3),
  give it a short header comment, update `Actor` field names. Keep
  functions in **callee-first order**: a function comes after every
  function it calls, so it needs no prototype; where neither calls the
  other, guest address order. The one call cycle, the game and screen
  loops, keeps three prototypes at the top of `goz.c`.
  `tools/goz_fnmap.py --order GROUP` gives the order; a group's file is
  included where `--order` says, before the first function that calls
  into it.
- **`docs/functions/<subsystem>.txt`** - how routines fit together:
  a subsystem's flow, the state it shares, what selects each variant.
- **`docs/data.txt`** - what a RAM location, table or register holds.
- **`docs/overview.txt`** - the game in one page and the document map.
- **`game_notes.txt`**: passwords, godmode patches, Gear breakpoints,
  keyboard defaults.
- **`port_plan.txt`**: strategy and phases only. Edit it only when a
  phase goal is wrong.

Every claim in docs/ carries an evidence tag - `[verified]`,
`[inferred]`, `[observed]`, `[guess]`, `[open]` or `[unsourced]`
(docs/README.txt 2).

**There is no findings log.** An append-only log is the journal rule 9
bans: it holds the old fact and its correction side by side, and the
reader cannot tell which is current. A finding goes into the body of
the file that owns it; an unanswered question is an `[open]` line in
its document's Open questions. `journalcheck.py` reports a FINDINGS
LOG heading wherever one appears.

Do not keep semantic game design only in chat - write it down.

### 5. `goz_debug.h` and `goz_agent_hook.h` are frozen

`Gearlynx_src/src/goz_debug.h` and `Gearlynx_src/src/goz_agent_hook.h`
are included by the 6502 core; changing either recompiles most of the
emulator. Do not create, edit, reformat or "refresh" them unless the
user asks for a new hook API. Keep the `goz_debug_hook(M6502*,
Memory*, u16)` signature. Probes go in `goz_debug.cpp`; agent work goes
in `platforms/shared/desktop/goz_agent/`.

### 6. Separate fact from inference, and the original from the port

Prefer evidence from disassembly, traces, assets and the emulator over
guessing, and say which a claim rests on. When proposing PC-side
design, keep **original behaviour** and **port adaptation** apart - in
the code (rule 10's markers) and in the notes.

A run of either program is `[observed]` evidence: it says what
happened, not what the code does. A prediction that needs a run to
confirm stays a prediction until the run happens.

### 7. Plain ASCII in everything we write

Every byte in a document, script, source file or comment we author
must be `<= 0x7F`. No em dashes, curly quotes, arrows, box-drawing or
ellipsis glyphs. Write `-` or `--`, `->`, `...`, `x`, and `+`/`-`/`|`
for diagrams. Identifiers, paths and guest addresses are ASCII
(`$4159`, `FUN_41fe`).

```
py -3.10 tools/asciify.py --check        every file of ours
py -3.10 tools/asciify.py --check P      just P
py -3.10 tools/asciify.py --fix P        transliterate in place
```

**docs/ is RFC-formatted, like spin's** (docs/README.txt 1): banner,
numbered sections, body indented 3 and wrapped at 72, `+---+` tables.
asciify.py always checks every `docs/**/*.txt` for width, table
alignment and doubled rules; `docs/types.txt` (generated) and
`docs/notes.txt` (scratch) are exempt. Other files get the width
check only with `--width`, and rewrapping only with `--wrap`.

When you touch a region that already holds non-ASCII, fix that region.
Do not run `--fix` over `goz_debug.h` (rule 5) - leave it for when the
user next changes that header. The cart's own strings are data, not
our writing, and are quoted as they are.

### 8. Tabs for C indentation

**Every C file of ours indents with TABS**: all of `goz_pc/`, and any
file we create fresh in `Gearlynx_src/` (new ones go under
`Gearlynx_src/platforms/shared/desktop/goz_agent/`). A continuation
line is one more tab than its statement - the style `goz_pc/` already
uses. Up to three spaces after the tabs are fine alignment.

**Upstream Gearlynx keeps upstream's four spaces**, and so do our
existing Gearlynx files written in its style (`goz_debug.*`,
`gui_debug_goz_level.*`). Match the file you are in there; an
indentation change in upstream code is a merge conflict for nothing.

Python in `tools/` is four spaces, as Python is.

```
py -3.10 tools/tabify.py --check         space-indented lines
py -3.10 tools/tabify.py --fix [FILE]    convert, losslessly
```

`goz_scope.py` is the one list of which files are which; every check
reads it.

### 9. Record facts, not the journey - and record each one once

Notes and comments say **what the game or the port does, and why**.
They do not narrate the search. Do not write "we first thought X, then
found Y" - write Y. No "this took three sessions", no restating what a
previous section established.

The one exception is a marked trap: if an approach looks obviously
right and is wrong, say so in a sentence, as a fact about the problem.

**Correct in place; never append.** When a fact changes, edit the
sentence that is now wrong. **An answered open question is deleted,
not annotated** - move its fact into the body and remove the bullet.

**One fact, one home** - rule 4 says where; everything else points at
that home and does not restate it.

THE TEST A SENTENCE MUST PASS: does it describe the GAME, or the
history of our work on it? A reader who has never seen a previous
session should not be able to tell there were any.

| Banned | Write instead |
|---|---|
| "this was called `poll_input` for several sessions" | "`poll_input` reads `$FCB0` once a frame" |
| "ANSWERED: `$1FE9` is the pipe hazard" | delete the bullet; state it in the body |
| "the first trace missed them" | "the actor table holds 24 slots" |
| "that cost four wrong names" | nothing - delete it |

#### 9.1. The check

```
py -3.10 tools/journalcheck.py          every hit, with its category
py -3.10 tools/journalcheck.py --count  just the totals
```

Its patterns were measured against relic's and rupture's whole
`docs/`; ones that fired on legitimate prose were dropped, because a
check with known false positives stops being read.

#### 9.2. The journey has a home, so it stops leaking

**`notes/` is the only place the search may be written down.** It is
gitignored, no check reads it, and it may be deleted at any time.
Without a home the journey leaks into whichever file is being written.

**A fact in `notes/` is a fact lost** - nobody greps it. The game goes
to `goz.c` and the notes of rule 4; the history of our work goes here.

#### 9.3. Comments must sit against what they describe

```
py -3.10 tools/commentcheck.py             every finding
py -3.10 tools/commentcheck.py --selftest  prove each rule fires
```

| Finding | What it means |
|---|---|
| **orphaned** | a block comment with nothing under it - something got inserted between it and what it described |
| **stacked** | two block comments in a row - a second explanation bolted beside the first, not replacing it |
| **no-provenance** | a port function that names no guest origin and is not `OURS` (rule 10) |

**An orphaned comment is the characteristic AI failure** and it
accrues silently: each insertion is locally reasonable and the
wreckage only shows when someone reads the file top to bottom.

**Run `--selftest` after touching any check.** A linter that has never
been seen to fire is not a linter.

### 10. Comments: the notes are the default, the code is the exception

**The failure this rule exists to stop: a one-line fix carrying five
lines of comment.** That is a changelog written into the code.

Comment **whole functions**, not individual edits. A three-line fix
inside a function gets **zero** comments unless it is one of these:

| Keep | Why |
|---|---|
| **the guest identity** (`FUN_xxxx`, `Guest $xxxx`, `ORIGIN`) | addresses do not drift; names do |
| **`OURS`** | a routine with no counterpart in the cart |
| **a landmine** | looks right, is wrong - state the PROBLEM, never the story |
| **a deliberate divergence** | so nobody "fixes" it back to the guest |
| **`[open]` / not implemented** | what is missing and what it would take |
| **a magic constant's provenance** | the guest address it came from |
| **a non-obvious WHY** | something reading the code cannot give you |

Delete on sight: the dev journal, restatement of the code, inline
disassembly listings (the address IS the listing), and anything stale
- highest priority, because a stale comment misleads where a missing
one merely omits.

**EVERY PORT FUNCTION SAYS WHICH IT IS.** A transcription names its
guest origin - `FUN_xxxx`, `Guest $xxxx` or `ORIGIN` in the header, or
the address in its name (`FUN_0699`, `ai_box_7771`). A host or
port-only routine opens with `OURS`. Without that a reader cannot tell
whether a piece of arithmetic is the game's or an invention. Gearlynx
code is wholly ours and needs no marker. Missing markers are added
when a function is touched, not in a bulk pass.

The gate, because the criteria above are a judgement and judgement is
generous toward one's own fresh work (`tools/README-commentbudget.txt`):

```
py -3.10 tools/commentbudget.py            net comment <= net code
py -3.10 tools/commentbudget.py --reduce   a sweep: comment must DROP
py -3.10 tools/commentbudget.py --inline   no in-body comments in ours
py -3.10 tools/commentbudget.py --blocks   runs over 12 lines
```

Run the first before calling any change done. It reads `git diff` in
both repositories plus untracked files. Going over is the signal to
move the explanation to the notes, never to delete something true.

> **The surrounding file is not the standard.** `goz.c` is dense with
> comment; that is evidence of the problem, not licence.

### 11. Building and running: the agent may, and should

**The agent may compile and run both the emulator and the port**, and
should want to: a run is the only thing that settles what the game
does on screen.

```
py -3.10 tools/build.py status                 every exe, stale or not
py -3.10 tools/build.py build gear|port|all    Debug; --release, --rebuild
py -3.10 tools/build.py run gear|port [-- ARG] detached; pid tracked
py -3.10 tools/build.py stop gear|port         only what run started
```

- **Debug is the build to probe.** Gearlynx's Debug build defines
  `GOZ_DEBUG_HOOK`; the probes and the agent pipe are Debug-only.
- **`run` refuses an exe older than its sources.** Rebuild after every
  change; probing a stale build is the failure this stops. `--stale-ok`
  exists for comparing against an old build on purpose - say so.
- **`stop` kills only a pid that `run` started.** Never `Stop-Process`
  or `taskkill` a program by name: the user may have their own
  instance open.
- **The originals are stock.** Never write to `goz_pc/gates.lnx`, the
  `dump_*.bin` and `gates.state*` files, or anything under `gearlynx/`
  or `decomp/GOZ.rep/`. A tool that transforms one writes a new file
  in the scratch directory.
- **Say what you ran and how**, so the result can be reproduced.

**Probe the emulator through the agent pipe**, not by reading
screenshots of a free-running window: `tools/gearctl.py`, reference
`tools/README-agent.txt`. It steps whole frames deterministically,
watches and hooks without stopping, and writes RAM, screen and audio
in the forms the port is compared in. Prefer it over adding a probe
to `goz_debug.cpp` and rebuilding.

**The port's Debug build has the same pipe** (`gearctl.py --port`).
Compare the two in game TICKS, never frames: a port frame is one
logic tick, an emulator frame is a fifth of one (README-agent 3.1).
The GOZ verb prints the same report from both - `goz_pc/goz_report.c`
is compiled into each - so diff those before diffing raw RAM.
`tools/goz_sync.py` does that every tick over a recorded play session
and stops at the first difference (README-agent 7.1).

Named-pipe clients must run from **PowerShell**: the sandboxed Bash
cannot see `\\.\pipe\`.

### 12. Python is `py -3.10`

Run scripts through the launcher: `py -3.10`. Do not assume `python`
is on PATH. Nothing in `tools/` needs more than the standard library;
ask before assuming a pip install.

### 13. Scratch files go to the temp directory

One-off scripts, test dumps, captures and debug output go to the
session scratch directory or `%TEMP%`, never into the repo. Repo paths
are for persistent artifacts. A `tools/_tmp_*.py` is a scratch file in
the wrong place: anything run more than twice becomes a real tool with
a header comment saying what it does and how to run it; the rest goes
to scratch.

### 14. Names: CamelCase types, snake_case everything else

| Kind | Style | Example |
|---|---|---|
| struct / union / enum typedef | CamelCase | `Actor`, `StagePack`, `ActorRef` |
| fixed-size integer | `u8 s8 u16 s16 u32 s32` | `u16 x;` |
| function, field, local, parameter | snake_case | `load_stage`, `shield_energy` |
| global | `g_` + snake_case | `g_game`, `g_actor_pool` |
| file static | `s_` + snake_case | `s_attract_phase` |
| macro, constant, enum value | ALL_CAPS | `ACTOR_MAX`, `GOZ_POOL_BASE` |

- `u8`..`s32` are `<stdint.h>` typedefs identical to Gearlynx's
  `src/types.h`, so code compiled into both programs
  (`goz_report.c`) sees one set. They are defined once, in
  `goz_pc/goz_types.h`.
- **ALL_CAPS is for macros only.** Every `DAT_xxxx` is a macro, so an
  ALL_CAPS type would read as a guest variable. The one exception is
  a lower-case macro that stands in for a variable (`#define g_lives
  DAT_0082`) until a struct owns that storage.
- **An actor is any object-pool slot** - player, parts, shots,
  enemies, FX, pickups, scenery, HUD digits. The pool is the storage;
  the actor list is the chain through `next`/`prev`, and it is never
  iterated in array order.
- Ghidra's `byte`, `ushort` and `undefinedN` are replaced as a
  function is touched, not in a bulk pass. A `char` that holds a
  signed byte becomes `s8` only when its function is converted -
  never by search and replace, because plain `char` is also text.
- Existing names that break this rule are renamed when their code is
  next changed, with the guest identity kept (rule 3).

## Closing a session

```
py -3.10 tools/build.py status          rule 11 - nothing left stale
py -3.10 tools/asciify.py --check       rule 7
py -3.10 tools/checkrefs.py             docs/ cross-references
py -3.10 tools/tabify.py --check        rule 8
py -3.10 tools/journalcheck.py          rule 9 - facts, not us
py -3.10 tools/commentcheck.py          rule 9.3
py -3.10 tools/commentbudget.py         rule 10
```

The checks report debt that predates them. Judge a session by what
its own change added - a check that got worse because of this
session's edits is not finished.

Then say what was renamed, transcribed and documented, and what is
still open.
