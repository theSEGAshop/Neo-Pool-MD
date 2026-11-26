/* sim.c - deterministic comparison harness for the Neo-Pool core.
 *
 * Built twice on the host: once against tests/ref (the original Neo Geo core, untouched) and once
 * against src (the optimised core). Both builds print the same report; `make -C tests` diffs them.
 * Every physics step of every scenario is folded into a running hash of the complete table state
 * (positions, velocities, spin, states, shot events), so any divergence, even 1 LSB in one ball for
 * one substep, shows up. Scenarios:
 *   A  random breaks (aim spread, power, spin)
 *   B  random scattered layouts with random shots (cushions, jaws, pockets, spin)
 *   C  full CPU-vs-CPU frames through the rules engine (match_*, cpu_*), with random player spin
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "physics.h"
#include "rules.h"
#include "aim.h"
#include "cpu.h"
#include "bench_scen.h"

static uint32_t rng = 1;
static uint32_t rnd(void) { rng = rng * 1103515245u + 12345u; return rng >> 8; }
static int32_t rrange(int32_t lo, int32_t hi) { return lo + (int32_t)(rnd() % (uint32_t)(hi - lo + 1)); }

static uint32_t h;
static void mix(uint32_t v) { h ^= v; h *= 16777619u; h ^= h >> 13; }
static void hash_table(const table_t *t)
{
    for (int i = 0; i < NUM_BALLS; i++) {
        const ball_t *b = &t->balls[i];
        mix((uint32_t)b->x); mix((uint32_t)b->y); mix((uint32_t)b->vx); mix((uint32_t)b->vy);
        mix((uint32_t)b->rx); mix((uint32_t)b->ry); mix((uint32_t)b->sz); mix(b->state);
    }
    mix((uint32_t)t->ev.first_contact); mix(t->ev.potted_count); mix(t->ev.cushion_mask);
    mix(t->ev.cushion_after_contact_mask); mix(t->ev.crossed_centre_mask);
    for (int k = 0; k < t->ev.potted_count; k++) mix(t->ev.potted[k]);
}
#ifdef __m68k__   /* under tests/m68k/run68k: count the cycles spent inside table_step */
#define STEP(t) do { *(volatile uint32_t *)0xFFFFF8 = 1; table_step(t); *(volatile uint32_t *)0xFFFFF8 = 0; } while (0)
#else
#define STEP(t) table_step(t)
#endif
static long total_steps;
static int run_to_rest(table_t *t, int limit)
{
    int n = 0;
    while (table_is_moving(t) && n < limit) { STEP(t); hash_table(t); n++; }
    total_steps += n;
    return n;
}
static void report(const char *tag, int idx, const table_t *t, int steps)
{
    printf("%s%04d steps=%d hash=%08lx pots=", tag, idx, steps, (unsigned long)h);
    for (int k = 0; k < t->ev.potted_count; k++) printf("%d,", t->ev.potted[k]);
    printf(" fc=%d cm=%04x cr=%04x\n", t->ev.first_contact, t->ev.cushion_mask, t->ev.crossed_centre_mask);
}

static void random_spin(fx *side, fx *top)
{
    *side = rrange(-SPIN_MAX_OFFSET * 3 / 2, SPIN_MAX_OFFSET * 3 / 2);   /* some outside the miscue circle */
    *top = rrange(-SPIN_MAX_OFFSET * 3 / 2, SPIN_MAX_OFFSET * 3 / 2);
    if ((rnd() & 3) == 0) { *side = 0; *top = SPIN_ROLL_TOP; }
}

