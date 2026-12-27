/* Title screen: a port of the Neo Geo original's (reference/neogeo-src/main.c draw_title / draw_text /
 * setup_input / animate_palettes), with its art converted by tools/gen_title.py. */
#ifndef TITLE_H
#define TITLE_H

#include "stats.h"

/* pad bits (shared with main.c) */
#define K_UP    0x01
#define K_DOWN  0x02
#define K_LEFT  0x04
#define K_RIGHT 0x08
#define K_A     0x10
#define K_B     0x20
#define K_C     0x40
#define K_START 0x80
/* 6-button pads only (X, Y, Z, MODE): main.c gives them their own jobs while aiming and pausing */
#define K_X     0x100
#define K_Y     0x200
#define K_Z     0x400
#define K_MODE  0x800

/* Sets up the VDP for the title (shadow/highlight off, its own tiles, palettes and planes) and
 * restarts the ring and the logo zoom. The caller reloads the game graphics afterwards. */
void title_enter(void);

/* One 60 Hz title frame. The menu picks the game mode (the header bar) and edits that mode's options in
 * sv->cfg[sv->mode]; B opens the profiles/statistics screens (name entry included), and before a game
 * the player-select screen fills sv->seat_profile. Returns TRUE when the game should start. */
bool title_frame(u16 pressed, save_t *sv);

/* The idle countdown (frames untouched so far, frames before the demo): the ring of balls thins out as it
 * runs - the hidden demo timer. */
void title_idle(u16 idle, u16 total);

/* DEBUG MODE (title.c): unlocked by a code on the main menu, off again at power off */
extern bool debug_mode;

/* TRUE on the screens the idle demo may start from (the main menu and the options screens) */
bool title_idle_screen(void);

#ifdef NP_LINKDBG
#include "savetest.h"
extern savetest_t svt;                    /* SAVE TEST (title.c) */
#endif
#endif
