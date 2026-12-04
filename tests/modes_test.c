/* Host tests for src/modes.c: every mode's rules driven with hand-made shot results, the English
 * pass-through compared with the original engine shot for shot, and CPU-vs-CPU games in every mode on
 * the real physics (each must finish).   make -C tests modes */
#include <stdio.h>
#include <string.h>
#include "modes.h"

static table_t T;
static game_t G;
static int fails, checks;

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void setup(int mode)
{
    game_config_t c;
    game_config_default(&c, mode);
    game_init(&G, &c);
    game_new_frame(&G, &T, 0);
    if (G.phase == PHASE_PLACE_CUE) game_place_cue(&G, &T, T.balls[0].x, T.balls[0].y);
}
static void setup_cfg(const game_config_t *c)
{
    game_init(&G, c);
    game_new_frame(&G, &T, 0);
    game_place_cue(&G, &T, T.balls[0].x, T.balls[0].y);
}
/* keep only these balls on the table (0-terminated list), spread out along the table */
static void only(const int *ids)
{
    for (int i = 1; i < NUM_BALLS; i++) T.balls[i].state = BALL_POTTED;
    for (int k = 0; ids[k]; k++) table_set_ball(&T, ids[k], FX_FROM_INT(100 + 9 * k), FX_FROM_INT(30 + (k % 3) * 30));
}
static void shot(int called, bool push)
{
    game_snapshot(&G, &T, called, push);
    memset(&T.ev, 0, sizeof T.ev);
    T.ev.first_contact = -1;
}
static void hit(int id) { T.ev.first_contact = (int8_t)id; T.ev.cushion_after_contact_mask |= 1; T.ev.cushion_mask |= 1; }
static void norail(void) { T.ev.cushion_after_contact_mask = 0; T.ev.cushion_mask = 0; }
static void rails(int n) { for (int i = 1; i <= n; i++) T.ev.cushion_mask |= (uint16_t)(1u << i); }
static void pot(int id) { T.ev.potted[T.ev.potted_count++] = (uint8_t)id; T.balls[id].state = BALL_POTTED; }
static void pot_in(int id, int pocket)
{
    static const int px[6] = { 1, 255, 1, 255, 128, 128 }, py[6] = { 1, 1, 127, 127, -2, 130 };
    T.balls[id].x = FX_FROM_INT(px[pocket]); T.balls[id].y = FX_FROM_INT(py[pocket]);
    pot(id);
}
static void done(void) { game_evaluate(&G, &T); }
static bool is_on(int id) { return T.balls[id].state == BALL_ON_TABLE; }

static void test_us8(void)
{
    setup(GM_US8);
    shot(-1, false); hit(1); pot(3); done();
    CHECK(G.current == 0 && G.phase == PHASE_AIM && G.open_table, "US8 legal break keeps the table");
    setup(GM_US8);
    shot(-1, false); hit(1); rails(3); done();
    CHECK((G.last_flags & GL_RERACK) && G.current == 1 && G.is_break, "US8 illegal break: re-rack, opponent breaks");
    setup(GM_US8);
    shot(-1, false); hit(1); pot(8); done();
    CHECK(is_on(8) && G.current == 0 && G.winner < 0, "US8 8 on the break is spotted, breaker continues");
    setup(GM_US8);
    shot(-1, false); hit(1); pot(8); pot(0); done();
    CHECK(is_on(8) && G.current == 1 && G.phase == PHASE_PLACE_CUE && !G.place_anywhere, "US8 8 + scratch on break: behind the line");
    setup(GM_US8); G.is_break = false;
    shot(-1, false); hit(2); pot(2); done();
    CHECK(G.group[0] == 1 && G.group[1] == 2 && !G.open_table && G.current == 0, "US8 group chosen by first pot");
    shot(-1, false); hit(11); done();
    CHECK(G.last_foul == FOUL_WRONG_FIRST && G.current == 1 && G.phase == PHASE_PLACE_CUE && G.place_anywhere, "US8 wrong group: BIH anywhere");
    setup(GM_US8); G.is_break = false;
    shot(-1, false); hit(3); pot(8); done();
    CHECK(G.phase == PHASE_FRAME_OVER && G.winner == 1 && G.end_reason == GE_EARLY_8, "US8 8 early loses");
    { int b[] = { 8, 9, 10, 0 }; setup(GM_US8); G.is_break = false; G.open_table = false; G.group[0] = 1; G.group[1] = 2; only(b); }
    shot(-1, false); hit(8); pot(8); done();
    CHECK(G.winner == 0 && G.end_reason == GE_GAME_BALL, "US8 8 legally potted wins");
    { int b[] = { 8, 9, 0 }; setup(GM_US8); G.is_break = false; G.open_table = false; G.group[0] = 1; G.group[1] = 2; only(b); }
    shot(-1, false); hit(8); pot(8); pot(0); done();
    CHECK(G.winner == 1 && G.end_reason == GE_8_ON_FOUL, "US8 8 with a scratch loses");
    setup(GM_US8); G.is_break = false;
    shot(-1, false); hit(5); norail(); done();
    CHECK(G.last_foul == FOUL_NO_RAIL && G.current == 1, "US8 no-rail foul");
}

