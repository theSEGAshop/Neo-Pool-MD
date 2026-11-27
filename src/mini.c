/* mini.c - the pause menu's mini games (see mini.h). Platform independent and deterministic: everything
 * here runs the same on both consoles of a link game, given the same commits in the same order. */
#include "mini.h"
#include "fineaim.h"
#include "minifmt.h"
#include <string.h>

#define PX(v)   FX_FROM_INT(v)
#define IPX(v)  ((int)(((v) + 0x8000) >> 16))          /* 16.16 -> nearest pixel */
#define TW 256
#define TH 128
#define BIT(i)  ((uint16_t)(1u << (i)))
#define SEATBIT(s) ((uint8_t)(1u << (s)))
#define ON(t, i) ((t)->balls[i].state == BALL_ON_TABLE)
#define ROLL_MAX_FRAMES 2400                          /* 40 seconds: anything still moving is stopped */

char mini_msg[41];
uint16_t mini_msg_serial;
uint8_t mini_sound;
static const char *nm[MG_SEATS] = { "P1", "P2", "P3", "P4" };

void mini_set_names(const char *const names[MG_SEATS])
{
    for (int s = 0; s < MG_SEATS; s++) nm[s] = names[s];
}

#define say(...) do { mini_snprintf(mini_msg, sizeof mini_msg, __VA_ARGS__); mini_msg_serial++; } while (0)

/* ------------------------------------------------------------------ the list */

typedef struct { const char *name; const char *rules[3]; uint8_t turn, input, low; } mg_info_t;
static const mg_info_t info[MG_COUNT] = {
    { "SUMO",          { "EVERYONE SHOOTS AT ONCE.", "KNOCK THE OTHERS INTO POCKETS.", "LAST BALL STANDING. FIRST TO 3." }, 0, MU_SHOT, 0 },
    { "BULLSEYE",      { "EVERYONE ROLLS AT ONCE.", "STOP NEAREST THE TARGET: 3-2-1.", "DEAD CENTRE +2. FIVE ROUNDS." }, 0, MU_SHOT, 0 },
    { "LAG RACE",      { "OFF THE FAR CUSHION AND BACK.", "NEAREST THE NEAR CUSHION WINS.", "TOUCH IT AGAIN AND YOU'RE BUST." }, 0, MU_SHOT, 0 },
    { "CHICKEN",       { "ROLL AT THE FAR CUSHION.", "CLOSEST WITHOUT TOUCHING IT", "WINS. NERVE NOT POWER." }, 0, MU_SHOT, 0 },
    { "HUNGRY POCKETS",{ "EACH PLAYER OWNS A CORNER.", "SHOOT BALLS INTO YOURS: +1.", "YOUR OWN BALL IN: -1." }, 0, MU_SHOT, 0 },
    { "BOWLING",       { "TEN PINS, TWO ROLLS A FRAME.", "STRIKE +5, SPARE +3.", "THREE FRAMES EACH." }, 1, MU_SHOT, 0 },
    { "POOL GOLF",     { "POT YOUR BALL IN THE HOLE.", "WRONG POCKET: +1 AND RE-TEE.", "FOUR HOLES. FEWEST STROKES." }, 0, MU_SHOT, 1 },
    { "HOT POTATO",    { "THE 8 IS A BOMB. LAST ONE TO", "TOUCH IT WHEN IT BLOWS LOSES", "A LIFE. POT IT AND IT BLOWS!" }, 0, MU_SHOT, 0 },
    { "ZOMBIES",       { "ONE ZOMBIE TO START. ANYONE", "IT TOUCHES TURNS. LAST HUMAN", "STANDING SCORES. RUN!" }, 0, MU_SHOT, 0 },
    { "BREAK KING",    { "BREAK A FULL RACK.", "A POINT FOR EVERY BALL POTTED.", "THE 8 IN +5. SCRATCH: NOTHING." }, 1, MU_SHOT, 0 },
    { "PICK A POCKET", { "EVERYONE PICKS A POCKET, THEN", "THE CUE BALL GOES WILD 3 TIMES.", "SCORE THE NUMBERS IN YOURS." }, 0, MU_POCKET, 0 },
    { "TRICK SHOTS",   { "FAMOUS TRICK SHOTS. ONE GO", "EACH. MAKE IT, SCORE ITS", "POINTS. FIVE TRICKS." }, 1, MU_SHOT, 0 },
    { "CURLING",       { "TWO STONES EACH PER END.", "NEAREST THE BUTTON SCORES.", "SHORT OF HALFWAY IS OFF." }, 1, MU_SHOT, 0 },
    { "KING OF THE HILL", { "EVERYONE SHOOTS AT ONCE.", "IN THE RING AT THE END: +1,", "ALONE IN IT: +2. EIGHT ROUNDS." }, 0, MU_SHOT, 0 },
    { "CUSHION CALL",  { "CALL 1-5 CUSHIONS (TAP B),", "THEN HIT EXACTLY THAT MANY.", "SCORE WHAT YOU CALLED." }, 1, MU_CALL, 0 },
    { "LONG POT LADDER", { "POT THE 8 TO CLIMB A RUNG.", "EACH RUNG IS FURTHER AND", "THINNER. MISS AND YOU'RE DOWN." }, 1, MU_SHOT, 0 },
    { "MINEFIELD",     { "ROLL AS FAR AS YOU CAN.", "TOUCH A STRIPE AND BOOM!", "THREE RUNS, DISTANCE ADDS UP." }, 0, MU_SHOT, 0 },
    { "POT LUCK",      { "THREE SHOTS AT A SCATTER.", "EACH BALL SCORES ITS NUMBER.", "SCRATCH: -5." }, 1, MU_SHOT, 0 },
    { "CANNON",        { "HIT BOTH BALLS IN ONE SHOT", "FOR A POINT AND GO AGAIN.", "MISS AND YOUR TURN ENDS." }, 1, MU_SHOT, 0 },
    { "JACK ATTACK",   { "ROLL TWO BALLS AT THE JACK,", "EVERYONE AT ONCE. NEAREST", "SCORES, LIKE BOWLS." }, 0, MU_SHOT, 0 },
};

const char *mini_name(int g) { return g >= 0 && g < MG_COUNT ? info[g].name : "?"; }
const char *mini_rules(int g, int line) { return g >= 0 && g < MG_COUNT && line >= 0 && line < 3 ? info[g].rules[line] : ""; }
bool mini_turn_based(int g) { return g >= 0 && g < MG_COUNT && info[g].turn; }
bool mini_low_wins(int g) { return g >= 0 && g < MG_COUNT && info[g].low; }
uint8_t mini_input(const mg_t *m) { return info[m->game].input; }

/* ------------------------------------------------------------------ helpers */

static uint32_t rnd(mg_t *m) { m->rng = m->rng * 1103515245u + 12345u; return (m->rng >> 16) & 0x7FFF; }
static int rnd_in(mg_t *m, int lo, int hi) { return lo + (int)(rnd(m) % (uint32_t)(hi - lo + 1)); }

static int popc8(uint8_t v) { int n = 0; while (v) { n += v & 1; v >>= 1; } return n; }
static bool in(const mg_t *m, int s) { return (m->in_mask >> s) & 1; }
static int players(const mg_t *m) { return popc8(m->in_mask); }
static int first_in(const mg_t *m) { for (int s = 0; s < MG_SEATS; s++) if (in(m, s)) return s; return 0; }
static int next_in(const mg_t *m, int s)          /* the next seat in play after s, -1 after the last */
{
    for (int k = s + 1; k < MG_SEATS; k++) if (in(m, k)) return k;
    return -1;
}
static int lane_of(const mg_t *m, int s)          /* 0.. among the seats in play */
{
    int k = 0;
    for (int i = 0; i < s; i++) k += in(m, i);
    return k;
}


static bool clear_at(const table_t *t, fx x, fx y, int self)
{
    const fx r = ball_radius(self);
    if (x < r + FX_ONE || x > PX(TW) - r - FX_ONE || y < r + FX_ONE || y > PX(TH) - r - FX_ONE) return false;
    if (!table_cushion_clear(x, y, r + FX_ONE)) return false;
    for (int i = 0; i < NUM_BALLS; i++)
        if (i != self && ON(t, i) && fx_len(t->balls[i].x - x, t->balls[i].y - y) < r + ball_radius(i) + FX_ONE)
            return false;
    return true;
}

/* a ball at (x, y) px, or the nearest free point found around it */
static void put(table_t *t, int id, int x, int y)
{
    static const int8_t off[25][2] = { {0,0},{8,0},{-8,0},{0,8},{0,-8},{8,8},{-8,8},{8,-8},{-8,-8},{16,0},{-16,0},
        {0,16},{0,-16},{16,8},{-16,8},{16,-8},{-16,-8},{8,16},{-8,16},{8,-16},{-8,-16},{24,0},{-24,0},{0,24},{0,-24} };
    t->balls[id].state = BALL_POTTED;
    for (int k = 0; k < 25; k++) {
        const fx fx_ = PX(x + off[k][0]), fy = PX(y + off[k][1]);
        if (clear_at(t, fx_, fy, id)) { table_set_ball(t, id, fx_, fy); return; }
    }
    table_set_ball(t, id, PX(x), PX(y));            /* nowhere free: overlapping beats missing */
}

static void scatter(mg_t *m, table_t *t, int id, int x0, int x1, int y0, int y1)
{
    for (int k = 0; k < 60; k++) {
        const int x = rnd_in(m, x0, x1), y = rnd_in(m, y0, y1);
        if (clear_at(t, PX(x), PX(y), id)) { table_set_ball(t, id, PX(x), PX(y)); return; }
    }
    put(t, id, (x0 + x1) / 2, (y0 + y1) / 2);
}

static void remove_ball(table_t *t, int id)
{
    ball_t *b = &t->balls[id];
    b->state = BALL_POTTED; b->vx = b->vy = b->rx = b->ry = b->sz = 0;
}

static void clear_all(table_t *t) { table_clear(t); }

/* the rack: 15 balls in the triangle, the 8 in the middle */
static void rack15(mg_t *m, table_t *t)
{
    uint8_t ids[15], n = 0;
    for (int i = 1; i <= 15; i++) if (i != 8) ids[n++] = (uint8_t)i;
    for (int i = 13; i > 0; i--) { const int j = (int)(rnd(m) % (uint32_t)(i + 1)); const uint8_t v = ids[i]; ids[i] = ids[j]; ids[j] = v; }
    int k = 0, idx = 0;
    for (int row = 0; row < 5; row++)
        for (int c = 0; c <= row; c++, idx++) {
            const int id = idx == 4 ? 8 : ids[k++];
            table_set_ball(t, id, RACK_APEX_X + (fx)row * RACK_ROW_DX, TABLE_H / 2 + (fx)(2 * c - row) * BALL_R);
        }
}

fx mini_speed(uint8_t power) { return (fx)((int32_t)3084 * power * power / 255); }   /* 0 .. 12.0: fine control when gentle */

