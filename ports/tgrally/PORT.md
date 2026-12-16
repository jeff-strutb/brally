# Top Gear Rally: the native port

The N64 game (`n64/`, certified complete at M1) as a native 64-bit program,
built by any C compiler, with a thin platform layer under it. The same
principles as the Boss Rally port (`ports/brally/PORTABLE-CORE.md`):

1. **The original game first.** The core is the decomp's own code. What it
   draws, plays and computes is what the cartridge does; the platform layer
   only answers what the game asks of the N64's operating system and
   hardware. Enhancements come later and stay switchable.
2. **Platform agnostic.** Game logic is built once. Each OS supplies the
   window, input, audio out, timing and files behind one small interface
   (the Boss Rally port's `platform/host/host.h`, shared). Rendering goes
   through an interface neutral between graphics APIs.
3. **macOS first** (Metal). Windows and Linux followed on the same core (`ports/brally/platform/host`: host/windows, host/linux).
4. **The user's own ROM, at build time.** Nothing derived from the cartridge is
   committed. The build takes what the port needs from the builder's
   `Top Gear Rally (USA)` ROM (`tools/assets.py`: the initialised data and
   every asset, ROM 0x70AB0 to the end; the header, boot and compiled code are
   left behind) and assembles it into the executable. A built game needs no
   ROM.

## How the core is made

`src/` and `include/` are a fork of `src/tgrally` and `src/tgrally/include/tgr` at the
commit in `src/FORKED-FROM`, with the port's changes on top (addresses, byte
order, the arena). The decomp keeps moving (M2 respells functions to match
byte for byte), so `tools/sync.py` merges its progress in: each `src/tgrally`
file changed since the fork commit is merged three ways (base: the fork
commit, theirs: `src/tgrally` at HEAD, ours: the port's file). Conflicts are
resolved by hand, keeping the decomp's new code and the port's conversions;
`sync.py --resolved` then runs `tools/errfix.py` and `tools/abicheck.py` over
the merged files and moves the stamp. After a sync, rebuild and run the
suite. `src/tgrally` itself is never edited for the port.

A function M2 restructures (arms swapped, blocks moved) is better rebuilt
than merged hunk by hunk: take the decomp's file and re-apply the port's
conversions, which can be read off as the diff from `src/tgrally` at the fork
commit to the port's file (`tools/segsync.py rebuild` does this per function,
keeping the port's text for every function the decomp left alone; `diff`
shows each rebuilt one against the port's, `check` lists what the port had
that the file lacks). Code that moved merges cleanly in its new place
without its conversions, so after any sync check that no line the port had
converted survives verbatim. Data the decomp now defines in a TU (an
initialised global, a function static) stays a declaration here:
`tools/globals.py` defines it in the arena and lifts its value from the ROM,
and `tools/staticlift.py` turns function statics into their address symbols.
gbi commands written as raw `words.w0`/`w1` stores need `tgr_wr32`.

Of the library code the decomp fenced, the pure parts the game calls come
along (libultra's `gu` matrix and trigonometry routines, zlib's inflater).
libultra's formatted output is in `platform/libc/xprintf.c`, because its
number formatting differs from the host's (`"%.0f"` of 0.7 is `0`); it is
checked against the ROM's own code by `tools/printfcheck.py`. The rest of
libultra (the OS, the I/O managers, the RCP) is what the platform layer
replaces.

## Regions

`TGR_REGION=usa` (the default), `eur` or `jpn` builds the game from that
cartridge: the decomp's code for it (`#if TGR_REGION_EUR` / `_JPN`) and its
ROM's data, so only that region's ROM is needed. Output goes to
`OUT-eur` / `OUT-jpn` (`build/tgrally/null-null-eur`, ...).

```bash
TGR_REGION=eur HOST=macos RENDER=metal ports/tgrally/link.sh
```

The source names USA addresses, as the decomp does. `tools/globals.py`
places every symbol at its home in the chosen cartridge through
`config/tgrally/<region>/addrmap.csv` (a name the map does not pair is placed
inside the mapped object below it, and reported), and writes
`gen/tgr_region.h`: the image's bounds and `TGR_VA(80XXXXXX)`, a USA address
the port's own code writes, at its home in the region. Europe's game runs at
its console's 50 Hz (its physics step is 1/25 s); its and Japan's cartridges
add a 4 Kbit EEPROM for the settings (`platform/os/si.c`, `eeprom.bin` in the
save folder; `TGR_EEPROM_FILE` in a scripted run).