static void test_nine(void)
{
    setup(GM_NINE);
    shot(-1, false); hit(2); pot(5); done();
    CHECK((G.last_foul & FOUL_WRONG_FIRST) && G.current == 1 && G.place_anywhere && !is_on(5), "9B break must hit the 1");
    setup(GM_NINE);
    shot(-1, false); hit(1); pot(9); done();
    CHECK(G.winner == 0 && G.end_reason == GE_GAME_BALL, "9B 9 on the break wins");
    setup(GM_NINE); G.is_break = false;
    shot(-1, false); hit(1); pot(9); done();
    CHECK(G.winner == 0, "9B combination on the 9 wins");
    setup(GM_NINE); G.is_break = false;
    shot(-1, false); hit(4); pot(9); done();
    CHECK(G.last_foul == FOUL_WRONG_FIRST && is_on(9) && G.winner < 0 && G.current == 1, "9B 9 on a foul is spotted");
    setup(GM_NINE); G.is_break = false;
    for (int k = 0; k < 3; k++) { G.current = 0; shot(-1, false); hit(1); pot(0); done(); if (k < 2) game_place_cue(&G, &T, FX_FROM_INT(30), FX_FROM_INT(64)); }
    CHECK(G.winner == 1 && G.end_reason == GE_THREE_FOULS, "9B three fouls lose");
    setup(GM_NINE);
    shot(-1, false); hit(1); pot(4); done();                  /* break pots: breaker continues, push available */
    CHECK(game_push_available(&G) && G.current == 0, "9B push-out offered after the break");
    shot(-1, true); norail(); done();
    CHECK(!G.last_foul && G.decide && G.current == 1 && (G.last_flags & GL_PUSH), "9B push-out: no contact is fine, opponent decides");
    game_decide(&G, false);
    CHECK(G.current == 0 && !G.decide && !game_push_available(&G), "9B pass back after a push");
    setup(GM_NINE);
    shot(-1, false); hit(1); rails(4); done();
    shot(-1, true); pot(0); done();
    CHECK(G.last_foul == FOUL_SCRATCH && G.phase == PHASE_PLACE_CUE && !G.decide, "9B push-out scratch is a foul");
    setup(GM_NINE);
    shot(-1, false); hit(1); rails(2); done();
    CHECK(G.last_foul == FOUL_BAD_BREAK && G.place_anywhere, "9B break needs a pot or four balls to a cushion");
}

static void test_ten_seven(void)
{
    setup(GM_TEN);
    shot(-1, false); hit(1); pot(10); pot(3); done();
    CHECK(is_on(10) && G.current == 0 && G.winner < 0, "10B 10 on the break is spotted");
    shot(1, false); hit(1); pot(1); done();
    CHECK(G.current == 0, "10B called ball in: continue");
    shot(4, false); hit(2); pot(6); done();
    CHECK(G.current == 1 && G.decide && (G.last_flags & GL_MISSCALL) && !is_on(6), "10B uncalled ball: opponent's option");
    game_decide(&G, true);
    { int b[] = { 10, 0 }; only(b); }
    shot(10, false); hit(10); pot(10); done();
    CHECK(G.winner == 1 && G.end_reason == GE_GAME_BALL, "10B called 10 wins");
    { int b[] = { 4, 10, 0 }; setup(GM_TEN); G.is_break = false; only(b); }
    shot(4, false); hit(4); pot(10); done();
    CHECK(is_on(10) && G.winner < 0 && G.current == 1, "10B 10 in off the call is spotted");
    setup(GM_SEVEN); G.is_break = false;
    shot(-1, false); hit(1); pot(7); done();
    CHECK(G.winner == 0, "7B 7 potted wins");
}