static void shoot(table_t *t, int id, const mg_commit_t *c)
{
    if (id < 0 || id >= NUM_BALLS || !ON(t, id)) return;
    ball_t *b = &t->balls[id];
    fx dx, dy;
    aim16_dir((uint16_t)(c->aim & (AIM16_TURN - 1)), &dx, &dy);
    const fx sp = mini_speed(c->power);
    b->vx = fx_mul(dx, sp); b->vy = fx_mul(dy, sp);
    b->rx = b->vx; b->ry = b->vy; b->sz = 0;      /* natural roll */
}

/* pocket centres (px), in game_pocket_of's order: 0 top left, 1 top right, 2 bottom left, 3 bottom right,
   4 top middle, 5 bottom middle */
static const int16_t pocket_px[6][2] = { {1,1}, {255,1}, {1,127}, {255,127}, {128,-3}, {128,131} };
static int pocket_of(const table_t *t, int id)
{
    const fx x = t->balls[id].x, y = t->balls[id].y;
    if (fx_abs(x - TABLE_W / 2) < POCKET_MOUTH) return y < TABLE_H / 2 ? 4 : 5;
    return (x < TABLE_W / 2 ? 0 : 1) + (y < TABLE_H / 2 ? 0 : 2);
}
/* was ball id on the table when the roll began, and is it potted now */
static bool dropped(const mg_t *m, const table_t *t, int id) { return m->sx[id] != -999 && !ON(t, id); }

/* lanes along the baulk end: y for the k-th seat in play of n */
static int lane_y(int k, int n) { return 16 + (96 * (2 * k + 1)) / (2 * (n < 1 ? 1 : n)); }

/* four spots round the middle (sumo, potato, zombies) */
static const int16_t ring4[4][2] = { {78, 64}, {178, 64}, {128, 26}, {128, 102} };
/* four corners' start spots (hungry pockets, hill) and the corner each seat owns */
static const int16_t corner4[4][2] = { {30, 24}, {226, 104}, {226, 24}, {30, 104} };
static const uint8_t corner_pocket[4] = { 0, 3, 1, 2 };

static void say_turn(const mg_t *m)
{
    if (mini_turn_based(m->game)) say(" %s - %s TO SHOOT", mini_name(m->game), nm[m->turn]);
}

/* ranking by score: 3 / 2 / 1 points for the best three of `key` (lower key better); -1 = no score */
static void award_321(mg_t *m, const int32_t *key, uint8_t mask, int *best_seat)
{
    static const int8_t pts[4] = { 3, 2, 1, 0 };
    *best_seat = -1;
    uint8_t used = 0;
    for (int place = 0; place < 4; place++) {
        int b = -1;
        for (int s = 0; s < MG_SEATS; s++)
            if ((mask >> s) & 1 && !((used >> s) & 1) && key[s] >= 0 && (b < 0 || key[s] < key[b])) b = s;
        if (b < 0) break;
        used |= SEATBIT(b);
        m->score[b] = (int16_t)(m->score[b] + pts[place]);
        if (place == 0) *best_seat = b;
    }
}

/* ------------------------------------------------------------------ trick shot layouts
 * Each: the cue ball, up to 6 balls, the balls that must drop (all of them; the cue ball must not), the
 * pocket they must drop in (-1 any), points, and the CPU's line (found by tests/mini_test.c's search). */
typedef struct {
    const char *name;
    int16_t cue[2];
    uint8_t n;
    struct { uint8_t id; int16_t x, y; } b[6];
    uint16_t target; int8_t pocket; uint8_t pts;
    uint16_t aim; uint8_t power;
} trick_t;

#include "mini_tricks.h"                         /* static const trick_t tricks[N_TRICKS] */

/* ------------------------------------------------------------------ ladder rungs */
/* rung k (0..): the 8 further from its pocket and the cue ball at a wider cut, each step */
static void ladder_layout(mg_t *m, table_t *t)
{
    clear_all(t);
    const int k = m->layout;
    for (int tries = 0; tries < 40; tries++) {
        const int p = rnd_in(m, 0, 3);              /* a corner pocket */
        const int px = pocket_px[p][0], py = pocket_px[p][1];
        const int sxs = px < 128 ? 1 : -1, sys = py < 64 ? 1 : -1;
        /* the 8: along a line out of the pocket, 20..120 px away */
        const int d8 = 22 + k * 11 + rnd_in(m, 0, 8);
        const uint16_t a_out = (uint16_t)aim16_from_vector(PX(sxs * 2 + rnd_in(m, -1, 1)), PX(sys * 1));
        fx ux, uy;
        aim16_dir((uint16_t)(a_out + rnd_in(m, -600, 600)), &ux, &uy);
        const fx ox = PX(px) + ux * d8, oy = PX(py) + uy * d8;
        /* the cue ball: behind the 8 on the pocket line, turned by the cut */
        const int cut = 300 + k * 260;              /* aim16 units: about 7 degrees, +5.7 a rung */
        const uint16_t a_line = (uint16_t)aim16_from_vector(ox - PX(px), oy - PX(py));
        fx cx, cy;
        aim16_dir((uint16_t)(a_line + ((rnd(m) & 1) ? cut : -cut)), &cx, &cy);
        const int dc = 30 + k * 9;
        const fx qx = ox + cx * dc, qy = oy + cy * dc;
        t->balls[8].state = BALL_POTTED; t->balls[0].state = BALL_POTTED;
        if (!clear_at(t, ox, oy, 8)) continue;
        table_set_ball(t, 8, ox, oy);
        if (!clear_at(t, qx, qy, 0)) { remove_ball(t, 8); continue; }
        table_set_ball(t, 0, qx, qy);
        m->hole = (int8_t)p;
        return;
    }
    table_set_ball(t, 8, PX(200), PX(40)); table_set_ball(t, 0, PX(150), PX(64)); m->hole = 1;   /* never needed */
}

/* ------------------------------------------------------------------ setting up */

static void set_need_all(mg_t *m)             /* SIM: every seat in play and not out of the round */
{
    m->need = 0;
    for (int s = 0; s < MG_SEATS; s++) if (in(m, s) && !(m->flags[s] & MF_OUT)) m->need |= SEATBIT(s);
    m->done = 0;
}
static void set_need_turn(mg_t *m) { m->need = SEATBIT(m->turn); m->done = 0; }

static void seat_balls_ring(mg_t *m, table_t *t)
{
    for (int s = 0; s < MG_SEATS; s++) {
        m->ball[s] = (uint8_t)(1 + s);
        if (in(m, s) && !(m->flags[s] & MF_OUT)) put(t, 1 + s, ring4[s][0], ring4[s][1]);
        else remove_ball(t, 1 + s);
    }
}

static void lanes(mg_t *m, table_t *t, int x, int id_base)
{
    const int n = players(m);
    for (int s = 0; s < MG_SEATS; s++) {
        m->ball[s] = (uint8_t)(id_base + s);
        if (in(m, s)) put(t, id_base + s, x, lane_y(lane_of(m, s), n));
    }
}

static void bowling_rack(table_t *t)
{
    static const int8_t pin[10][2] = { {0,0}, {12,-6},{12,6}, {24,-12},{24,0},{24,12}, {36,-18},{36,-6},{36,6},{36,18} };
    for (int i = 0; i < 10; i++) table_set_ball(t, 5 + i, PX(172 + pin[i][0]), PX(64 + pin[i][1]));
}

static void golf_hole(mg_t *m, table_t *t)
{
    clear_all(t);
    m->hole = (int8_t)rnd_in(m, 0, 5);
    const int n = players(m);
    int tx, ty;                                        /* the tee: the far end from the hole */
    if (m->hole == 4 || m->hole == 5) { tx = (rnd(m) & 1) ? 34 : 222; ty = 64; }
    else { tx = pocket_px[m->hole][0] < 128 ? 226 : 30; ty = pocket_px[m->hole][1] < 64 ? 96 : 32; }
    for (int s = 0; s < MG_SEATS; s++) {
        m->ball[s] = (uint8_t)(1 + s);
        m->flags[s] &= (uint8_t)~MF_DONE;
        m->aux[s] = 0;
        if (in(m, s)) put(t, 1 + s, tx, ty - 18 + lane_of(m, s) * 36 / (n > 1 ? n - 1 : 1));
    }
    m->tx = (int16_t)tx; m->ty = (int16_t)ty;           /* the tee, for re-teeing */
    for (int id = 9; id <= 13; id++) scatter(m, t, id, 70, 186, 16, 112);   /* the trees */
}

static void potato_layout(mg_t *m, table_t *t)
{
    clear_all(t);
    for (int s = 0; s < MG_SEATS; s++) if (m->aux[s] <= 0) m->flags[s] |= MF_OUT;
    seat_balls_ring(m, t);
    put(t, 8, 128, 64);
    m->fuse = (uint8_t)rnd_in(m, 2, 5);
    m->hole = -1;
}

static void zombie_wave(mg_t *m, table_t *t)
{
    clear_all(t);
    int z = first_in(m);                               /* the starting zombie: the next seat each wave */
    for (int k = 0; k < m->round; k++) { z = next_in(m, z); if (z < 0) z = first_in(m); }
    for (int s = 0; s < MG_SEATS; s++) m->flags[s] = (uint8_t)(s == z ? MF_ZOMBIE : 0);
    seat_balls_ring(m, t);
    m->shots = 0;
}

static void curling_end(mg_t *m, table_t *t)
{
    clear_all(t);
    m->sub = 0;
    m->turn = (uint8_t)first_in(m);
    m->tx = 196; m->ty = 64; m->tr = 22;
}
static int curling_stone(const mg_t *m, int seat) { return m->sub < players(m) ? 1 + seat : 9 + seat; }

static void hungry_layout(mg_t *m, table_t *t)
{
    clear_all(t);
    for (int s = 0; s < MG_SEATS; s++) {
        m->ball[s] = (uint8_t)(1 + s);
        if (in(m, s)) put(t, 1 + s, corner4[lane_of(m, s)][0], corner4[lane_of(m, s)][1]);
    }
    for (int id = 5; id <= 15; id++) scatter(m, t, id, 76, 180, 20, 108);
}

static void mines_layout(mg_t *m, table_t *t)
{
    clear_all(t);
    for (int s = 0; s < MG_SEATS; s++) m->flags[s] = 0;
    lanes(m, t, 18, 1);
    m->pins = 0;
    for (int id = 9; id <= 15; id++) { scatter(m, t, id, 60, 236, 10, 118); m->pins |= BIT(id); }
}

static void potluck_layout(mg_t *m, table_t *t, uint32_t seed)
{
    const uint32_t keep = m->rng;
    m->rng = seed;                                     /* the same scatter for everyone in the round */
    clear_all(t);
    for (int id = 5; id <= 15; id++) scatter(m, t, id, 90, 240, 10, 118);
    put(t, 0, 40, 64);
    m->rng = keep;
}

static void cannon_layout(mg_t *m, table_t *t)
{
    clear_all(t);
    scatter(m, t, 0, 20, 100, 20, 108);
    scatter(m, t, 2, 110, 236, 14, 114);
    scatter(m, t, 3, 110, 236, 14, 114);
}

