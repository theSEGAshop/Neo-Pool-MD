/* demo_test.c - the idle demo's game picker (src/demo.c), and demo games played through to the end on
 * the real physics with the statistics kept the way main.c keeps them:
 *   make -C tests demo */
#include <stdio.h>
#include <string.h>
#include "demo.h"

static uint8_t sram[0x10000];
void np_sram_read(uint16_t off, uint8_t *dst, uint16_t n) { memcpy(dst, sram + off, n); }
void np_sram_write(uint16_t off, const uint8_t *src, uint16_t n) { memcpy(sram + off, src, n); }

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static save_t S, before;
static table_t T;
static game_t G;

/* one shot by the CPU in the seat to play (main.c cpu_turn, without the delays); false if refused */
static bool cpu_shot(uint32_t seed)
{
    cpu_t c; cpu_shot_t s;
    if (game_phase(&G) == PHASE_PLACE_CUE) {
        fx x, y;
        game_cpu_place(&G, &T, &x, &y);
        if (!game_place_cue(&G, &T, x, y)) { game_default_cue_pos(&G, &T, &x, &y); if (!game_place_cue(&G, &T, x, y)) return false; }
        return true;
    }
    if (game_deciding(&G)) game_decide(&G, true);
    if (game_choosing(&G)) { game_choose(&G, &T, game_cpu_choice(&G, &T)); return true; }
    game_cpu_begin(&G, &c, &T, seed);
    while (!cpu_think(&c, &G.eng, &T)) {}
    cpu_get_shot(&c, &s);
    if (game_needs_call(&G)) game_set_call_pocket(&G, cpu_target_pocket(&c));
    if (!game_take_shot(&G, &T, s.dx, s.dy, s.power, s.side, s.top, cpu_target(&c), false)) return false;
    while (!game_update(&G, &T)) {}
    return true;
}

static void test_pick(void)
{
    uint32_t rng = 12345;
    int last = -1, seen[GM_COUNT] = { 0 }, with_saves = 0, made_up = 0;
    for (int k = 0; k < 4000; k++) {
        demo_game_t d;
        demo_pick(&S, &rng, last, &d);
        const int m = d.cfg.mode;
        seen[m]++;
        CHECK(m != GM_PRACTICE, "pick %d: practice", k);
        CHECK(m != last, "pick %d: the same mode twice running (%d)", k, m);
        game_t tmp; tmp.cfg = d.cfg;
        const int n = game_seats(&tmp);
        CHECK(n >= 2 && n <= 4, "pick %d: %d seats", k, n);
        if (m == GM_CUTTHROAT) CHECK(n == 3, "cut-throat seats %d", n);
        for (int s = 0; s < n; s++) CHECK(game_seat_cpu(&tmp, s), "pick %d: seat %d not a CPU", k, s);
        for (int s = 0; s < GM_MAX_PLAYERS; s++) {
            if (s >= n) { CHECK(d.seat[s] == 0xFF && d.level[s] == -1, "pick %d: seat %d beyond the table is filled", k, s); continue; }
            CHECK(d.level[s] >= 0 && d.level[s] < CPU_LEVELS, "pick %d: level %d", k, d.level[s]);
            if (d.seat[s] == 0xFF) { made_up++; continue; }
            with_saves++;
            CHECK(d.seat[s] < NUM_PROFILES && S.prof[d.seat[s]].used && S.prof[d.seat[s]].kind == PK_CPU,
                  "pick %d: seat %d holds save %d, not a CPU save", k, s, d.seat[s]);
            CHECK(d.level[s] == S.prof[d.seat[s]].cpu_level, "pick %d: a CPU save not at its own level", k);
            for (int o = 0; o < s; o++) CHECK(d.seat[o] != d.seat[s], "pick %d: save %d in two seats", k, d.seat[s]);
        }
        /* with 3 CPU saves, every seat of a 2-3 seat game is a save; a 4th seat is made up */
        int saves_here = 0;
        for (int s = 0; s < n; s++) saves_here += d.seat[s] != 0xFF;
        CHECK(saves_here == (n < 3 ? n : 3), "pick %d: %d saves at a %d-seat table", k, saves_here, n);
        last = m;
    }
    for (int m = 0; m < GM_COUNT; m++) if (m != GM_PRACTICE) CHECK(seen[m] > 150, "mode %d picked only %d times", m, seen[m]);
    CHECK(memcmp(&S, &before, sizeof S) == 0, "picking changed the save");
    printf("picks: every mode but practice, %d seats with CPU saves, %d made-up CPUs\n", with_saves, made_up);

    /* no CPU saves at all: every seat made up */
    save_t none = S;
    for (int p = 0; p < NUM_PROFILES; p++) if (none.prof[p].kind == PK_CPU) memset(&none.prof[p], 0, sizeof(profile_t));
    for (int k = 0; k < 200; k++) {
        demo_game_t d; demo_pick(&none, &rng, -1, &d);
        for (int s = 0; s < GM_MAX_PLAYERS; s++) CHECK(d.seat[s] == 0xFF, "no CPU saves: seat %d holds %d", s, d.seat[s]);
    }
}