static void test_rotation(void)
{
    setup(GM_ROTATION); G.is_break = false;
    shot(-1, false); hit(1); pot(1); pot(15); done();
    CHECK(G.score[0] == 16 && G.current == 0, "ROT points = numbers");
    shot(-1, false); hit(3); pot(2); done();
    CHECK(G.score[0] == 16 && is_on(2) && G.current == 1 && G.place_anywhere, "ROT foul: no points, balls spotted");
    G.score[1] = 55; shot(-1, false); hit(2); pot(2); pot(4); done();
    CHECK(G.winner == 1 && G.end_reason == GE_SCORE, "ROT 61 wins");
}

static void test_straight(void)
{
    setup(GM_STRAIGHT);
    shot(-1, false); hit(1); rails(1); done();
    CHECK(G.score[0] == -2 && G.current == 1 && G.last_foul == FOUL_BAD_BREAK, "14.1 break without two balls + cue to a cushion: -2");
    setup(GM_STRAIGHT); G.is_break = false;
    shot(5, false); hit(5); pot(5); pot(6); done();
    CHECK(G.score[0] == 2 && G.current == 0, "14.1 called ball in: every ball counts");
    shot(7, false); hit(8); pot(8); done();
    CHECK(G.score[0] == 2 && is_on(8) && G.current == 1 && (G.last_flags & GL_MISSCALL), "14.1 call missed: spotted, turn over");
    shot(9, false); hit(9); pot(0); done();
    CHECK(G.score[1] == -1 && G.current == 0 && G.phase == PHASE_PLACE_CUE && !G.place_anywhere, "14.1 scratch: -1, BIH behind the line");
    game_place_cue(&G, &T, FX_FROM_INT(30), FX_FROM_INT(64));
    shot(9, false); hit(9); norail(); done();
    CHECK(G.score[0] == 1 && G.phase == PHASE_AIM && G.current == 1, "14.1 other fouls: -1, table in position");
    G.fouls[1] = 2;
    shot(9, false); hit(9); norail(); done();
    CHECK(G.score[1] == -17 && (G.last_flags & GL_RERACK) && G.is_break && G.current == 1, "14.1 third foul: -15 more, re-rack");
    { int b[] = { 3, 4, 0 }; setup(GM_STRAIGHT); G.is_break = false; only(b); }
    shot(3, false); hit(3); pot(3); done();
    int n = 0; for (int i = 1; i < 16; i++) n += is_on(i);
    CHECK(n == 15 && (G.last_flags & GL_RERACK) && G.current == 0, "14.1 one ball left: the other 14 re-racked");
    game_config_t c; game_config_default(&c, GM_STRAIGHT); c.target = 3; setup_cfg(&c); G.is_break = false;
    shot(2, false); hit(2); pot(2); pot(3); pot(4); done();
    CHECK(G.winner == 0, "14.1 target reached");
}

static void test_onepocket(void)
{
    setup(GM_ONEPOCKET); G.is_break = false;
    int mine = game_own_pocket(&G, 0), theirs = game_own_pocket(&G, 1);
    shot(-1, false); hit(1); pot_in(1, mine); done();
    CHECK(G.score[0] == 1 && G.current == 0, "1P own pocket scores and continues");
    shot(-1, false); hit(2); pot_in(2, theirs); pot_in(3, 4); done();
    CHECK(G.score[1] == 1 && G.current == 1 && is_on(3) && !is_on(2), "1P opponent's pocket counts for them, neutral spotted");
    shot(-1, false); hit(4); pot(0); pot_in(4, mine); done();
    CHECK(G.score[0] == 1 && G.score[1] == 0 && is_on(4) && G.phase == PHASE_PLACE_CUE, "1P scratch: -1, ball in opponent's pocket spotted");
    game_place_cue(&G, &T, FX_FROM_INT(30), FX_FROM_INT(64));
    G.score[0] = 7; shot(-1, false); hit(5); pot_in(5, mine); done();
    CHECK(G.winner == 0 && G.end_reason == GE_SCORE, "1P eight balls wins");
}

