GATES OF ZENDOCON                                              Tool Note


                 THE AGENT PIPES: GEARLYNX AND THE PORT (gearctl)


1.  What they are

   The Debug builds of Gearlynx and of the port each serve a named
   pipe: one line of text in, one reply out. Gearlynx's steps the
   emulator, reads and writes memory, breaks, watches and hooks, saves
   and loads states, and writes the screen, the RAM and the audio
   registers in the forms the port is compared in. The port's answers
   the same verbs wherever it can (8). One client drives both:
   tools/gearctl.py, with --port for the port.

       \\.\pipe\gearlynx_goz    Gearlynx Debug
       \\.\pipe\goz_port        goz_pc Debug

   Sources (all OURS, tab-indented):

       Gearlynx_src/platforms/shared/desktop/goz_agent/
         goz_agent.cpp        the pipe, the mailbox, argument parsing
         goz_agent_cmd.cpp    the verbs
         goz_agent_probe.cpp  WATCH, HOOK, TRACE, ticks, the core's hooks
       Gearlynx_src/src/goz_agent_hook.h   the core's two calls in
       emu.cpp emu_debug_run_frames         runs frames inside a verb
       goz_pc/agent.c agent_cmd.c agent.h   the port's agent
       goz_pc/goz_report.c .h               the GOZ verb's text, compiled
                                            into BOTH programs

   Each agent exists only in its Debug build (GOZ_DEBUG_HOOK in
   Gearlynx, _DEBUG in the port). Release has no pipe.