/* demo games one after another, the way main.c runs them: each finished game counts for the CPU saves
 * at the table; the people's saves and the remembered settings never change */
static void test_games(void)
{
    uint32_t rng = 777;
    int last = -1, finished = 0, total = 0;
    uint32_t played_before = 0, played_after = 0;
    for (int p = 0; p < NUM_PROFILES; p++) if (S.prof[p].kind == PK_CPU) for (int m = 0; m < GM_COUNT; m++) played_before += S.prof[p].mode[m].played;
    for (int k = 0; k < 60; k++) {
        demo_game_t d; demo_pick(&S, &rng, last, &d); last = d.cfg.mode;
        game_init(&G, &d.cfg);
        for (int s = 0; s < GM_MAX_PLAYERS; s++) if (d.level[s] >= 0) G.cpu_seat_level[s] = d.level[s];
        table_clear(&T);
        game_new_frame(&G, &T, 0);
        int8_t sp[GM_MAX_PLAYERS];
        for (int s = 0; s < GM_MAX_PLAYERS; s++) sp[s] = d.seat[s] == 0xFF ? -1 : (int8_t)d.seat[s];
        stats_ctx_t x;
        stats_game_begin(&x, &G, sp);
        for (int s = 0; s < game_seats(&G); s++) if (d.level[s] >= 0) CHECK(game_seat_level(&G, s) == d.level[s], "game %d: seat %d level", k, s);
        int shots = 0;
        while (game_phase(&G) != PHASE_FRAME_OVER && shots < 600) {
            if (!cpu_shot(rng + (uint32_t)shots * 77u)) break;
            if (game_phase(&G) != PHASE_PLACE_CUE || G.last_shooter >= 0) stats_shot(&S, &x, &G);
            shots++;
        }
        total++;
        if (game_phase(&G) == PHASE_FRAME_OVER) { stats_game_end(&S, &x, &G); finished++; }
    }
    for (int p = 0; p < NUM_PROFILES; p++) if (S.prof[p].kind == PK_CPU) for (int m = 0; m < GM_COUNT; m++) played_after += S.prof[p].mode[m].played;
    CHECK(finished >= total - 2, "only %d of %d demo games finished", finished, total);
    CHECK(played_after > played_before, "the CPU saves gained no games");
    for (int p = 0; p < NUM_PROFILES; p++)
        if (S.prof[p].kind == PK_PERSON) CHECK(memcmp(&S.prof[p], &before.prof[p], sizeof(profile_t)) == 0, "person save %d changed", p);
    CHECK(S.mode == before.mode && memcmp(S.cfg, before.cfg, sizeof S.cfg) == 0 && memcmp(S.seat_profile, before.seat_profile, sizeof S.seat_profile) == 0,
          "the remembered settings changed");
    for (int p = 0; p < NUM_PROFILES; p++)
        if (S.prof[p].kind == PK_CPU) CHECK(S.prof[p].abandoned == 0, "CPU save %d has abandoned games", p);
    printf("demo games: %d of %d finished, CPU save games %u -> %u\n", finished, total, (unsigned)played_before, (unsigned)played_after);
}

int main(void)
{
    save_defaults(&S);
    static const uint8_t code[4] = { PB_UP, PB_UP, PB_A, PB_B };
    profile_create(&S, 0, "DANIEL", PK_PERSON, 0, code, 4);
    profile_create(&S, 2, "ROBO", PK_CPU, 2, code, 4);
    profile_create(&S, 4, "CHIP", PK_CPU, 0, code, 4);
    profile_create(&S, 7, "HAL", PK_CPU, 1, code, 4);
    profile_create(&S, 9, "SAM", PK_PERSON, 0, code, 4);
    S.mode = GM_NINE; S.seat_profile[0] = 0; S.seat_profile[1] = 9;
    before = S;
    test_pick();
    test_games();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
