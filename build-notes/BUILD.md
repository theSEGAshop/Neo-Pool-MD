# Building Neo-Pool (Mega Drive)

Tested on Debian 13 (trixie) x86_64, 2026-11-24. Result: `out/rom.bin`, 640 KB, zero errors and
zero warnings with SGDK's `-Wall -Wextra`.

## Toolchain (one time)

    tools/setup_toolchain.sh          # installs into /workspace/toolchains (override with TC=...)

It builds/installs, outside the project tree:

| What | Where | Why |
|---|---|---|
| binutils 2.42 + GCC **14.2** for `m68k-elf` (C only, no newlib, default CPU 68000) | `$TC/m68k-elf-gcc14` | SGDK's makefile on Linux calls `m68k-elf-gcc` etc. from `PATH` |
| `stdint.h` shim -> `<stdint-gcc.h>` | `$TC/m68k-elf-gcc14/m68k-elf/include` | no newlib on this toolchain; gives `int32_t = long`, same as SGDK's `s32` |
| LTO plugin symlink | `$TC/m68k-elf-gcc14/lib/bfd-plugins` | lets `ar`/`nm` index SGDK's LTO objects |
| SGDK **v2.00** (git tag), `lib/libmd.a` rebuilt with the GCC above | `$TC/SGDK` | the shipped libmd.a is built by SGDK's Windows GCC |
| Java (default-jre-headless) | system | `rescomp.jar`, `sizebnd.jar` |
| Genesis Plus GX libretro core + `tools/mdshot.c` | `$TC/gpgx`, `$TC/mdshot` | headless screenshots |

Notes on choices that matter:

* **Use GCC 14, not 13.** GCC 13.2 compiles the core's `fx_mul()` (fixed.h) to four `__mulsi3`
  library calls instead of four `MULU.W` instructions; GCC 14 emits `MULU.W` as the core intends.
  Debian's `gcc-m68k-linux-gnu` package is *not* usable: its Linux ABI defaults produce ROMs that
  don't boot (even SGDK's hello-world sample).
* SGDK's Z80 sound drivers (`*.s80`) need `sjasm`, which SGDK only ships for Windows. They are
  plain Z80 binaries, so the setup script reuses the driver objects from SGDK's prebuilt
  `libmd.a` (kept as `lib/libmd.orig.a`) and rebuilds everything else.

## Build

    tools/build.sh            # = GDK=$TC/SGDK PATH=$TC/m68k-elf-gcc14/bin:$PATH make -f $GDK/makefile.gen release
    tools/build.sh clean
    tools/build.sh debug

Plain `make GDK=/path/to/SGDK` also works (the project Makefile includes `$(GDK)/makefile.gen`)
as long as `m68k-elf-gcc` is on `PATH`. On Windows, SGDK's own `build.bat`/`make` works as usual.

Debug builds (always `tools/build.sh clean` first; make doesn't notice a flag change):

* `tools/build.sh EXTRA_FLAGS=-DNP_PERF`: row 0 shows the last frame's cost in sub-ticks (1280 = one
  frame) for P physics, S sprites, H HUD, R rest, W waiting for vblank, plus `game frames/vblanks`
  top right. The overlay's own text drawing costs time, so use it to compare parts, not to judge fps.
* `tools/build.sh EXTRA_FLAGS=-DNP_BENCH`: a benchmark ROM instead of the game. It runs the four
  break scenarios of `tests/bench_scen.h` and shows per scenario the steps, the end-state hash (the
  original core gives F62D4566 DF83DA41 4F462382 EE0A13BF), average/max sub-ticks per physics step,
  the first-120-steps average and how many steps took more than one frame.

## Core tests (tests/)

* `make -C tests`: builds `tests/sim.c` against the original core (`tests/ref`, from commit 51284ce)
  and against `src/`, runs 944 scenarios (300 breaks, 600 random shots, 40 CPU-vs-CPU frames, the 4
  bench breaks) hashing the whole table after every physics step, and diffs. Prints `IDENTICAL`.
* `make -C tests fxcheck`: the fast fixed-point routines against the originals (edge cases + random).
* `make -C tests aimcheck`: the front end's fine aim (`src/fineaim.c`, table `src/sin16k.h` from
  `tools/gen_sintab.py`): coarse angles give exactly the core's `aim_dir`, plus accuracy checks.
