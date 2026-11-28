Neo-Pool for Sega Mega Drive / Genesis
======================================

A complete port of the Neo Geo "Neo-Pool" English 8-ball game to the Sega Mega Drive
using SGDK.

What is included
----------------
- Full deterministic pool physics (fixed-point, 7 ft table proportions)
- English 8-ball rules (fouls, groups, ball-in-hand, break, black), plus 11 more game modes:
  US 8-ball, 9-ball, 10-ball, 7-ball, rotation 61, straight pool 14.1, one pocket, cut-throat,
  killer, 3-ball and practice (rules and sources: docs/RULES.md and "Game modes" below)
- Battery save: up to 10 saves, each a person or a CPU player with its own level, with their
  statistics, a passcode, and a master save; and the last settings
- Aiming with power, spin / English (top, draw, side) and curl (a raised cue: swerve / masse)
- Rolling stripes: the numbered set's striped balls turn as they roll
- Computer opponent that thinks over multiple frames
- Title screen, placement, aiming, shot resolution, frame end, pause menu, stats screen

The physics, rules, aim and CPU modules are the original plain-C code from the Neo Geo
version. Only the frontend (sprites, text, input, VBlank) was rewritten for the Genesis.

Controls
--------
Title     Up/Down: select a row, Left/Right: change it, A or Start: play
          Top row: the game mode (< 9-BALL >); the rows under it are that mode's options:
          English: BALL IN HAND ON/OFF, SHOTS AFTER FOUL 1/2, BLACK ON BREAK RESPOT/RE-RACK (the
          core's rules_config_t), OPPONENT; others: OPPONENT (2 PLAYERS / CPU EASY / NORMAL / PRO),
          PUSH-OUT, THREE FOULS, points/balls/lives/stroke limit, PLAYERS, CPU PLAYERS, CPU LEVEL
          B: saves and statistics. With saves made, A goes to WHO IS PLAYING? (Left/Right: a
          person's save or GUEST for a person's seat, a CPU save or the plain CPU for a CPU seat,
          A: play, B: back)
Saves     Left/Right: save slot (1-10), Up/Down: page (overall, fouls + v CPU, games 1/2, 2/2),
          A: on an empty slot make a save (PERSON or CPU and its level, then the name, then the
          passcode twice); on a save, its passcode opens EDIT (RENAME, CHANGE PASSCODE, CPU LEVEL,
          ERASE THIS SAVE with ARE YOU SURE?), B: back
Passcode  U D L R A B C: the code (4-6 presses), Start: done (with nothing typed: back)
Name      D-pad: move on the letter grid, A: type (< deletes, END finishes), B: delete,
          Start: done (saved straight away)
          OPTIONS > MUSIC: VOLUME and SOUND EFFECTS (HIGH / LOW / OFF), PLAY MODE (SEQUENTIAL /
          RANDOM), PLAY TIMER (1-4 minutes a song), LIBRARY (genres > songs: A or Left/Right switches a
          song ON/OFF, C plays it now). Saved when you leave the screen.
          OPTIONS > MEMORY: DELETE A SAVE (any save but the master), WIPE ALL SAVES; both ask
          ARE YOU SURE? and then the master's passcode.
Pads      Menus: pad 1. In a game each person plays on their own pad, detected at the start:
          one pad: everyone on pad 1; two pads: 2 people P1 pad 1, P2 pad 2; 3: P1+P2 pad 1, P3
          pad 2; 4: P1+P2 pad 1, P3+P4 pad 2; Team Player / EA 4-Way Play: person N on pad N.
          Every player's pad can pause at any time (CPU turns and other players' shots too): hold
          Start, or tap it when it has no other use (the shooter's tap picks the next ball). The
          pad that paused (or pad 1) works the pause menu; pad 1 also works the end-of-game screen.
Placing   D-pad: move the cue ball (hold B for fine steps), A: place
Aiming    Left/Right: aim (tap = one step of 1.41 deg, hold to repeat)
          Up/Down: power in 64 steps; tap = one step, hold to speed up (every other frame after
          10 frames, 2 steps a frame after half a second). Every shot starts at 25% (16/64).
          B + D-pad: spin / English (strike point shown on the cue ball icon). Every shot starts
          with a dead-centre strike: stun / stop on a straight shot, no follow-through.
          C + Up/Down: raise / lower the cue for curl, 4 levels (^1-^4 beside the spin ball; every
          visit starts level). With side on, the cue ball curls towards the side struck while it
          slides, then grips and runs straight: full side at ^4 swerves about 31 degrees, each
          level adds about 8 (any power). No side: no curl. The aim guide bends to show the path.
          Start (short tap): the next ball you may legally hit (nearest first)
          A: FINE AIM (cueing mode); A again: shoot. A short tap of B on its own: back to normal
          aiming (holding B for spin doesn't).
          While B or C is held the help line shows what they do.
          Call shot (10-ball, 14.1): the obvious pocket for the ball on is called for you (that
          pocket blinks with the ball's colour; HUD "CALL n > TM"); B + C: call the next pocket.
          Choosing another ball goes back to its obvious pocket.
          B + A: push-out (9/10/7-ball, on the shot after the break), as the second A press
          After a push-out or an uncalled ball (10-ball): A play on, C pass it back
Cut-throat group: after the first legal pot the potter chooses a group, Left/Right then A
          (the counts show the balls of each group left); the second player to pot chooses from
          the two left; the third gets the last.
Pause     Hold Start (half a second) at any time, or tap Start while the balls roll, the CPU
          plays or the cue ball is in hand: the game freezes and a panel shows
          RESUME / MUSIC / QUIT TO MENU (MUSIC only when pad 1 paused). Up/Down, A: choose; Start or
          B: resume. MUSIC: the title's OPTIONS > MUSIC in a bigger panel (volume, sound effects,
          play mode, play timer, now playing, LIBRARY > genre > songs: A or Left/Right on/off, C play
          it now); B: back a page, Start: straight back to the game; saved when you leave. The balls
          are hidden while it is open. Quitting asks again
          (NO, KEEP PLAYING / YES, QUIT) and goes back to the title; the game counts as
          abandoned for the profiles at the table (see Save and statistics).
Link play C: OPTIONS > LINK PLAY: a game on two consoles joined by a Zero Tolerance link cable (port 2 of
          both). Left/Right: THIS CONSOLE HOST or JOIN (one of each), until they connect. The host
          picks the MODE (with the rules as set on its own menu for that mode) and the SEATS (how many
          each console has: 2 for most modes, 3 for cut-throat, 2-4 for killer and 3-ball). Each
          console picks the players for its own seats (Left/Right): one of its saves (a person or a CPU
          save), a guest, or a CPU (easy / normal / pro). START: ready (START or B again: not ready);
          once both are ready the game starts on both. Both consoles must run the same build (NOT THE
          SAME BUILD ON BOTH CONSOLES otherwise). In the game each console plays only its own seats
          (its pads, its CPUs); the other console's players are marked * on the HUD. WAITING FOR THE
          OTHER CONSOLE shows if a player is held back for a moment. A pause on either console pauses
          both. At the end of a frame the host starts the next one (A); C: back to the menu on either.
          Statistics: each console records its own saves only. Quitting from the pause menu is an
          abandoned game for that console's saves; on the other console, and when the link is lost
          (no connection for 5 seconds), the game is not counted.
Link test C: OPTIONS > LINK TEST (debug mode only, see below): two consoles joined by a Zero Tolerance link cable in port 2 of both.
          Left/Right: THIS CONSOLE HOST or JOIN (one of each). Shows the port's lines (all 1 with nothing
          plugged in), WAITING / FOUND / CONNECTED, test packets sent and received (each one checked:
          WRONG should stay 0), BAD FRAMES (caught by the checksum and sent again), RECONNECTS and the
          speed. B: back (port 2 stays off until the next game start re-detects the pads). Plug the cable
          in with both consoles switched off. Safety: the link only ever pulls lines low (never drives one
          high), and it will not run while anything in port 2 answers the TH select line (a pad drives its
          lines high, so the two would fight): the screen shows UNPLUG THE PAD FROM PORT 2 and starts by
          itself once the port is clear. Checked on opening, then every second while not connected.
Demo      After 5 minutes with no button pressed on the title menu or the options screens (MUSIC,
          LIBRARY, MEMORY; not while a passcode, a name or an ARE YOU SURE? is on screen) the CPU
          plays on its own: a random mode (never practice, never the same mode twice running), 2-4
          CPUs at a random level, the mode's rules as last set on the menu. CPU saves take the seats
          first (at their own levels); seats left over get made-up CPUs. The result shows for 5
          seconds, then the next random game. Any button on any pad goes back to the title screen.
          A finished demo game counts in the CPU saves' statistics (and is saved); the one that was
          interrupted is forgotten (not an abandoned game, nothing kept). The remembered mode,
          settings and player choices are not changed. A demo game still going after 25 minutes is
          dropped and the next one starts.
Fine aim  Left/Right: nudge the aim by 1/16384 turn (0.022 deg); hold to repeat, speeding up
          (every 4th frame, then every frame, then 4 and 16 steps a frame)
          Start (tap): line up on the exact centre of the next legal ball (and back to normal aiming);
          Up/Down power, B + D-pad spin, C + Up/Down cue angle; A: shoot; a short tap of B: back
          to normal aiming (each visit starts in normal aiming)
          Extended guide: longer object-ball line and the cue ball's tangent (stun) line.
Readouts  (second HUD row, while aiming)
          AIM 123.45  aim direction in degrees, 0 = towards the rack, clockwise on screen
          CUT 22.41R  cut angle on the first ball the cue ball would hit, and the side (L/R)
                      the object ball goes off the aim line
          OVL 62%     ball overlap at contact: 100% full ball, 50% half ball (30 deg cut)
Frame end A: next frame (the break rotates), C: back to the title

Game modes
----------
Rules as implemented, with sources, are in docs/RULES.md. In short:
- English 8-ball: the original engine, untouched (`make -C tests` IDENTICAL, 944 scenarios).
- US 8-ball, 9-ball, 10-ball (call ball and pocket), rotation, 14.1 (call ball and pocket): WPA Rules
  of Play (wpapool.com/rules-of-play).
- 7-ball: Wikipedia "Seven-ball" with the WPA 9-ball fouls and push-out.
- One pocket: CSI/BCAPL rules and onepocket.org's rules.
- Cut-throat: the 2002 BCA/WPA cut-throat rules (as published on billiardsforum.com).
- Killer: pub rules (billiardsforum.com, thepoolhub.com, interleague.com) - a shot each, pot or lose a life.
- 3-ball: Wikipedia "Three-ball" and qbilliardshtx.com - fewest strokes, penalty stroke for a scratch.
- Practice: free play, no fouls, shots counted.
Simplifications: the obvious pocket is called unless you call another (WPA lets obvious shots go
uncalled); the baulk line is the head string; the CPU always plays on after a push-out; the table
balls are unnumbered (the HUD shows the ball on as an icon and number). Not done: bank pool, golf,
last pocket, Chicago, snooker.
Every mode can be played against the CPU (easy / normal = the original CPU / pro, with kick shots
when nothing is in sight), and the 3-4 player modes are hot-seat with any seats given to the CPU.

Save and statistics
-------------------
Battery-backed SRAM (declared in the ROM header: 0x200001-0x20FFFF, odd bytes). The save
(src/stats.c, about 2 KB, version 3) has a magic, a version, a sequence number and a Fletcher-16 checksum, and is
written alternately to two banks with a read-back check, so a power cut during a write keeps the
previous copy. It holds the last mode, music and settings of every mode, and 10 saves. Banks are 4 KB at SRAM 0
and 0x1000; saves from before version 3 are not read (the game starts fresh).
Each save is a PERSON or a CPU (with its own level, EASY/NORMAL/PRO: it plays any CPU seat at that
level and keeps its own statistics). Every save has a passcode of 4-6 presses of U D L R A B C,
chosen twice when the save is made; it is needed to edit the save (rename, change the passcode or
the CPU level) or erase it. Anyone can play as a save or put a CPU save in a game, and anyone can
read the statistics. The first save made is the MASTER: Options > Memory > DELETE A SAVE deletes
any other save with the master's passcode (not that player's), and WIPE ALL SAVES clears every save
and its statistics with the master's passcode (music settings and game rules are kept). The master
is removed only by WIPE ALL; after a wipe the next save made is the master. A forgotten master
passcode can only be undone by clearing the cartridge's save memory (for example in the flash cart
menu). Written
after every shot played by a profile, at the end of a game and on leaving a game.
Per profile: games played / won / lost and per mode (with the best: highest score in rotation, 14.1
and one pocket, fewest strokes in 3-ball, fewest shots in practice, else best run), win rate,
current and best winning streak, shots, balls potted, potting % (shots that potted a ball of yours),
best run, breaks, balls on breaks, break-and-runs, games won on the break, longest pot (inches),
safeties/misses and how often the opponent then failed, time at the table, fouls by kind (scratch /
in-off, no hit, wrong ball first, bad break, no cushion, three fouls), record against the CPU at each
level, push-outs, games against people, and abandoned games.
Abandoned games (quit from the pause menu after the break has been played) are counted on their own:
they are not in played / won / lost, do not break or extend a streak and are not in the CPU record;
the shots and time played in them do count. Quitting before the break counts nothing but the time.
Guests and CPU seats are not recorded.

