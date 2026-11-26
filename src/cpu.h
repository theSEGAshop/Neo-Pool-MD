/* cpu.h - computer opponent for Neo-Pool (platform independent, integer maths only).
 *
 * The CPU picks a shot the way a decent club player would: for every ball it is allowed to hit
 * and every pocket it works out the "ghost ball" position (where the cue ball must be at the
 * moment of impact to send the object ball at the pocket), rejects shots with a bad cut angle,
 * a blocked line, or a ghost ball that does not fit on the table, and keeps the best-scoring one.
 * If nothing can be potted it plays safe: the nearest legal ball, gently.
 *
 * Thinking is split into small steps so the game loop can run one step per frame instead of
 * stalling the 68000 for several frames:
 *     cpu_begin(...);  while (!cpu_think(...)) { draw a frame };  cpu_get_shot(...);
 */
#ifndef CPU_H
#define CPU_H

#include "rules.h"

typedef struct {
    fx dx, dy;        /* aim direction (not necessarily unit length) */
    fx power;         /* 0..FX_ONE, as match_take_shot_spin expects */
    fx side, top;     /* strike point on the cue ball, fractions of its radius */
} cpu_shot_t;

#define CPU_MAX_TARGETS 14
#define CPU_POCKETS     6

typedef struct {
    uint8_t  targets[CPU_MAX_TARGETS];   /* legal object balls */
    int      n_targets;
    int      step;                       /* next step to run */
    int      steps_total;
    bool     done;
    bool     have_pot, have_fb;
    int      pot_score, fb_score;
    cpu_shot_t pot, fb;
    uint32_t rng;
    /* added for the other game modes (cpu_begin sets the values that keep the original behaviour) */
    uint8_t  pocket_mask;                /* pockets it may aim at, bit per pocket (0x3F = all) */
    uint16_t prefer_mask, avoid_mask;    /* balls worth potting more / never to pot */
    int8_t   pot_id, fb_id;              /* object ball of each candidate shot */
    int8_t   pot_pocket;                 /* pocket of the pot candidate (call shot) */
    bool     kicks;                      /* look for one-cushion kicks when a legal ball is hidden */
} cpu_t;

/* Skill: 0 easy, 1 normal (the original CPU), 2 pro. Changes the aiming error only. */
void cpu_set_level(int level);

/* Where the CPU puts the cue ball when it has ball in hand (behind the baulk line). */
void cpu_place(const table_t *t, fx *x, fx *y);

/* Start thinking about the shot for match->current. `seed` varies the small aiming errors. */
void cpu_begin(cpu_t *c, const match_t *m, const table_t *t, uint32_t seed);

/* The same for any game mode: `legal` = bit per ball it may hit first, `pockets` = pockets it may pot into,
 * balls in `prefer` score higher, balls in `avoid` are never aimed at for a pot. On the break it aims
 * at (bx, by) at full power. */
void cpu_begin_custom(cpu_t *c, const table_t *t, uint16_t legal, uint8_t pockets, uint16_t prefer,
                      uint16_t avoid, bool is_break, fx bx, fx by, uint32_t seed);

/* Let the CPU try one-cushion kicks at hidden balls (call after cpu_begin_custom; not used by English). */
void cpu_enable_kicks(cpu_t *c);

/* The ball the chosen shot aims at (its called ball), or -1. Valid once cpu_think has returned true. */
int cpu_target(const cpu_t *c);
int cpu_target_pocket(const cpu_t *c);           /* the pocket it is potting into, -1 for a safety */

/* Ball in hand anywhere on the table: a spot for a straight-in pot on a legal ball. False if none found. */
bool cpu_place_free(const table_t *t, uint16_t legal, uint8_t pockets, fx *x, fx *y);

/* One small step of thinking. Returns true once a shot is ready. */
bool cpu_think(cpu_t *c, const match_t *m, const table_t *t);

/* The chosen shot (valid once cpu_think has returned true). */
void cpu_get_shot(const cpu_t *c, cpu_shot_t *out);

#endif