static void test_cutthroat(void)
{
    /* open table: no groups until someone pots legally after the break; then they choose */
    setup(GM_CUTTHROAT);
    shot(-1, false); hit(1); pot(2); done();
    CHECK(!game_choosing(&G) && G.group[0] == 0 && G.current == 0, "CT balls on the break: no choice yet, breaker continues");
    shot(-1, false); hit(2); done();
    CHECK(G.last_foul == 0 && G.current == 1, "CT open table: any ball may be hit first");
    shot(-1, false); hit(3); pot(3); done();
    CHECK(game_choosing(&G) && game_choose_seat(&G) == 1 && game_choice_mask(&G, &T) == 0x0E, "CT first legal pot: that player chooses from all three");
    CHECK(!game_take_shot(&G, &T, FX_ONE, 0, FX_ONE / 2, 0, 0, -1, false), "CT no shot until the group is chosen");
    CHECK(game_cpu_choice(&G, &T) == 2 || game_cpu_choice(&G, &T) == 3, "CT CPU picks a group with the most balls left");
    game_choose(&G, &T, 2);
    CHECK(G.group[1] == 2 && !game_choosing(&G) && G.current == 1, "CT chosen: 6-10, still at the table");
    shot(-1, false); hit(7); done();
    CHECK(G.last_foul == FOUL_WRONG_FIRST && G.current == 2, "CT then hitting your own group first is a foul");
    shot(-1, false); hit(12); pot(12); done();
    CHECK(game_choosing(&G) && game_choice_mask(&G, &T) == 0x0A, "CT second chooser: the two groups left");
    game_choose(&G, &T, 1);
    CHECK(G.group[2] == 1 && G.group[0] == 3, "CT the last player gets the last group");
    /* foul penalty: one ball of each opponent's group back */
    T.balls[1].state = BALL_POTTED;
    G.current = 0; shot(-1, false); hit(13); pot(0); done();
    CHECK(is_on(1) && !is_on(2) && !is_on(12) && G.current == 1 && G.phase == PHASE_PLACE_CUE,
          "CT foul: one ball of each opponent with balls down comes back (1-5: the 1), the shooter's stay down");
    /* elimination and the end */
    { int b[] = { 6, 11, 0 }; setup(GM_CUTTHROAT); G.is_break = false; only(b); }
    G.group[0] = 1; G.group[1] = 2; G.group[2] = 3;
    shot(-1, false); hit(6); pot(6); done();
    CHECK(G.winner == 2 && G.end_reason == GE_LAST_STANDING, "CT last player with balls wins");
    { int b[] = { 1, 6, 7, 11, 0 }; setup(GM_CUTTHROAT); G.is_break = false; only(b); }
    G.group[0] = 1; G.group[1] = 2; G.group[2] = 3;
    G.current = 1; shot(-1, false); hit(11); pot(11); done();
    CHECK((G.out_mask & 4) && G.current == 1, "CT eliminated player");
    shot(-1, false); hit(1); pot(0); done();
    CHECK(!(G.out_mask & 4) && (G.last_flags & GL_BACK), "CT a foul brings an eliminated player back");
    /* only one group still has balls: no choice, it is given */
    { int b[] = { 1, 6, 7, 0 }; setup(GM_CUTTHROAT); G.is_break = false; only(b); }
    G.group[0] = 1; G.current = 1;
    shot(-1, false); hit(1); pot(1); done();
    CHECK(!game_choosing(&G) && G.group[1] == 2 && G.group[2] == 3 && (G.out_mask & 4), "CT one live group left: given; the empty one is out");
}