Checked like the USA build, against n64box running that cartridge:
`TGR_REGION=eur TGR_CHECK=1 tools/suite.py`.

## The memory model

The game is ILP32 big-endian; the port is LP64 little-endian.

**One arena at the original addresses.** All of the game's memory is one
8 MB block, `tgr_rdram`, laid out as the N64's RAM. Every `.data` and `.bss`
symbol is an assembler alias into it at its original address
(`build/tgrally/null-null/gen/arena.s`, from `tools/globals.py`), so every 32-bit
address the game holds (in display lists, segment tables, loaded track and
car data, its own structures) is exactly the value the cartridge would hold.
`tgr_addr.h` translates: `TGR_PTR(T, a)` an address to a native pointer,
`tgr_addr32(p)` back, `TGR_FN`/`tgr_fnaddr` for the code addresses the game
stores. Pointer fields in game memory are `TgrAddr` (4 bytes).

**Pointer variables and tables are native.** A standalone pointer variable,
or a table of pointers in `.data`, is a native object outside the arena
(`tgr_natives`); its ROM values become native pointers at start-up, and an
address the game stores for one maps back to the original's address (a page
map in `tgr_addr.h` sends those addresses to the native table).

**Byte order.** Scalars the CPU uses are native: at start-up the ROM's
`.data` is copied into the arena and every symbol's multi-byte units swapped,
by the layouts `tools/globals.py` reads from the source with libclang (each
byte once; objects reached only through a pointer table are lifted with the
table's pointee type). What the RSP reads (`Mtx`, `Vp`, lights,
textures, palettes) and what is loaded from the cartridge (track, models,
animations, car models) stays big-endian, typed `be16_t`, `be32_t`, `bef_t`
and read through `BE16`, `BE32`, `BEF`, `BEPTR`, `SET32` and friends
(`tgr_core.h`). The compiler rejects mixing the two.

**Conversions as the N64 did them.** A float converted to an unsigned type
goes through `tgr_f2u`/`tgr_f2ull` (out of range gives all ones, as IDO's code
and libultra's `__d_to_ull` give; the host clamps). Apple arm64 packs stack
arguments by their declared size, so every declaration of a function matches
its definition exactly (`tools/abicheck.py`, `tools/protofix.py`).

## The platform layer

| | |
|---|---|
| `platform/os/` | what the game asks of the machine, natively: the game on a host thread of its own calling its frame, input and drawing steps directly, the display's retrace thread (60 a second) the game's frame waits on, the mixer's thread on its own tick, the cartridge's data (built into the executable) copied straight to where the game wants it, the controllers read straight into the game's pad state, the Controller Pak and EEPROM, the host clock |
| `platform/gfx/` | the drawer: it runs the list of typed drawing commands the game builds each frame (`include/tgr/gbi.h`: an operation and its operands, native pointers, no packed words), transforming and lighting the vertices and decoding each texture from the game's own image, onto a renderer with the combiner and blender state. A vertex (`Vtx`) is native (int16 position and texture coordinates, colour bytes). The cartridge's models (F3DEX words, big-endian vertices) are read into native commands and vertices once, when the game loads them (`gx_mesh_*`: car and track loading in `startup/boot.c`, the initialised-data lists in `startup/main.c`); the race-kind patch and the animations work on the native form |
| `platform/render/` | renderers behind `rdr.h`: Metal (draws at the window's resolution: the frame scaled to the largest area of its shape the window holds, the N64's 4:3 or the whole window when a race fills it, `TGR_SCALE` without a window; 4x multisampling stands in for the RDP's coverage, alpha to coverage for texture edges, the VI's gamma), soft (the N64's own resolution, the reference: 8-sample coverage kept per pixel, 5-bit colour dithered as the RDP dithers, and the VI's anti-aliasing, dither filter, divot filter and gamma on each finished frame), null (headless) |
| `platform/audio/` | the sound mixer: once a wake-up the music player (`src/audio/music.c`) calls `BrMixBlock`, which mixes the music and effects voices over the time elapsed straight into floats for the host's output (`out.c`: the sinc resampler to the device's rate); no buffer shared with an audio interface |
| host | `ports/brally/platform/host/` (window, input, audio out, time, files) |

## Playing

`package_app.sh [--rom FILE]` builds `Top Gear Rally.app` (Metal). The ROM
(`--rom`, else `$TGR_ROM`, else `reference/tgrally/Top Gear Rally (USA).z64`;
any byte order, checked by its SHA-1) is read only while building; the app is
one executable with the game's data inside and runs anywhere without it.
Saves are a Controller Pak in port 1, kept in
`~/Library/Application Support/Top Gear Rally/controller-pak-1.bin`.