static void jack_end(mg_t *m, table_t *t)
{
    clear_all(t);
    m->sub = 0;
    scatter(m, t, 0, 150, 230, 24, 104);
    lanes(m, t, 22, 1);
}

static void trick_layout(mg_t *m, table_t *t)
{
    const trick_t *k = &tricks[m->layout];
    clear_all(t);
    for (int i = 0; i < k->n; i++) table_set_ball(t, k->b[i].id, PX(k->b[i].x), PX(k->b[i].y));
    table_set_ball(t, 0, PX(k->cue[0]), PX(k->cue[1]));
    m->pins = k->target; m->hole = k->pocket;
}

/* the start of a turn in the TURN games: lay out the table for m->turn */
static void turn_layout(mg_t *m, table_t *t)
{
    const int s = m->turn;
    switch (m->game) {
    case MG_BOWLING:
        if (m->sub == 0) { clear_all(t); bowling_rack(t); m->pins = 0x7FE0; }
        for (int i = 1; i <= 4; i++) remove_ball(t, i);
        put(t, 1 + s, 40, 64); m->ball[s] = (uint8_t)(1 + s);
        break;
    case MG_BREAK:
        clear_all(t); rack15(m, t); put(t, 0, 44, 64); m->ball[s] = 0;
        break;
    case MG_TRICK: trick_layout(m, t); m->ball[s] = 0; break;
    case MG_CURLING: {
        const int id = curling_stone(m, s);
        put(t, id, 40, 64); m->ball[s] = (uint8_t)id;
        break; }
    case MG_CUSHION:
        clear_all(t); scatter(m, t, 1 + s, 40, 216, 30, 98); m->ball[s] = (uint8_t)(1 + s); m->aux[s] = 0;
        break;
    case MG_LADDER: ladder_layout(m, t); m->ball[s] = 0; break;
    case MG_POTLUCK: if (m->sub == 0) potluck_layout(m, t, 0x9E3779B9u * (uint32_t)(m->round + 1) ^ m->fuse); m->ball[s] = 0; break;
    case MG_CANNON: if (m->sub == 0) cannon_layout(m, t); m->ball[s] = 0; break;
    default: break;
    }
    set_need_turn(m);
    say_turn(m);
}

static void round_layout(mg_t *m, table_t *t)
{
    switch (m->game) {
    case MG_SUMO:
        clear_all(t);
        for (int s = 0; s < MG_SEATS; s++) m->flags[s] = 0;
        seat_balls_ring(m, t); m->shots = 0;
        say(" SUMO - ROUND %d. FIGHT!", m->round + 1);
        break;
    case MG_BULLSEYE:
        clear_all(t); lanes(m, t, 24, 1);
        m->tx = (int16_t)rnd_in(m, 150, 222); m->ty = (int16_t)rnd_in(m, 28, 100); m->tr = 10;
        say(" BULLSEYE - ROUND %d OF %d", m->round + 1, m->rounds);
        break;
    case MG_LAG:
        clear_all(t); lanes(m, t, 20, 1);
        for (int s = 0; s < MG_SEATS; s++) m->flags[s] = 0;
        say(" LAG RACE - ROUND %d OF %d", m->round + 1, m->rounds);
        break;
    case MG_CHICKEN:
        clear_all(t); lanes(m, t, 20, 1);
        for (int s = 0; s < MG_SEATS; s++) m->flags[s] = 0;
        say(" CHICKEN - ROUND %d OF %d", m->round + 1, m->rounds);
        break;
    case MG_HUNGRY: break;                             /* one layout for the whole game (mini_start) */
    case MG_GOLF: golf_hole(m, t); say(" POOL GOLF - HOLE %d OF %d", m->round + 1, m->rounds); break;
    case MG_POTATO: potato_layout(m, t); say(" HOT POTATO - THE FUSE IS LIT..."); break;
    case MG_ZOMBIES: {
        zombie_wave(m, t);
        int z = 0; for (int s = 0; s < MG_SEATS; s++) if (m->flags[s] & MF_ZOMBIE) z = s;
        say(" WAVE %d - %s IS A ZOMBIE!", m->round + 1, nm[z]);
        break; }
    case MG_POCKET:
        clear_all(t);
        for (int id = 1; id <= 15; id++) scatter(m, t, id, 12, 244, 10, 118);
        put(t, 0, 128, 64);
        for (int s = 0; s < MG_SEATS; s++) m->ball[s] = 0xFF;
        say(" PICK A POCKET - ROUND %d OF %d", m->round + 1, m->rounds);
        break;
    case MG_HILL:
        if (m->round == 0) {
            clear_all(t);
            for (int s = 0; s < MG_SEATS; s++) { m->ball[s] = (uint8_t)(1 + s); if (in(m, s)) put(t, 1 + s, corner4[s][0], corner4[s][1]); }
            m->tx = 128; m->ty = 64; m->tr = 18;
        }
        say(" KING OF THE HILL - ROUND %d OF %d", m->round + 1, m->rounds);
        break;
    case MG_MINES: mines_layout(m, t); say(" MINEFIELD - RUN %d OF %d", m->round + 1, m->rounds); break;
    case MG_JACK: jack_end(m, t); say(" JACK ATTACK - END %d OF %d", m->round + 1, m->rounds); break;
    default: break;
    }
    if (m->game == MG_JACK) { m->tx = (int16_t)IPX(t->balls[0].x); m->ty = (int16_t)IPX(t->balls[0].y); m->tr = 0; }
    set_need_all(m);
}

void mini_start(mg_t *m, table_t *t, int game, uint8_t in_mask, uint32_t seed)
{
    memset(m, 0, sizeof *m);
    m->game = (uint8_t)(game >= 0 && game < MG_COUNT ? game : 0);
    m->in_mask = in_mask & 0x0F;
    m->rng = seed ^ 0x5DEECE66u;
    for (int k = 0; k < 4; k++) rnd(m);
    m->winner = -1; m->tx = m->ty = -1; m->hole = -1;
    for (int s = 0; s < MG_SEATS; s++) { m->ball[s] = (uint8_t)(1 + s); m->c[s].aim = 0; m->c[s].power = 60; }
    for (int i = 0; i < NUM_BALLS; i++) m->sx[i] = -999;
    static const uint8_t rounds[MG_COUNT] = { 7, 5, 5, 5, 12, 3, 4, 20, 4, 2, 5, 5, 3, 8, 3, 2, 3, 2, 3, 3 };
    m->rounds = rounds[m->game];
    m->phase = MP_AIM;
    clear_all(t);
    switch (m->game) {
    case MG_ZOMBIES: m->rounds = (uint8_t)players(m); break;
    case MG_POTATO: for (int s = 0; s < MG_SEATS; s++) m->aux[s] = m->score[s] = 3; break;
    case MG_HUNGRY: hungry_layout(m, t); say(" HUNGRY POCKETS - FEED YOUR POCKET!"); break;
    case MG_TRICK: {                                   /* five different tricks, in a random order */
        uint8_t ord[N_TRICKS];
        for (int i = 0; i < N_TRICKS; i++) ord[i] = (uint8_t)i;
        for (int i = N_TRICKS - 1; i > 0; i--) { const int j = (int)(rnd(m) % (uint32_t)(i + 1)); const uint8_t v = ord[i]; ord[i] = ord[j]; ord[j] = v; }
        m->rounds = N_TRICKS < 5 ? N_TRICKS : 5;
        m->fuse = 0;
        for (int i = 0; i < 4; i++) m->aux[i] = 0;
        /* the order lives in tx (4 bits each), ty: up to 8 tricks */
        m->tx = (int16_t)(ord[0] | ord[1] << 4 | ord[2] << 8);
        m->ty = (int16_t)(ord[3] | ord[4] << 4);
        m->layout = ord[0];
        break; }
    case MG_POTLUCK: m->fuse = (uint8_t)rnd(m); break;
    default: break;
    }
    if (mini_turn_based(m->game)) {
        m->turn = (uint8_t)first_in(m);
        if (m->game == MG_CURLING) curling_end(m, t);
        turn_layout(m, t);
    } else round_layout(m, t);
}

/* ------------------------------------------------------------------ commits */

int mini_next_seat(const mg_t *m)
{
    if (m->phase != MP_AIM) return -1;
    const uint8_t left = (uint8_t)(m->need & ~m->done);
    for (int s = 0; s < MG_SEATS; s++) if ((left >> s) & 1) return s;
    return -1;
}

void mini_default_commit(const mg_t *m, const table_t *t, int seat, mg_commit_t *c)
{
    c->power = 70; c->opt = 0;
    const int id = seat >= 0 && seat < MG_SEATS ? m->ball[seat] : 0xFF;
    fx bx = PX(128), by = PX(64);
    if (id < NUM_BALLS && ON(t, id)) { bx = t->balls[id].x; by = t->balls[id].y; }
    fx tx = PX(128), ty = PX(64);
    switch (m->game) {
    case MG_BULLSEYE: case MG_CURLING: case MG_HILL: tx = PX(m->tx); ty = PX(m->ty); break;
    case MG_JACK: tx = t->balls[0].x; ty = t->balls[0].y; break;
    case MG_LAG: case MG_CHICKEN: case MG_MINES: case MG_BOWLING: tx = bx + PX(100); ty = by; break;
    case MG_GOLF: tx = PX(pocket_px[m->hole][0]); ty = PX(pocket_px[m->hole][1]); break;
    case MG_BREAK: tx = RACK_APEX_X; ty = TABLE_H / 2; c->power = 200; break;
    case MG_LADDER: tx = t->balls[8].x; ty = t->balls[8].y; break;
    case MG_HUNGRY: tx = PX(128); ty = PX(64); break;
    case MG_CUSHION: c->opt = 2; break;
    case MG_POCKET: c->opt = (uint8_t)(seat & 3); break;
    default: break;
    }
    if (tx == bx && ty == by) tx += FX_ONE;
    c->aim = aim16_from_vector(tx - bx, ty - by);
    if (m->game == MG_TRICK && m->layout < N_TRICKS) {   /* aim at the first target */
        const trick_t *k = &tricks[m->layout];
        for (int i = 0; i < k->n; i++) if (k->target & BIT(k->b[i].id)) {
            c->aim = aim16_from_vector(PX(k->b[i].x) - bx, PX(k->b[i].y) - by); break;
        }
    }
}

static void launch(mg_t *m, table_t *t)
{
    memset(&t->ev, 0, sizeof t->ev);
    t->ev.first_contact = -1;
    for (int i = 0; i < NUM_BALLS; i++) {
        phys_touch[i] = 0;
        if (ON(t, i)) { m->sx[i] = (int16_t)IPX(t->balls[i].x); m->sy[i] = (int16_t)IPX(t->balls[i].y); }
        else m->sx[i] = m->sy[i] = -999;
    }
    m->touch = 0; m->frames = 0;
    for (int s = 0; s < MG_SEATS; s++) { m->cush[s] = 0; m->sgn[s] = 0; }
    if (m->game == MG_POCKET) {                        /* the table breaks itself */
        mg_commit_t house;
        house.aim = (uint16_t)(rnd(m) & (AIM16_TURN - 1));
        house.power = (uint8_t)rnd_in(m, 235, 255); house.opt = 0;
        shoot(t, 0, &house);
    } else {
        for (int s = 0; s < MG_SEATS; s++)
            if ((m->need >> s) & 1) shoot(t, m->ball[s], &m->c[s]);
    }
    if (m->game == MG_CUSHION) {
        const ball_t *b = &t->balls[m->ball[m->turn]];
        m->sgn[m->turn] = (int8_t)((b->vx < 0 ? 1 : 0) | (b->vy < 0 ? 2 : 0));
        m->aux[m->turn] = m->c[m->turn].opt;
    }
    m->phase = MP_ROLL;
}