static void test_call_pocket(void)
{
    setup(GM_TEN); G.is_break = false;
    game_set_call_pocket(&G, 3); shot(1, false); hit(1); pot_in(1, 3); done();
    CHECK(G.current == 0 && !(G.last_flags & GL_MISSCALL), "10B called ball in the called pocket");
    game_set_call_pocket(&G, 3); shot(2, false); hit(2); pot_in(2, 0); done();
    CHECK(G.current == 1 && (G.last_flags & GL_MISSCALL) && game_deciding(&G), "10B called ball in another pocket: not called, option");
    setup(GM_STRAIGHT); G.is_break = false;
    game_set_call_pocket(&G, 4); shot(5, false); hit(5); pot_in(5, 4); done();
    CHECK(G.score[0] == 1 && G.current == 0, "14.1 called ball and pocket: a point");
    game_set_call_pocket(&G, 4); shot(6, false); hit(6); pot_in(6, 5); done();
    CHECK(G.score[0] == 1 && is_on(6) && G.current == 1, "14.1 wrong pocket: spotted, turn over");
    shot(7, false); hit(7); pot_in(7, 2); done();
    CHECK(G.score[1] == 1, "14.1 no pocket called (obvious shot): any pocket");
}

static void test_killer(void)
{
    setup(GM_KILLER);
    shot(-1, false); hit(1); done();
    CHECK(G.current == 0 && G.score[0] == 3, "KL nothing on the break: shoot again, no life lost");
    shot(-1, false); hit(1); done();
    CHECK(G.current == 1 && G.score[0] == 2 && (G.last_flags & GL_LIFE), "KL miss loses a life");
    shot(-1, false); hit(1); pot(1); done();
    CHECK(G.current == 2 && G.phase == PHASE_AIM && G.score[1] == 3, "KL pot: next player plays from where the cue ball lies");
    G.score[2] = 1; shot(-1, false); hit(2); pot(0); done();
    CHECK((G.out_mask & 4) && G.current == 0, "KL scratch on the last life: out");
    CHECK(G.phase == PHASE_PLACE_CUE && !G.place_anywhere, "KL scratch: next player BIH behind the line");
    game_place_cue(&G, &T, FX_FROM_INT(30), FX_FROM_INT(64));
    G.score[0] = 1; shot(-1, false); hit(2); done();
    CHECK(G.winner == 1 && G.end_reason == GE_LAST_STANDING, "KL last one standing");
    /* 8 seats (a linked killer game): play goes round all eight, the last one standing wins */
    game_config_t c; game_config_default(&c, GM_KILLER); c.players = 8; c.cpu_mask = 0; setup_cfg(&c);
    CHECK(game_seats(&G) == 8, "KL8: eight seats");
    shot(-1, false); hit(1); pot(1); done();                       /* the break pots: next */
    for (int k = 1; k < 8; k++) { CHECK(G.current == k, "KL8: seat %d plays in turn", k); shot(-1, false); hit(2); pot(2); done(); }
    CHECK(G.current == 0, "KL8: round to the first seat again");
    for (int k = 1; k < 7; k++) G.score[k] = 1;                    /* seats 1-6 on their last life */
    shot(-1, false); hit(3); pot(3); done();
    for (int k = 1; k < 7; k++) { shot(-1, false); hit(4); done(); }    /* each misses: out */
    CHECK(G.out_mask == 0x7E && G.current == 7, "KL8: six out, seat 8 to play");
    G.score[7] = 1; shot(-1, false); hit(4); done();
    CHECK(G.winner == 0 && G.end_reason == GE_LAST_STANDING, "KL8: last one standing out of eight");
}