Building
--------
See build-notes/BUILD.md. In short: `tools/setup_toolchain.sh` once, then `tools/build.sh`.
The ROM is out/rom.bin. Builds with SGDK v2.00 and GCC 14 (m68k-elf).

Boot splash
-----------
At power-on and reset a theSEGAshop splash ("Trick Shot", about 10.7 s) plays before the title: the
table lamp flickers on, the cue feathers and strikes, the cue ball goes three cushions lighting "the",
"SEGA" and "shop", cuts the 8-ball into the corner pocket, the pocket spits it out to land as the "o",
every pocket fires a coloured ball that lands in a row under the name, a wave runs along them, the name
shines, PRESENTS comes up and the table dims; then the whole scene rewinds like a tape and the lamp
flickers off to black. Start, A, B or C skips it (a quick fade). Its jingle is FM + PSG only (no PCM).
Code: src/splash.c. Art, timeline and jingle: tools/gen_splash.py -> res/splash_art.h, res/music/splash.vgm.

Graphics
--------
Title screen: converted from the original Neo Geo art pipeline by tools/gen_title.py (see below).
The game screens: no original Neo Geo art was supplied for them, so they are generated by tools/gen_gfx.py from the
physics table geometry (1 table unit = 1 pixel, as on the Neo Geo): the felt with lamp shading,
cushions whose noses and pocket jaws sit exactly where the physics puts them, wood rails with
sights, pockets, baulk line and black spot; true-size shaded balls (6.5 px, like the physics);
pot animation into the pocket. The VDP's shadow/highlight mode gives translucent ball shadows and
a light-on-the-cloth aim guide (dots to the first contact, ghost ball, object-ball direction).

