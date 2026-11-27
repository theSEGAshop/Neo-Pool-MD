/* demo.c - picks the attract demo's games (see demo.h). */
#include "demo.h"

static uint32_t demo_rand(uint32_t *r, uint32_t n)       /* 0..n-1 (xorshift32; n is small) */
{
    uint32_t x = *r ? *r : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *r = x;
    return n ? (x >> 8) % n : 0;
}

void demo_pick(const save_t *sv, uint32_t *rng, int last_mode, demo_game_t *out)
{
    /* the mode: any but practice (one player) and the one just played */
    uint8_t modes[GM_COUNT], nm = 0;
    for (uint8_t m = 0; m < GM_COUNT; m++)
        if (m != GM_PRACTICE && (int)m != last_mode) modes[nm++] = m;
    const uint8_t mode = modes[demo_rand(rng, nm)];

    game_config_t *c = &out->cfg;
    *c = sv->cfg[mode];                                   /* the rules as last set on the menu */
    c->mode = mode;
    if (mode == GM_KILLER || mode == GM_THREEBALL) c->players = (uint8_t)(2 + demo_rand(rng, 3));   /* 2-4 */
    else if (mode == GM_CUTTHROAT) c->players = 3;
    else c->players = 2;
    game_t tmp; tmp.cfg = *c;
    const int seats = game_seats(&tmp);
    c->cpu_mask = (uint8_t)((1u << seats) - 1);           /* the computer in every seat */
    c->cpu_level = (uint8_t)demo_rand(rng, CPU_LEVELS);

    /* the CPU saves, shuffled */
    uint8_t cpus[NUM_PROFILES], nc = 0;
    for (uint8_t p = 0; p < NUM_PROFILES; p++)
        if (sv->prof[p].used && sv->prof[p].kind == PK_CPU && !sv->prof[p].no_demo) cpus[nc++] = p;   /* not ones kept out */
    for (int i = nc - 1; i > 0; i--) {
        const uint8_t j = (uint8_t)demo_rand(rng, (uint32_t)i + 1), t = cpus[i];
        cpus[i] = cpus[j]; cpus[j] = t;
    }
    /* the seats in a random order, so a save is not always the one to break */
    uint8_t order[GM_MAX_PLAYERS];
    for (uint8_t s = 0; s < GM_MAX_PLAYERS; s++) order[s] = s;
    for (int i = seats - 1; i > 0; i--) {
        const uint8_t j = (uint8_t)demo_rand(rng, (uint32_t)i + 1), t = order[i];
        order[i] = order[j]; order[j] = t;
    }
    for (uint8_t s = 0; s < GM_MAX_PLAYERS; s++) { out->seat[s] = 0xFF; out->level[s] = -1; }
    for (int k = 0; k < seats; k++) {
        const uint8_t s = order[k];
        if (k < nc) {
            out->seat[s] = cpus[k];
            out->level[s] = (int8_t)(sv->prof[cpus[k]].cpu_level >= CPU_LEVELS ? CPU_LEVELS - 1 : sv->prof[cpus[k]].cpu_level);
        } else out->level[s] = (int8_t)demo_rand(rng, CPU_LEVELS);   /* made-up CPU */
    }
}