2.  Running them

   From POWERSHELL - the sandboxed Bash cannot see \\.\pipe\:

       py -3.10 tools/gearctl.py launch [--state FILE] [--rom FILE]
       py -3.10 tools/gearctl.py VERB key=value ...
       py -3.10 tools/gearctl.py quit
       py -3.10 tools/gearctl.py --port launch [--ram FILE]
       py -3.10 tools/gearctl.py --port VERB key=value ...
       py -3.10 tools/gearctl.py --port get NAME... | set NAME VALUE...
       py -3.10 tools/gearctl.py --port quit

   launch runs `tools/build.py run gear|port', which refuses an exe
   older than its sources, waits for the pipe, then holds the program
   and resets it. Gearlynx comes up at frame 0 on the boot ROM ($FF80)
   at the same seeded power-on every time (3.2), then --state loads a
   save state. The port cold-boots, or loads --ram, a 64 KiB dump. A
   launch refuses to start a second program while an agent answers.

   gearctl makes a relative path in path=, vram=, script= or rom=
   absolute against the shell's directory; the programs' own working
   directories differ. Exit status: 0 OK, 1 ERR, 2 no agent.

   A second copy of either program finds its pipe name taken and
   serves nothing; its log says so.

3.  Protocol

   A request is one line: VERB, then words. A word is key=value,
   key="a value with spaces", or a bare flag. The verb is not case
   sensitive.

   The reply's first line is "OK <head> lines=N" followed by N body
   lines, or "ERR <message>" with no body.

   STATUS and CANCEL answer at once, on the pipe thread, even while
   another verb runs; STATUS then carries busy=VERB, and its counts are
   the ones from before that verb started. Every other verb runs on the
   program's own thread between frames. Clients take turns.

   NUMBERS: every address and value is HEX ($ and 0x optional) - in
   addr=, pc=, hex=, value=, obj=, type= and when=. Counts (n=, len=,
   max=, frame=, tick=, ticks=, ms=, id=, since=) are decimal unless
   written $ or 0x.

3.1.  Frames and ticks

   A FRAME is one Gearlynx video frame. A TICK is one pass of the
   game's logic loop, LAB_0515 (INC $08): about five frames in play
   [observed: 10 ticks took 49 frames on stage $04]. THE PORT HAS NO
   FRAMES - one goz_host_frame is one tick - so the tick is the unit the
   two are compared in.

   Gearlynx counts a tick each time the instruction at a tick pc
   executes. The tick pcs are $0515 unless TICK pc= sets a list of up
   to eight: TICK pc=0515,0F9D,0FAE,0C9D makes every pass of a screen
   loop a tick as well as every pass of play - FUN_0f9d (game over,
   dock, intros, fades) and FUN_0fae (menu, password), which is its own
   copy of the pass, not a call of $0F9D - and each iteration of the
   menu's key-up wait at $0C9D, the unit the port's attract phases run
   in (goz_sync.py says why the wait is one). STEP ticks=N runs to the Nth next arrival at any of
   them and stops BEFORE it, the point where the port's g_ram sits
   between two goz_host_frame calls. A capture names its list in
   start.txt (goz_sync.py --screens). The first STEP ticks= from
   inside a tick only finishes that tick. Outside play
   (boot, title) there is no tick, and STEP ticks= ends stop=no-tick.

   Both counts restart at 0 on RESET, LOAD, STATE load and (port)
   LOADRAM. A trace line is stamped with the frame (Gearlynx) or tick
   (port) in progress.

3.2.  Determinism

   GEARLYNX RANDOMISES A RESET: RAM, the CPU registers and two timers'
   phase come from rand(), which it seeds from the clock, and rand()
   is drawn again at run time without being saved in a state. So
   RESET, LOAD and STATE load reseed rand() with a fixed value
   (AGENT_SEED, goz_agent_cmd.cpp). From any of them, the same STEP,
   RUN_TO and INPUT verbs reach byte-identical RAM [observed: three
   RESET + STEP n=600 runs, and two STATE load + STEP n=300 runs with
   a held key, each identical]. CONTINUE runs on the wall clock and
   is not repeatable.

   The port is deterministic from RESET or LOADRAM [observed: three
   RESET + STEP ticks=100 runs with right,a held, identical]. Its music
   advances a fixed 50 ms per agent tick - the port's own default
   speed - not the emulator's timer, so music RAM ($39xx-$3Fxx) is not
   expected to match Gearlynx's.

4.  Verbs

   Running. STEP and RUN_TO run inside the verb, without audio or the
   wall clock: about 250 Gearlynx frames a second were observed in the
   Debug build. Any verb that runs or stops switches Gearlynx to debug
   mode first, which holds the emulator until it is told to run.

       PAUSE                    stop at the next frame or instruction
       CONTINUE                 run free, in real time, with audio
       WAIT [ms=10000]          until the emulator stops (a break)
       STEP [n=1]               n frames; stops early on a break
       STEP ticks=N [max=60]    N ticks (3.1), at most max frames each
       RUN_TO frame=N           to frame N
       RUN_TO tick=N [max=60]   to tick N
       RUN_TO pc=HEX [max=600]  until pc is reached, at most max frames;
                                reached=0 when it was not
       STEPI [n=1]              n instructions (n <= 1000)
       RESET                    power-on reset; frame 0, tick 0
       LOAD rom=FILE            load a cart; frame 0, tick 0
       TICK [pc=HEX[,HEX..]] [zero]   the tick count and pcs (3.1)
       GOLDEN input=FILE out=FILE [ticks=N] [max=120]
                                replay a goz_sync input.txt, writing
                                every tick's RAM to out
       QUIT                     close the program

   A STEP/RUN_TO reply: frames= run, frame= now, pc=, and stop=done,
   break (a breakpoint, or a WATCH/HOOK with stop; at= is the
   instruction that hit), cancel or no-tick; with ticks, also ticks=
   run and tick= now.

   GOLDEN runs a whole recording inside Gearlynx from where it stands,
   each tick as INPUT hold= and STEP ticks=1 max=120 would, and writes
   the file tools/goz_golden.py describes; that tool does the STATE
   load and the cheats first and is the way to run it. The reply:
   ticks=, frames=, bytes=, rng= and carry= (values logged), ms=, and
   stop=done, no-tick (a death, dock or portal ended it) or cancel.
   STATUS and CANCEL answer while it runs.

   State:

       REGS                     pc a x y s p frame
       SETREG name=A value=HEX  PC A X Y S P; needs the emulator held
       READ addr=HEX [len=1] [ram]       one line of hex
       WRITE addr=HEX hex=BYTES [ram]
       DISASM [addr=pc] [n=16]
       STATE save path=FILE | load path=FILE
       DUMPRAM path=FILE        the 64 KiB RAM array (6)
       SCREEN path=PNG [vram=FILE]       (6)
       GOZ [type=HEX] [obj=HEX] the game's state (4.1)
       AUDIO                    Mikey channels and stereo registers
       MUTE [off]
       PATCH add addr=HEX new=BYTES [old=BYTES] [tag=T]
       PATCH del id=N|tag=T | clear | list

   READ and WRITE use the CPU's view - the hardware registers, the
   boot ROM when it is mapped - read without side effects. With ram
   they touch the RAM array underneath instead.

   A PATCH holds bytes in place: before every instruction they are
   written again where they differ. With old= only while memory holds
   the old or the new bytes, so a patch waits through boot and leaves
   other code alone; without, a pin. del and clear put old= back. The
   test cheats are patches: tools/goz_cheats.py names them, goz_pattern
   puts them in a capture's start and goz_sync turns them on in both
   programs. The Debug menu's GOZ god mode writes $2381 too: keep it
   off during agent runs.

   Breaking and probing:

       BREAK add addr=HEX|LO-HI [r] [w] [x]   default x
       BREAK del addr=... | list | clear
       WATCH add addr=HEX|LO-HI [pc=LO-HI] [when=..] [log=..]
                 [stop] [max=1000] [tag=T]
       HOOK  add pc=HEX|LO-HI [when=..] [log=..] [stop] [max=1000]
                 [tag=T]
       WATCH|HOOK del id=N | list | clear
       TRACE [n=200] [since=SEQ] | clear
       CALLS [on|off] [clear] [list [range=LO-HI]]   executions per pc
       INPUT hold=KEYS | script=FILE | stop
       HELP STATUS CANCEL

4.1.  GOZ

   goz_report.c's text, the same source in both programs, so a diff of
   the two replies shows only the game's differences. The head:

       stage lives score dmg shield dock delay free tick8 objs
       $2F   $82   $35..$32 $67 $AE $62  $10   $36  $08   live slots

   then one line per live object - a pool slot ($4450 + n x $27, 200
   slots) whose +4 is not $FF - in SLOT order, not list order:

       slot=NNN $ADDR t=TYPE x=+7w y=+9w mode=+5w st=+1F f=+0+1
       size=+Bw/+Dw next=+3w

   type= lists only that type; obj=HEX prints the 39 bytes there. The
   fields are docs/data.txt and docs/functions/actors.txt 2.

5.  WATCH, HOOK and TRACE

   A WATCH fires on a CPU write into its range, before the byte lands:
   v is the value written, old the byte it replaces, and pc= filters
   by the writer's address. A HOOK fires before the instruction at an
   address in its range runs, with the registers as they are on entry.
   Each fires at most max= times, then shows as spent in list.

   WRITES THAT DO NOT GO THROUGH THE CPU ARE NOT SEEN: Suzy's sprite
   engine drawing into the frame, and the cart loader.

   when= is up to four tests joined by &&. A test is OPERAND OP HEX,
   with OP one of == != < > <= >= and & (any bit set); or the word
   changed (v != old). log= is a comma list of operands. Operands:

       v old         the byte written, the byte it replaces (WATCH)
       a x y s p pc  registers
       $HHHH         a byte of memory; $HHHHw the little-endian word

       WATCH add addr=0062 when=changed log=a,pc tag=dock
       HOOK add pc=1fe9 when=a==3&&$0020>=80 log=x,$0021w stop

   stop halts the debugger after the instruction that fired. A
   breakpoint or a stop needs debug mode; logging works either way.

   TRACE lines:

       #SEQ f=FRAME W $ADDR=$VV old=$OO pc=$PPPP [log...] [tag=T]
       #SEQ f=FRAME X pc=$PPPP [log...] [tag=T]
       #SEQ t=TICK W $ADDR=$VV old=$OO [tag=T]          (the port)

   The ring holds the last 131072 (the port's, 4096). since=SEQ returns
   only newer lines, for polling; n= still picks the NEWEST n of them,
   so read everything since SEQ with n= set to the count.

6.  File formats

   DUMPRAM: the 65536-byte RAM array, byte for byte - what the port's
   goz_load_dump and LOADRAM read into g_ram. In Gearlynx the hardware
   registers at $FC00-$FFFF are NOT in it; RAM underneath them is. The
   port's holds its own $FCxx/$FDxx copies, with the live Mikey audio
   registers at $FD20-$FD3F.

   SCREEN vram=: what was drawn, 8192 bytes:

       0      16  green, pens 0-15 (low nibble)
       16     16  blue/red, pens 0-15 (blue high nibble, red low)
       32   8160  the 4bpp frame, 80 bytes x 102 lines, the LEFT pixel
                  in the HIGH nibble

   [verified: Gearlynx's vram decoded this way matches its own PNG in
   all 16320 pixels; low-nibble-first mismatches 3162.]

   Gearlynx's comes from Mikey ($FDA0-$FDBF) and the frame at DISPADR.
   The port's comes from the pens its soft-Suzy drew in the last
   present and the palette it drew them with ($0320/$0330). SCREEN
   path= writes Gearlynx's PNG; the port has no PNG writer.

       py -3.10 tools/goz_vram.py png A.vram OUT.png [--scale N]
       py -3.10 tools/goz_vram.py diff A.vram B.vram [--png OUT.png]

   diff compares pen indices and palette separately; --png writes the
   two frames and a mask of the pixels that differ.

   INPUT script: one "N KEYS" per line, N the frame (Gearlynx) or tick
   (port) counted from the script's start, KEYS comma-separated from
   up down left right a b opt1 opt2 pause, "-" for none. # starts a
   comment. A script drives STEP and RUN_TO only.

   KEY NAMES MEAN THE SAME $FCB0 BIT IN BOTH. Gearlynx applies the
   cart's rotation to its keys, so up sets $40, down $80, left $10,
   right $20 [observed, READ $FCB0 with each held]; the port's agent
   sets those bits. They are not the port keyboard's JOY_* names.

7.  Comparing the two

       gearctl STEP ticks=1               Gearlynx to a tick boundary
       gearctl DUMPRAM path=e0.bin
       gearctl --port LOADRAM path=e0.bin
       gearctl STEP ticks=1 ; gearctl --port STEP ticks=1
       gearctl GOZ ; gearctl --port GOZ   diff the bodies
       gearctl DUMPRAM / --port DUMPRAM   diff the RAM
       gearctl SCREEN vram= / --port SCREEN vram=, goz_vram.py diff

   Differences expected in a RAM diff that are not the port's fault:
   Gearlynx's Suzy-drawn frame buffers (VIDBAS and DISPADR, 8160 bytes
   each), and the ranges goz_pc/goz_noise.h lists with their reasons.
   goz_sync and goz_test's golden cases both read that list.

   Zero page is g_ram itself: goz_pc/goz_ram.h names each DAT_00xx as
   its byte, so a DUMPRAM of it is live, and so is the rest of guest
   RAM. Only some Suzy and Mikey registers ($FC00-$FFFF) are DAT_xxxx
   globals that goz_sync_to_ram does not copy, so the port's DUMPRAM of
   those is stale. get reads them by name (8.1); goz_sync compares them.

7.1.  goz_sync.py

   Does section 7 for every tick of a recorded play session. Record in
   Gearlynx with the keyboard; the replay feeds each tick's keys to
   both programs, steps both a tick, and diffs both GOZ reports and
   both RAM dumps with the noise above masked:

       py -3.10 tools/goz_sync.py record start NAME     then play
       py -3.10 tools/goz_sync.py record stop           names itself
       py -3.10 tools/goz_sync.py run NAME [--resync] [--types 67,01]
       py -3.10 tools/goz_sync.py goto NAME TICK

   tools/goz_start.py starts any stage directly - no menu, dock or
   savestate - with chosen lives, damage stage, weapons and score, and
   leaves Gearlynx at the tick pc, ready for record start:

       py -3.10 tools/goz_start.py XTNT --lives 5 --weapons hunter
       py -3.10 tools/goz_sync.py record start xtnt2

   The script's header is the reference: the capture directory
   (captures/NAME/, gitignored), --resync, the type filters, and what
   run/ keeps at the first differing tick for a WATCH session.

   It compares the port's C copies of the hardware registers too, and loads
   Gearlynx's bytes into them on every load; its header says how.
   run/port.bin is the port's RAM with those copies in.

   Each tick it also compares call counts (8.3): a "call" line names a
   goz.c function that ran a different number of times than Gearlynx
   entered its guest address. A tick that differs only in calls is
   reported but does not stop the run. --alias NAME=HEX maps an AI the
   current stage's overlay put elsewhere; --no-calls turns it off.

   Two guest reads depend on the sound engine, which runs per video
   frame in the guest and on host time in the port. A difference that
   traces back to one of them is a limit of lockstep replay, not a port
   bug; go on past it with --resync.

     - $1FAF, the PRNG that reads RAM at ($5F) as entropy, walks
       through the music's zero page ($F8, $FA-$FD) and stream state.
       Only the tentacle arms call it (ANEX $77B4, ROXX $7A38), plus
       the ending.
     - $1CAD's carry out: $36E4 returns C=1 when no voice slot is free
       ($39B9-$39BC priorities). The dish (t$34: XTNT, YARR, NYET)
       borrows from it for its first shotgun bolt's Y: that t$63 lands
       one pixel off, and nothing else differs.

8.  What the port answers differently

   The port has no CPU. HOOK, BREAK, DISASM, REGS, SETREG, STEPI,
   STATE, WAIT and LOAD answer ERR. STEP n= is STEP ticks=; RUN_TO
   takes tick= only. PAUSE holds main_loop's own ticks and music;
   CONTINUE gives them back. RESET is Ctrl+R's cold boot. LOADRAM
   path= loads a dump as R does.

   PEEK addr=HEX [len=1] [path=FILE] and POKE addr=HEX hex=BYTES read
   and write the port's own process - any C global, not just g_ram -
   by its address in goz_pc/Debug/goz_pc.map. The Debug link has ASLR
   off, so the map's addresses are the live ones; STATUS base= says
   where the exe loaded, and a tool refuses when it is not the map's.
   PEEK answers one line of hex, or writes len bytes (up to 16 MiB) to
   path=. POKE writes only writable, non-executable pages, so it never
   patches code. Unmapped or protected memory answers ERR.

   The port's WATCH compares RAM before and after each tick, so it sees
   a byte that CHANGED across a tick - not each write, and with no pc=
   or log=. when= takes v and old only.

8.1.  Port globals by name

       py -3.10 tools/gearctl.py --port get g_godmode 'g_ram[0x69]'
       py -3.10 tools/gearctl.py --port set g_godmode 0 g_audio_volume 0
       py -3.10 tools/portsym.py NAME... | --at HEX... | --list REGEX

   tools/portsym.py reads goz_pc/Debug/goz_pc.map for the address and
   the variable's file-scope declaration in goz_pc/ for its type, so
   get prints int, byte and pointer values as numbers and set range-
   checks what it writes. A NAME takes [index] in elements, +off in
   bytes, and #obj when a static name is defined in two files. A
   struct, a function pointer or a function-local static has no
   parsed type: its size is the gap to the next symbol - a bound, not
   an end - and get prints it as hex. A DAT_xxxx named in
   goz_pc/goz_ram.h is guest RAM, not a variable: it resolves to
   g_ram + $xxxx with the macro's type (get DAT_003d reads the word).

   get and set refuse a map older than the exe, a STATUS base= that
   is not the map's load address, and a running port whose PE
   timestamp is not the exe's on disk: each means the addresses are
   not the live ones. The map's own Timestamp line is not updated by
   an incremental link, so it is not checked; its addresses are.

   gearctl --port launch sets g_audio_volume to 0 (--sound keeps it),
   and so does goz_sync when it starts the port itself; the port does
   not save its volume. goz_sync sets g_godmode to match Gearlynx's
   $2381 patch: on, it makes FUN_2349 - every touch test - always
   miss. The port starts with it off, as the cart plays.

8.2.  HWATCH

       HWATCH add addr=HEX [len=1|2|4] [w]     a slot; w: writes only
       HWATCH del slot=N | clear | list
       HWATCH hits [slot=N]     each instruction that hit: n=, ticks=,
                                and v=, the value its last write left
       HWATCH log [since=SEQ] [n=200]   every hit in order

       py -3.10 tools/hwatch.py add DAT_00da w     the same, by name
       py -3.10 tools/hwatch.py step 2 --last      last writer per tick

   Debug-register watchpoints on the port's own memory - any C global
   or g_ram byte. Each hit records ra=, the address of the
   instruction AFTER the access. tools/hwatch.py takes portsym.py
   names and prints every ra= as its function, and so the guest
   routine: FUN_1662+0x20f ($1662). A write-only watch also records
   the value written; a read watch cannot.

   Four slots, of 1, 2 or 4 bytes aligned to their length. Only the
   main thread is watched, and agent verbs (DUMPRAM, PEEK, LOADRAM and
   the rest) are not recorded, except for the ticks STEP and RUN_TO
   run; a free-running tick is recorded with the agent's last tick=.
   The hit log holds the last 8192 hits.

   The port's own writes to a byte include goz_sync_to_ram's copy from
   its C global: the writer of a g_ram byte can be the sync, not the
   routine. Watch the DAT_xxxx global for that routine.

8.3.  CALLS

       CALLS [on|off] [clear] [list]    counts since the last clear
       py -3.10 tools/calls.py step [N] [--by count|addr] [--all]

   Gearlynx's CALLS (4) counts the executions of every guest pc while
   on, answering pc= n=. The count at a routine's entry pc is its calls
   - by JSR or by JMP - plus any branch back to that first instruction,
   so it compares with the port's count for the function named after
   that address. list also answers disp= n= for each pc the AI dispatch
   JMP ($2D) at $165F landed on; goz_sync compares an AI at the AI
   entries of the types it runs by those, so code that merely runs
   through one of them does not count.

   How many times each goz.c function ran. goz.c alone is compiled
   with /Gh in the Win32 Debug build (CLAUDE.md rule 2), so each of its
   functions calls _penter (goz_pc/agent_calls.c) first; list answers
   ra= n= per function and tools/calls.py names it, with the guest
   address its name carries: FUN_1662 $1662, ai_sucker_7ac5 $7ac5.
   That address is the one the function was named for; an AI the
   dispatch reaches at a stage-overlaid address (the sucker's $7E86 on
   NERB) still prints its name's.

   Counting is off until CALLS on, only the main thread counts, and
   agent verbs do not, except for the ticks STEP and RUN_TO run.
   calls.py step turns it on for its ticks only. Counting costs about
   a fifth of a Debug tick; off, the hook is a test and a return.

8.4.  Who enters a guest routine

       py -3.10 tools/goz_sync.py goto NAME TICK
       py -3.10 tools/callers.py ADDR [ADDR...] [--ticks 1]

   Hooks every JSR, JMP and relative branch to ADDR in Gearlynx's RAM
   and ADDR itself, runs the ticks, and prints which sites entered it,
   how often, for which objects ($3D), and the port function each site
   sits in. Entries no site explains print as "other": a fall-through
   from the instruction before ADDR, or JMP (vector). With a call
   difference from goz_sync it shows which caller the port is missing,
   duplicating or has swapped.

   The port often copies a guest routine's body where the guest
   branches or falls into it: its function then runs fewer times than
   Gearlynx's entry pc, though the RAM agrees. Calling the function
   there, as the guest does, makes the counts line up.

9.  Open questions

   o RUN_TO pc= that is not reached leaves Gearlynx's run-to
     breakpoint armed; the next run stops there if it is reached.
   o Debug mode is a Gearlynx setting and is saved with its config on
     exit, so the next ordinary launch opens the debugger too.
   o The port cannot yet mark a guest-routine boundary, so a HOOK has
     no port equivalent; a probe call at guest-labelled functions
     would give one.
