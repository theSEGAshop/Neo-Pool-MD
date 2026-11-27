/* demo.h - the attract demo (platform independent, integer maths only).
 *
 * After 5 minutes with no buttons pressed on the main menu or the options screens, the computer plays
 * games on its own: a random mode (never practice, never the same mode twice running), every seat a
 * CPU. CPU saves (but not those set to stay out of demo games) take the seats first, in a random order; any seats left over get made-up CPUs at a
 * random level. The mode's own rule options are the ones last set on the menu; the demo never changes
 * the remembered settings (save.mode, save.cfg, save.seat_profile). The front end (main.c) keeps the
 * statistics: a finished game counts for the CPU saves at the table, an interrupted one is forgotten. */
#ifndef DEMO_H
#define DEMO_H

#include "stats.h"

#define DEMO_IDLE_SECONDS 300            /* 5 minutes on the menu or options with no button pressed */
#define DEMO_RESULT_SECONDS 5            /* the result stays on screen before the next game */
#define DEMO_GAME_MAX_SECONDS (25 * 60)  /* a game still going after this is dropped (no statistics) */

typedef struct {
    game_config_t cfg;                   /* mode, seats, every seat a CPU */
    uint8_t seat[GM_MAX_PLAYERS];        /* the CPU save in each seat, 0xFF = a made-up CPU */
    int8_t  level[GM_MAX_PLAYERS];       /* each seat's CPU level (a save's own level), -1 for no seat */
} demo_game_t;

/* Picks the next demo game. `last_mode` is the mode just played (-1 for none); `rng` is any seed,
 * advanced by the call. */
void demo_pick(const save_t *sv, uint32_t *rng, int last_mode, demo_game_t *out);

#endif
