/* tourney_test.c - TOURNAMENT's knockout and league (src/tourney.c)
 *   cc -O2 -std=gnu11 -I../src -o tourney_test tourney_test.c ../src/tourney.c && ./tourney_test */
#include <stdio.h>
#include <string.h>
#include "tourney.h"

static int checks, fails;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static tourney_t T;
static const uint8_t SLOTS[8] = { 9, 3, 5, 0, 7, 1, 2, 4 };

/* play it out: the lower entrant number (the better seed) wins every game, unless upset says otherwise */
static int play(int upset_a, int upset_b)
{
    int games = 0;
    uint8_t a, b;
    while (tn_current(&T, &a, &b)) {
        bool a_won = a < b;
        if ((a == upset_a && b == upset_b) || (a == upset_b && b == upset_a)) a_won = a == upset_a;
        tn_record(&T, a_won);
        if (++games > 500) break;
    }
    return games;
}

int main(void)
{
    for (int n = 2; n <= 8; n++) {                      /* knockout, single games: n - 1 matches, seed 1 wins */
        tn_start(&T, 1, TN_KNOCKOUT, 1, (uint8_t)n, SLOTS);
        int g = play(-1, -1);
        CHECK(g == n - 1, "KO %d entrants: %d matches (%d)", n, n - 1, g);
        CHECK(tn_over(&T) && T.champion == 0, "KO %d: the top seed wins it", n);
    }
    /* byes: 5 entrants in a bracket of 8 - the top three seeds skip the first round */
    tn_start(&T, 1, TN_KNOCKOUT, 1, 5, SLOTS);
    CHECK(T.nm == 1 && T.m[0].a + T.m[0].b == 3 + 4, "KO 5: one first-round match, 4 v 5 (%d v %d)", T.m[0].a, T.m[0].b);
    /* seeds 1 and 2 only meet in the final */
    tn_start(&T, 1, TN_KNOCKOUT, 1, 8, SLOTS);
    play(-1, -1);
    const tn_match_t *f = &T.m[T.nm - 1];
    CHECK(T.nm == 7 && ((f->a == 0 && f->b == 1) || (f->a == 1 && f->b == 0)), "KO 8: final is 1 v 2");
    /* an upset: seed 8 beats seed 1 in round one and goes on to lose to seed 4 */
    tn_start(&T, 1, TN_KNOCKOUT, 1, 8, SLOTS);
    play(7, 0);
    CHECK(T.champion == 1, "KO upset: seed 2 wins once seed 1 is out (%d)", T.champion);
    /* best of 3: a match ends at 2 games */
    tn_start(&T, 1, TN_KNOCKOUT, 3, 2, SLOTS);
    CHECK(!tn_record(&T, true), "BO3: 1-0 is not over");
    CHECK(!tn_record(&T, false), "BO3: 1-1 is not over");
    CHECK(tn_record(&T, true) && tn_over(&T) && T.champion == T.m[0].a, "BO3: 2-1 wins the final");
    CHECK(play(-1, -1) == 0 && !tn_record(&T, true), "over: nothing more to play");
    /* league: everyone plays everyone once */
    for (int n = 2; n <= 8; n++) {
        tn_start(&T, 2, TN_LEAGUE, 1, (uint8_t)n, SLOTS);
        CHECK(T.nm == n * (n - 1) / 2, "league %d: %d matches (%d)", n, n * (n - 1) / 2, T.nm);
        int seen[8][8]; memset(seen, 0, sizeof seen);
        bool ok = true;
        for (int k = 0; k < T.nm; k++) {
            const int a = T.m[k].a, b = T.m[k].b;
            if (a == b || a >= n || b >= n || seen[a][b] || seen[b][a]) ok = false;
            seen[a][b] = 1;
        }
        CHECK(ok, "league %d: each pair once", n);
        play(-1, -1);
        tn_row_t rows[TN_MAX];
        tn_table(&T, rows);
        CHECK(tn_over(&T) && T.champion == 0 && rows[0].who == 0 && rows[0].won == n - 1, "league %d: unbeaten top seed", n);
        CHECK(rows[n - 1].who == n - 1 && rows[n - 1].won == 0, "league %d: bottom seed last", n);
    }
    /* league best of 5: games count in the table's game difference */
    tn_start(&T, 2, TN_LEAGUE, 5, 3, SLOTS);
    tn_record(&T, false); tn_record(&T, true); tn_record(&T, true); tn_record(&T, true);   /* 3-1 */
    tn_row_t rows[TN_MAX];
    tn_table(&T, rows);
    CHECK(rows[0].won == 1 && rows[0].gd == 2 && rows[0].gw == 3, "league BO5: 3-1 gives +2");
    CHECK(T.cur == 1, "league BO5: on to the next match");
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
