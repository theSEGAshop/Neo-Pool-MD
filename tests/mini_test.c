/* mini_test.c - the mini games (src/mini.c) on the real physics:
 *   mini_test calib     how far a ball rolls for each power, against the CPU's model
 *   mini_test tricks    searches every trick shot for its lines; prints "idx aim power" for the best
 *   mini_test           every game CPU v CPU for many seeds and seatings: ends, is deterministic, sane scores */
#include "mini.h"
#include "fineaim.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static table_t T;
static mg_t M;

static int run_game(int g, uint8_t mask, uint32_t seed, int *lv, uint32_t *hash, int verbose)
{
    static const char *const names[4] = { "AL", "BO", "CY", "DI" };
    mini_set_names(names);
    mini_start(&M, &T, g, mask, seed);
    uint32_t r = seed * 7 + 1;
    long frames = 0; int shots = 0;
    while (M.phase != MP_OVER) {
        if (M.phase == MP_AIM) {
            int s = mini_next_seat(&M);
            if (s < 0) { printf("  g%d: AIM with nobody to commit\n", g); return -1; }
            mg_commit_t c; mini_cpu(&M, &T, s, lv[s], &r, &c);
            mini_commit(&M, &T, s, &c);
        } else if (M.phase == MP_ROLL) {
            mini_step(&M, &T); frames++;
            if (frames > 3000000) { printf("  g%d: too long\n", g); return -1; }
        } else if (M.phase == MP_RESULT) {
            shots++;
            if (verbose) printf("   %s\n", mini_msg);
            mini_next(&M, &T);
            if (shots > 2000) { printf("  g%d: too many shots\n", g); return -1; }
        }
    }
    *hash = mini_hash(&M, &T);
    return shots;
}

static int trick_ok(int i, uint16_t aim, uint8_t pw)
{
    mg_t m; memset(&m, 0, sizeof m);
    mini_start(&m, &T, MG_TRICK, 1, 1);
    m.layout = (uint8_t)i;
    /* lay out trick i: start again with it first */
    extern void mini_test_trick(mg_t *, table_t *, int);
    mini_test_trick(&m, &T, i);
    mg_commit_t c = { aim, pw, 0 };
    mini_commit(&m, &T, m.turn, &c);
    while (m.phase == MP_ROLL) mini_step(&m, &T);
    return m.score[m.turn] > 0;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "calib")) {
        for (int p = 20; p <= 255; p += 15) {
            table_clear(&T); table_set_ball(&T, 1, FX_FROM_INT(10), FX_FROM_INT(64));
            T.balls[1].vx = mini_speed((uint8_t)p); T.balls[1].rx = T.balls[1].vx;
            int f = 0; while (table_is_moving(&T) && f < 20000) { table_step(&T); f++; }
            double d = (T.balls[1].x - FX_FROM_INT(10)) / 65536.0, v = mini_speed((uint8_t)p) / 65536.0;
            printf("p%3d v=%.3f dist=%.1f S/d=%.1f %s\n", p, v, d, v * v * 65536 / d, d > 230 ? "(cushion)" : "");
        }
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "tricks")) {
        for (int i = 0; i < 64; i++) {
            mg_t m; memset(&m, 0, sizeof m);
            extern int mini_test_ntricks(void);
            if (i >= mini_test_ntricks()) break;
            static uint8_t ok[512][64];
            int n = 0;
            for (int a = 0; a < 512; a++) for (int p = 0; p < 64; p++) { ok[a][p] = (uint8_t)trick_ok(i, (uint16_t)(a * 32), (uint8_t)(4 + p * 4)); n += ok[a][p]; }
            int ba = -1, bp = -1, bs = -1;
            for (int a = 0; a < 512; a++) for (int p = 0; p < 64; p++) if (ok[a][p]) {
                int sc = 0;
                for (int da = -2; da <= 2; da++) for (int dp = -3; dp <= 3; dp++) {
                    int aa = (a + da + 512) % 512, pp = p + dp; if (pp < 0 || pp > 63) continue; sc += ok[aa][pp];
                }
                if (sc > bs) { bs = sc; ba = a; bp = p; }
            }
            /* refine: finer aim around the best */
            int fa = ba * 32, fp = 4 + bp * 4, fs = -1;
            if (ba >= 0) for (int da = -32; da <= 32; da += 4) for (int dp = -4; dp <= 4; dp += 2) {
                int sc = 0;
                for (int ea = -8; ea <= 8; ea += 4) for (int ep = -2; ep <= 2; ep += 2) {
                    int pp = fp + dp + ep; if (pp < 4 || pp > 255) continue;
                    sc += trick_ok(i, (uint16_t)((ba * 32 + da + ea) & 16383), (uint8_t)pp);
                }
                if (sc > fs) { fs = sc; fa = (ba * 32 + da) & 16383; fp = 4 + bp * 4 + dp; }
            }
            fprintf(stderr, "trick %2d: %5d of 32768 succeed (%.2f%%), best cluster %d/35, refined %d/15 at aim %d power %d\n",
                    i, n, n * 100.0 / 32768, bs, fs, fa, fp);
            if (n > 0) printf("%d %d %d\n", i, fa, fp);
        }
        return 0;
    }
    int bad = 0;
    for (int g = 0; g < MG_COUNT; g++) {
        long tot = 0; int games = 0;
        int verbose = argc > 1 && atoi(argv[1]) == g + 100;
        for (uint32_t seed = 1; seed <= 24; seed++) {
            static const uint8_t masks[6] = { 0x3, 0x7, 0xF, 0x5, 0xA, 0xE };
            uint8_t mask = masks[seed % 6];
            int lv[4]; for (int s = 0; s < 4; s++) lv[s] = (int)((seed + s) % 4);
            uint32_t h1, h2;
            int s1 = run_game(g, mask, seed, lv, &h1, verbose && seed == 1);
            int s2 = run_game(g, mask, seed, lv, &h2, 0);
            if (s1 < 0 || s2 < 0 || h1 != h2 || s1 != s2) { printf("FAIL %s seed %u\n", mini_name(g), seed); bad++; continue; }
            tot += s1; games++;
            if (seed <= 2) {
                char b[41]; mini_result_text(&M, b, sizeof b);
                printf("  %-16s mask %X: %3d shots  scores %d %d %d %d  %s\n", mini_name(g), mask, s1, M.score[0], M.score[1], M.score[2], M.score[3], b);
            }
        }
        printf("%-16s %d games, %.1f shots average\n", mini_name(g), games, games ? (double)tot / games : 0);
    }
    printf(bad ? "%d FAILED\n" : "ALL GAMES OK\n", bad);
    return bad != 0;
}
