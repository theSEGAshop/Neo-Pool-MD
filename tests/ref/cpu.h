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
} cpu_t;

/* Where the CPU puts the cue ball when it has ball in hand (behind the baulk line). */
void cpu_place(const table_t *t, fx *x, fx *y);

/* Start thinking about the shot for match->current. `seed` varies the small aiming errors. */
void cpu_begin(cpu_t *c, const match_t *m, const table_t *t, uint32_t seed);

/* One small step of thinking. Returns true once a shot is ready. */
bool cpu_think(cpu_t *c, const match_t *m, const table_t *t);

/* The chosen shot (valid once cpu_think has returned true). */
void cpu_get_shot(const cpu_t *c, cpu_shot_t *out);

#endif
