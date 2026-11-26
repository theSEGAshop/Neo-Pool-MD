# Neo-Pool in the browser (Genesis Plus GX with the link adapter built in)

The browser page's "This browser" mode runs the game in the page, so players without a Mega Drive (or
without an adapter) can join LINK PLAY. Players on a Mega Drive with a Pico adapter and players in a
browser play each other the same way: the lobby pairs them, then both pick Options > LINK PLAY, one HOST
and one JOIN.

The emulator is [Genesis Plus GX](https://github.com/ekeeke/Genesis-Plus-GX) with one small change: its
port 2 can hold a **virtual link adapter** (`nplink.c`). That adapter runs the same code as the Pico:
`../bridge.c` plays the other console's part of the game's link protocol (`../../src/link.c`), and
`../chan.c` carries its packets over the message server. The page only carries the messages
(`VAdapter` in `../web/neopool_link.html`, on the same topics as the Pico's firmware).

## What's in here

| | |
|---|---|
| `emu.c` | the front end the page drives: load the ROM, run a frame, picture (RGBA), sound, save memory, the link adapter's room and messages |
| `nplink.c/.h` | the virtual adapter in port 2: the emulated cable (wired-AND data lines, crossed strobes) and the bridge |
| `osd.h` | what Genesis Plus GX needs from a front end |
| `gpgx_link.patch` | the change to Genesis Plus GX: port 2's handlers for the adapter (`SYSTEM_NPLINK`), 9 lines |
| `core_sources.txt` | the Genesis Plus GX files built |
| `build.sh` | `sh adapter/emu/build.sh web` (Emscripten) or `native` (a shared library for `tests/emu_test.c`); clones Genesis Plus GX at a fixed commit and applies the patch |

GitHub builds it (`.github/workflows/adapter.yml`) and puts `npl_emu.js` and `npl_emu.wasm` next to the page.

## The game file

The page loads `neopool.bin` from next to itself. Put a copy of `out/rom.bin` at `adapter/web/neopool.bin`
in the repository and the workflow publishes it with the page. Without it, browser players choose the
game file with "Game file" (the page keeps it in the browser for next time).

**Every player must have the same build.** The game checks this when two consoles meet ("NOT THE SAME
BUILD ON BOTH CONSOLES"): the ROM on the page must be the one on the Mega Drives' carts.

## Saves

The game's save memory (profiles and stats) is kept in the browser (localStorage), checked every five
seconds and when the page closes.

## Things to know

- Keep the game's tab in front while playing: browsers pause pages in the background, and after
  about 9 seconds the other side counts the link as lost (not counted).
- Sound starts with the "Switch on" button (browsers only allow sound after a click).

## Genesis Plus GX's licence

Genesis Plus GX is (c) Charles MacDonald and Eke-Eke. Its licence allows sharing and changing it for
non-commercial use only: the browser version may not be sold or used commercially, and a changed version
must come with its complete source code. This folder plus the Genesis Plus GX commit named in `build.sh`
is that source; keep them together wherever the page is published.

## Tests

- `tests/emu_test.c` - two copies of the emulator run the real ROM and play LINK PLAY against each other
  through a server that delays, loses and repeats messages: lobby, connecting, a game started by both, a
  minute of play, then one side's messages stop and both show the link lost and go back to the menu.
- `tests/emu_wasm_test.mjs` - the WebAssembly build in Node (run by the workflow).
- `tests/web_ui_test.py` - the page in Chrome with a stand-in emulator: two browser players pair, the
  adapters carry messages both ways, keys reach the game, saves are kept.
