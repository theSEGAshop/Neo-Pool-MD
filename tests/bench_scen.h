/* bench_scen.h - fixed physics scenarios shared by the host harness (tests/sim.c, "D" lines) and the
 * on-target benchmark build of the ROM (src/main.c with -DNP_BENCH), so the 68000 results can be
 * checked hash-for-hash against the original core run on the host. Header-only, core API only. */
#ifndef BENCH_SCEN_H
#define BENCH_SCEN_H
#include "physics.h"

#define BENCH_SCENARIOS 4

static uint32_t bench_hash;
static void bench_mix(uint32_t v) { bench_hash ^= v; bench_hash *= 16777619u; bench_hash ^= bench_hash >> 13; }
static void bench_hash_table(const table_t *t)
{
    for (int i = 0; i < NUM_BALLS; i++) {
        const ball_t *b = &t->balls[i];
        bench_mix((uint32_t)b->x); bench_mix((uint32_t)b->y); bench_mix((uint32_t)b->vx); bench_mix((uint32_t)b->vy);
        bench_mix((uint32_t)b->rx); bench_mix((uint32_t)b->ry); bench_mix((uint32_t)b->sz); bench_mix(b->state);
    }
    bench_mix((uint32_t)t->ev.first_contact); bench_mix(t->ev.potted_count); bench_mix(t->ev.cushion_mask);
    bench_mix(t->ev.cushion_after_contact_mask); bench_mix(t->ev.crossed_centre_mask);
}

/* Set up scenario n and strike the cue ball. */
static void bench_setup(table_t *t, int n)
{
    static const int16_t cue[BENCH_SCENARIOS][2] = { {40, 64}, {30, 50}, {45, 80}, {20, 64} };
    static const int8_t spin[BENCH_SCENARIOS][2] = { {0, 4}, {0, 4}, {2, -3}, {-3, 2} };   /* side, top in tenths */
    static const uint8_t pw[BENCH_SCENARIOS] = { 8, 6, 8, 7 };                               /* eighths */
    table_clear(t);
    table_rack(t);
    fx cx = FX_FROM_INT(cue[n][0]), cy = FX_FROM_INT(cue[n][1]);
    table_place_cue(t, cx, cy);
    table_shoot_spin(t, RACK_APEX_X - cx, TABLE_H / 2 - cy, (fx)pw[n] * (FX_ONE / 8),
                     (fx)spin[n][0] * (FX_ONE / 10), spin[n][1] == 4 ? SPIN_ROLL_TOP : (fx)spin[n][1] * (FX_ONE / 10));
    bench_hash = 2166136261u;
}
#endif