bool mini_commit(mg_t *m, table_t *t, int seat, const mg_commit_t *c)
{
    if (m->phase != MP_AIM || seat < 0 || seat >= MG_SEATS || !((m->need >> seat) & 1)) return false;
    m->c[seat] = *c;
    m->c[seat].aim &= AIM16_TURN - 1;
    if (m->c[seat].power < 4 && mini_input(m) != MU_POCKET) m->c[seat].power = 4;
    if (mini_input(m) == MU_POCKET && m->c[seat].opt > 5) m->c[seat].opt = 0;
    if (mini_input(m) == MU_CALL) { if (m->c[seat].opt < 1) m->c[seat].opt = 1; if (m->c[seat].opt > 5) m->c[seat].opt = 5; }
    m->done |= SEATBIT(seat);
    if ((m->done & m->need) != m->need) return false;
    launch(m, t);
    return true;
}

/* ------------------------------------------------------------------ the roll */

static uint16_t seat_ball_mask(const mg_t *m, uint8_t flags_want, uint8_t flags_not)
{
    uint16_t b = 0;
    for (int s = 0; s < MG_SEATS; s++)
        if (in(m, s) && m->ball[s] < NUM_BALLS && (m->flags[s] & flags_want) == flags_want && !(m->flags[s] & flags_not))
            b |= BIT(m->ball[s]);
    return b;
}

static void step_hooks(mg_t *m, table_t *t)
{
    switch (m->game) {
    case MG_POTATO: {
        const uint16_t mine = phys_touch[8] & seat_ball_mask(m, 0, MF_OUT);
        for (int s = 0; s < MG_SEATS; s++) if (m->ball[s] < NUM_BALLS && (mine & BIT(m->ball[s]))) { m->hole = (int8_t)s; break; }
        break; }
    case MG_ZOMBIES: {
        const uint16_t z = seat_ball_mask(m, MF_ZOMBIE, 0);
        for (int s = 0; s < MG_SEATS; s++) {
            if (!in(m, s) || (m->flags[s] & MF_ZOMBIE)) continue;
            if (phys_touch[m->ball[s]] & z) m->flags[s] |= MF_ZOMBIE;   /* bitten: it bites from now on too */
        }
        break; }
    case MG_CANNON: m->touch |= phys_touch[0]; break;
    case MG_MINES:
        for (int s = 0; s < MG_SEATS; s++) {
            const int id = m->ball[s];
            if (!in(m, s) || (m->flags[s] & MF_BAD) || !ON(t, id)) continue;
            if (phys_touch[id] & m->pins) {
                m->flags[s] |= MF_BAD;
                m->aux[s] = (int16_t)IPX(t->balls[id].x);     /* how far it got */
                remove_ball(t, id);
                say(" BOOM! %s HIT A MINE", nm[s]);
            }
        }
        break;
    case MG_LAG: case MG_CHICKEN:
        for (int s = 0; s < MG_SEATS; s++) {
            const int id = m->ball[s];
            if (!in(m, s) || !ON(t, id)) continue;
            const fx x = t->balls[id].x;
            if (x >= PX(TW) - BALL_R - FX_ONE * 3 / 2) m->flags[s] |= MF_FOOT;
            else if (x <= BALL_R + FX_ONE * 3 / 2 && (m->flags[s] & MF_FOOT)) m->flags[s] |= MF_BAD;
        }
        break;
    case MG_CUSHION: {
        const int s = m->turn, id = m->ball[s];
        if (!ON(t, id)) break;
        const ball_t *b = &t->balls[id];
        if (!b->vx && !b->vy) break;
        const int8_t sg = (int8_t)((b->vx < 0 ? 1 : 0) | (b->vy < 0 ? 2 : 0));
        const int8_t flip = (int8_t)(sg ^ m->sgn[s]);
        bool hit = false;
        if ((flip & 1) && (b->x < BALL_R + PX(3) || b->x > PX(TW) - BALL_R - PX(3))) hit = true;
        if ((flip & 2) && (b->y < BALL_R + PX(3) || b->y > PX(TH) - BALL_R - PX(3))) hit = true;
        if (hit && m->cush[s] < 99) m->cush[s]++;
        m->sgn[s] = sg;
        break; }
    default: break;
    }
    for (int i = 0; i < NUM_BALLS; i++) phys_touch[i] = 0;
}

static void settle(mg_t *m, table_t *t);

bool mini_step(mg_t *m, table_t *t)
{
    if (m->phase != MP_ROLL) return false;
    table_step(t);
    step_hooks(m, t);
    if (++m->frames >= ROLL_MAX_FRAMES)
        for (int i = 0; i < NUM_BALLS; i++) { ball_t *b = &t->balls[i]; b->vx = b->vy = b->rx = b->ry = b->sz = 0; }
    if (table_is_moving(t)) return false;
    for (int i = 0; i < NUM_BALLS; i++) t->balls[i].sz = 0;
    settle(m, t);
    m->phase = MP_RESULT;
    return true;
}

/* ------------------------------------------------------------------ scoring */

enum { AF_SHOT, AF_ROUND, AF_TURN, AF_OVER, AF_HOUSE };   /* AF_HOUSE: pick a pocket's cue ball goes again */       /* after the result: the same round again / next round / next player / done */

static int32_t d2_to(const table_t *t, int id, int x, int y)   /* squared distance in 1/16 px units */
{
    const int32_t dx = (t->balls[id].x - PX(x)) >> 12, dy = (t->balls[id].y - PX(y)) >> 12;
    return dx * dx + dy * dy;
}

/* who is nearest (x, y) with the balls in `ids` (each seat's balls: seat s owns bits in owner[]),
   and how many of their balls beat every other seat's nearest; for curling and jack */
static int nearest_scores(const mg_t *m, const table_t *t, int x, int y, int32_t maxd2, int *count)
{
    int32_t best[MG_SEATS];
    int owner_best = -1;
    for (int s = 0; s < MG_SEATS; s++) {
        best[s] = 0x7FFFFFFF;
        if (!in(m, s)) continue;
        const int ids[2] = { 1 + s, 9 + s };
        for (int k = 0; k < 2; k++) if (ON(t, ids[k])) { const int32_t d = d2_to(t, ids[k], x, y); if (d < best[s] && d <= maxd2) best[s] = d; }
        if (best[s] != 0x7FFFFFFF && (owner_best < 0 || best[s] < best[owner_best])) owner_best = s;
    }
    *count = 0;
    if (owner_best < 0) return -1;
    int32_t other = 0x7FFFFFFF;
    for (int s = 0; s < MG_SEATS; s++) if (s != owner_best && best[s] < other) other = best[s];
    const int ids[2] = { 1 + owner_best, 9 + owner_best };
    for (int k = 0; k < 2; k++) if (ON(t, ids[k]) && d2_to(t, ids[k], x, y) < other && d2_to(t, ids[k], x, y) <= maxd2) (*count)++;
    return owner_best;
}