static void test_threeball_practice(void)
{
    game_config_t c; game_config_default(&c, GM_THREEBALL); c.players = 2; setup_cfg(&c);
    shot(-1, false); hit(1); pot(1); done();
    shot(-1, false); hit(2); pot(2); pot(0); done();
    CHECK(G.score[0] == 3 && G.current == 0 && G.phase == PHASE_PLACE_CUE, "3B stroke + foul penalty, same player");
    game_place_cue(&G, &T, FX_FROM_INT(30), FX_FROM_INT(64));
    shot(-1, false); hit(3); pot(3); done();
    CHECK(G.score[0] == 4 && G.current == 1 && (G.last_flags & GL_INNING) && G.is_break, "3B rack done: next player breaks");
    game_place_cue(&G, &T, T.balls[0].x, T.balls[0].y);
    shot(-1, false); hit(1); pot(1); pot(2); pot(3); done();
    CHECK(G.winner == 1 && G.end_reason == GE_STROKES, "3B fewest strokes wins");
    /* a tie is played off, not given to seat 0 (the host on the link) */
    game_config_default(&c, GM_THREEBALL); c.players = 3; setup_cfg(&c);
    shot(-1, false); hit(1); pot(1); pot(2); pot(3); done();                     /* seat 0: 1 stroke */
    game_place_cue(&G, &T, T.balls[0].x, T.balls[0].y);
    shot(-1, false); hit(1); pot(1); done();                                     /* seat 1: 2 strokes */
    shot(-1, false); hit(2); pot(2); pot(3); done();
    CHECK(G.current == 2, "3B tie test: third player up");
    game_place_cue(&G, &T, T.balls[0].x, T.balls[0].y);
    shot(-1, false); hit(1); pot(1); pot(2); pot(3); done();                     /* seat 2: 1 stroke - tie */
    CHECK(G.winner < 0 && G.phase != PHASE_FRAME_OVER, "3B tie: no winner yet");
    CHECK((G.last_flags & GL_INNING) && (G.last_flags & GL_OUT) && G.out_mask == 2 && G.current == 0 &&
          G.score[0] == 0 && G.score[2] == 0, "3B tie: play-off between the tied two, seat 1 out");
    game_place_cue(&G, &T, T.balls[0].x, T.balls[0].y);
    shot(-1, false); hit(1); pot(1); done();                                     /* play-off: seat 0 takes 2 */
    shot(-1, false); hit(2); pot(2); pot(3); done();
    CHECK(G.current == 2, "3B play-off: skips the player who is out");
    game_place_cue(&G, &T, T.balls[0].x, T.balls[0].y);
    shot(-1, false); hit(1); pot(1); pot(2); pot(3); done();                     /* seat 2 takes 1 */
    CHECK(G.winner == 2 && G.end_reason == GE_STROKES, "3B play-off: fewer strokes wins, not the first seat");
    setup(GM_PRACTICE);
    shot(-1, false); hit(1); pot(0); done();
    CHECK(G.phase == PHASE_PLACE_CUE && G.place_anywhere && G.current == 0, "PR scratch: ball in hand anywhere");
}

/* ---- simulated games on the real physics ---- */
static uint32_t hash_table(const table_t *t)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < NUM_BALLS; i++) {
        const uint32_t v[3] = { (uint32_t)t->balls[i].x, (uint32_t)t->balls[i].y, t->balls[i].state };
        for (int k = 0; k < 3; k++) { h ^= v[k]; h *= 16777619u; }
    }
    return h;
}

static int pushes, curls;
/* play one game CPU v CPU; returns shots taken, or -1 if it did not finish */
static int play_game(game_t *g, table_t *t, uint32_t seed, int max_shots, int *fouls)
{
    cpu_t c; cpu_shot_t s;
    int shots = 0;
    while (game_phase(g) != PHASE_FRAME_OVER) {
        if (shots >= max_shots) return -1;
        if (game_phase(g) == PHASE_PLACE_CUE) {
            fx x, y;
            game_cpu_place(g, t, &x, &y);
            if (!game_place_cue(g, t, x, y)) { game_default_cue_pos(g, t, &x, &y); if (!game_place_cue(g, t, x, y)) return -2; }
        }
        if (game_deciding(g)) game_decide(g, game_cpu_play_on(g, t));
        if (game_choosing(g)) { game_choose(g, t, game_cpu_choice(g, t)); continue; }
        game_cpu_begin(g, &c, t, seed + (uint32_t)shots * 77u);
        while (!cpu_think(&c, &g->eng, t)) {}
        cpu_get_shot(&c, &s);
        if (game_needs_call(g)) game_set_call_pocket(g, cpu_target_pocket(&c));
        if (!game_take_shot(g, t, s.dx, s.dy, s.power, s.side, s.top, cpu_target(&c), s.push && game_push_available(g))) return -3;
        if (s.elev) table_shot_curl(t, (fx)s.elev * (FX_ONE / 4));     /* as main.c's act_shot */
        if (s.push) pushes++;
        if (s.elev) curls++;
        while (!game_update(g, t)) {}
        if (g->last_foul) (*fouls)++;
        shots++;
    }
    return shots;
}