Sound
-----
SGDK's XGM2 driver (Z80): FM + PSG music with 3 PCM channels mixed into the DAC. The music's drums
use PCM channel 1, sound effects channels 2 and 3 (and 1 too when the music is off).
- tools/gen_sfx.py -> res/sfx/*.wav: every effect synthesised (impact/modal synthesis, filtered
  noise, FM bells), no recorded samples (res/sfx/LICENSES.txt).
- Music: 91 original chiptune songs (FM + PSG only, no samples), 13 in each of 7 genres, plus the title music
  (GREEN BAIZE DREAMS, res/music/trance.vgm, title screen and menus only):
  - tools/gen_chiptunes.py: the engine (VGM writer, drums, bass, chords, arpeggio, lead, chord themes)
    and the hand-written house 1-12 and trance 1-12.  python3 tools/gen_chiptunes.py house trance
  - tools/gen_genres.py: Synth Pop, Lounge, Funk, Drum and Bass, Ambient (13 each) and house 13 and
    trance 13. Every song's FM instruments are generated for that song alone (family rules plus a
    per-song seed), and tempo, swing, key, mode, chords, drum pattern, bass and chord rhythm, arpeggio
    and melody are dealt per song so they change from song to song. COUNT sets how many per genre (songs past FIRST are dealt from a second hand, so adding songs never changes the earlier ones);
    tools/genre_levels.json holds each song's trims, set by ear-level measurement of the chip output
    against the approved house and trance songs: [carrier TL steps louder, modulator TL steps mellower,
    dB of lift from harder notes and louder PSG voices].  python3 tools/gen_genres.py
  - tools/check_songs.py checks generated songs (length, minute marks, clean drums, lead range).
  - Every song is a full 4:00, and the play timer offers 1, 2, 3 or 4 minutes. (NP_SHORT=1 writes only
    the first 3 minutes, looping into minute 3, if the ROM ever needs the space.)
  - The drums are clean on purpose: an FM kick, one snare on 2 and 4, 8th-note or offbeat hats, no
    fills, flams or ghost notes. Every minute ends on a held cadence, so a turn never cuts a phrase.
  - ROM budget: a real build with all 91 songs is 1,966,080 bytes (1.87 MB), so the songs take only about
    10 KB each once converted to XGM2. tools/xgm2_estimate.py is calibrated to that build. A cartridge maps
    4 MB without bank switching, which leaves about 2.2 MB, room for roughly 200 more songs. The library
    holds up to 128 songs (MUS_LIB_MAX, and the 16 bytes of ON/OFF bits in the save); going past 128 needs
    a bigger save block.
- tools/audio.sh renders previews from the ROM into audio-preview/ (WAV + MP3) with level checks;
  tools/mdshot has `wav FILE` / `wavend` for this.

Notes
-----
- Physics runs one step per displayed frame, as on the Neo Geo. While the whole rack is moving in a
  cluster just after a hard break a step can take longer than a frame (about 40-55 fps for the
  first two seconds); everything else runs at 60 fps.
- All maths is 16.16 fixed-point (no floating point).
- The CPU AI is the same multi-frame thinker from the original.

Enjoy!

CHANGES
-------
2026-11-27 - rolling stripes, curl, new aiming controls, music in the pause menu
- Tested on two real consoles (link cable) with the 2026-11-26 build: watching the other console's aim,
  the tall menu panel's bottom edge and the all-CPU auto-rack all work. Some menus have alignment
  issues still to look at.
- Rolling stripes (tested on hardware): the numbered set's stripes 9-15 turn as they roll, in 4 travel
  directions x 16 frames a turn (res/balls_roll.png, made by tools/gen_gfx.py gen_balls_roll from a
  striped sphere; the band is tilted 50 degrees off the travel line so it never hides at the rim).
  Each ball has its own VRAM tile, rewritten only when its frame changes (src/main.c roll_update).
  The turn follows the ball's roll vector, so it is tied to the distance rolled and a screw shot's
  back spin turns the stripe backwards while it slides; at most 3 frames a frame (fast balls spin at
  that rate). Frozen while paused or aiming. A racked ball looks exactly as before. Display only.
- Curl (swerve / masse): C + Up/Down raises the cue (4 levels). src/physics.c table_shot_curl, called
  straight after the strike, turns the raised cue's side into a sideways part of the roll vector; the
  cloth's sliding friction bends the path (a parabola) until the ball grips. Checked on the host build
  of physics.c: 8.5 / 16.7 / 24.2 / 31 degrees at the 4 levels with full side, the same at any power;
  a level cue is unchanged (CURL_MAX in physics.h tunes it).
- The aim guide follows a curled shot: the sliding part is worked out from the same strike (the physics
  on a scratch ball) and tested as 8 chords, then the straight run after it. Against the real shot it
  lands within 0.3 px sideways of the contact point. Recalculated only when the aim, power, spin, cue
  angle or balls change. The CUT / OVL readouts use the curve's last approach.
- LINK PLAY: the cue angle goes with the shot (NA_SHOT flag bits 1-3, push-out stays bit 0) and with the
  watched aim (bits 1-3 of byte 6), so the curve is the same on both consoles and the watching guide
  bends too. Both consoles need this build.
- New aiming controls: A goes into fine aim, A again shoots; a short tap of B leaves fine aim; Start
  (short tap, on release) picks the next legal ball and leaves fine aim; holding Start pauses as before
  (the ball doesn't change); C no longer picks the ball. New help lines, including ones while B or C
  is held.
- Pause menu: MUSIC (pad 1 only) with the title's music settings and library; saved on the way out.
- Checked here with a stand-in SGDK header (main.c compiles clean with -Wall -Wextra) and a host
  run of the real input code frame by frame; not yet built with SGDK or played on hardware.

2026-11-26 (Frankie) - after the first two-console tests
- CPU v CPU no longer gets stuck: when nothing has been potted for 6 shots, the CPU's safeties turn into
  firmer, off-centre break-up shots (and its kicks vary), so two CPUs stop repeating the same touch off a
  cushion until the stalemate rule re-racks. In 600 simulated games of every mode: no stalemates (there
  were 3 in 400 of 10-ball and 14.1 before). English 8-ball's CPU is unchanged. (src/cpu.c, modes.c)
- Cut-throat's groups are coloured: reds 1-5, yellows 6-10, blues 11-15, and named that way on screen.
- LINK PLAY: you can watch the other console's player line up - the aim guide, power bar, spin dot, the
  cue ball in hand and the called pocket move as they do (their CPU's chosen shot too). These are sent
  only when the link has nothing else to send and never affect the game (src/net.c: T_AIM; protocol 2,
  so both consoles need this build).
- Options > LINK PLAY's description fits the screen ("TWO CONSOLES: CABLE OR ADAPTER, PORT 2").
- Every seat a CPU: at the end of a frame the CPU racks the next one by itself after 5 seconds, game
  after game (A: at once, C: the title). In a link game the host's console does it.
- The tall menu panel (Music, Memory, the stats pages, LINK PLAY, LINK TEST, names and passcodes) has
  its bottom edge back: the label row moved up one and takes the separator's place.

2026-11-26 (Frankie) - LINK PLAY in a web browser, and three link fixes found with it
- adapter/emu/: the game in the browser page ("This browser"): Genesis Plus GX with a virtual link adapter
  in port 2, running the Pico's own bridge/channel code. Browser players and Mega Drive players play each
  other through the same lobby. Keys or a game controller; saves kept in the browser. GitHub builds it
  (WebAssembly) and publishes it with the page. Put out/rom.bin at adapter/web/neopool.bin to publish
  the game with it (every player needs the same build).
- src/link_md.c: the build id is now a quick checksum (no multiplies) worked out once at power-on. Before,
  opening LINK PLAY froze the game for about 6 seconds while it was worked out with __mulsi3.
- src/link.c: before the first good frame, the link now waits 90 frames instead of 30 (LINK_START_TIMEOUT).
  A console whose main loop runs below 60 Hz on the lobby screen counts its quiet frames more slowly than
  an adapter, and the adapter used to give up just before the console started.
- adapter/bridge.c: an adapter keeps counting its console as there while the link is quiet or starting
  (it used to drop it after 1.5 s and start over), and only says its console is there while it hears the
  other adapter, so a one-way internet failure ends the game on both sides.
- Tests: tests/emu_test.c (two emulators running the real ROM play LINK PLAY over a lossy server),
  tests/emu_wasm_test.mjs, tests/web_ui_test.py; tests/web_test.mjs covers the browser adapter.

2026-11-26 (Frankie) - the link adapter: a browser page instead of the relay
- adapter/web/neopool_link.html: one page, nothing to install. It makes each player's adapter file (name,
  Wi-Fi; no IP addresses) and is the lobby: everyone with it open appears as a ball on a pool table, click
  one to challenge, and on a yes both adapters are paired by themselves.
- The adapters now talk through a free public message server (MQTT, broker.emqx.io by default), so nobody
  runs a relay or opens router ports. adapter/chan.c numbers and acknowledges their packets, so lost or
  repeated messages don't matter. New LED code: a blink every 2 s = ready, pair it in the page.
- The adapter settings block is version 2 (adapter/pico/config.h): files from the old PC program won't
  load; make the adapter file again with the page. adapter/pc/ (the PC program) is no longer used.
- The workflow also publishes the page with npl_adapter.uf2 to GitHub Pages.
- Tests: tests/adapter_test.c now runs over a server losing, repeating and reordering messages;
  tests/web_test.mjs (Node) tests the page's lobby, its settings block against config.h
  (tests/config_check.c) and the UF2 builder.

2026-11-26 (Frankie) - the link adapter (Raspberry Pi Pico 2 W): LINK PLAY over the internet
- adapter/: plugs into port 2 in place of the link cable and plays the other console's part with the
  game's own src/link.c; two adapters pass the packets through a relay server. adapter/README.md has the
  parts, the wiring (through a level shifter), the LED codes and how it fits together. The game itself
  is unchanged.
- adapter/bridge.c (the logic, platform independent), adapter/pico/ (the firmware: core 1 the console port,
  core 0 Wi-Fi and TCP; settings in the last flash sector), adapter/pc/npl_link.py (the PC program: the
  relay, UPnP port opening, the settings merged into the firmware's UF2 and copied onto the Pico).
- .github/workflows/adapter.yml builds npl_adapter.uf2 on GitHub and runs the tests.
- tests/adapter_test.c: consoles through two simulated adapters and the relay (whole games, a late
  console, both HOST, the relay dropping); adapter/pc/tests/test_npl_link.py: the relay, the settings
  block, the UF2 builder. Not yet tried on real hardware.

2026-11-26 (Frankie) - LINK PLAY: a game on two consoles over the link cable
- src/net.c (platform independent): lobby (HELLO with the build, the host's SETUP, each console's SEATS
  with a ready flag, the host's GO) and the lockstep: every seat belongs to one console; each move (cue
  ball placed, shot, push-out decision, cut-throat group, next frame) is applied where it is made and
  sent; after it settles (a shot: the balls stop) both send a checksum of the game, the table and the
  breaker (net_hash), and neither makes the next move without the other's checksum for this one. A
  difference: the host sends its game+table+breaker (about 740 bytes) and the joiner takes it. Also
  PAUSE, QUIT, and a lost link (NET_LOST_FRAMES = 5 s).
- src/main.c: act_place / act_shot / act_decide / act_choose / act_next (made here: applied and sent;
  from the other console: net_apply), input and the CPU only for this console's seats, the waiting
  message, both consoles paused together, the end of the game from the other side (not counted), the
  resync, seat saves and names from the lobby, '*' on the HUD for the other console's players, and no
  pad re-detection in a link game (port 2 holds the cable).
- src/link_md.c: md_net, and the build id (a checksum of the ROM's code, up to _etext).
- src/title.c: Options > LINK PLAY (TS_NET), above LINK TEST.
- tests/net_test.c: two consoles simulated on the cable (drifting clocks), running the lobby and whole
  games of every mode except practice with the seats split 1+1, 1+2, 2+2 and 1+3, each console's seats
  played by the CPU: the tables are identical after every move, the winners are the same, each console
  records only its own saves; a forced desync is repaired from the host; the cable pulled for good ends
  the game on both; different builds are refused. Build from tests/:
  cc -O2 -std=gnu11 -I../src -o net_test net_test.c ../src/net.c ../src/link.c ../src/stats.c
     ../src/modes.c ../src/rules.c ../src/physics.c ../src/cpu.c ../src/aim.c
  (takes about 2 minutes). The title test covers the LINK PLAY screen with nothing plugged in.
- Not yet tried on two consoles.

2026-11-26 (Frankie) - link cable test (step 1 of network play)
- src/link.c: the protocol for two consoles on a Zero Tolerance link cable (pins 1-4 and 8 straight, 7 and 9
  crossed): open-drain only (a line is an input or driven low, never driven high), the 4 data lines a
  shared bus, each console's TR its strobe into the other's TH; a ping-pong of strobe toggles carrying
  nibbles; connect by present/ready lines (one HOST, one JOIN); framed packets [len][seq][ack][data][crc8],
  one at a time each way, resent until acked, kept over a reconnect. Platform independent; a Pico/ESP
  adapter on port 2 can play the other console's part later.
- src/link_md.c: port 2's registers; the link is serviced in the main loop after each frame's work until
  the VDP's vblank flag (link_md_idle), so it gets all the time the game does not use.
- Options > LINK TEST (src/title.c TS_LINK). Safety: link_md_device (src/link_md.c) reads port 2 with TH
  high and low; anything whose lines change (a pad, mouse, multitap) blocks the link until it is unplugged.
  The cable, another console and an empty port read the same both ways.
- tests/link_test.c: two consoles simulated as coroutines with drifting clocks, slow-rising lines, random
  frame loads: 6 normal runs (connect in about 1 second, about 400 bytes a second each way, nothing lost),
  heavy bus glitches (every bad frame caught, nothing wrong or repeated delivered), the cable pulled out
  and put back (reconnects, nothing lost), both set to HOST (never connect), one console leaving.
  Build: cc -O2 -std=gnu11 -I../src -o link_test link_test.c ../src/link.c (from tests/). The title test
  covers the LINK TEST screen with nothing plugged in.
- Not yet tried on hardware: the pull-ups on released lines and the cable's rise time are assumptions
  (SETTLE in src/link.c sets how long a read waits after a strobe edge).

2026-11-26 (Frankie) - important lines glow
- The notes and warnings on the Memory, Delete, Edit (master save) and ARE YOU SURE? screens are drawn
  with put_hi / put_centre_hi (src/title.c): amber-to-gold shimmer, a white sweep running diagonally down
  through them every 4 seconds, and a short dark stutter now and then. They use PAL3's font colours
  (12, 15), free on those screens because the ball ring is hidden; leaving for the menu puts the ring's
  colours back. Rows are only written when their text or the sweep over them changes.

2026-11-26 (Frankie) - flickering text on the Memory, Edit and Are You Sure screens
- draw_memory, draw_sure and draw_edit (src/title.c) blanked their text rows and then wrote the text
  back every frame, so the lines flickered on the TV. Every row is now written once a frame (so
  unchanged rows are not written at all). tests/title/title_test.c checks that a still screen
  writes no text rows on two frames running (13 screen states failed before, none now).

2026-11-26 (Frankie) - idle demo
- src/demo.c picks the games (platform independent); src/main.c runs them (idle timer, wake on any pad,
  next game after the result, statistics for finished games only, a 25-minute cut-off);
  title_idle_screen() in src/title.c says where the idle timer runs. Untested on hardware or in the
  emulator: built and checked on the host only (tests/demo_test.c, make -C tests demo: 4000 picks,
  60 demo games CPU v CPU on the real physics, all finished, people's saves and settings untouched).

2026-11-26 (Frankie) - saves
- 10 saves (was 6). A save is a person or a CPU player with its own level and statistics, which can
  take any CPU seat (WHO IS PLAYING? offers CPU saves for CPU seats). Every save has a 4-6 press
  passcode, needed to edit or erase it. The first save made is the master: Options > Memory deletes
  any save, or wipes them all, with the master's passcode, after an ARE YOU SURE?. Save version 3
  (older saves start fresh). A CPU save's level is kept from frame to frame (game_new_frame), and a
  person's record v CPU counts the strongest CPU at the table at that CPU's own level.
- tests/title/title_test.c drives the real title screen by button presses (make -C tests title).

2026-11-26 (Frankie) - the whole soundtrack
- 91 songs: 13 in each genre (House, Trance, Synth Pop, Lounge, Funk, Drum and Bass, Ambient). The five
  placeholder songs are gone (their library slots went to the first song of each new genre, so saved
  ON/OFF settings still line up). GREEN BAIZE DREAMS is the title music only. Every song is 4:00 and
  the play timer now goes up to 4 MINUTES.

2026-11-25 (Frankie) - pause from any pad
- Start on any human player's pad (pad 1 included) pauses at any time; the pausing pad or pad 1
  drives the menu. Only the shooter's tap toggles fine aim. Untested with 2+ pads / multitap.

2026-11-25 (Frankie) - pads per player
- Pad detection at every game start (JOY_getPortType; Team Player / EA 4-Way Play enabled with
  JOY_setSupport) and per-seat pads (see Controls). Menus stay on pad 1; CPU turns read pad 1 for
  pausing only. Multitap mapping untested (no multitap in the emulator harness).

2026-11-25 (Frankie) - music playlist
- All 7 tracks play as one playlist everywhere (title and games): each plays twice, then the next,
  HOUSE TRANCE POP LOUNGE FUNK DNB AMBIENT and round again, carrying on across menus and games.
  Title C: OPTIONS > MUSIC (src/title.c; settings in the save, src/stats.h music_cfg_t; playback in
  src/audio.c). The library table in src/audio.c lists every song with its genre: add new songs at the
  end (the saved ON/OFF bits are by position). Version 1 saves are upgraded (profiles kept; MUSIC OFF
  becomes VOLUME OFF). SOUND EFFECTS LOW plays quiet copies (res/sfx/low, tools/gen_sfx_low.py), as
  XGM2 has no PCM volume.

2026-11-25 (Frankie) - 4 more music tracks
- tools/gen_music.py: lounge (jazz, 100 BPM), funk (disco, 112.5 BPM), dnb (drum and bass, 180 BPM),
  ambient (75 BPM). The title's C button cycles HOUSE TRANCE POP LOUNGE FUNK DNB AMBIENT OFF.

2026-11-25 (Frankie) - CPU defaults, killer play-on, profile select, HUD counts
- New games default to CPU opponents at NORMAL: seat 2 in the 2-player modes, seats 2-3 in
  cut-throat and killer; practice stays solo. Saves from before get these defaults once
  (SETTINGS_REV in the save header; profiles and stats kept).
- Killer: after a pot or a miss the next player plays the cue ball from where it stopped; only a
  scratch (cue ball potted / off the table) gives ball in hand behind the line (and costs a life).
- Player select: profiles held by seats not played by a person in this game (CPU seats, seats beyond
  the player count, left over from an earlier game) were skipped as "taken", so only some profiles
  could be picked. Those seats are cleared before the select; duplicates keep the first seat.
- HUD: text and ball icons share BG_B's cells but had separate caches, and clearing the HUD did not
  reset the icon cache, so icons could stay missing or stale (counts not matching the table) after a
  new frame, re-rack or game. Each cache now invalidates the other's cell, the clear resets both, and
  the counts are always derived from the table.

2026-11-25 (Frankie) - call pocket, cut-throat choice, power and spin defaults
- 10-ball and 14.1: ball AND pocket are called (WPA). The obvious pocket for the ball on (from the
  ghost ball -> object ball direction) is called automatically and blinks on the table; B + C calls
  the next pocket; the HUD shows "CALL n > TL/TR/BL/BR/TM/BM". A ball potted in another pocket does
  not count (10-ball: the incoming player may pass it back; 14.1: no point, it is spotted). The CPU
  calls the pocket it aims at (on a safety, the obvious one).
- Cut-throat: groups are chosen, BCA open-table style. Pots on the break choose nothing; the first
  player to pot legally after it chooses a group, the second chooses from the two left, the third
  gets the last (automatic when only one choice is left). Choice panel in the message row; the CPU
  takes the group with the most balls left on the table. Max 2 CPUs (P1 is always a person).
- Power: 64 steps (was 8) with hold-to-speed-up; every shot starts at 25%. The physics input for
  the old steps is unchanged (step 8k = old step k, `_Static_assert` in main.c), so the CPU's power
  and the English 8-ball tests are as before (IDENTICAL 944). New 68-tile HUD bar (1 px per step).
- Spin: the centre of the control is now a dead-centre strike (stun / stop), not natural roll, and
  it is reset every shot. The CPU still picks its own strike points (natural roll, stun on
  near-straight pots when kicks are on): its shots are unchanged.
- B + C no longer opens the pause menu (it calls the pocket); hold Start, as before.
- tools/build.sh: rebuilds the resources when any file in res/ is newer (a regenerated hud.png was
  missed before).
- Screenshots: tools/shots-v3.txt (V01-V05: 25% power + centred spin, fine steps, spin moved, the
  called pocket blinking, B + C), tools/shots-cutthroat.txt (CT01-CT04: both choices, CPU picks).
- Tests: `make -C tests modes` 82 checks (cut-throat choice flow, called pockets).

2026-11-25 (Frankie) - game modes, save, statistics, pause menu
- 11 new game modes (src/modes.c/.h, docs/RULES.md), behind one game_t interface; English 8-ball is
  passed through to the untouched rules.c (`make -C tests` IDENTICAL, 944 scenarios). Racks for each
  mode (diamond, 4-row, hexagon, 3-ball triangle...), push-out with play/pass, called balls, three-foul
  rule, re-racks (14.1 continuous, stalemates after 40 dry shots), ball in hand anywhere/kitchen.
- Numbered balls: tools/gen_gfx.py makes res/balls_us.png (solids, white balls with a colour band for
  stripes, shrink frames) in their own palette; the cue ball looks as before.
- CPU (src/cpu.c): levels easy/normal/pro (normal is the original), legal-ball masks for every mode,
  one-cushion kick shots and stun when nothing is in sight, free ball-in-hand placement; English
  calls are unchanged (verified IDENTICAL). CPU-v-CPU: every mode finishes 20/20 on the host.
- Title: the menu's header row picks the mode; each mode's options below it; player select, a 4-page
  stats screen and name entry (src/title.c). The table shows the mode in the opening message.
- Save (src/stats.c, src/save_md.c, src/boot/rom_head.c): two-bank checksummed SRAM, 6 profiles, many
  statistics (see "Save and statistics"). Checksum without divides: a save costs about 2 frames.
- Stats and name entry use a taller panel (rows 7-22, built from the panel's own tiles), two aligned
  label/value columns, redrawn only when they change; leaving a game no longer leaves HUD text on the title.
- Pause menu (hold Start / tap Start when it has no other use / B + C): RESUME / QUIT TO MENU with a
  confirm; the game, CPU and physics freeze; replaces the old B + C quit prompt.
- HUD: 1-4 seats with names, scores, lives, groups as ball icons; "ON THE n"/"CALL n"/"BALL n/m".
  The HUD's game-state check is skipped while the balls roll (it cost ~4% of a frame on the break):
  break frame counts are now 55/82/100 game frames per 100 against 54/79/100 before.
- tools/mdshot: `sramsave`, `sramload`, `sramclear`, `reset`. New screenshot scripts:
  shots-modes.txt (M01-M12 menus, G01-G12 each mode in play), shots-pushout.txt (X01-X03),
  shots-save.txt + shots-save2.txt (S01-S11: name entry, player select, quit, stats pages, then the
  same stats after a reset and after a power cycle with the saved SRAM), shots-pause.txt (Z01-Z08).
- Tests: `make -C tests modes` (69 checks), `make -C tests stats` (23 checks: banks, power cut,
  version, statistics, abandoned games).

2026-11-24 (Frankie)
- Builds cleanly (0 errors, 0 warnings) with SGDK v2.00 + GCC 14.2 m68k-elf on Linux; toolchain
  setup, build and screenshot scripts in tools/, notes in build-notes/BUILD.md. Verified running
  in Genesis Plus GX (screens/).
- Core modules (physics, rules, aim, cpu, fixed.h, minifmt.h): unchanged. inc/string.h shim lets
  physics.c's <string.h> build under SGDK.
- Frontend fixes (src/main.c):
  - didn't compile against SGDK 2.x (VDP_setSprite with 6 args, missing cpu_state_t, stdint/bool
    clashes);
  - sprite link list: every sprite linked to 0, unused sprites parked on screen at (0,0); the list
    is now rebuilt front-to-back and terminated after the last sprite;
  - shot power: power*3 as 16.16 always clamped to full power; now 1/8 .. 8/8 (the CPU's steps);
  - spin: B+D-pad also turned the aim; spin range was 2x past the miscue limit (now its edge);
  - balls were 14 px circles on a table where they are 6.5 px, so touching balls overlapped;
  - the table was invisible (blank font tile on a black backdrop);
  - title text left on screen in game, longer strings left fragments, HUD redrawn every frame;
  - auto-aim distance overflowed 16.16 beyond ~180 px and could pick illegal balls; auto-aim and
    C now use the rules' nearest/next legal ball;
  - after a shot the next player wasn't re-aimed and the placement cursor wasn't reset;
  - aiming: one step per frame made single-step aiming impossible; tap = one step, hold repeats;
  - Start didn't start the game (README said it did); placement validity re-checked 3x per frame
    (placement screen ran at 30 fps).
- Graphics: generated table, balls, shadows, aim guide, HUD (power bar, spin indicator, players
  with remaining-ball icons, foul / turn / frame messages), pot animation, ROM header name.

2026-11-25 (Frankie) - speed, spin
- Core speed-up with bit-identical results (src/fixed.h, src/physics.c only; physics.h, rules.c,
  aim.c, cpu.c unchanged). Checked by tests/: the original core (tests/ref) and the new one run 944
  scenarios (breaks, random shots, CPU-vs-CPU frames, 408,404 physics steps), hashing the full table
  state after every step: identical on the host, and identical with the 68000 build (ROM compiler +
  flags, inline asm) run under the Musashi CPU core. fxcheck compares every fixed-point routine;
  isqrt was checked over all 2^32 inputs. No divergence, not even 1 LSB.
  - fixed.h: DIVU-based fx_div and isqrt (table estimate + one Newton step + exact correction),
    fx_mul skips zero partial products, table bit-length.
  - physics.c: friction skipped for resting balls; sort-and-sweep pair loop with exact early rejects
    and a 16-bit pre-filter (MULS.W), so resting/far pairs cost a few compares; cushion/pocket tests
    skipped for a ball that hasn't moved or been hit since its last check (same result); faster
    insertion sort; collision maths moved out of the loop.
  - 68000 cycles per physics step (break scenarios, 1,251 steps): average 126.6k -> 78.8k (-38%),
    worst 611k -> 362k, steps longer than one frame 396 -> 13 (a frame is 127.8k cycles).
- Frontend: HUD redrawn only when something on it changed; sprites written straight to the sprite
  cache. Frame rate through a break (game frames per second, Genesis Plus GX): was 24, 25, then 30
  until the balls stop; now 40, 55, then 60 (the first second or so of a hard break, when all 16
  balls are moving in a cluster, still drops frames).
- Spin: the centre of the spin control now means natural roll, the same as the CPU's shots and
  match_take_shot (top spin = SPIN_ROLL_TOP); the control maps radially from there out to the miscue
  limit, and the indicator dot shows the actual strike point (slightly above centre by default).
- Aim guide (ghost ball and object-ball direction) kept.
- Tests: `make -C tests` (host, original vs new), `make -C tests fxcheck`, `make -C tests m68k`.
  Bench ROM: `tools/build.sh EXTRA_FLAGS=-DNP_BENCH`; timing overlay: `EXTRA_FLAGS=-DNP_PERF`.

2026-11-25 (Frankie) - fine aim (cueing mode)
- Start toggles FINE AIM while aiming: the aim moves in 1/16384-turn steps (0.022 deg, 64 per normal
  step of 1.41 deg; at 200 px that is 0.08 px against 4.9 px), tap = one step, hold accelerates.
  C lines up on a ball's exact centre. Power, spin and shooting work as in normal aiming.
- Calibrated readouts on a second HUD row: AIM (0.01 deg), CUT angle and side, OVL (ball overlap %),
  from the exact 16.16 geometry. Fine mode also draws a longer object-ball line and the tangent line.
- src/fineaim.c + generated src/sin16k.h (tools/gen_sintab.py): a 16384-step direction table whose
  every 64th entry is the core's 256-step table, so normal-mode aiming and shots are bit-for-bit as
  before (tests/aimcheck.c checks all 256). No core change: the core takes the direction as a vector.
  The CPU is unaffected. The readout row redraws on its own (never in the same frame as the rest of
  the HUD), so aiming stays at 60 fps in both modes; screenshots 01-14 are pixel-identical to before
  apart from the two bottom HUD rows.
- tools/mdshot: `trace` can hold buttons; screenshots 15-19 (normal vs fine aim).

2026-11-25 (Frankie) - Neo Geo title screen
- The title is now a port of the original's (reference/neogeo-src, supplied by Daniel), in src/title.c:
  - ring: draw_title()'s code: 16 balls (cue, 7 red, 7 yellow, black, in id order) a sixteenth of a
    turn apart on a 138 x 84 px ellipse round (160, 104), turning clockwise 1/256 turn every 2 frames
    (one turn in 8.5 s), each with its shadow sprite behind it at the same x-7, y-7. 32 16x16 sprites,
    at most 8 on a line (tests/ringcheck.c), so nothing is ever dropped;
  - logo 'NEO-POOL' with its 40-frame zoom-in (the Neo Geo's sprite shrink, pre-rendered on BG_A) and
    the chrome ramp cycling every 3 frames; neon studs/border pulsing every 4 frames (animate_palettes());
  - menu: draw_text()/setup_input()'s rows and strings; LEFT/RIGHT change the core's rules_config_t
    (ball in hand, shots after foul, black on break) and the opponent; the match starts with them
    (it used to ignore the menu and always use rules_config_default). The original's bottom LOAD row
    (a CPU-load debug meter) is left out. Shadow/highlight mode is off on the title, back on in game.
- tools/gen_title.py -> res/title_art.h (+ res/title_preview.png): runs the original make_art.py's
  background painter unchanged, takes the ball, shadow and logo tiles from its pool.gif (and re-renders
  the logo with Poppins Bold to confirm they match), palettes from art.h, the fix-layer font from
  unscii8 (res/fonts, public domain, as ngdevkit's base-srom-text-shadow) with its +1,+1 shadow.
  Converted to 3-bit MD colour: background in 2 palettes (+ animated neon slots), logo + text in 1,
  balls + shadows in 1. Deterministic.
- Screenshots T01-T12 (zoom, ring, each option changed, match start) and screens/title-comparison.png
  (original vs port, same ring phase). Core unchanged: `make -C tests` IDENTICAL, aimcheck, fxcheck OK.

2026-11-25 (Frankie) - sound effects and music
- The Neo Geo original had no sound (ngdevkit's empty sound driver), so the hooks are new (src/audio.c):
  - cue strike: 3 by power (human and CPU shots); ball-ball click: 5 by impact speed; cushion/jaw
    thud: 3 by impact speed; pocket drop: 2 (alternating), then the ball rolling down the return;
    foul cue; frame-win jingle (the music ducks under it); menu move / change / select.
  - contacts come from a read-only sound hook in the core: physics.c notes the hardest ball-ball and
    cushion impact speeds of each step in a global outside table_t (two compares per contact). No
    result changes: `make -C tests` IDENTICAL, `make -C tests m68k` M68K-IDENTICAL (944 scenarios).
    At most one click and one cushion sound a frame, one PCM start a frame, channel stealing by
    priority, so the break never floods the two effect channels.
- Music: house "Corner Pocket" (120 BPM, 1:36), relaxing trance "Green Baize Dreams" (128.6 BPM,
  1:45), pop "Rack 'Em Up" (112.5 BPM, 1:34), all original; FM bass/pads/plucks/leads with my own
  patches, PSG arps/echo/harmony, sampled drums (synthesised, one pre-mixed sample per beat).
  Title: the selected track loops (TRANCE by default; C changes it). Music at 72% FM / 70% PSG.
- Frame rate: physics bench 825 -> 828 sub-ticks per step with the hook. Break (game frames in each
  second after a hard break, Genesis Plus GX): 39, 36, 60 before -> 37, 32, 57, then 60 as before;
  the remaining cost is the XGM2 driver running (the same with the music off), elsewhere 60 fps.
- Screens: only the title's bottom row changed (music choice); 03-19 pixel-identical.

## Debug mode
On the main menu, pad 1, after the 2nd ball of the ring has gone and before the 3rd goes: UP, DOWN, LEFT,
RIGHT (again to turn it off; it never survives a power off). "DEBUG" shows on the menu. It shows
OPTIONS > LINK TEST and lets the computer take the first seat (P1 locally, each console's first seat on
LINK PLAY). Without it the first seat is always a person or a guest and CPUs only fill the other seats.
src/title.c: debug_mode, debug_code(), p1_person(). Test: tests/title/debug_test.c.

## Menu layout notes
The title's text is placed to the pixel: BG_A is scrolled 2 px down so every line has a gap under the
header bar; the header (up 4) and the footer rows 25/27 (up 2) use shifted copies of the font to cancel
it (src/title.c BODY_DROP). Text in the panels must stay within columns 3-34 of a line (the box's
inside); the header within 6-31 (between the bar's rivets). STATS and OPTIONS are rows of the main menu
(B and C no longer jump there). The pause menus use a framed panel (src/main.c panel_draw), with a
glint on the selected item and sparkle sprites round the frame.