static void settle(mg_t *m, table_t *t)
{
    int16_t before[MG_SEATS];
    for (int k = 0; k < MG_SEATS; k++) before[k] = m->score[k];
    m->after = AF_ROUND;
    const int s = m->turn;
    switch (m->game) {
    case MG_SUMO: {
        m->shots++;
        int alive = 0, last = -1;
        for (int k = 0; k < MG_SEATS; k++) {
            if (!in(m, k) || (m->flags[k] & MF_OUT)) continue;
            if (!ON(t, m->ball[k])) { m->flags[k] |= MF_OUT; continue; }
            alive++; last = k;
        }
        if (alive <= 1) {
            if (last >= 0) { m->score[last]++; say(" %s WINS THE ROUND!", nm[last]); }
            else say(" NOBODY LEFT - A DRAW");
            for (int k = 0; k < MG_SEATS; k++) if (m->score[k] >= 3) m->after = AF_OVER;
        } else if (m->shots >= 8) say(" TIME! THE ROUND IS A DRAW");
        else { say(" %d LEFT - SHOOT AGAIN", alive); m->after = AF_SHOT; }
        break; }
    case MG_BULLSEYE: {
        int32_t key[MG_SEATS]; int best;
        for (int k = 0; k < MG_SEATS; k++) key[k] = in(m, k) && ON(t, m->ball[k]) ? d2_to(t, m->ball[k], m->tx, m->ty) : -1;
        award_321(m, key, m->in_mask, &best);
        bool bull = false;
        for (int k = 0; k < MG_SEATS; k++) if (key[k] >= 0 && key[k] <= 36 * 256) { m->score[k] = (int16_t)(m->score[k] + 2); bull = true; }
        if (best >= 0) say(bull ? " BULLSEYE! %s NEAREST" : " %s IS NEAREST: +3", nm[best]); else say(" NOBODY ON THE TABLE!");
        break; }
    case MG_LAG: case MG_CHICKEN: {
        int32_t key[MG_SEATS]; int best;
        for (int k = 0; k < MG_SEATS; k++) {
            key[k] = -1;
            if (!in(m, k) || !ON(t, m->ball[k])) continue;
            const ball_t *b = &t->balls[m->ball[k]];
            if (m->game == MG_LAG) { if ((m->flags[k] & MF_FOOT) && !(m->flags[k] & MF_BAD)) key[k] = b->x >> 8; }
            else if (!(m->flags[k] & MF_FOOT)) key[k] = (PX(TW) - b->x) >> 8;
        }
        award_321(m, key, m->in_mask, &best);
        if (best >= 0) say(m->game == MG_LAG ? " %s WINS THE LAG: +3" : " %s HAS THE MOST NERVE: +3", nm[best]);
        else say(" EVERYBODY'S BUST!");
        break; }
    case MG_HUNGRY: {
        int got = 0, who = -1;
        for (int id = 5; id <= 15; id++) {
            if (!dropped(m, t, id)) continue;
            const int p = pocket_of(t, id);
            for (int k = 0; k < MG_SEATS; k++)
                if (in(m, k) && corner_pocket[lane_of(m, k)] == p) { m->score[k]++; got++; who = k; }
        }
        for (int k = 0; k < MG_SEATS; k++)
            if (in(m, k) && !ON(t, m->ball[k])) {
                m->score[k]--;
                put(t, m->ball[k], corner4[lane_of(m, k)][0], corner4[lane_of(m, k)][1]);
            }
        int left = 0;
        for (int id = 5; id <= 15; id++) left += ON(t, id);
        if (got == 1) say(" YUM! %s'S POCKET EATS", nm[who]); else if (got) say(" %d BALLS EATEN!", got);
        else say(" %d BALLS LEFT", left);
        m->after = (left == 0 || m->round + 1 >= m->rounds) ? AF_OVER : AF_ROUND;
        if (left == 0) m->round = (uint8_t)(m->rounds - 1);
        break; }
    case MG_BOWLING: {
        int knocked = 0;
        for (int id = 5; id <= 14; id++) {
            if (!(m->pins & BIT(id))) continue;
            const bool gone = !ON(t, id) || d2_to(t, id, m->sx[id], m->sy[id]) > 9 * 256;
            if (gone) { knocked++; m->pins &= (uint16_t)~BIT(id); remove_ball(t, id); }
        }
        m->score[s] = (int16_t)(m->score[s] + knocked);
        if (m->sub == 0 && m->pins == 0) { m->score[s] = (int16_t)(m->score[s] + 5); say(" STRIKE!!! %s +15", nm[s]); m->after = AF_TURN; }
        else if (m->sub == 1 && m->pins == 0) { m->score[s] = (int16_t)(m->score[s] + 3); say(" SPARE! %s", nm[s]); m->after = AF_TURN; }
        else if (m->sub == 0) { say(" %d PIN%s - ROLL AGAIN", knocked, knocked == 1 ? "" : "S"); m->sub = 1; m->after = AF_SHOT; }
        else { say(" %d MORE - FRAME OVER", knocked); m->after = AF_TURN; }
        break; }
    case MG_GOLF: {
        int holed = -1;
        for (int k = 0; k < MG_SEATS; k++) {
            if (!((m->need >> k) & 1)) continue;
            m->aux[k]++;
            const int id = m->ball[k];
            if (!ON(t, id)) {
                if (pocket_of(t, id) == m->hole) { m->flags[k] |= MF_DONE; holed = k; }
                else { m->aux[k]++; put(t, id, m->tx, m->ty); }   /* wrong pocket: a stroke and back to the tee */
            }
        }
        int left = 0;
        for (int k = 0; k < MG_SEATS; k++) if (in(m, k) && !(m->flags[k] & MF_DONE)) left++;
        if (left && m->aux[first_in(m)] < 99) {
            int most = 0; for (int k = 0; k < MG_SEATS; k++) if (in(m, k) && !(m->flags[k] & MF_DONE) && m->aux[k] > most) most = m->aux[k];
            if (most >= 6) {                           /* the stroke limit: 7 for anyone still out there */
                for (int k = 0; k < MG_SEATS; k++) if (in(m, k) && !(m->flags[k] & MF_DONE)) { m->aux[k] = 7; m->flags[k] |= MF_DONE; }
                left = 0;
            }
        }
        if (holed >= 0) say(m->aux[holed] == 1 ? " HOLE IN ONE!!! %s" : " %s IS DOWN IN %d", nm[holed], m->aux[holed]);
        else say(" STROKE %d", m->aux[first_in(m)]);
        if (left) m->after = AF_SHOT;
        else for (int k = 0; k < MG_SEATS; k++) if (in(m, k)) m->score[k] = (int16_t)(m->score[k] + m->aux[k]);
        break; }
    case MG_POTATO: {
        bool boom = !ON(t, 8);
        for (int k = 0; k < MG_SEATS; k++)
            if (in(m, k) && !(m->flags[k] & MF_OUT) && !ON(t, m->ball[k])) put(t, m->ball[k], ring4[k][0], ring4[k][1]);
        if (!boom && m->fuse > 0) m->fuse--;
        if (boom || m->fuse == 0) {
            int victim = m->hole;
            if (victim < 0) {                          /* nobody touched it: the nearest ball takes it */
                int32_t bd = 0x7FFFFFFF;
                for (int k = 0; k < MG_SEATS; k++)
                    if (in(m, k) && !(m->flags[k] & MF_OUT) && ON(t, m->ball[k]) && ON(t, 8)) {
                        const int32_t d = d2_to(t, m->ball[k], IPX(t->balls[8].x), IPX(t->balls[8].y));
                        if (d < bd) { bd = d; victim = k; }
                    }
            }
            if (victim >= 0) { m->aux[victim]--; m->score[victim] = m->aux[victim]; say(" BOOM!!! %s LOSES A LIFE", nm[victim]); }
            else say(" BOOM!!! NOBODY HURT");
            int alive = 0;
            for (int k = 0; k < MG_SEATS; k++) if (in(m, k) && m->aux[k] > 0) alive++;
            m->after = alive <= 1 || m->round + 1 >= m->rounds ? AF_OVER : AF_ROUND;
            if (m->after == AF_OVER) m->round = (uint8_t)(m->rounds - 1);
        } else {
            if (m->hole >= 0) say(" %s HAS THE BOMB%s", nm[m->hole], m->fuse == 1 ? " - TICK TICK..." : "");
            else say(m->fuse == 1 ? " TICK TICK TICK..." : " NOBODY HAS TOUCHED IT...");
            m->after = AF_SHOT;
        }
        break; }
    case MG_ZOMBIES: {
        m->shots++;
        for (int k = 0; k < MG_SEATS; k++) {
            if (!in(m, k) || ON(t, m->ball[k])) continue;
            m->flags[k] |= MF_ZOMBIE;                  /* in a pocket: back as a zombie */
            put(t, m->ball[k], ring4[k][0], ring4[k][1]);
        }
        int humans = 0, last = -1;
        for (int k = 0; k < MG_SEATS; k++) if (in(m, k) && !(m->flags[k] & MF_ZOMBIE)) { humans++; last = k; }
        if (humans == 1) { m->score[last] = (int16_t)(m->score[last] + 3); say(" %s SURVIVES! +3", nm[last]); }
        else if (humans == 0) say(" EVERYONE'S A ZOMBIE!");
        else if (m->shots >= 6) {
            for (int k = 0; k < MG_SEATS; k++) if (in(m, k) && !(m->flags[k] & MF_ZOMBIE)) m->score[k]++;
            say(" DAWN! %d SURVIVORS +1", humans);
        } else { say(" %d HUMAN%s LEFT", humans, humans == 1 ? "" : "S"); m->after = AF_SHOT; }
        break; }
    case MG_BREAK: {
        int n = 0; bool eight = false;
        for (int id = 1; id <= 15; id++) if (dropped(m, t, id)) { n++; if (id == 8) eight = true; }
        if (!ON(t, 0)) say(" SCRATCH! NOTHING FOR %s", nm[s]);
        else {
            m->score[s] = (int16_t)(m->score[s] + n + (eight ? 5 : 0));
            if (eight) say(" THE 8 ON THE BREAK! %s +%d", nm[s], n + 5); else say(" %s POTS %d", nm[s], n);
        }
        m->after = AF_TURN;
        break; }
    case MG_POCKET: {
        int16_t got[MG_SEATS] = { 0, 0, 0, 0 };
        for (int id = 0; id <= 15; id++) {
            if (!dropped(m, t, id)) continue;
            const int p = pocket_of(t, id);
            for (int k = 0; k < MG_SEATS; k++) if (in(m, k) && m->c[k].opt == p) got[k] = (int16_t)(got[k] + (id == 0 ? -5 : id));
        }
        int best = -1;
        for (int k = 0; k < MG_SEATS; k++) if (in(m, k)) { m->score[k] = (int16_t)(m->score[k] + got[k]); if (best < 0 || got[k] > got[best]) best = k; }
        if (best >= 0 && got[best] > 0) say(" %s'S POCKET PAYS %d!", nm[best], got[best]);
        else say(m->sub < 2 ? " NOTHING YET... AGAIN!" : " NOTHING FOR ANYONE!");
        if (!ON(t, 0)) put(t, 0, 128, 64);
        if (++m->sub < 3) m->after = AF_HOUSE;         /* three wild shots a round */
        else m->sub = 0;
        break; }
    case MG_TRICK: {
        const trick_t *k = &tricks[m->layout];
        bool ok = ON(t, 0);
        for (int id = 1; id < NUM_BALLS; id++)
            if (k->target & BIT(id)) { if (ON(t, id) || (k->pocket >= 0 && pocket_of(t, id) != k->pocket)) ok = false; }
        if (ok) { m->score[s] = (int16_t)(m->score[s] + k->pts); say(" %s MAKES IT! +%d", nm[s], k->pts); }
        else say(" SO CLOSE... %s MISSES", nm[s]);
        m->after = AF_TURN;
        break; }
    case MG_CURLING: {
        const int id = m->ball[s];
        if (ON(t, id) && t->balls[id].x < PX(TW / 2)) { remove_ball(t, id); say(" %s'S STONE IS SHORT - OFF", nm[s]); }
        else if (!ON(t, id)) say(" %s'S STONE IS GONE", nm[s]);
        else say(" %s'S STONE IS IN PLAY", nm[s]);
        for (int b = 1; b < NUM_BALLS; b++) if (ON(t, b) && t->balls[b].x < PX(TW / 2) && b != id) remove_ball(t, b);
        m->after = AF_TURN;
        if (m->layout + 1 >= 2 * players(m)) {         /* the last stone of the end: score it now */
            int cnt = 0;
            const int who = nearest_scores(m, t, m->tx, m->ty, (int32_t)(m->tr + 4) * (m->tr + 4) * 256, &cnt);
            if (who >= 0) { m->score[who] = (int16_t)(m->score[who] + cnt); say(" END %d: %s SCORES %d", m->round + 1, nm[who], cnt); }
            else say(" END %d: NOBODY IN THE HOUSE", m->round + 1);
            m->after = m->round + 1 >= m->rounds ? AF_OVER : AF_ROUND;
        }
        break; }
    case MG_HILL: {
        int inside[MG_SEATS], n = 0, who = -1;
        for (int k = 0; k < MG_SEATS; k++) {
            inside[k] = in(m, k) && ON(t, m->ball[k]) && d2_to(t, m->ball[k], m->tx, m->ty) <= (int32_t)(m->tr * m->tr) * 256;
            if (inside[k]) { n++; who = k; }
        }
        for (int k = 0; k < MG_SEATS; k++) if (inside[k]) m->score[k] = (int16_t)(m->score[k] + (n == 1 ? 2 : 1));
        for (int k = 0; k < MG_SEATS; k++) if (in(m, k) && !ON(t, m->ball[k])) put(t, m->ball[k], corner4[k][0], corner4[k][1]);
        if (n == 1) say(" %s IS KING OF THE HILL! +2", nm[who]);
        else if (n) say(" %d ON THE HILL: +1 EACH", n); else say(" THE HILL IS EMPTY");
        break; }
    case MG_CUSHION: {
        const int call = m->aux[s], got = m->cush[s];
        if (!ON(t, m->ball[s])) say(" POTTED! NOTHING FOR %s", nm[s]);
        else if (got == call) { m->score[s] = (int16_t)(m->score[s] + call); say(" CALLED %d, HIT %d: +%d!", call, got, call); }
        else say(" CALLED %d, HIT %d", call, got);
        m->after = AF_TURN;
        break; }
    case MG_LADDER: {
        const bool ok = !ON(t, 8) && ON(t, 0) && pocket_of(t, 8) >= 0;
        if (ok && m->layout + 1 < 10) { m->layout++; say(" RUNG %d! KEEP CLIMBING", m->layout); m->after = AF_SHOT; }
        else {
            const int rung = ok ? 10 : m->layout;
            if (rung > m->score[s]) m->score[s] = (int16_t)rung;
            say(ok ? " TOP OF THE LADDER! %s" : " %s FALLS AT RUNG %d", nm[s], rung + 1 - (ok ? 1 : 0));
            m->after = AF_TURN;
        }
        break; }
    case MG_MINES: {
        int best = -1, bd = -1;
        for (int k = 0; k < MG_SEATS; k++) {
            if (!in(m, k)) continue;
            int d = 0;
            if (!(m->flags[k] & MF_BAD) && ON(t, m->ball[k])) d = IPX(t->balls[m->ball[k]].x) - m->sx[m->ball[k]];
            if (d < 0) d = 0;
            m->score[k] = (int16_t)(m->score[k] + d);
            if (d > bd) { bd = d; best = k; }
        }
        if (best >= 0 && bd > 0) say(" %s GETS FURTHEST: %d", nm[best], bd); else say(" NOBODY SURVIVED THE MINES!");
        break; }
    case MG_POTLUCK: {
        int got = 0;
        for (int id = 1; id <= 15; id++) if (dropped(m, t, id)) got += id;
        if (!ON(t, 0)) { got -= 5; put(t, 0, 40, 64); }
        m->score[s] = (int16_t)(m->score[s] + got);
        if (++m->sub < 3) { say(got > 0 ? " %s +%d - SHOT %d OF 3" : " %s %d - SHOT %d OF 3", nm[s], got, m->sub + 1); m->after = AF_SHOT; }
        else { say(" %s %s%d", nm[s], got > 0 ? "+" : "", got); m->after = AF_TURN; }
        break; }
    case MG_CANNON: {
        const bool ok = (m->touch & (BIT(2) | BIT(3))) == (BIT(2) | BIT(3)) && ON(t, 0);
        if (ok) { m->score[s]++; m->sub++; say(" CANNON! %s +1 - GO AGAIN", nm[s]); m->after = m->sub >= 10 ? AF_TURN : AF_SHOT; }
        else { say(" %s MISSES THE CANNON", nm[s]); m->after = AF_TURN; }
        if (!ON(t, 0) || !ON(t, 2) || !ON(t, 3)) { if (m->after == AF_SHOT) { m->after = AF_TURN; } }
        break; }
    case MG_JACK: {
        m->sub++;
        if (m->sub < 2 && ON(t, 0)) { say(" SECOND BALLS - ROLL!"); m->after = AF_SHOT; break; }
        int cnt = 0, who = -1;
        if (ON(t, 0)) who = nearest_scores(m, t, IPX(t->balls[0].x), IPX(t->balls[0].y), 0x7FFFFFFF, &cnt);
        if (who >= 0) { m->score[who] = (int16_t)(m->score[who] + cnt); say(" %s SCORES %d", nm[who], cnt); }
        else say(ON(t, 0) ? " NO SCORE" : " THE JACK'S GONE! NO SCORE");
        break; }
    default: break;
    }
    if (m->after == AF_ROUND && m->round + 1 >= m->rounds && !mini_turn_based(m->game)) m->after = AF_OVER;
    mini_sound = 0;
    for (int k = 0; k < MG_SEATS; k++) {
        const bool lower_good = mini_low_wins(m->game) || m->game == MG_POTATO;
        if (m->score[k] != before[k]) mini_sound = (uint8_t)(((m->score[k] < before[k]) != lower_good) ? 2 : 1);
    }
    if (mini_msg[1] == 'B' && mini_msg[2] == 'O') mini_sound = 2;   /* BOOM */
}