* `make -C tests m68k`: the same harness built for the 68000 with the ROM's compiler and flags (so the
  inline DIVU/MULS asm runs) and executed under the Musashi CPU core by `tests/m68k/run68k`, compared
  with the host original. Needs Musashi: `git clone https://github.com/kstenerud/Musashi` into
  `/workspace/toolchains/src/Musashi`, `make` there (builds m68kcpu.o etc.). About 2 minutes.
  `run68k -p image.sym image.bin` also prints cycles by function; the image can bracket a region with
  writes to 0xFFFFF8 (1/0) and run68k reports cycles per window, worst window and windows over one
  frame (127,840 cycles); `RUN68K_WINDOWS=1` lists every window.
* `tools/mdshot` script command `trace ADDR N STEP [BUTTONS]` (optionally holding buttons) prints a 32-bit work-RAM value every STEP frames
  for N frames, e.g. `trace ff03d0 600 1` traces `anim_tick` (address from `out/symbol.txt`) to count
  game frames per vblank after a shot.

## Graphics

All art is generated: `python3 tools/gen_gfx.py` (needs Pillow) writes `res/table.png`,
`res/balls.png`, `res/fx.png`, `res/hud.png`, which `res/resources.res` feeds to rescomp. The PNGs
are committed, so Python is only needed after changing the generator.

Boot splash: `python3 tools/gen_splash.py` (needs numpy + scipy; it imports `tools/gen_music.py` for its
VGM writer) writes `res/splash_art.h` (tiles, maps, palettes, sprite tables and the per-frame timeline
for `src/splash.c`) and `res/music/splash.vgm` (the jingle, FM 1-5 + PSG, no PCM). Both are committed.
Music library: `python3 tools/gen_chiptunes.py [genre]` writes the chiptune songs to `res/music/chip/` (FM + PSG only, 4:00
each, every minute mark on a phrase end so the play timer can cut there). Songs are listed in `res/resources.res` and in
the library table in `src/audio.c` (new songs go at the end). `tools/audio/*.txt` still use the old title C = music
toggle and need redoing for Options > Music.

`tools/build.sh EXTRA_FLAGS=-DNP_NOSPLASH` builds without the splash (boots straight to the title).

## Screenshots

    tools/shots.sh            # runs tools/shots*.txt in Genesis Plus GX, writes screens/*.png

Every scenario (and `tools/audio/*.txt`) starts with `wait 645`, and has one after each `reset`: the boot
splash's length (`SPL_TOTAL` + 1 frames in `res/splash_art.h`). Change those if the splash's length
changes, or build with `-DNP_NOSPLASH` and remove them. `tools/shots-splash.txt` screenshots the splash
itself and `tools/audio/splash.txt` records its jingle.

## Project-side build fixes (no core changes)

* `inc/string.h`: the core's `physics.c` includes `<string.h>`, which resolves to SGDK's string.h
  and drags in SGDK's `types.h` (its `bool` typedef clashes with `<stdbool.h>`). The shim declares
  just `memset`/`memcpy` for core files and forwards to SGDK's header for SGDK code.
* `src/main.c` includes `<stdint.h>` before `<genesis.h>`, and the core headers after it.
* `inc/stdint.h`, `inc/stdbool.h`, `inc/stdarg.h`: SGDK's Windows GCC has none of GCC's own headers, so the project brings
  these (same types as GCC's m68k-elf ones: int32_t = long). They also set the `__intN_t_defined`
  guards so SGDK's types.h skips its fallback macros. Windows build (from cmd, in the project folder;
  map the folder to a drive letter with `subst` first if its path has spaces):
  `set PATH=%GDK%\bin;%PATH%` then `%GDK%\bin\make -f %GDK%\makefile.gen release` (LTO's link step
  runs SGDK's tools by name, so they must be on PATH).
* `src/boot/sega.s` is not kept: SGDK's makefile copies the one that matches the installed SGDK (an old
  copy from another SGDK version fails to link against that version's libmd). `src/boot/rom_head.c` is
  the project's own (it declares the SRAM) and stays.
