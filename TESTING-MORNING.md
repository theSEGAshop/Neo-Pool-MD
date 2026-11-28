# Neo-Pool MD - things to test (written 27 Nov 2026, overnight)

Nothing below could be built or run in the cloud (no SGDK there). Every changed file passed a
syntax check against the project's host stubs, and the save still fits its SRAM bank (2136 of 4096
bytes). Build as normal from `N:\neopool-md`, then work down the list.

**Saves start fresh with this build** (the save layout grew: rankings, link stats, the intro flag).

## From earlier tonight (graphics / HUD)

- [ ] Argyle carpet down the table's sides; cyan-trimmed HUD panels top and bottom; check the carpet
      strips aren't lost to the TV's overscan.
- [ ] Round pockets (corner and side) look right at normal size; a ball sitting on the black lip just
      before it drops doesn't look odd.
- [ ] Rounded wooden frame corners, and the table's shadow on the carpet.
- [ ] New power bar (green -> red sweep, gloss, ticks).
- [ ] Labels (POWER, AIM, CUT, OVL) in cyan, values in white.
- [ ] Highlight text glows (P1 marker/name, FINE AIM, pause selection).
- [ ] Cue-lift picture: flat cue at level 0, tilts up for 1-4 (C + up/down on a 3-button pad).
- [ ] The red strike dot sits correctly on the spin ball (it moved to columns 17-18).
- [ ] OVL and the bottom-line prompt never overwrite each other: go in and out of aiming, fine aim,
      ball in hand and the pause menu.
- [ ] Pause menu: RESUME / CONTROLS / PLAYERS / MUSIC (pad 1 only) / QUIT TO MENU; the box is taller.
      MUSIC's B goes back to the MUSIC row.

## Item 1 - Rankings (stats page 5/5)

- [ ] Two saves play each other: both get ranked games; the winner's WON goes up.
- [ ] A CPU save in a CPU seat counts as a save; an unsaved CPU or practice doesn't count.
- [ ] Fewer than 5 ranked games shows "--"; 5+ gets a place; order is by win %.
- [ ] The save you're viewing shimmers in the table.

## Item 2 - LINK row (stats page 4/5, where PRACTICE was)

- [ ] After a finished LINK PLAY game, both consoles' saves show LINK played / won / lost.
- [ ] A disconnect or a quit doesn't add a link game.

## Item 3 - QWERTY name entry

- [ ] Rows: 1-0, QWERTYUIOP, ASDFGHJKL, ZXCVBNM, then SPACE / DEL / END. It opens on Q.
- [ ] UP/DOWN lands on the nearest key; LEFT/RIGHT wraps; B still deletes; START still finishes.

## Item 4 - PLAYERS page (pause menu)

- [ ] Each seat with its pad: PAD 1 / PAD 2, 4-WAY PAD n (EA 4-Way), TEAM PLAYER A-D, COMPUTER,
      OTHER CONSOLE (link). ", 6-BUTTON" after a 6-button pad. "PAUSED FROM ..." line.
- [ ] Try with the EA 4-Way Play: are the pad numbers the right way round?

## Item 5 - 6-button pads (SGDK detects them itself)