/* the TURN games: who is next, or the next round */
static void next_turn(mg_t *m, table_t *t)
{
    m->sub = 0;
    if (m->game == MG_CURLING) {                       /* stones go round the seats twice (settle scores the end) */
        const int n = players(m), k = ++m->layout;     /* throws made this end */
        int seat = first_in(m);
        for (int i = 0; i < k % n; i++) seat = next_in(m, seat);
        m->turn = (uint8_t)seat; m->sub = (uint8_t)k;
        turn_layout(m, t);
        return;
    }
    int nx = next_in(m, m->turn);
    if (nx < 0) {
        if (++m->round >= m->rounds) { m->over = 1; return; }
        nx = first_in(m);
        if (m->game == MG_TRICK) {
            const int r = m->round;
            m->layout = (uint8_t)(r < 3 ? (m->tx >> (4 * r)) & 15 : (m->ty >> (4 * (r - 3))) & 15);
        }
    }
    m->turn = (uint8_t)nx;
    if (m->game == MG_LADDER) m->layout = 0;
    turn_layout(m, t);
}

void mini_next(mg_t *m, table_t *t)
{
    if (m->phase != MP_RESULT) return;
    for (int i = 0; i < NUM_BALLS; i++) m->sx[i] = m->sy[i] = -999;
    switch (m->after) {
    case AF_SHOT:
        if (mini_turn_based(m->game)) turn_layout(m, t); else set_need_all(m);
        if (m->game == MG_GOLF) for (int k = 0; k < MG_SEATS; k++) if (m->flags[k] & MF_DONE) m->need &= (uint8_t)~SEATBIT(k);
        if (m->game == MG_JACK) {                      /* the second balls from the lanes */
            const int n = players(m);
            for (int k = 0; k < MG_SEATS; k++) if (in(m, k)) { m->ball[k] = (uint8_t)(9 + k); put(t, 9 + k, 22, lane_y(lane_of(m, k), n)); }
        }
        break;
    case AF_TURN: next_turn(m, t); break;
    case AF_HOUSE: launch(m, t); return;               /* rolls again at once: no commits */
    case AF_ROUND:
        if (m->game == MG_CURLING) { m->round++; m->layout = 0; curling_end(m, t); turn_layout(m, t); break; }
        if (mini_turn_based(m->game)) { next_turn(m, t); break; }
        m->round++;
        round_layout(m, t);
        break;
    default: m->over = 1; break;
    }
    if (m->over) {
        m->phase = MP_OVER;
        uint8_t ord[MG_SEATS];
        const int n = mini_rank(m, ord);
        m->win_mask = 0; m->winner = -1;
        if (n > 0) {
            for (int k = 0; k < n; k++) if (m->score[ord[k]] == m->score[ord[0]]) m->win_mask |= SEATBIT(ord[k]);
            if (popc8(m->win_mask) == 1) m->winner = (int8_t)ord[0];
        }
        return;
    }
    m->phase = MP_AIM;
}

int mini_rank(const mg_t *m, uint8_t *order)
{
    int n = 0;
    for (int s = 0; s < MG_SEATS; s++) if (in(m, s)) order[n++] = (uint8_t)s;
    const bool low = mini_low_wins(m->game);
    for (int i = 1; i < n; i++) {
        const uint8_t v = order[i]; int j = i - 1;
        while (j >= 0 && (low ? m->score[v] < m->score[order[j]] : m->score[v] > m->score[order[j]])) { order[j + 1] = order[j]; j--; }
        order[j + 1] = v;
    }
    return n;
}

void mini_result_text(const mg_t *m, char *buf, int n)
{
    if (m->winner >= 0) mini_snprintf(buf, n, "%s WINS %s!", nm[m->winner], mini_name(m->game));
    else mini_snprintf(buf, n, "A DRAW!");
}

void mini_seat_text(const mg_t *m, int seat, char *buf, int n)
{
    if (!in(m, seat)) { buf[0] = 0; return; }
    switch (m->game) {
    case MG_POTATO:
        if (m->aux[seat] <= 0) mini_snprintf(buf, n, "DEAD");
        else mini_snprintf(buf, n, m->aux[seat] == 1 ? "%d LIFE" : "%d LIVES", m->aux[seat]);
        break;
    case MG_GOLF: mini_snprintf(buf, n, "%d+%d", m->score[seat], m->aux[seat]); break;
    case MG_ZOMBIES: mini_snprintf(buf, n, "%d %s", m->score[seat], (m->flags[seat] & MF_ZOMBIE) ? "ZMB" : ""); break;
    default: mini_snprintf(buf, n, "%d", m->score[seat]); break;
    }
}

int mini_marks(const mg_t *m, const table_t *t, mg_mark_t *out, int max)
{
    int n = 0;
#define MARK(k, s_, x_, y_, r_) do { if (n < max) { out[n].kind = (k); out[n].seat = (uint8_t)(s_); out[n].x = (int16_t)(x_); out[n].y = (int16_t)(y_); out[n].r = (uint8_t)(r_); n++; } } while (0)
    switch (m->game) {
    case MG_BULLSEYE: case MG_CURLING: case MG_HILL: MARK(MK_RING, 0, m->tx, m->ty, m->tr); break;
    case MG_HUNGRY:
        for (int s = 0; s < MG_SEATS; s++) if (in(m, s)) { const int p = corner_pocket[lane_of(m, s)]; MARK(MK_POCKET, s, pocket_px[p][0], pocket_px[p][1], 0); }
        break;
    case MG_GOLF: case MG_LADDER: if (m->hole >= 0) MARK(MK_POCKET, 0xFF, pocket_px[m->hole][0], pocket_px[m->hole][1], 0); break;
    case MG_TRICK: if (m->hole >= 0) MARK(MK_POCKET, 0xFF, pocket_px[m->hole][0], pocket_px[m->hole][1], 0); break;
    case MG_POCKET:
        for (int s = 0; s < MG_SEATS; s++) if (in(m, s) && ((m->done >> s) & 1)) MARK(MK_POCKET, s, pocket_px[m->c[s].opt][0], pocket_px[m->c[s].opt][1], 0);
        break;
    case MG_POTATO: if (ON(t, 8)) MARK(MK_DANGER, m->fuse <= 1 ? 1 : 0, IPX(t->balls[8].x), IPX(t->balls[8].y), 0); break;
    case MG_ZOMBIES:
        for (int s = 0; s < MG_SEATS; s++)
            if (in(m, s) && (m->flags[s] & MF_ZOMBIE) && ON(t, m->ball[s])) MARK(MK_DANGER, 0, IPX(t->balls[m->ball[s]].x), IPX(t->balls[m->ball[s]].y), 0);
        break;
    case MG_MINES:
        for (int id = 9; id <= 15; id++) if ((m->pins & BIT(id)) && ON(t, id)) MARK(MK_DANGER, 0, IPX(t->balls[id].x), IPX(t->balls[id].y), 0);
        break;
    case MG_JACK: if (ON(t, 0)) MARK(MK_SPOT, 0, IPX(t->balls[0].x), IPX(t->balls[0].y), 0); break;
    default: break;
    }
#undef MARK
    return n;
}

