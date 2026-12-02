# Neo-Pool link adapter (Raspberry Pi Pico 2 W)

Plays LINK PLAY over the internet: each console gets an adapter in **port 2**, where the link cable would
go. To the console the adapter *is* the other console (it speaks the game's own link protocol,
`../src/link.c`, in the opposite role), and the two adapters pass the game's packets to each other through
a free public message server (MQTT). The game is unchanged: Options > LINK PLAY, one console HOST, the
other JOIN.

Players find each other with the browser page, `web/neopool_link.html`: no server to run, no router
settings, no IP addresses. The same page makes each player's adapter file once, and can also run the
game itself ("This browser", `emu/`), so a player without a Mega Drive can join in.

Nothing here has been tried on real hardware yet. What can be tested on a PC is (see below): whole games
through two simulated adapters over a lossy server, the browser page's lobby against a test server, the
settings block (read back by the firmware's own C header) and the UF2 builder.

## What's in here

| | |
|---|---|
| `web/neopool_link.html` | the browser page: makes the adapter file, and the lobby where players see each other, challenge and pair |
| `emu/` | the browser version: Genesis Plus GX with a virtual link adapter in port 2 (`emu/README.md`) |
| `bridge.c/.h` | the adapter's logic: watches the console's lines for its role, connects to it (in the opposite role) only while both consoles are on their link screen and the other adapter is there, passes packets both ways |
| `chan.c/.h` | numbered, acknowledged packets between the two adapters, so a lost or repeated message on the server doesn't matter |
| `pico/` | the Pico 2 W firmware: core 1 runs the bridge on the console port without a pause, core 0 Wi-Fi and the message server; `config.h` the settings block in flash |
| `../.github/workflows/adapter.yml` | builds `npl_adapter.uf2` on GitHub, runs the tests and puts the page online |
| `pc/` | the old PC program (relay server version): no longer used |

## Parts (per adapter)

- Raspberry Pi **Pico 2 W** (the Wi-Fi one; a plain Pico 2 won't do)
- a **bidirectional level shifter**, BSS138 type, 6 channels (an 8-channel board, or two 4-channel ones)
- a **DB9 female** plug for the console's port 2 (or the plug end of an old Mega Drive pad cable)
- a USB lead and a phone charger to power the Pico

## Wiring

**Wiring diagram:** a print-quality pinout of the Pico 2 W, the level shifter and both views of the DB9 (console port and the end of your extension lead), so the plug isn't read backwards:

![Neo-Pool-MD Link Adapter wiring](wiring/npl_adapter_wiring.svg)

[SVG](wiring/npl_adapter_wiring.svg) · a 2400px PNG is produced by [`wiring/build_diagram.py`](wiring/build_diagram.py)

```
console port 2 (DB9)          level shifter            Pico 2 W
pin 1  D0  ------------------ HV1 | LV1 ------------- GP2  (pin 4)
pin 2  D1  ------------------ HV2 | LV2 ------------- GP3  (pin 5)
pin 3  D2  ------------------ HV3 | LV3 ------------- GP4  (pin 6)
pin 4  D3  ------------------ HV4 | LV4 ------------- GP5  (pin 7)
pin 9  TR  ------------------ HV5 | LV5 ------------- GP6  (pin 9)    the console's strobe, read
pin 7  TH  ------------------ HV6 | LV6 ------------- GP7  (pin 10)   our strobe
pin 5  +5V ------------------ HV  (the shifter's 5 V side, reference only)
                              LV  ------------------- 3V3(OUT) (pin 36)
pin 8  GND ------------------ GND ------------------- GND  (pin 3 or 8)
pin 6  TL  not connected (leave it unwired at both ends)
```

- **Six signal lines only:** D0-D3, TR and TH. TL (pin 6) is not used by this adapter; TR is the
  console's strobe (the Pico reads it), TH is the adapter's strobe (the Pico pulls it). Neither is a clock.
  The pins are fixed in `pico/main.c` (`PIN_D0` 2, `PIN_PEER` 6, `PIN_OURS` 7). Spare shifter channels
  stay unconnected.
- **Power the Pico from USB only.** Never join the console's +5V to the Pico's VBUS or VSYS, not even
  through a diode: two supplies must not feed each other, and the Pico W's Wi-Fi draws more than the
  controller port is meant to give. The console's +5V goes to the shifter's HV pin and nowhere else.
- Don't leave the Pico powered on USB for long with the console switched off: the shifter can leak a
  little 3.3 V back into the unpowered console's I/O chip.
- **Port 2 only.** The game's link code uses port 2 ($A10005 / $A1000B), where the link cable goes. Wiring
  to the Model 1 internal EXT port would need game changes and isn't supported.
- Like the consoles, the adapter only ever pulls a line low or lets it go; it never drives one high.
  The level shifter keeps the console's 5 V off the Pico's 3.3 V pins.
- The adapter does not answer the TH select line, so the game's pad check sees it as a link partner, and
  the pad code at power-on sees an empty port.
- Plug it into the console with the console switched off.

## LED

| | |
|---|---|
| off | no Wi-Fi (yet) |
| slow blink | reaching the message server |
| a blink every 2 seconds | ready, not paired: pair it in the browser page |
| a blink a second | paired, waiting for the other player's adapter |
| double blink | both adapters there: waiting for the consoles (LINK PLAY, one HOST, one JOIN) |
| triple blink | both consoles are HOST (or both JOIN): set one to the other on the LINK PLAY screen |
| on | linked |
| fast flicker | no settings: make its file in the browser page |

The USB serial port (115200) logs every stage: Wi-Fi, the message server (`MQTT CONNECT STATUS: 0`), the room
(`ROOM: in ...`), then once a second while something changes a `CONSOLE ...` line: this console's lines and role,
the other adapter and its console, whether this adapter is connected to its console (`armed`, link `BEACON` ->
`READY` -> `QUIET` -> `RUN`), frames checked good/bad and the link packets sent to / received from the other
adapter, with a `HINT:` when it is stuck.

## The browser page

Open `neopool_link.html` (online it's on the project's GitHub Pages; see below) in Chrome, Edge or Firefox.
First pick how you play: **Mega Drive** (with a Pico adapter) or **This browser** (the game runs in the
page; see `emu/README.md`; nothing to set up, so step 1 is only your name).

1. **Your adapter** (once): your name, Wi-Fi name and password, then "Make my adapter file". It saves
   `npl_adapter_<id>.uf2`. Hold the Pico's BOOTSEL button while you plug it into the PC; it opens as a drive
   called RP2350. Drag the file onto it, or use "Write it to the Pico" (Chrome and Edge). The Wi-Fi password
   goes into that file only: the page doesn't keep it or send it anywhere.
2. **Find a player**: everyone with the page open is a ball on the table. Click one to challenge them; they
   get "ACE wants a game". When they say yes, the page tells both adapters their room and the LEDs move on.
   Then on both Mega Drives: Options > LINK PLAY, one HOST and one JOIN.

The pairing stays until either player presses "End the pairing", so the page can be closed during play.
The Wi-Fi country (under More settings; it defaults from your browser's language, "Other / worldwide" if unknown) sets which
channels the adapter may use: a router on channel 12 or 13 needs the right country (UK: United Kingdom). It is stored in the
adapter file; adapter files made before this option existed simply use worldwide.

The adapter ID (under More settings) ties the page to your adapter; to use another computer, type the same
ID there. The page needs `npl_adapter.uf2` next to it; opened from a file on your PC, choose the firmware
under More settings.

**Privacy:** names, challenges and game packets pass through a free public server where anyone could read
them. Use a name you're happy to share. Wi-Fi details never leave your adapter.

## How it fits together

```
console A --port 2-- adapter A ==Wi-Fi== public MQTT server ==Wi-Fi== adapter B --port 2-- console B
                                              ||
                           browser page (player A)   browser page (player B)
```

- The adapters mirror their consoles: an adapter connects to its console only while the other adapter is
  in the room, both consoles are on their link screen, and one is HOST and the other JOIN. When a console
  goes away, or the internet connection drops, both adapters let go: the consoles see the link lost (in a
  game: not counted; in the lobby: back to waiting).
- Packets the other console sends before this one has connected (its HELLO and the host's setup) are kept
  by the adapter and passed on once it has.
- Server topics, all under `neopoolmd/v1/`:
  - `lobby/<player>`: a player's presence (retained; the page's last will clears it)
  - `inbox/<player>`: challenges and answers between pages
  - `adapter/<id>/status`: `1` while an adapter is connected, `0` when it isn't (retained, last will)
  - `adapter/<id>/room`: the room the page paired the adapter into (retained; empty for none)
  - `room/<room>/<id>`: what an adapter sends the other; each listens to `room/<room>/+`
- Adapter messages (`chan.c`): `[1][epoch]` then `S role present`, `R seq ack data` (one link packet) or
  `A ack`. Up to 16 unacknowledged, resent after 0.7 s; the other adapter counts as gone after 9 s of quiet.
- A browser player's adapter is the page itself: it publishes the same `adapter/<id>/status` and
  `room/<room>/<id>` topics as a Pico, so the other side can't tell the difference.
- Servers: EMQX `broker.emqx.io` (the default) or HiveMQ `broker.hivemq.com`, chosen under More settings.
  Both players must use the same one; changing it means making the adapter file again.

## Building the firmware and putting the page online

GitHub does it (`.github/workflows/adapter.yml`): every push that touches the adapter or the link code
builds `npl_adapter.uf2` (the run's artifact) and the browser emulator, runs the tests and publishes the
page with the firmware, the emulator and the game (`web/neopool.bin`, if it's there) next to it on GitHub Pages (in the repository's Settings > Pages, set Source to "GitHub Actions" once).
A tag `adapter-v1`, `adapter-v2`... also makes a release. By hand, with the Pico SDK 2.x and an Arm
compiler: `cmake -S adapter/pico -B build -DPICO_BOARD=pico2_w && cmake --build build`.

## Tests (on a PC)

- `tests/adapter_test.c` - two consoles playing whole games (9-ball 1+1, killer 2+2) through two simulated
  adapters and a server that loses, repeats and reorders messages; a console arriving 20 s late; both set
  to HOST (never linked); the server dropping mid-game (lost on both, not counted). Build line at the top.
- `tests/emu_test.c`, `tests/emu_wasm_test.mjs`, `tests/web_ui_test.py` - the browser version (`emu/README.md`)
- `node tests/web_test.mjs` - the page's lobby (two to five players, challenges, pairing, reloads, last
  wills, a server outage) against a test server; the settings block checked against `pico/config.h`
  through `tests/config_check.c`; the UF2 builder.