- [ ] Plug in a 6-button pad: the PLAYERS page says 6-BUTTON. (If it doesn't, SGDK isn't
      detecting it - tell me and I'll switch detection on explicitly.)
- [ ] Aiming: X + d-pad = spin, Y + up/down = cue lift, C = next ball, MODE = pause (and closes
      the pause menu), Z = call another pocket (call-shot games).
- [ ] 9 / 10 / 7-ball, shot after the break: prompt says "Z+A: PUSH-OUT" and Z + A plays a push-out.
      On that one shot, Z doesn't change the called pocket (B + C still does).
- [ ] B, B+A, B+C and START still work on a 6-button pad as they do on a 3-button one.
- [ ] Pause menu CONTROLS page shows the 6-button layout when opened from a 6-button pad.
- [ ] A 3-button pad behaves exactly as before.
- [ ] Watch for MODE-press oddities on 6-button pads on the multitaps.

## Item 6 - "How saves work" screen

- [ ] Fresh save: first B from the main menu shows HOW SAVES WORK 1/2, buttons dead for 2 seconds
      ("PLEASE READ..."), then A: NEXT PAGE; page 2 also waits 2 seconds, then A goes to the saves.
- [ ] It never shows again after that (also after a power cycle).
- [ ] "WRITE YOUR PASSCODES DOWN!" shimmers.

## Item 7

Left as an idea (your choice): carpets via the Wi-Fi adaptor, or a ROM pack builder in the
browser page.

## CPU aim fix (27 Nov, morning)

The CPU aimed by plain ghost-ball geometry, which ignores throw and the slight overlap at which the
physics registers a contact - every pot left a degree or two thin, so about 4 in 10 easy pots missed
even with perfect aim. It now tries its chosen pot on a scratch table (cue ball and object ball only)
up to the moment they meet and turns the aim until the object ball leaves along the pocket line.
Also fixed: the aim error for NORMAL and PRO was being rounded to nothing.

Host tests on a spread of open pots: EASY ~50% potted (was 16%), NORMAL ~78%, PRO ~87%
(both were 62%). All 83 game-mode checks pass; CPU v CPU games all finish.

- [ ] CPU now pots near-straight and moderate cuts reliably; the three levels feel different.
- [ ] "CPU THINKING..." lasts a little longer (usually ~0.2 s more, at most ~0.7 s). No stutter.
- [ ] No stray ball-click sounds while the CPU thinks.
- [ ] CPU v CPU / idle demo: fewer cushion-banging stalemates.

## CPU levels: BEGINNER / EASY / NORMAL / PRO (27 Nov)

The old EASY is now BEGINNER, the old NORMAL is EASY, the old PRO aim is NORMAL (the new default),
and PRO is NORMAL's aim plus new shots:
- **Position:** each pot is tried with follow, stun and screw on a scratch table, played out, and the
  one that leaves the best next pot without scratching is used. (Host tests: scratches 19 -> 6.)
- **Curl:** when a ball partly blocks the line, it raises the cue (level 4) with side and swerves round
  it. (Host tests: 43 of 44 curls potted.) A ball dead in the middle of the line can't be curled round
  with the game's curl strength, so it banks or plays safe instead.
- **Banks:** one-cushion banks when there's no direct pot, checked by playing them out first.
- **Push-outs:** in 9 / 10 / 7-ball, with nothing to pot after the break, it pushes out to leave a
  middling cut. After YOUR push-out, PRO plays on only if there's a decent pot, otherwise passes it back
  ("CPU PASSES IT BACK"). The other levels always play on, as before.

Host tests: all 95 game-mode checks pass (CPU v CPU at NORMAL and at PRO, every game finishes);
demo and stats tests pass. Pro fouls about a third as often as NORMAL.

- [ ] Menus show BEGINNER / EASY / NORMAL / PRO (opponent option, CPU level, CPU saves).
- [ ] Stats page 2 shows four V CPU rows.
- [ ] PRO's think time: about 2 s typically, up to ~5 s. **Watch for animation stutter while PRO thinks**
      - the trial runs share each frame with the game; if it stutters, tell me and I'll lower the
      simulation budget per frame (REF_BALL_FRAMES in cpu.c).
- [ ] PRO curls (you'll see the cue-lift picture isn't shown for the CPU, but the ball swerves).
- [ ] PRO push-outs show " PUSH-OUT" and the game offers you play on / pass back.
- [ ] Your push-out against PRO: sometimes "CPU PASSES IT BACK".
- [ ] Link play with a PRO CPU seat: both consoles stay in step.

## CPU: one test per shot, and learning (27 Nov, later)

Replaces the "tries until it works" testing above (that was cheating). Every CPU now gets ONE test of the
shot it has chosen on a scratch table, then must play:
- It corrects its aim once from what the test showed, and folds the error into what it has learned
  ("this kind of cut at this pace comes off about this thin"). Its first guesses improve as it plays.
- A CPU save keeps what it has learned with the save (survives power-off); CPUs without a save learn
  per level for the session. Saves reset again with this build (the save grew to 3256 of 4096 bytes).
- PRO reads position like a player (tangent line, follow / screw), plays its one test out to the end,
  and if the cue ball went in, changes spin for the real shot without testing again. Its curls are
  planned from the same curve the aim guide shows you; banks from the cushion's mirror image.

Host tests (one test each): BEGINNER ~52%, EASY ~77%, NORMAL ~83%, PRO ~80% potted on open pots,
PRO scratching about a third as often as the others; PRO curls 44/57 potted. First-guess error drops
about 17% with learning. PRO's extra think time ~0.5 s. All game / stats / demo tests pass.

- [ ] The CPU still pots well at NORMAL / PRO and misses more at BEGINNER / EASY.
- [ ] Make a CPU save, play it for a while: it should get a little sharper over games.

## MINI GAMES (pause menu) - added 27 Nov 2026 afternoon

Pause menu has a new item, MINI GAMES (between MUSIC and QUIT TO MENU; the pause box is a row taller).
20 games, all on the real pool physics, nothing saved. Rules engine: `src/mini.c` (host-tested:
`make -C tests mini` plays every game CPU v CPU for 24 seeds, twice each, and checks they end and replay
identically). Front end: `src/mini_md.inc` (included by main.c). Couldn't be built in the cloud, so:

- [ ] Someone pauses and walks off: any other person's pad at the table takes the pause menu over with a
      press (that first press only takes over; MUSIC shows only on pad 1). Their pad then drives MINI GAMES,
      and every person's pad can drive the mini-game menus.
- [ ] Pause -> MINI GAMES -> the WHO'S PLAYING screen: each seat PLAYS / CPU (4 levels) / SITS OUT with L/R;
      extra seats can be CPUs. B goes back to the pause menu. Fewer than 2 players: buzz.
- [ ] The list (two columns, 20 games + RANDOM + BACK TO POOL), rules under the cursor, session WINS line.
- [ ] Each game's intro panel, then play. Everyone-at-once games: each person aims on their own pad
      (L/R aim, hold C for fine, U/D power, A lock in, B unlock); a shared pad does its seats one after
      another. The aim dots reach about as far as the ball would roll. 25-second clock (40 in turn games).
- [ ] BACK TO POOL puts the pool game back exactly as it was (balls, HUD, which ball set, music carries on).
- [ ] Hold START in a mini game: RESUME / END THIS GAME / BACK TO POOL.
- [ ] Sprites: 4 aim lines + rings + 16 balls + shadows - watch for flicker on busy rows.
- [ ] Rolling stripes and pot animation in the mini games, then again back in an English 8-ball game
      (the red/yellow set must come back).
- [ ] LINK PLAY: the console that opens MINI GAMES leads (seats, picks); the other follows and shows
      "THE OTHER CONSOLE IS CHOOSING". Commits go in seat order. A shot still rolling: "FINISH THE SHOT FIRST".
      Back to pool: both consoles carry on the pool game. Needs both consoles on this build.
- Games: SUMO, BULLSEYE, LAG RACE, CHICKEN, HUNGRY POCKETS, BOWLING, POOL GOLF, HOT POTATO, ZOMBIES,
  BREAK KING, PICK A POCKET, TRICK SHOTS (12 layouts, each proved makeable by a search on the real physics:
  `tools/tricks_src.py`, `tools/gen_tricks.py`, `tests/mini_test tricks`), CURLING, KING OF THE HILL,
  CUSHION CALL, LONG POT LADDER, MINEFIELD, POT LUCK, CANNON, JACK ATTACK.
- Core change: `physics.c` now records which balls struck each other (`phys_touch`, like the sound hook:
  written, never read by the simulation). `make -C tests` output is byte-identical to before.

## Evening 27 Nov 2026
- [ ] Fine aim (first A): the cue stick slides in from off screen along the aim line, draws back as power
      goes up, follows the aim. Tap B: it slides back out. Shoot: it jabs into the ball, then slides away.
      If the build stops with "VRAM: too many tiles", tell Claude (the cue added 27 tiles).
- [ ] New CPU save: DEMO GAMES PLAYS / STAYS OUT (also on its edit screen); a STAYS OUT CPU never sits in the demo.
- [ ] Main menu: STATS and OPTIONS are the last two rows (up/down + A); B and C still work as shortcuts.
- [ ] Music: LIBRARY marks the playing song's genre with *; a new save defaults to RANDOM play.
- [ ] Music volume LOW: start a song and check every part drops (the volume now goes in before the song).
- [ ] Mini games: end page B goes straight back to pool; intro page shows HOLD START: PAUSE.

## Rewards (neo-pool-md-link) - 27 Nov 2026 night
20 rewards (4 table colours, 6 skins incl. NEO-POOL MD, 6 cues, 5 carpets... see tools/gen_items.py for the
milestones) plus the private theSEGAshop skin (an item file only you have: load it on the page with
"Load an item file"; it goes to the master save). Items live in the save memory after the save banks
(24 KB on a 32 KB cart; the game checks the size first and never touches the saves).
- [ ] Options > REWARDS (4th item): "WAITING FOR THE LINK PAGE...". On the link page, step 3 "Send my
      rewards" (not while paired in step 2). Browser mode first (no hardware): the game in the page,
      Options > REWARDS, then the button. Saves listed with what they've earned; items arrive one by one.
- [ ] A save > MY ITEMS: TABLE / CUE / CARPET, left/right through what that save owns (STANDARD = the
      game's own). Start a game with that save in seat 1: its table and carpet show; its cue in fine aim.
      Each player's own cue when it's their turn.
- [ ] Pause and unpause, mini games and back: the skin picture and carpet stay (they're redrawn too).
- [ ] Demo games: the master's items, picked at random each game.
- [ ] Erase a save: items only it owned disappear. Memory > WIPE ALL: every item goes.
- PC tests: tests/items_test.c (store), node tests/web_gift_test.mjs (page <-> game code, and the page's
  channel against adapter/chan.c over a lossy server). Regenerate items: python3 tools/gen_items.py.

## Debug mode - 27 Nov 2026 late
Main menu, pad 1: leave the pads alone until the 2nd ball of the ring has gone (about 38 s), then before
the 3rd goes (about 56 s) press UP, DOWN, LEFT, RIGHT (each within 3 s of the last). The same again
turns it off; power off always does.
- [ ] Too early (0 or 1 ball gone) or too late (3 gone): nothing. Wrong order: nothing.
- [ ] No press is ever eaten: any other press (or 3 s gap) voids the code and works as normal; to try
      again, leave the pads until the 2nd ball has gone again.
- [ ] On: "DEBUG" beside PRESS A TO START; the menu is exactly as it was before the code's UP.
- [ ] Options: LINK TEST only in debug, as the last row. Off: MUSIC, MEMORY, LINK PLAY, REWARDS.
- [ ] Debug, 2-player modes: OPPONENT goes on past CPU PRO to 2 CPU BEGINNER..2 CPU PRO (P1 the computer).
      Cut-throat / killer / 3-ball: CPU PLAYERS can reach every seat.
- [ ] Debug off again: any 2 CPU / all-CPU setting goes back to P1 a person (also after a power cycle).
- [ ] LINK PLAY, not debug: each console's first seat only offers a guest or a person's save (no CPU,
      no CPU save); the other seats still can. Debug: the first seat can be a CPU too.
- PC test: tests/title/debug_test.c (55 checks).

## Menus and the pause panel - 28 Nov 2026 early
- [ ] Title menus: the header text sits centred in its bar; every line under the bar has a small gap
      above it (2 px lower than before); the bottom lines (UP/DOWN SELECT, B BACK) haven't moved.
- [ ] No line pokes past the box on any menu: LINK PLAY, LINK TEST, a CPU save's stats (its level is now
      on the page label), the player select with long CPU names, the new-save and edit pages.
- [ ] Save info pages: 3 pages, all inside the box.
- [ ] MEMORY: the yellow lines never go dark (the flicker now flashes bright instead).
- [ ] Main menu: B and C do nothing; STATS and OPTIONS open from their own rows.
- [ ] Pause (hold START): a gold-framed panel with a header band, the selected item on a bar with a
      white glint running along it, sparkles twinkling round the frame. Up/down moves the bar.
      CONTROLS / PLAYERS / MUSIC pages and QUIT THIS GAME? use the same panel. Resume: the table comes
      back cleanly (no frame left behind).
- [ ] Mini games: the setup / pick / results pages and their own pause use the same panel and
      sparkles; back in the game nothing is left on screen.
- PC test: tests/title/debug_test.c (57 checks).