uint32_t mini_hash(const mg_t *m, const table_t *t)
{
    uint32_t h = 2166136261u;
    const uint8_t *p = (const uint8_t *)m;
    for (unsigned i = 0; i < sizeof *m; i++) { h ^= p[i]; h *= 16777619u; }
    for (int i = 0; i < NUM_BALLS; i++) {
        const ball_t *b = &t->balls[i];
        const int32_t v[5] = { b->x, b->y, b->vx, b->vy, b->state };
        for (int k = 0; k < 5; k++) for (int j = 0; j < 4; j++) { h ^= (uint8_t)(v[k] >> (8 * j)); h *= 16777619u; }
    }
    return h;
}

/* ------------------------------------------------------------------ the computer */

/* S = v^2 x 65536 for a ball that rolls d pixels and stops (rolling resistance, see physics.h) */
#define ROLL_S_PER_PX 524
static uint32_t s_for(int d) { return d <= 0 ? 0 : (uint32_t)d * ROLL_S_PER_PX; }
static uint8_t power_for_s(uint32_t S)
{
    uint32_t v = fx_isqrt32(S) << 8;                   /* speed, 16.16 */
    if (v > 786432u) v = 786432u;
    uint32_t p2 = v * 255u / 3084u;
    uint32_t p = fx_isqrt32(p2);
    if (p > 255) p = 255;
    if (p < 4) p = 4;
    return (uint8_t)p;
}
static int32_t jitter(uint32_t *r, int amp)
{
    if (amp <= 0) return 0;
    *r = *r * 1103515245u + 12345u;
    return (int32_t)((*r >> 16) % (uint32_t)(2 * amp + 1)) - amp;
}
static const int16_t aim_noise[4] = { 360, 190, 95, 22 };
static const int8_t pow_noise[4] = { 22, 13, 7, 3 };
static void cpu_noise(uint32_t *r, int level, mg_commit_t *c, int scale)
{
    if (level > 3) return;                             /* (tests: a perfect CPU) */
    if (level < 0) level = 0;
    c->aim = (uint16_t)((c->aim + jitter(r, aim_noise[level] * scale / 4)) & (AIM16_TURN - 1));
    int p = c->power + c->power * jitter(r, pow_noise[level] * scale / 4) / 100;
    c->power = (uint8_t)(p < 4 ? 4 : p > 255 ? 255 : p);
}
static int ipx_dist(fx ax, fx ay, fx bx, fx by) { return IPX(fx_len(ax - bx, ay - by)); }

/* aim ball a at ball b so that b heads for (px, py); *S the speed a needs (with `extra` x 1/4 more) */
static void ghost(const table_t *t, int a, int b, fx px, fx py, mg_commit_t *c, int extra4)
{
    const ball_t *A = &t->balls[a], *B = &t->balls[b];
    fx dx = px - B->x, dy = py - B->y;
    fx l = fx_len(dx, dy);
    if (l == 0) l = FX_ONE;
    const fx rs = ball_radius(a) + ball_radius(b);
    const fx gx = B->x - fx_mul(fx_div(dx, l), rs), gy = B->y - fx_mul(fx_div(dy, l), rs);
    c->aim = aim16_from_vector(gx - A->x, gy - A->y);
    /* the cut: the object ball takes cos(cut) of the speed along the line of centres */
    fx ax = gx - A->x, ay = gy - A->y, al = fx_len(ax, ay);
    fx cosv = al > 0 ? fx_div(fx_mul(ax, dx) + fx_mul(ay, dy), fx_mul(al, l)) : FX_ONE;
    if (cosv < FX_ONE / 4) cosv = FX_ONE / 4;
    uint32_t So = s_for(IPX(l) + 14);
    uint32_t c2 = (uint32_t)fx_mul(cosv, cosv) >> 8;   /* cos^2 x 256: 16..256 */
    if (c2 < 16) c2 = 16;
    uint32_t Sc = So * 512u / c2;                     /* x 2: a struck ball slides first and keeps 5/7 of its speed */
    uint32_t S = Sc + s_for(IPX(al));
    S += S / 4 * (uint32_t)extra4;
    c->power = power_for_s(S);
}

static int nearest_pocket(const table_t *t, int id)
{
    int best = 0; int bd = 1 << 30;
    for (int p = 0; p < 6; p++) {
        const int d = ipx_dist(t->balls[id].x, t->balls[id].y, PX(pocket_px[p][0]), PX(pocket_px[p][1]));
        if (d < bd) { bd = d; best = p; }
    }
    return best;
}

/* is the straight path from (x0, y0) to (x1, y1) clear of every ball but those in `skip`, for a ball
   of radius r? */
static bool path_clear(const table_t *t, fx x0, fx y0, fx x1, fx y1, uint16_t skip, fx r)
{
    const fx dx = x1 - x0, dy = y1 - y0, l = fx_len(dx, dy);
    if (l == 0) return true;
    const fx ux = fx_div(dx, l), uy = fx_div(dy, l);
    for (int i = 0; i < NUM_BALLS; i++) {
        if ((skip & BIT(i)) || !ON(t, i)) continue;
        const fx bx = t->balls[i].x - x0, by = t->balls[i].y - y0;
        const fx along = fx_mul(bx, ux) + fx_mul(by, uy);
        if (along < 0 || along > l) continue;
        if (fx_abs(fx_mul(bx, uy) - fx_mul(by, ux)) < r + ball_radius(i)) return false;
    }
    return true;
}

/* a quick straight-path pot: the easiest (object, pocket) for ball a among `mask`; false if none */
static bool best_pot(const table_t *t, int a, uint16_t mask, uint8_t pockets, mg_commit_t *c, int *who)
{
    int best = 1 << 30;
    *who = -1;
    for (int id = 0; id < NUM_BALLS; id++) {
        if (!(mask & BIT(id)) || !ON(t, id) || id == a) continue;
        for (int p = 0; p < 6; p++) {
            if (!((pockets >> p) & 1)) continue;
            const fx px = PX(pocket_px[p][0]), py = PX(pocket_px[p][1]);
            const fx bx = t->balls[id].x, by = t->balls[id].y, ax = t->balls[a].x, ay = t->balls[a].y;
            const fx ox = px - bx, oy = py - by, cx = bx - ax, cy = by - ay;
            const fx ol = fx_len(ox, oy), cl = fx_len(cx, cy);
            if (ol == 0 || cl == 0) continue;
            const fx cosv = fx_div(fx_mul(ox, cx) + fx_mul(oy, cy), fx_mul(ol, cl));
            if (cosv < FX_ONE / 3) continue;            /* too thin */
            const fx rs = ball_radius(a) + ball_radius(id);
            const fx gx = bx - fx_mul(fx_div(ox, ol), rs), gy = by - fx_mul(fx_div(oy, ol), rs);
            if (!path_clear(t, ax, ay, gx, gy, (uint16_t)(BIT(a) | BIT(id)), ball_radius(a))) continue;
            if (!path_clear(t, bx, by, px, py, (uint16_t)(BIT(a) | BIT(id)), BALL_R)) continue;
            const int cost = IPX(ol) + IPX(cl) / 2 + (FX_ONE - cosv) / 200;
            if (cost < best) { best = cost; *who = id; ghost(t, a, id, px, py, c, 0); }
        }
    }
    return *who >= 0;
}

/* a cheap rolling prediction for one ball alone on the table: how many cushions, and where it stops. It keeps
   the direction and the speed apart, so a step is two multiplies (the 68000 has no fast square root); a
   cushion keeps 0.286 of the speed into it (0.8 back, then the slide takes 2/7 of the difference). */
static int predict_cushions(fx x, fx y, uint16_t aim, uint8_t power, fx *ex, fx *ey)
{
    fx ux, uy;
    aim16_dir(aim, &ux, &uy);
    fx sp = mini_speed(power);
    const fx lo = BALL_R, hix = PX(TW) - BALL_R, hiy = PX(TH) - BALL_R;
    int n = 0;
    while (sp > FX_FROM_FLOAT(0.05) && n < 12) {
        x += fx_mul(ux, sp) * 4; y += fx_mul(uy, sp) * 4;
        bool hit = false;
        fx vx = fx_mul(ux, sp), vy = fx_mul(uy, sp);
        if (x < lo)  { x = 2 * lo - x;  vx = -fx_mul(vx, FX_FROM_FLOAT(0.286)); hit = true; }
        if (x > hix) { x = 2 * hix - x; vx = -fx_mul(vx, FX_FROM_FLOAT(0.286)); hit = true; }
        if (y < lo)  { y = 2 * lo - y;  vy = -fx_mul(vy, FX_FROM_FLOAT(0.286)); hit = true; }
        if (y > hiy) { y = 2 * hiy - y; vy = -fx_mul(vy, FX_FROM_FLOAT(0.286)); hit = true; }
        if (hit) {
            n++;
            sp = fx_len(vx, vy);
            if (sp == 0) break;
            ux = fx_div(vx, sp); uy = fx_div(vy, sp);
        }
        sp -= FRICTION_DECEL * 4;
    }
    *ex = x; *ey = y;
    return n;
}