int main(int argc, char **argv)
{
    int na = argc > 1 ? atoi(argv[1]) : 300, nb = argc > 2 ? atoi(argv[2]) : 600, nc = argc > 3 ? atoi(argv[3]) : 40;
    static table_t t;
    /* A: breaks */
    for (int i = 0; i < na; i++) {
        h = 2166136261u; rng = 1000 + i;
        table_clear(&t); table_rack(&t);
        fx cx = rrange(FX_FROM_INT(8), BAULK_LINE_X), cy = rrange(FX_FROM_INT(8), TABLE_H - FX_FROM_INT(8));
        table_place_cue(&t, cx, cy);
        uint8_t a = aim_from_vector(RACK_APEX_X - cx, TABLE_H / 2 - cy) + (uint8_t)rrange(-6, 6);
        fx dx, dy; aim_dir(a, &dx, &dy);
        fx side, top; random_spin(&side, &top);
        table_shoot_spin(&t, dx, dy, rrange(FX_ONE / 4, FX_ONE + FX_ONE / 8), side, top);
        report("A", i, &t, run_to_rest(&t, 20000));
    }
    /* B: scattered layouts */
    for (int i = 0; i < nb; i++) {
        h = 2166136261u; rng = 50000 + i;
        table_clear(&t);
        int nballs = rrange(1, 15);
        for (int id = 0; id <= nballs; id++) {
            int id2 = id == 0 ? 0 : (int)rrange(1, 15);
            if (t.balls[id2].state == BALL_ON_TABLE) continue;
            for (int tries = 0; tries < 50; tries++) {
                fx x = rrange(BALL_R, TABLE_W - BALL_R), y = rrange(BALL_R, TABLE_H - BALL_R);
                bool ok = table_cushion_clear(x, y, ball_radius(id2));
                for (int j = 0; j < NUM_BALLS && ok; j++)
                    if (t.balls[j].state == BALL_ON_TABLE && fx_len(t.balls[j].x - x, t.balls[j].y - y) < ball_radius(j) + ball_radius(id2)) ok = false;
                if (ok) { table_set_ball(&t, id2, x, y); break; }
            }
        }
        if (t.balls[0].state != BALL_ON_TABLE) continue;
        fx dx, dy; aim_dir((uint8_t)rnd(), &dx, &dy);
        if (rnd() & 1) { dx = rrange(-FX_ONE * 3, FX_ONE * 3); dy = rrange(-FX_ONE * 3, FX_ONE * 3); }  /* non-unit directions */
        fx side, top; random_spin(&side, &top);
        table_shoot_spin(&t, dx, dy, rrange(FX_ONE / 16, FX_ONE), side, top);
        report("B", i, &t, run_to_rest(&t, 20000));
    }
    /* C: CPU vs CPU frames */
    static match_t m; static cpu_t c; rules_config_t cfg;
    for (int i = 0; i < nc; i++) {
        h = 2166136261u; rng = 90000 + i;
        rules_config_default(&cfg);
        if (i & 1) { cfg.ball_in_hand = false; cfg.shots_after_foul = 1; cfg.black_on_break = BLACK_BREAK_RERACK; }
        match_init(&m, &cfg); table_clear(&t);
        match_new_frame(&m, &t, i & 1);
        int shots = 0;
        while (m.phase != PHASE_FRAME_OVER && shots < 300) {
            if (m.phase == PHASE_PLACE_CUE) {
                fx x, y; cpu_place(&t, &x, &y);
                if (!match_place_cue(&m, &t, x, y)) { rules_default_cue_pos(&t, &x, &y); if (!match_place_cue(&m, &t, x, y)) break; }
            }
            cpu_begin(&c, &m, &t, rnd());
            int think = 0;
            while (!cpu_think(&c, &m, &t)) think++;
            cpu_shot_t s; cpu_get_shot(&c, &s);
            if ((rnd() & 3) == 0) random_spin(&s.side, &s.top);
            match_take_shot_spin(&m, &t, s.dx, s.dy, s.power, s.side, s.top);
            int n = 0;
            while (m.phase == PHASE_MOVING && n < 20000) { match_update(&m, &t); hash_table(&t); n++; }
            total_steps += n;
            mix(m.phase); mix(m.current); mix(m.group[0]); mix(m.group[1]); mix(m.last_foul); mix(m.shots_left); mix(think);
            shots++;
        }
        printf("C%04d shots=%d winner=%d reason=%d hash=%08lx\n", i, shots, m.winner, m.end_reason, (unsigned long)h);
    }
    /* D: the on-target benchmark scenarios (compare with the NP_BENCH ROM's screen) */
    for (int n = 0; n < BENCH_SCENARIOS; n++) {
        bench_setup(&t, n);
        int steps = 0;
        while (table_is_moving(&t) && steps < 20000) { STEP(&t); bench_hash_table(&t); steps++; }
        printf("D%d steps=%d hash=%08lX\n", n, steps, (unsigned long)bench_hash);
    }
    printf("total physics steps: %ld\n", total_steps);
    return 0;
}