| N64 | game controller | keyboard |
|---|---|---|
| stick | left stick (to the N64's octagonal gate: 80 at the cardinal points, 70 on each axis at the diagonals) | arrows |
| A, B | A, B | X or Return, Z |
| C buttons | right stick; X is C-left, Y is C-up, the right stick pressed C-down (the chase view), the left stick pressed C-right | I J K L |
| Z | left trigger | Space |
| L, R | shoulders (right trigger is R too) | Q, W or E |
| START | menu | Escape or P |
| D-pad | d-pad | |

Those are the defaults. Options > Keys and Pad, a row after the controller
row, sets the keys and pad buttons for each of the N64 pad's buttons and its
stick's four ways (`src/menus/keysmenu.c`, `platform/os/si.c`; kept in
`keys.cfg` in the save folder); the sticks stay the stick and the C buttons.
The controller row still opens the game's own screen, whose five layouts say
what each of the pad's buttons does. A scripted run has no such row.

Exit Game, as Boss Rally has it: the pause menu's last row, after Exit to
Main Menu, and Escape on the main menu, which says so at its top right
(elsewhere Escape is START). The cartridge has neither; a scripted run
neither.

The picture is the N64's 4:3, the window held at that shape. View > Enter
Full Screen (Ctrl-Cmd-F); on Windows, Alt+Enter. In the background the game is paused: the N64's
clock stops.

**Top Gear Rally Remastered** (`ports/remastered`, its `README.md`) builds
this port with its own files and changes over it (`ports/remastered/tree.sh`):
a race that fills a window of any shape, Boss Rally's engine running the
races, the iPhone's touch controls. None of that is here.

Time is the host's: 60 retraces a second against the wall clock, the
clock counting the N64 counter's 46.875 MHz ticks (781,250 a retrace), and audio
mixed for the time that has passed at each wake-up of the mixer's thread, played
60 ms behind, trimmed by up to 0.2% to the output device's clock. `TGR_STATS=1` reports, each second, the
retraces and the N64 time they covered, frames drawn (and, with the Metal renderer, how many the screen showed), the worst gap between
retraces, the time spent presenting and the audio buffered.

## Verification

The port's counted-clock check mode (`TGR_CHECK=1`, one game thread at a time
on a virtual clock) and its per-retrace trace (`--trace`) are gone with the N64
OS model they ran on, so the tools below that drive them (`suite.py`,
`streamcmp.py`, `lockstep.py`, the `TGR_CHECK` run in Regions) no longer run
against the port as it is.

`tools/tgrally/n64box.py` runs the original ROM headless (the CPU under Unicorn,
the OS modelled exactly as the platform layer implements it: one game
thread at a time, one virtual clock, one scripted input timeline). The
port's tools use it through `tools/tgrbox.py`, which corrects its model of
`__d_to_ull` to the ROM's and leaves a non-CI tile's palette field (never read
by the RDP, stack residue in `BrTexLoad`) out of the display-list digest.

| tool | |
|---|---|
| `tools/suite.py` | every `tools/tgrally/n64box_scripts` script through `streamcmp.py`, in parallel, on a snapshot of the binary; the original's streams are cached per script (`build/tgrally/null-null/boxcache`), so a full suite takes seconds |
| `tools/streamcmp.py` | one script: every frame-buffer swap and audio buffer of the port against the original, first difference reported (the game builds native drawing commands, not the original's display lists, so the port writes no display-list digest to compare) |
| `tools/lockstep.py` | the game's state and display list at the k-th graphics task, symbol by symbol and command by command |
| `tools/fncheck.py` | the game's state at the k-th call of any game function |
| `tools/watch.py` | which of the original's instructions write an address |

`BrPaintDashRect` reads an uninitialised byte (`c`, at sp+0x59 in the ROM)
when a dashed rectangle is under four pixels wide, and gets whatever the last
function to reach that stack address left there. The port keeps that byte
(`tgr_dash_slot`, paintshop.c) and stores it where the ROM does: the paint
shop's setup, `BrPaintFillRect`, the style menus' panels and `BrPakMessage`
(each saves a word whose second byte lands there). Every script is identical
to the original in its display lists, swaps and audio up to the change that made the
game draw through native commands; since then the swaps and audio are what compare.