void mini_cpu(const mg_t *m, const table_t *t, int seat, int level, uint32_t *r, mg_commit_t *c)
{
    mini_default_commit(m, t, seat, c);
    const int a = m->ball[seat];
    const bool have = a < NUM_BALLS && ON(t, a);
    const fx ax = have ? t->balls[a].x : PX(128), ay = have ? t->balls[a].y : PX(64);
    int scale = 4;                                     /* noise x scale/4 */
    switch (m->game) {
    case MG_SUMO: {                                    /* push the nearest rival towards its nearest pocket, hard */
        int tgt = -1, bd = 1 << 30;
        for (int k = 0; k < MG_SEATS; k++) {
            if (k == seat || !in(m, k) || (m->flags[k] & MF_OUT) || !ON(t, m->ball[k])) continue;
            const int d = ipx_dist(ax, ay, t->balls[m->ball[k]].x, t->balls[m->ball[k]].y);
            if (d < bd) { bd = d; tgt = m->ball[k]; }
        }
        if (tgt >= 0) { const int p = nearest_pocket(t, tgt); ghost(t, a, tgt, PX(pocket_px[p][0]), PX(pocket_px[p][1]), c, 4); }
        break; }
    case MG_BULLSEYE: case MG_HILL: case MG_JACK: {
        fx tx = PX(m->tx), ty = PX(m->ty);
        if (m->game == MG_JACK) { tx = t->balls[0].x; ty = t->balls[0].y; }
        /* the hill / jack at higher levels: knock out a rival sitting on the spot */
        if (level >= 2 && m->game != MG_BULLSEYE) {
            for (int k = 0; k < MG_SEATS; k++) {
                if (k == seat || !in(m, k) || !ON(t, m->ball[k])) continue;
                if (ipx_dist(t->balls[m->ball[k]].x, t->balls[m->ball[k]].y, tx, ty) < 12 && (*r & 3) != 0) {
                    const int p = nearest_pocket(t, m->ball[k]);
                    ghost(t, a, m->ball[k], PX(pocket_px[p][0]), PX(pocket_px[p][1]), c, 2);
                    goto noise;
                }
            }
        }
        c->aim = aim16_from_vector(tx - ax, ty - ay);
        c->power = power_for_s(s_for(ipx_dist(ax, ay, tx, ty) - (m->game == MG_JACK ? 7 : 0)));
        break; }
    case MG_LAG: {                                     /* head-on to the far cushion; the rebound keeps 0.286 */
        c->aim = aim16_from_vector(PX(100), 0);
        const int d1 = TW - 4 - IPX(ax), d2 = TW - 4 - 12;
        c->power = power_for_s(s_for(d1) + s_for(d2) * 1000u / 82u);
        break; }
    case MG_CHICKEN:
        c->aim = aim16_from_vector(PX(100), 0);
        c->power = power_for_s(s_for(TW - 4 - 6 - IPX(ax)));
        scale = 3;
        break;
    case MG_HUNGRY: {
        const uint8_t mine = (uint8_t)(1u << corner_pocket[lane_of(m, seat)]);
        int who;
        if (!best_pot(t, a, 0xFFE0, mine, c, &who)) { c->aim = aim16_from_vector(PX(128) - ax, PX(64) - ay); c->power = 90; }
        break; }
    case MG_BOWLING: {
        int head = -1;
        for (int id = 5; id <= 14; id++) if ((m->pins & BIT(id)) && ON(t, id)) { if (head < 0 || t->balls[id].x < t->balls[head].x) head = id; }
        if (head >= 0) c->aim = aim16_from_vector(t->balls[head].x - ax, t->balls[head].y + PX((*r & 1) ? 2 : -2) - ay);
        c->power = (uint8_t)(150 + (level * 15));
        break; }
    case MG_GOLF: {
        const fx px = PX(pocket_px[m->hole][0]), py = PX(pocket_px[m->hole][1]);
        c->aim = aim16_from_vector(px - ax, py - ay);
        c->power = power_for_s(s_for(ipx_dist(ax, ay, px, py) + 25));
        break; }
    case MG_POTATO: {
        const fx bx = t->balls[8].x, by = t->balls[8].y;
        if (m->hole == seat) {                         /* holding it: shove a rival into it */
            int tgt = -1, bd = 1 << 30;
            for (int k = 0; k < MG_SEATS; k++) {
                if (k == seat || !in(m, k) || (m->flags[k] & MF_OUT) || !ON(t, m->ball[k])) continue;
                const int d = ipx_dist(bx, by, t->balls[m->ball[k]].x, t->balls[m->ball[k]].y);
                if (d < bd) { bd = d; tgt = m->ball[k]; }
            }
            if (tgt >= 0) { ghost(t, a, tgt, bx, by, c, 2); break; }
        }
        /* get away from it */
        fx dx = ax - bx, dy = ay - by;
        if (!dx && !dy) dx = FX_ONE;
        c->aim = aim16_from_vector(dx, dy);
        c->power = power_for_s(s_for(30 + level * 6));
        break; }
    case MG_ZOMBIES: {
        const bool z = m->flags[seat] & MF_ZOMBIE;
        int tgt = -1, bd = 1 << 30;
        for (int k = 0; k < MG_SEATS; k++) {
            if (k == seat || !in(m, k) || !ON(t, m->ball[k])) continue;
            if (z == (bool)(m->flags[k] & MF_ZOMBIE)) continue;
            const int d = ipx_dist(ax, ay, t->balls[m->ball[k]].x, t->balls[m->ball[k]].y);
            if (d < bd) { bd = d; tgt = m->ball[k]; }
        }
        if (tgt < 0) break;
        const fx tx = t->balls[tgt].x, ty = t->balls[tgt].y;
        if (z) { c->aim = aim16_from_vector(tx - ax, ty - ay); c->power = power_for_s(s_for(bd + 70)); }
        else {                                         /* run: away from the nearest zombie, towards the middle */
            fx dx = ax - tx, dy = ay - ty;
            dx += (PX(128) - ax) / 3; dy += (PX(64) - ay) / 3;
            if (!dx && !dy) dx = FX_ONE;
            c->aim = aim16_from_vector(dx, dy);
            c->power = power_for_s(s_for(45 + level * 10));
        }
        break; }
    case MG_BREAK:
        c->aim = aim16_from_vector(RACK_APEX_X - ax, TABLE_H / 2 - ay);
        c->power = (uint8_t)(225 + level * 10);
        scale = 2;
        break;
    case MG_POCKET: {
        *r = *r * 1103515245u + 12345u;
        static const uint8_t pick[8] = { 0, 1, 2, 3, 1, 3, 4, 5 };   /* the far corners a little more often */
        c->opt = pick[(*r >> 16) & 7];
        return; }
    case MG_TRICK:
        if (m->layout < N_TRICKS) { c->aim = tricks[m->layout].aim; c->power = tricks[m->layout].power; }
        scale = 1;
        break;
    case MG_CURLING: {
        const fx tx = PX(m->tx), ty = PX(m->ty);
        /* at higher levels: if a rival's stone sits nearest the button, take it out */
        if (level >= 1) {
            int nearest = -1; int32_t nd = 0x7FFFFFFF;
            for (int id = 1; id < NUM_BALLS; id++) if (ON(t, id) && id != a) { const int32_t d = d2_to(t, id, m->tx, m->ty); if (d < nd) { nd = d; nearest = id; } }
            if (nearest >= 0 && nd < (int32_t)(m->tr * m->tr) * 256) {
                const int owner = (nearest - 1) & 7;
                if (owner != seat && (level >= 2 || (*r & 1))) { ghost(t, a, nearest, PX(TW), t->balls[nearest].y, c, 3); break; }
            }
        }
        c->aim = aim16_from_vector(tx - ax, ty - ay);
        c->power = power_for_s(s_for(ipx_dist(ax, ay, tx, ty)));
        break; }
    case MG_CUSHION: {                                 /* try a few shots, call what the best one should give */
        int best_n = -1; mg_commit_t bc = *c;
        for (int k = 0; k < 6; k++) {
            mg_commit_t tc;
            *r = *r * 1103515245u + 12345u;
            tc.aim = (uint16_t)((*r >> 8) & (AIM16_TURN - 1));
            *r = *r * 1103515245u + 12345u;
            tc.power = (uint8_t)(70 + ((*r >> 16) % 120));
            fx ex, ey;
            const int n = predict_cushions(ax, ay, tc.aim, tc.power, &ex, &ey);
            if (n >= 1 && n <= 5 && n > best_n && (level >= 2 || n <= 3)) { best_n = n; bc = tc; bc.opt = (uint8_t)n; }
        }
        *c = bc;
        if (best_n < 0) { c->opt = 1; c->aim = aim16_from_vector(0, ay < PX(64) ? PX(1) : -PX(1)); c->power = 80; }
        scale = 2;
        break; }
    case MG_LADDER:
        ghost(t, 0, 8, PX(pocket_px[m->hole][0]), PX(pocket_px[m->hole][1]), c, 1);
        scale = 2;
        break;
    case MG_MINES: {                                   /* the aim along the table that passes furthest from every mine */
        int best_clear = -1; uint16_t best_aim = 0;
        for (int k = -6; k <= 6; k++) {
            const uint16_t aim = (uint16_t)(k * 120 & (AIM16_TURN - 1));
            fx ux, uy; aim16_dir(aim, &ux, &uy);
            int clear = 1 << 20;
            for (int id = 9; id <= 15; id++) {
                if (!(m->pins & BIT(id)) || !ON(t, id)) continue;
                const fx dx = t->balls[id].x - ax, dy = t->balls[id].y - ay;
                const fx along = fx_mul(dx, ux) + fx_mul(dy, uy);
                if (along <= 0) continue;
                const int off = IPX(fx_abs(fx_mul(dx, uy) - fx_mul(dy, ux)));
                if (off < clear) clear = off;
            }
            if (clear > best_clear) { best_clear = clear; best_aim = aim; }
        }
        c->aim = best_aim;
        c->power = power_for_s(s_for(TW - 30 - IPX(ax)));
        break; }
    case MG_POTLUCK: {
        int who;
        if (!best_pot(t, 0, 0xFFE0, 0x3F, c, &who)) c->power = 120;
        scale = 3;
        break; }
    case MG_CANNON: {                                  /* sweep the contact on either ball; follow the cue ball off it */
        int best = 1 << 30; mg_commit_t bc = *c;
        for (int b1 = 2; b1 <= 3; b1++) {
            const int b2 = 5 - b1;
            const fx bx = t->balls[b1].x, by = t->balls[b1].y, cx2 = t->balls[b2].x, cy2 = t->balls[b2].y;
            const fx rs = CUE_R + BALL_R;
            const uint16_t to1 = aim16_from_vector(bx - ax, by - ay);
            for (int k = -14; k <= 14; k++) {
                const uint16_t aim = (uint16_t)((to1 + k * 40) & (AIM16_TURN - 1));
                fx ux, uy; aim16_dir(aim, &ux, &uy);
                const fx qx = bx - ax, qy = by - ay;
                const fx along = fx_mul(qx, ux) + fx_mul(qy, uy), e = fx_mul(qx, uy) - fx_mul(qy, ux);
                if (along <= 0 || fx_abs(e) >= rs) continue;
                const fx back = (fx)(fx_isqrt32((uint32_t)(fx_mul(rs, rs) - fx_mul(e, e))) << 8);   /* sqrt in 16.16 */
                const fx gx = ax + fx_mul(ux, along - back), gy = ay + fx_mul(uy, along - back);
                if (!path_clear(t, ax, ay, gx, gy, (uint16_t)(BIT(0) | BIT(b1)), CUE_R)) continue;
                fx nx = bx - gx, ny = by - gy; const fx nl = fx_len(nx, ny);
                if (nl == 0) continue;
                nx = fx_div(nx, nl); ny = fx_div(ny, nl);
                const fx un = fx_mul(ux, nx) + fx_mul(uy, ny);
                /* rolling cue ball after the hit: u - 5/7 (u.n) n */
                const fx fxv = ux - fx_mul(fx_mul(un, FX_FROM_FLOAT(0.714)), nx), fyv = uy - fx_mul(fx_mul(un, FX_FROM_FLOAT(0.714)), ny);
                const fx fl = fx_len(fxv, fyv);
                if (fl < FX_ONE / 16) continue;
                const fx px = cx2 - gx, py = cy2 - gy;
                const fx al2 = fx_div(fx_mul(px, fxv) + fx_mul(py, fyv), fl);
                if (al2 <= 0) continue;
                const int miss = IPX(fx_abs(fx_div(fx_mul(px, fyv) - fx_mul(py, fxv), fl)));
                if (miss < best) {
                    best = miss; bc.aim = aim;
                    const uint32_t S2 = (uint32_t)(s_for(IPX(al2) + 20) * 256u / (uint32_t)(fx_mul(fl, fl) >> 8 | 1));
                    bc.power = power_for_s(S2 + s_for(IPX(along)));
                }
            }
        }
        *c = bc;
        scale = 2;
        break; }
    default: break;
    }
noise:
    cpu_noise(r, level, c, scale);
}

#ifdef MINI_TEST
/* for tests/mini_test.c's trick search */
int mini_test_ntricks(void) { return N_TRICKS; }
void mini_test_trick(mg_t *m, table_t *t, int i) { m->layout = (uint8_t)i; m->turn = (uint8_t)first_in(m); turn_layout(m, t); }
#endif