static void test_sim_level(int level, int games)
{
    printf("\nCPU v CPU, %d games per mode (level %d):\n  %-20s %6s %8s %8s\n", games, level, "mode", "done", "shots", "fouls");
    pushes = curls = 0;
    for (int mode = 0; mode < GM_COUNT; mode++) {
        int finished = 0, tot = 0, fouls = 0;
        for (int k = 0; k < games; k++) {
            game_config_t c; game_config_default(&c, mode);
            c.cpu_level = (uint8_t)level;
            if (mode == GM_STRAIGHT) c.target = 25;
            c.cpu_mask = 0xF;
            game_init(&G, &c);
            game_new_frame(&G, &T, k & 1);
            G.rng ^= (uint32_t)k * 2654435761u;
            game_new_frame(&G, &T, k & 1);
            int n = play_game(&G, &T, (uint32_t)k * 1000u + 17u, mode == GM_STRAIGHT ? 3000 : 1500, &fouls);
            if (n > 0) { finished++; tot += n; }
            else CHECK(n == -1, "%s game %d: error %d", game_mode_name(mode), k, n);
        }
        printf("  %-20s %3d/%d %8d %8d\n", game_mode_name(mode), finished, games, finished ? tot / finished : 0, fouls);
        CHECK(finished == games, "%s: every simulated game finishes (level %d)", game_mode_name(mode), level);
    }
    if (level == CPU_PRO) printf("  pro: %d push-outs, %d curls\n", pushes, curls);
}
static void test_sim(void) { test_sim_level(CPU_NORMAL, 20); test_sim_level(CPU_PRO, 10); }

/* English through game_t must be the original engine exactly */
static void test_english_passthrough(void)
{
    rules_config_t rc; rules_config_default(&rc);
    game_config_t gc; game_config_default(&gc, GM_ENGLISH); gc.eng = rc;
    static table_t ta, tb; match_t m; game_t g;
    int same = 1;
    for (int k = 0; k < 6 && same; k++) {
        memset(&m, 0, sizeof m); memset(&g, 0, sizeof g);   /* memcmp below sees padding bytes too */
        match_init(&m, &rc); table_clear(&ta); match_new_frame(&m, &ta, k & 1);
        game_init(&g, &gc); table_clear(&tb); game_new_frame(&g, &tb, k & 1);
        for (int shot_no = 0; shot_no < 80 && m.phase != PHASE_FRAME_OVER; shot_no++) {
            cpu_t ca, cb; cpu_shot_t sa, sb;
            if (m.phase == PHASE_PLACE_CUE) { fx x, y; cpu_place(&ta, &x, &y); match_place_cue(&m, &ta, x, y); }
            if (game_phase(&g) == PHASE_PLACE_CUE) { fx x, y; game_cpu_place(&g, &tb, &x, &y); game_place_cue(&g, &tb, x, y); }
            uint32_t seed = (uint32_t)(k * 131 + shot_no);
            cpu_set_level(CPU_NORMAL);            /* the default level, which game_cpu_begin sets for cb */
            cpu_begin(&ca, &m, &ta, seed); while (!cpu_think(&ca, &m, &ta)) {}
            game_cpu_begin(&g, &cb, &tb, seed); while (!cpu_think(&cb, &g.eng, &tb)) {}
            cpu_get_shot(&ca, &sa); cpu_get_shot(&cb, &sb);
            match_take_shot_spin(&m, &ta, sa.dx, sa.dy, sa.power, sa.side, sa.top);
            game_take_shot(&g, &tb, sb.dx, sb.dy, sb.power, sb.side, sb.top, -1, false);
            while (!match_update(&m, &ta)) {}
            while (!game_update(&g, &tb)) {}
            if (hash_table(&ta) != hash_table(&tb) || memcmp(&m, &g.eng, sizeof m) != 0) { same = 0; break; }
        }
    }
    CHECK(same, "English through game_t = the original engine, shot for shot");
}

int main(void)
{
    test_us8(); test_nine(); test_ten_seven(); test_rotation(); test_straight(); test_onepocket();
    test_cutthroat(); test_call_pocket(); test_killer(); test_threeball_practice(); test_english_passthrough();
    test_sim();
    printf("\n%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
