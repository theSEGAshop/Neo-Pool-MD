#include "cpu.h"
#include "aim.h"

/* Aiming error: the direction is nudged sideways by up to +-aim_jitter (radians) after the aim has been
 * corrected (see the aim correction below). A cue-ball error grows several times over by the time the object
 * ball reaches the pocket, so the values are small. Measured on a spread of open pots (tests): pro about
 * 87% potted, normal about 78%, easy about 50%. (Until 27/11/2026 the error was rounded to nothing on
 * normal and pro, and the uncorrected aim missed about 4 pots in 10 anyway.) */
#ifndef CPU_AIM_JITTER
#define CPU_AIM_JITTER FX_FROM_FLOAT(0.003)
#endif
static fx aim_jitter = CPU_AIM_JITTER;

static bool pro_level;

void cpu_set_level(int level)
{
    aim_jitter = level <= CPU_BEGINNER ? FX_FROM_FLOAT(0.008) : level == CPU_EASY ? CPU_AIM_JITTER : FX_FROM_FLOAT(0.0008);
    pro_level = level >= CPU_PRO;
}

#define CPU_MIN_COS    FX_FROM_FLOAT(0.30)       /* sharpest cut it will try (about 72 degrees) */

/* Line tests run on plain integers in 1/16 pixel (table 4096 x 2048 units): every product fits in
 * 32 bits, and none of it needs 64-bit maths or a division. */
#define Q(v) ((int)((v) >> 12))

typedef struct { int ax, ay, bx, by, len; } segq_t;

static void seg_set(segq_t *s, int ax, int ay, int bx, int by)
{
    int dx = bx - ax, dy = by - ay;
    s->ax = ax; s->ay = ay; s->bx = bx; s->by = by;
    s->len = (int)fx_isqrt32((uint32_t)(dx * dx + dy * dy));
}

/* Does a ball centred at (px,py) come closer than r to the segment? */
static bool seg_hits(const segq_t *s, int px, int py, int r)
{
    int minx = s->ax < s->bx ? s->ax : s->bx, maxx = s->ax < s->bx ? s->bx : s->ax;
    int miny = s->ay < s->by ? s->ay : s->by, maxy = s->ay < s->by ? s->by : s->ay;
    if (px < minx - r || px > maxx + r || py < miny - r || py > maxy + r) return false;   /* cheap reject */
    int ex = px - s->ax, ey = py - s->ay;
    if (ex * ex + ey * ey < r * r) return true;
    int fx2 = px - s->bx, fy2 = py - s->by;
    if (fx2 * fx2 + fy2 * fy2 < r * r) return true;
    int dx = s->bx - s->ax, dy = s->by - s->ay;
    int along = dx * ex + dy * ey;
    if (along <= 0 || along >= dx * dx + dy * dy) return false;
    int cross = dx * ey - dy * ex;
    if (cross < 0) cross = -cross;
    return cross < r * s->len;
}

/* Is any ball (other than the cue ball and `skip`) in the way of the segment? */
static bool path_blocked(const table_t *t, const segq_t *s, int skip, int r)
{
    for (int i = 1; i < NUM_BALLS; i++) {
        const ball_t *b = &t->balls[i];
        if (i == skip || b->state != BALL_ON_TABLE) continue;
        if (seg_hits(s, Q(b->x), Q(b->y), r)) return true;
    }
    return false;
}

static uint32_t rnd(cpu_t *c)
{
    c->rng = c->rng * 1664525u + 1013904223u;
    return c->rng >> 8;
}

/* A random sideways nudge in -CPU_AIM_JITTER..+CPU_AIM_JITTER, applied to the direction. */
static void jitter_dir(cpu_t *c, fx *dx, fx *dy)
{
    fx e = (fx)(((int)(rnd(c) % 2001u) - 1000) * aim_jitter / 1000);   /* (aim_jitter / 1000 alone rounded to 0) */
    fx nx = *dx - fx_mul(*dy, e);
    fx ny = *dy + fx_mul(*dx, e);
    *dx = nx; *dy = ny;
}

/* Pocket aim points: a little inside each mouth. */
static void pocket_point(int p, fx *x, fx *y)
{
    const fx k = CORNER_NOSE / 3;
    switch (p) {
    case 0: *x = k;           *y = k;           break;
    case 1: *x = TABLE_W - k; *y = k;           break;
    case 2: *x = k;           *y = TABLE_H - k; break;
    case 3: *x = TABLE_W - k; *y = TABLE_H - k; break;
    case 4: *x = TABLE_W / 2; *y = -FX_ONE;     break;
    default:*x = TABLE_W / 2; *y = TABLE_H + FX_ONE; break;
    }
}

void cpu_place(const table_t *t, fx *x, fx *y)
{
    rules_default_cue_pos(t, x, y);
}

void cpu_begin_custom(cpu_t *c, const table_t *t, uint16_t legal, uint8_t pockets, uint16_t prefer,
                      uint16_t avoid, bool is_break, fx bx, fx by, uint32_t seed)
{
    c->n_targets = 0; c->step = 0; c->done = false;
    c->have_pot = c->have_fb = false;
    c->pot_score = c->fb_score = 0;
    c->rng = seed * 2654435761u + 12345u;
    c->pocket_mask = pockets; c->prefer_mask = prefer; c->avoid_mask = avoid;
    c->pot_id = c->fb_id = -1;
    c->pot_pocket = -1;
    c->kicks = false;
    c->dry = 0;
    c->ps = 0; c->learn = 0; c->kind = 0;
    c->is_break = is_break; c->pro = pro_level; c->push_ok = false;
    c->next_mask = 0; c->rotation = false; c->n_cand = 0; c->scan = 0; c->looked = 0; c->tested = false; c->esc_id = -1; c->best_cand = -1; c->best_val = -1; c->kick = false; c->wall = -1;
    c->n_bank = 0; c->have_curl = c->have_push = false; c->curl_chance = 0; c->pos_score[0] = c->pos_score[1] = c->pos_score[2] = 0;
    c->pot.elev = 0; c->pot.push = false; c->fb.elev = 0; c->fb.push = false;

    const ball_t *cue = &t->balls[BALL_CUE];
    if (is_break) {                          /* the break: full power at the apex of the rack */
        fx dx = bx - cue->x, dy = by - cue->y;
        jitter_dir(c, &dx, &dy);
        c->pot.dx = dx; c->pot.dy = dy; c->pot.power = FX_ONE;
        c->pot.side = 0; c->pot.top = SPIN_ROLL_TOP;
        c->have_pot = true;
        c->steps_total = 0; c->done = true;
        return;
    }
    for (int id = 1; id < NUM_BALLS && c->n_targets < CPU_MAX_TARGETS; id++)
        if (legal & (1u << id)) c->targets[c->n_targets++] = (uint8_t)id;
    c->steps_total = c->n_targets * (CPU_POCKETS + 1);   /* every ball/pocket pair, then a safety look at every ball */
    if (c->steps_total == 0) c->done = true;
}

void cpu_begin(cpu_t *c, const match_t *m, const table_t *t, uint32_t seed)
{
    uint16_t legal = 0;
    if (!m->is_break)
        for (int id = 1; id < NUM_BALLS; id++)
            if (rules_legal_target(m, t, id)) legal |= (uint16_t)(1u << id);
    cpu_begin_custom(c, t, legal, 0x3F, 0, 0, m->is_break, RACK_APEX_X, TABLE_H / 2, seed);
    c->next_mask = (uint16_t)(1u << BALL_BLACK);
}

void cpu_enable_kicks(cpu_t *c) { c->kicks = true; }
void cpu_set_next(cpu_t *c, bool rotation, uint16_t then) { c->rotation = rotation; c->next_mask = then; }
void cpu_set_learn(cpu_t *c, cpu_learn_t *learn) { c->learn = learn; }
void cpu_allow_push(cpu_t *c, bool allowed) { c->push_ok = allowed && c->pro && !c->is_break; }
void cpu_set_dry(cpu_t *c, int dry_shots) { c->dry = (uint8_t)(dry_shots > 255 ? 255 : dry_shots < 0 ? 0 : dry_shots); }

int cpu_target(const cpu_t *c)
{
    return c->have_pot ? c->pot_id : c->have_fb ? c->fb_id : -1;
}

int cpu_target_pocket(const cpu_t *c) { return c->have_pot ? c->pot_pocket : -1; }

/* Power steps of 1/8 of full speed. Short shots are played softly so the cue ball stays near. */
static fx pick_power(int total_px)
{
    int n = 2 + total_px / 150;
    if (n > 5) n = 5;
    return (fx)n * 8192;
}

/* Direct pot of ball `id` into `pocket`: the cue ball's aim at the ghost ball and the pot's score (straight
 * and short is best), or POT_NONE. With `cue_blocked` set, a ball in the cue ball's way is allowed (and
 * reported there) - PRO looks at those for a curl. */
#define POT_NONE (-1000000)
static int pot_geom2(const table_t *t, int id, int pocket, uint8_t pockets, uint16_t avoid, pot_geom_t *g, bool *cue_blocked)
{
    const ball_t *cue = &t->balls[BALL_CUE], *o = &t->balls[id];
    fx px, py;
    if (!(pockets & (1u << pocket)) || (avoid & (1u << id)) || o->state != BALL_ON_TABLE) return POT_NONE;
    pocket_point(pocket, &px, &py);

    fx dx = px - o->x, dy = py - o->y;
    if (((o->x - cue->x) >> 17) * (dx >> 17) + ((o->y - cue->y) >> 17) * (dy >> 17) < -256) return POT_NONE;   /* the pocket is behind the cue ball's side of it: no pot */
    fx len = fx_len(dx, dy);
    if (len == 0) return POT_NONE;
    fx ux = fx_div(dx, len), uy = fx_div(dy, len);

    /* ghost ball: one ball-plus-cue-ball spacing behind the object ball, on the pocket line */
    const fx gap = BALL_R + CUE_R;
    fx gx = o->x - fx_mul(ux, gap), gy = o->y - fx_mul(uy, gap);

    fx vx = gx - cue->x, vy = gy - cue->y;
    fx clen = fx_len(vx, vy);
    if (clen == 0) return POT_NONE;
    fx cosv = fx_div(fx_mul(vx, ux) + fx_mul(vy, uy), clen);     /* 1 = straight in, 0 = 90 degree cut */
    if (cosv < CPU_MIN_COS) return POT_NONE;
    if (!table_cushion_clear(gx, gy, CUE_R)) return POT_NONE;

    segq_t s;
    seg_set(&s, Q(o->x), Q(o->y), Q(px), Q(py));
    if (path_blocked(t, &s, id, Q(BALL_D) + 12)) return POT_NONE;      /* object ball's way to the pocket */
    seg_set(&s, Q(cue->x), Q(cue->y), Q(gx), Q(gy));
    const bool blocked = path_blocked(t, &s, id, Q(CUE_R + BALL_R) + 12);   /* cue ball's way to the ghost ball */
    if (cue_blocked) *cue_blocked = blocked;
    else if (blocked) return POT_NONE;

    g->vx = vx; g->vy = vy; g->px = px; g->py = py; g->cosv = cosv;
    g->total_px = (int)((clen + len) >> 16);
    g->clen_px = (int)(clen >> 16); g->len_px = (int)(len >> 16);
    g->ap = pocket >= 4 ? fx_abs(uy) : (fx)(((fx_abs(ux) + fx_abs(uy)) >> 8) * 181);   /* 1 = square to the mouth */
    return (int)(cosv >> 7) - g->total_px / 2;
}
static int pot_geom(const table_t *t, int id, int pocket, uint8_t pockets, uint16_t avoid, pot_geom_t *g)
{
    return pot_geom2(t, id, pocket, pockets, avoid, g, (bool *)0);
}

/* PRO: the chance (percent) of a pot, from how far an aiming error has grown by the time the ball gets to the
 * pocket (cue distance / cos cut x pocket distance) and how much of the mouth it can see. The figures are
 * what the CPU's own shots do on the real physics, measured over 60000 of them. */
static int pot_chance(const pot_geom_t *g, int pocket)
{
    static const uint8_t corner[9] = { 95, 90, 87, 82, 76, 70, 62, 46, 26 };
    static const uint8_t middle[9] = { 92, 90, 82, 71, 54, 36, 21, 14, 6 };
    static const uint8_t edge[8] = { 1, 2, 4, 6, 9, 13, 20, 30 };
    int32_t d = (int32_t)g->clen_px * g->len_px;                  /* < 80000 */
    int cs = (int)(g->cosv >> 10); if (cs < 8) return 0;          /* cos in 1/64 */
    d = (d << 6) / cs;
    if (pocket >= 4) {
        int see = (int)((g->ap - FX_FROM_FLOAT(0.625)) >> 10);    /* 24 = all of it */
        if (see < 3) return 2;
        d = d * 24 / see;
    } else if (g->ap < FX_FROM_FLOAT(0.76)) d += d >> 1;          /* right along the cushion */
    d /= 1000;
    int k = 0; while (k < 8 && d >= edge[k]) k++;
    return (pocket >= 4 ? middle : corner)[k];
}

/* PRO weighs up its best few pots instead of settling for the first good one */
static void add_cand(cpu_t *c, const table_t *t, int id, int pocket)
{
    cpu_cand_t n;
    if (pot_geom(t, id, pocket, c->pocket_mask, c->avoid_mask, &n.g) == POT_NONE) return;
    int ch = pot_chance(&n.g, pocket);
    if (c->prefer_mask & (1u << id)) ch += 40;
    n.id = (int8_t)id; n.pocket = (int8_t)pocket; n.chance = (uint8_t)ch;
    int at = c->n_cand;
    if (at == CPU_CANDS) { if (ch <= c->cand[--at].chance) return; } else c->n_cand++;
    while (at > 0 && c->cand[at - 1].chance < ch) { c->cand[at] = c->cand[at - 1]; at--; }
    c->cand[at] = n;
}

static void think_pot(cpu_t *c, const table_t *t, int id, int pocket)
{
    if (c->pro) { add_cand(c, t, id, pocket); return; }
    pot_geom_t g;
    int score = pot_geom(t, id, pocket, c->pocket_mask, c->avoid_mask, &g);
    if (score == POT_NONE) return;
    if (c->prefer_mask & (1u << id)) score += 400;
    if (c->have_pot && score <= c->pot_score) return;

    c->have_pot = true; c->pot_score = score; c->pot_id = (int8_t)id; c->pot_pocket = (int8_t)pocket;
    c->pot.dx = g.vx; c->pot.dy = g.vy;
    c->pot_ux = g.vx; c->pot_uy = g.vy;                 /* the aim is corrected, then the error added */
    c->want_x = g.px; c->want_y = g.py;
    c->pot.power = pick_power(g.total_px);
    c->pot.side = 0; c->pot.top = SPIN_ROLL_TOP;
    if (c->kicks && g.cosv > FX_FROM_FLOAT(0.94)) c->pot.top = -FX_FROM_FLOAT(0.1);   /* nearly straight: stun, don't follow in */
}

/* One-cushion kick at a hidden ball: aim at the ball's mirror image in a cushion line (the cue ball's
 * centre turns at one radius from the cushion). Ignores spin and cushion friction, as a club player would. */
static bool try_kick(const table_t *t, int id, int *best, fx *kx, fx *ky)
{
    const ball_t *cue = &t->balls[BALL_CUE], *o = &t->balls[id];
    bool found = false;
    for (int k = 0; k < 4; k++) {
        fx mx = o->x, my = o->y, line;
        if (k == 0)      { line = CUE_R;           mx = 2 * line - o->x; }
        else if (k == 1) { line = TABLE_W - CUE_R; mx = 2 * line - o->x; }
        else if (k == 2) { line = CUE_R;           my = 2 * line - o->y; }
        else             { line = TABLE_H - CUE_R; my = 2 * line - o->y; }
        fx dx = mx - cue->x, dy = my - cue->y;
        fx bx, by;                                     /* where the cue ball meets the cushion */
        if (k < 2) { if (dx == 0) continue; bx = line; by = cue->y + fx_div(fx_mul(dy, line - cue->x), dx); }
        else       { if (dy == 0) continue; by = line; bx = cue->x + fx_div(fx_mul(dx, line - cue->y), dy); }
        if (k < 2 && (by < CORNER_NOSE + CUE_R || by > TABLE_H - CORNER_NOSE - CUE_R)) continue;
        if (k >= 2 && (bx < CORNER_NOSE + CUE_R || bx > TABLE_W - CORNER_NOSE - CUE_R ||
                       fx_abs(bx - TABLE_W / 2) < POCKET_MOUTH)) continue;
        segq_t s;
        seg_set(&s, Q(cue->x), Q(cue->y), Q(bx), Q(by));
        if (path_blocked(t, &s, -1, Q(CUE_R + BALL_R) + 12)) continue;
        fx ll = fx_len(o->x - bx, o->y - by);
        if (ll <= BALL_R + CUE_R) continue;
        fx sh = fx_div(BALL_R + CUE_R, ll);              /* stop at the contact point */
        seg_set(&s, Q(bx), Q(by), Q(o->x - fx_mul(o->x - bx, sh)), Q(o->y - fx_mul(o->y - by, sh)));
        if (path_blocked(t, &s, id, Q(CUE_R + BALL_R) + 12)) continue;
        int len = (int)(fx_len(dx, dy) >> 16);
        if (*best <= -len - 500) continue;
        *best = -len - 500; *kx = dx; *ky = dy; found = true;
    }
    return found;
}

#define CPU_DRY_BREAKUP 6                     /* shots without a pot before safeties turn into break-up shots */

static void think_safe(cpu_t *c, const table_t *t, int id)
{
    const ball_t *cue = &t->balls[BALL_CUE], *o = &t->balls[id];
    fx vx = o->x - cue->x, vy = o->y - cue->y;
    fx len = fx_len(vx, vy);
    if (len == 0) return;
    segq_t s;
    seg_set(&s, Q(cue->x), Q(cue->y), Q(o->x), Q(o->y));
    int score = -(int)(len >> 16);
    fx power = (fx)3 * 8192;
    if (path_blocked(t, &s, id, Q(CUE_R + BALL_R) + 12)) {
        score -= 1000;                                   /* another ball would be hit first */
        int kb = score; fx kx = 0, ky = 0;
        if (!c->pro && c->kicks && try_kick(t, id, &kb, &kx, &ky)) {
            score = kb; vx = kx; vy = ky;
            int n = 3 + (int)(fx_len(kx, ky) >> 16) / 110;
            power = (fx)(n > 6 ? 6 : n) * 8192;
        }
    }
    if (c->have_fb && score <= c->fb_score) return;
    c->have_fb = true; c->fb_score = score; c->fb_id = (int8_t)id;
    c->fb.dx = vx; c->fb.dy = vy;
    jitter_dir(c, &c->fb.dx, &c->fb.dy);
    if (c->kicks && power == (fx)3 * 8192) {          /* vary the touch so two CPUs never loop on the same safety */
        int n = 2 + (int)(len >> 16) / 90 + (int)(rnd(c) % 2u);
        power = (fx)(n > 6 ? 6 : n) * 8192;
    }
    c->fb.power = power;
    c->fb.side = 0; c->fb.top = SPIN_ROLL_TOP;
    if (c->kicks && c->dry >= CPU_DRY_BREAKUP && score > -1000) {
        /* nothing has gone in for a while: a break-up shot. Hit the ball off-centre (a third to two thirds
           of a ball to one side, either side), firmer the longer it has been, with a touch of side, so the
           balls move somewhere new instead of the same touch coming back to the same spot. */
        const fx reach = BALL_R + CUE_R;
        fx f = (fx)(21845 + (int)(rnd(c) % 21846u));          /* 1/3 .. 2/3 */
        if (rnd(c) & 1) f = -f;
        fx ux = fx_div(o->x - cue->x, len), uy = fx_div(o->y - cue->y, len);
        fx ax = 0, ay = 0;
        bool clear = false;
        for (int side = 0; side < 2 && !clear; side++, f = -f) {   /* the other side if this one is blocked */
            fx off = fx_mul(reach, f);
            ax = o->x - fx_mul(uy, off) - cue->x; ay = o->y + fx_mul(ux, off) - cue->y;
            seg_set(&s, Q(cue->x), Q(cue->y), Q(cue->x + ax), Q(cue->y + ay));
            clear = !path_blocked(t, &s, id, Q(CUE_R + BALL_R) + 12);
        }
        if (clear) {
            c->fb.dx = ax; c->fb.dy = ay;
            int n = 4 + (c->dry - CPU_DRY_BREAKUP) / 4 + (int)(rnd(c) % 2u);
            c->fb.power = (fx)(n > 7 ? 7 : n) * 8192;
            c->fb.side = (fx)((int)(rnd(c) % 13107u) - 6553);   /* -0.1 .. +0.1 */
            c->fb.top = 0;
        }
    } else if (c->kicks && c->dry >= CPU_DRY_BREAKUP && score > -2000) {
        /* the ball is hidden and the same kick keeps coming back: kick it harder each time, with some side */
        int n = 5 + (c->dry - CPU_DRY_BREAKUP) / 4 + (int)(rnd(c) % 2u);
        c->fb.power = (fx)(n > 7 ? 7 : n) * 8192;
        c->fb.side = (fx)((int)(rnd(c) % 19661u) - 9830);       /* -0.15 .. +0.15 */
    }
}

/* ======================================================================================== one test, then learn
 * Before every shot the CPU gets ONE test: the shot it has chosen, played on a scratch copy of the table
 * (c->sim), a few simulated frames per cpu_think call so the game keeps running. It can't keep trying
 * aims until one works; it has to learn from that single go, as a player learns from experience:
 *
 *  - Its first aim is the ghost-ball line turned by what it has learned so far about how far such shots
 *    come off line (throw, and the slight overlap at which the physics registers a contact): a bias per
 *    kind of shot (cut angle x pace x spin, cpu_learn_t), kept with a CPU save between games.
 *  - The test shows how far off the object ball really went. The CPU turns its aim once by that much
 *    (through the ghost-ball geometry: a turn of the cue moves the contact point, which turns the object
 *    ball by G = 1 + d / ((R1 + R2) cos cut) times as much), plays that, and folds what it saw into the
 *    bias for next time.
 *  - PRO plays its test out to the end. If the cue ball went in, it changes the spin for the real shot
 *    (without testing again). PRO chooses position by reading the cue ball's path after contact - the
 *    tangent line, bent forward by follow or back by screw - and plans a curl from the same curve the aim
 *    guide shows a person, a bank from the cushion's mirror image; each then gets the one test. */
#define REF_BALL_FRAMES     10             /* per cpu_think call: simulated frames x moving balls (the real table is at rest) */
#define REF_MAX_FRAMES      300            /* a test whose cue ball takes longer than this to reach the ball is given up */
#define REST_MAX_FRAMES     300            /* a played-out test stops here even if something still rolls */
#define LEARN_UNIT          1024           /* learned biases are kept in 1/1024 radian */
#define CURL_POWER          FX_FROM_FLOAT(0.45)
#define CURL_SIDE           FX_FROM_FLOAT(0.5)
#define CURL_CHORDS         8
#ifndef BANK_N
#define BANK_N 4
#endif
#ifndef KISS
#define KISS 0                             /* frames after contact at which the cue ball's follow is looked at */
#endif
#ifndef BANK_PC
#define BANK_PC 90                         /* a bank / a curl drops this often (percent) of what a plain pot of its length does */
#endif
#ifndef CURL_PC
#define CURL_PC 80
#endif
#ifndef SAFE_BELOW
#define SAFE_BELOW 20                      /* no shot better than this (percent): play safe */
#endif
#define CPU_TWO_SEVENTHS    ((fx)18725)    /* 65536 x 2/7, as physics.c */

static fx elev_of(uint8_t e) { return (fx)e * (FX_ONE / 4); }   /* as main.c's elev_fx (4 cue levels) */

static void turn_dir(fx *dx, fx *dy, fx a)  /* small-angle turn of a direction (as jitter_dir) */
{
    fx nx = *dx - fx_mul(*dy, a), ny = *dy + fx_mul(*dx, a);
    *dx = nx; *dy = ny;
}

/* -- what it has learned: a bias for each kind of shot -- */
static int learn_slot(fx cosv, fx power, fx top)
{
    int cut = cosv > FX_FROM_FLOAT(0.985) ? 0 : cosv > FX_FROM_FLOAT(0.94) ? 1 : cosv > FX_FROM_FLOAT(0.866) ? 2 :
              cosv > FX_FROM_FLOAT(0.707) ? 3 : cosv > FX_FROM_FLOAT(0.5) ? 4 : 5;     /* <10, 20, 30, 45, 60, more degrees */
    int pace = power < FX_FROM_FLOAT(0.3) ? 0 : power < FX_FROM_FLOAT(0.5) ? 1 : 2;
    int spin = top >= SPIN_ROLL_TOP ? 0 : top >= 0 ? 1 : 2;                                /* follow, stun, screw */
    return (cut * 3 + pace) * 3 + spin;
}
/* biases are learned as "thin" (+) or "thick" (-) whichever way the ball is cut: cut_sign turns them round */
static fx learned_bias(const cpu_t *c, int slot)
{
    return c->learn ? (fx)c->learn->bias[slot] * (FX_ONE / LEARN_UNIT) * c->cut_sign : 0;
}
/* fold one observed bias into the slot: quickly at first, then steadier */
static void learn_from(cpu_t *c, int slot, fx seen)
{
    if (!c->learn) return;
    cpu_learn_t *L = c->learn;
    int v = (int)(seen / (FX_ONE / LEARN_UNIT)) * c->cut_sign;
    if (v > 127) v = 127;
    if (v < -127) v = -127;
    int n = L->n[slot];
    int w = n < 1 ? 1 : n < 3 ? 2 : 4;                 /* weight of the new sighting: 1, 1/2, 1/4 */
    int b = L->bias[slot] + (v - L->bias[slot]) / w;
    L->bias[slot] = (int8_t)(b > 127 ? 127 : b < -127 ? -127 : b);
    if (n < 255) L->n[slot] = (uint8_t)(n + 1);
}

/* how much the object ball turns per radian the cue turns, for a cue ball d away from contact at cut cosv:
 * the cue's own turn, less the contact point moving across by d per radian (negative: turning the cue
 * one way sends the object ball the other) */
static fx turn_gain(fx d, fx cosv)
{
    fx k = fx_mul(BALL_R + CUE_R, cosv < FX_FROM_FLOAT(0.2) ? FX_FROM_FLOAT(0.2) : cosv);
    return FX_ONE - fx_div(d, k);
}

/* how far to turn the cue to turn the object ball by `obj`. With the cue ball nearly touching the ball the gain is
 * about 0: turning the cue hardly turns the ball at all, and dividing by it used to swing the cue anywhere, even
 * right round. So the turn is kept to what such a correction can sensibly be. */
static fx cue_turn(fx obj, fx gain)
{
    const fx most = FX_FROM_FLOAT(0.10);
    if (fx_abs(gain) < FX_FROM_FLOAT(0.35)) return 0;
    const fx a = fx_div(obj, gain);
    return a > most ? most : a < -most ? -most : a;
}

/* -- the test -- */
enum { K_POT, K_CURL, K_BANK, K_KICK, K_SAFE };
enum { TR_CONTACT, TR_REST };
static void trial_start(cpu_t *c, const table_t *t, fx ang, uint8_t kind)
{
    const cpu_plan_t *p = &c->pl;
    c->sim = *t;
    if (kind == TR_CONTACT && !p->all_balls)
        for (int i = 1; i < NUM_BALLS; i++) if (i != p->id) c->sim.balls[i].state = BALL_POTTED;
    fx dx = p->ux, dy = p->uy;
    turn_dir(&dx, &dy, ang);
    table_shoot_spin(&c->sim, dx, dy, p->power, p->side, p->top);
    if (p->elev) table_shot_curl(&c->sim, elev_of(p->elev));
    c->tr_kind = kind; c->tr_frames = 0; c->tr_hit = -1; c->tr_err = 0;
    c->near2 = 0x7FFFFFFF; c->miss = 0;
}

/* a played-out test can stop once the cue ball and the plan's ball have stopped (or dropped) */
static bool ball_still(const ball_t *b) { return b->state != BALL_ON_TABLE || (b->vx | b->vy) == 0; }

#ifndef NEAR_PX
#define NEAR_PX 40
#endif
/* a cushion shot: once the ball is off its cushion, how near does it pass its target, and on which side? */
static void trial_near(cpu_t *c)
{
    const int m = c->kind == K_KICK ? BALL_CUE : c->pl.id;
    const ball_t *b = &c->sim.balls[m];
    if (!(c->sim.ev.cushion_mask & (1u << m)) || b->state != BALL_ON_TABLE) return;
    if (c->kind == K_KICK && c->tr_hit > 0) return;
    const fx dx = c->aim_x - b->x, dy = c->aim_y - b->y, a = fx_abs(dx), q = fx_abs(dy);
    const fx near = (a > q ? a : q) + (a > q ? q : a) / 2;
    if (near >= c->near2 || c->near2 < FX_FROM_INT(NEAR_PX)) return;    /* close enough to tell: the jaws may turn it from here */
    const fx v = fx_len(b->vx, b->vy);
    if (v < FX_ONE / 16) return;
    c->near2 = near;
    c->miss = fx_mul(fx_div(b->vx, v), dy) - fx_mul(fx_div(b->vy, v), dx);
}

/* true when the test is over. tr_hit = the first ball the cue ball met (-1 none), tr_err the object ball's
 * direction error at that moment (the sine of the angle from the plan's aim point to its path). TR_REST
 * then carries on until things stop: c->sim is the outcome. */
static bool trial_run(cpu_t *c)
{
    const phys_sound_t keep = phys_sound;          /* a test makes no noise */
    bool fin = false;
    int moving = 0;                                /* keep the work per call about even */
    for (int i = 0; i < NUM_BALLS; i++) { const ball_t *b = &c->sim.balls[i]; if (b->state == BALL_ON_TABLE && (b->vx | b->vy)) moving++; }
    const int frames = moving <= 1 ? REF_BALL_FRAMES : REF_BALL_FRAMES / moving;
    for (int f = 0; f < (frames < 1 ? 1 : frames) && !fin; f++) {
        table_step(&c->sim);
        c->tr_frames++;
        if (c->tr_hit < 0 && c->sim.ev.first_contact >= 0) {
            c->tr_hit = c->sim.ev.first_contact;
            const ball_t *o = &c->sim.balls[c->pl.id < 0 ? 0 : c->pl.id];
            if (c->pl.id >= 0 && c->tr_hit == c->pl.id) {
                fx wx = c->pl.want_x - o->x, wy = c->pl.want_y - o->y;
                fx wl = fx_len(wx, wy), vl = fx_len(o->vx, o->vy);
                if (wl && vl) c->tr_err = fx_mul(fx_div(wx, wl), fx_div(o->vy, vl)) - fx_mul(fx_div(wy, wl), fx_div(o->vx, vl));
                else c->tr_hit = -2;
            }
            if (c->tr_kind == TR_CONTACT) fin = true;
        }
        if (c->kind == K_BANK || c->kind == K_KICK) trial_near(c);
        if (fin) break;
        if (c->tr_kind == TR_REST && ball_still(&c->sim.balls[BALL_CUE]) && (c->pl.id < 0 || ball_still(&c->sim.balls[c->pl.id]))) fin = true;
        else if (!table_is_moving(&c->sim) || c->tr_frames >= (c->tr_kind == TR_CONTACT ? REF_MAX_FRAMES : REST_MAX_FRAMES)) fin = true;
    }
    phys_sound = keep;
    return fin;
}

/* -- reading the table (PRO): where the cue ball goes after the pot, and what that leaves -- */
#define LEAVE_NONE (-100000)

/* the best chance of a direct pot from the cue ball at (x, y), with `gone` off the table */
static int leave_from(cpu_t *c, const table_t *t, int gone, fx x, fx y)
{
    c->sim = *t;
    if (gone > 0) c->sim.balls[gone].state = BALL_POTTED;
    c->sim.balls[BALL_CUE].x = x; c->sim.balls[BALL_CUE].y = y;
    uint16_t next = 0;
    if (c->rotation) { for (int i = 1; i < NUM_BALLS && !next; i++) if (c->sim.balls[i].state == BALL_ON_TABLE) next = (uint16_t)(1u << i); }
    else {
        for (int i = 0; i < c->n_targets; i++) if (c->sim.balls[c->targets[i]].state == BALL_ON_TABLE) next |= (uint16_t)(1u << c->targets[i]);
        if (!next) next = c->next_mask;
    }
    int best = 0;
    for (int id = 1; id < NUM_BALLS; id++) {
        if (!(next & (1u << id)) || c->sim.balls[id].state != BALL_ON_TABLE) continue;
        for (int p = 0; p < CPU_POCKETS; p++) {
            pot_geom_t g;
            if (pot_geom(&c->sim, id, p, c->pocket_mask, c->avoid_mask, &g) == POT_NONE) continue;
            int s = pot_chance(&g, p);
            if (s > best) best = s;
        }
    }
    return best;
}

/* -- how a ball runs, as physics.c has it: slides until the cloth grips it, then rolls, and comes off a
 *    cushion slower and still turning the old way, so it takes a wider angle than it went in at -- */
typedef struct { fx x, y, vx, vy, rx, ry; } run_t;

/* the sliding part from r, up to `t` frames of it: where it is and how it moves then */
static void run_slide(run_t *r, fx sxu, fx syu, fx t)
{
    const fx h = fx_mul(fx_mul(t, t), SLIDE_DECEL / 2), dv = fx_mul(t, SLIDE_DECEL), dr = dv * 5 / 2;
    r->x += fx_mul(r->vx, t) - fx_mul(h, sxu); r->y += fx_mul(r->vy, t) - fx_mul(h, syu);
    r->vx -= fx_mul(dv, sxu); r->vy -= fx_mul(dv, syu);
    r->rx += fx_mul(dr, sxu); r->ry += fx_mul(dr, syu);
}
/* just the place, t frames on */
static void slide_at(const run_t *r, fx sxu, fx syu, fx t, fx *x, fx *y)
{
    const fx h = fx_mul(fx_mul(t, t), SLIDE_DECEL / 2);
    *x = r->x + fx_mul(r->vx, t) - fx_mul(h, sxu); *y = r->y + fx_mul(r->vy, t) - fx_mul(h, syu);
}
/* when does it cross `lim` (one direction only)? null if it doesn't within T */
static fx slide_cross(fx x, fx v, fx s, fx lim, fx T)
{
    fx lo = 0, hi = T;
    const bool up = lim > x;
    const fx hs = fx_mul(SLIDE_DECEL / 2, s);
    for (int i = 0; i < 9; i++) {
        const fx m = (lo + hi) >> 1, q = x + fx_mul(m, v - fx_mul(m, hs));
        if (up ? q > lim : q < lim) hi = m; else lo = m;
    }
    return hi;
}
static int run_out(const run_t *r, fx rad)     /* the cushion it is past: 0 left 1 right 2 top 3 bottom, -1 none */
{
    return r->x < rad && r->vx < 0 ? 0 : r->x > TABLE_W - rad && r->vx > 0 ? 1 : r->y < rad && r->vy < 0 ? 2 : r->y > TABLE_H - rad && r->vy > 0 ? 3 : -1;
}
/* on to the next cushion (returned), or to rest (-1). A cushion's bounce is applied. */
static int run_leg(run_t *r, fx rad)
{
    int w = -1;
    const fx sx = r->vx - r->rx, sy = r->vy - r->ry, S = fx_len(sx, sy);
    if (S > FX_ONE / 32) {
        const fx sxu = fx_div(sx, S), syu = fx_div(sy, S), T = fx_div(S, SLIDE_DECEL * 7 / 2);
        run_t e = *r;
        run_slide(&e, sxu, syu, T);
        w = run_out(&e, rad);
        if (w >= 0) {                              /* it meets the cushion while still sliding: when? */
            fx t = T;
            if (e.x < rad)               { t = slide_cross(r->x, r->vx, sxu, rad, T); w = 0; }
            else if (e.x > TABLE_W - rad) { t = slide_cross(r->x, r->vx, sxu, TABLE_W - rad, T); w = 1; }
            if (e.y < rad)               { const fx q = slide_cross(r->y, r->vy, syu, rad, T); if (w > 1 || q < t) { t = q; w = 2; } }
            else if (e.y > TABLE_H - rad) { const fx q = slide_cross(r->y, r->vy, syu, TABLE_H - rad, T); if (w > 1 || q < t) { t = q; w = 3; } }
            e = *r; run_slide(&e, sxu, syu, t);
        }
        *r = e;
    }
    if (w < 0) {
        const fx v = fx_len(r->vx, r->vy);
        if (v < FX_ONE / 32) return -1;
        const fx ex = fx_div(r->vx, v), ey = fx_div(r->vy, v);
        const fx roll = fx_mul(fx_mul(v, v), FX_FROM_INT(125));         /* v^2 / (2 x rolling resistance) */
        fx lim = roll, tc;
        if (ex > 0) { tc = fx_div(TABLE_W - rad - r->x, ex > 64 ? ex : 64); if (tc >= 0 && tc < lim) { lim = tc; w = 1; } }
        if (ex < 0) { tc = fx_div(r->x - rad, -ex > 64 ? -ex : 64);           if (tc >= 0 && tc < lim) { lim = tc; w = 0; } }
        if (ey > 0) { tc = fx_div(TABLE_H - rad - r->y, ey > 64 ? ey : 64); if (tc >= 0 && tc < lim) { lim = tc; w = 3; } }
        if (ey < 0) { tc = fx_div(r->y - rad, -ey > 64 ? -ey : 64);           if (tc >= 0 && tc < lim) { lim = tc; w = 2; } }
        r->x += fx_mul(ex, lim); r->y += fx_mul(ey, lim);
        if (w < 0) return -1;
        const fx v2 = fx_mul(v, v) - lim / 125, nv = v2 > 0 ? fx_isqrt32((uint32_t)v2) << 8 : 0;
        r->vx = r->rx = fx_mul(ex, nv); r->vy = r->ry = fx_mul(ey, nv);
    }
    fx *vn = w < 2 ? &r->vx : &r->vy, *vt = w < 2 ? &r->vy : &r->vx;
    const fx j = fx_mul(FX_ONE + CUSHION_E, fx_abs(*vn)), cap = fx_mul(CUSHION_FRIC, j);
    *vn = -fx_mul(*vn, CUSHION_E);
    fx f = fx_mul(*vt, CPU_TWO_SEVENTHS);
    *vt -= f > cap ? cap : f < -cap ? -cap : f;
    return w;
}

static bool leg_blocked(const table_t *t, fx x0, fx y0, fx x1, fx y1, int skip, fx reach)
{
    segq_t s; seg_set(&s, Q(x0), Q(y0), Q(x1), Q(y1));
    return path_blocked(t, &s, skip, Q(reach) + 12);
}

/* the cue ball as it gets to a ball d away, struck at `power` with `top`: its speed and roll along the aim */
static void at_contact(fx d, fx power, fx top, fx *v, fx *r)
{
    run_t b = { 0, 0, 0, 0, 0, 0 };
    b.vx = fx_mul(MAX_SHOT_SPEED, power); b.rx = top == SPIN_ROLL_TOP ? b.vx : fx_mul(b.vx, top) * 5 / 2;
    fx slip = b.vx - b.rx, T = fx_div(fx_abs(slip), SLIDE_DECEL * 7 / 2), t = fx_div(d, b.vx > FX_ONE / 4 ? b.vx : FX_ONE / 4);
    if (t < T) { run_slide(&b, slip < 0 ? -FX_ONE : FX_ONE, 0, t); *v = b.vx; *r = b.rx; return; }
    run_slide(&b, slip < 0 ? -FX_ONE : FX_ONE, 0, T);
    fx v2 = fx_mul(b.vx, b.vx) - (d - b.x) / 125;
    *v = *r = v2 > 0 ? fx_isqrt32((uint32_t)v2) << 8 : 0;
}

#define READ_SCRATCH (-1)
/* reads candidate k played with this spin and power: where the cue ball runs, and the chance of the next pot
 * from there. READ_SCRATCH if it looks like going in a pocket. */
static int read_position(cpu_t *c, const table_t *t, const cpu_cand_t *k, fx top, fx power)
{
    const ball_t *cue = &t->balls[BALL_CUE], *o = &t->balls[k->id];
    const fx ul = fx_len(k->g.vx, k->g.vy);
    if (ul == 0) return READ_SCRATCH;
    const fx ux = fx_div(k->g.vx, ul), uy = fx_div(k->g.vy, ul);
    run_t b; b.x = cue->x + k->g.vx; b.y = cue->y + k->g.vy;
    const fx nx = fx_div(o->x - b.x, BALL_R + CUE_R), ny = fx_div(o->y - b.y, BALL_R + CUE_R);
    fx v, r; at_contact(ul, power, top, &v, &r);
    const fx keep = fx_mul(fx_mul(v, k->g.cosv), FX_FROM_FLOAT(0.98));     /* what the object ball takes */
    b.vx = fx_mul(ux, v) - fx_mul(nx, keep); b.vy = fx_mul(uy, v) - fx_mul(ny, keep);
    b.rx = fx_mul(ux, r); b.ry = fx_mul(uy, r);
    for (int leg = 0; leg < 4; leg++) {
        const fx x0 = b.x, y0 = b.y;
        const int w = run_leg(&b, CUE_R);
        segq_t s; seg_set(&s, Q(x0), Q(y0), Q(b.x), Q(b.y));
        for (int p = 0; p < CPU_POCKETS; p++) {
            fx px, py; pocket_point(p, &px, &py);
            if (seg_hits(&s, Q(px), Q(py), Q(POCKET_MOUTH / 2 + CUE_R / 2))) return READ_SCRATCH;
        }
        if (w < 0) break;
    }
    return leave_from(c, t, k->id, b.x, b.y);
}

/* a ball at (x, y) sent off along (ux, uy) at speed v with roll r: by how much, and to which side, does it
 * pass (tx, ty) after coming off cushion `wall`? False if it meets another cushion first or dies. Fills the
 * bounce point and the way it is heading at the end. */
#define BEND_SHIFT  2
#define BEND_CHORDS (1 << BEND_SHIFT)
typedef struct { fx bx, by, ex, ey, miss; } cush_t;
static bool cushion_read(fx x, fx y, fx ux, fx uy, fx v, fx r, fx rad, int wall, fx tx, fx ty, cush_t *o)
{
    run_t b; b.x = x; b.y = y; b.vx = fx_mul(ux, v); b.vy = fx_mul(uy, v); b.rx = fx_mul(ux, r); b.ry = fx_mul(uy, r);
    if (run_leg(&b, rad) != wall) return false;
    o->bx = b.x; o->by = b.y;
    /* off the cushion it bends for a good way until the cloth grips it: follow the bend in a few chords */
    const fx sx = b.vx - b.rx, sy = b.vy - b.ry, S = fx_len(sx, sy);
    if (S > FX_ONE / 32) {
        const fx sxu = fx_div(sx, S), syu = fx_div(sy, S), T = fx_div(S, SLIDE_DECEL * 7 / 2);
        fx x0 = b.x, y0 = b.y, x1, y1;
        for (int i = 0; i < BEND_CHORDS; i++, x0 = x1, y0 = y1) {
            const fx t0 = i * (T >> BEND_SHIFT), t1 = t0 + (T >> BEND_SHIFT);
            slide_at(&b, sxu, syu, t1, &x1, &y1);
            /* in half pixels: is the target level with this stretch? */
            const int cx = (x1 - x0) >> 15, cy = (y1 - y0) >> 15, al = ((tx - x0) >> 15) * cx + ((ty - y0) >> 15) * cy, ll = cx * cx + cy * cy;
            if (al > ll) continue;
            if (al < 0 && i == 0) return false;
            run_slide(&b, sxu, syu, al > 0 && ll ? t0 + fx_mul(T >> BEND_SHIFT, fx_div(al, ll)) : t0);   /* where exactly, and heading where */
            const fx q = fx_len(b.vx, b.vy);
            if (q < FX_ONE / 16) return false;
            o->ex = fx_div(b.vx, q); o->ey = fx_div(b.vy, q);
            o->miss = fx_mul(o->ex, ty - b.y) - fx_mul(o->ey, tx - b.x);
            return true;
        }
        run_slide(&b, sxu, syu, T);
    }
    const fx e = fx_len(b.vx, b.vy);
    if (e < FX_ONE / 8) return false;
    o->ex = fx_div(b.vx, e); o->ey = fx_div(b.vy, e);
    const fx along = fx_mul(tx - b.x, o->ex) + fx_mul(ty - b.y, o->ey);
    if (along > fx_mul(fx_mul(e, e), FX_FROM_INT(118))) return false;    /* it wouldn't get there */
    o->miss = fx_mul(o->ex, ty - b.y) - fx_mul(o->ey, tx - b.x);
    return true;
}
/* the heading that takes it from (x, y) off the cushion to (tx, ty): start from the mirror image and close in */
static bool cushion_aim(fx x, fx y, fx v, fx r, fx rad, int wall, fx tx, fx ty, fx *ux, fx *uy, cush_t *o)
{
    const fx line = wall == 0 || wall == 2 ? rad : (wall == 1 ? TABLE_W : TABLE_H) - rad;
    /* s: how far behind the cushion the image stands (1 = the mirror). A ball that slides in comes off a little
     * wider than it went in, one that rolls in much wider, so its image is further away. */
    static const fx first[2][3] = { { FX_ONE * 5 / 4, FX_ONE * 9 / 4, FX_ONE * 3 / 4 }, { FX_ONE * 3 / 2, FX_ONE * 5 / 2, FX_ONE } };
    fx s = 0, miss0 = 0, s0 = 0;
    int tryi = 0;
    for (int i = 0; i < 12; i++) {
        if (!s) { if (tryi == 3) return false; s = first[r ? 1 : 0][tryi++]; s0 = 0; }
        fx dx = tx - x, dy = ty - y;
        if (wall < 2) dx = line - x + fx_mul(line - tx, s); else dy = line - y + fx_mul(line - ty, s);
        const fx l = fx_len(dx, dy);
        if (l == 0) return false;
        *ux = fx_div(dx, l); *uy = fx_div(dy, l);
        if (!cushion_read(x, y, *ux, *uy, v, r, rad, wall, tx, ty, o)) { s = 0; continue; }
        if (fx_abs(o->miss) < FX_ONE / 8) return true;
        fx to = s + s / 8;
        if (s0) { const fx dm = o->miss - miss0; if (fx_abs(dm) < 256) return false; to = s - fx_mul(o->miss, fx_div(s - s0, dm)); }
        if (to > 2 * s) to = 2 * s;
        if (to < s / 2) to = s / 2;
        s0 = s; miss0 = o->miss; s = to;
        if (s > 12 * FX_ONE) s = 0;
    }
    return false;
}

/* -- curl, as the aim guide draws it: the strike made on a scratch ball, then the sliding parabola
 *    p(t) = p0 + v0 t - SLIDE_DECEL t^2 / 2 s^ until the slip closes, then straight on. Walks that path
 *    and returns the first ball it meets (-1 none) and the object ball's direction error there. -- */
static int curl_read(cpu_t *c, const table_t *t, fx ang, fx *err)
{
    const cpu_plan_t *p = &c->pl;
    ball_t *b = &c->sim.balls[BALL_CUE];
    c->sim = *t;
    fx dx = p->ux, dy = p->uy;
    turn_dir(&dx, &dy, ang);
    if (!table_shoot_spin(&c->sim, dx, dy, p->power, p->side, p->top)) return -1;
    table_shot_curl(&c->sim, elev_of(p->elev));
    const fx sx = b->vx - b->rx, sy = b->vy - b->ry, S = fx_len(sx, sy);
    if (S == 0) return -1;
    const fx sxu = fx_div(sx, S), syu = fx_div(sy, S), T = fx_div(S, SLIDE_DECEL * 7 / 2);
    fx x = b->x, y = b->y;
    for (int k = 1; k <= CURL_CHORDS + 1; k++) {
        fx nx, ny;
        if (k <= CURL_CHORDS) {
            const fx tt = T / CURL_CHORDS * k, h = fx_mul(fx_mul(tt, tt), SLIDE_DECEL / 2);
            nx = b->x + fx_mul(b->vx, tt) - fx_mul(h, sxu); ny = b->y + fx_mul(b->vy, tt) - fx_mul(h, syu);
        } else {                                       /* gripped: on along v0 - 2/7 slip, far enough */
            fx fx_ = b->vx - fx_mul(sx, CPU_TWO_SEVENTHS), fy_ = b->vy - fx_mul(sy, CPU_TWO_SEVENTHS), l = fx_len(fx_, fy_);
            if (l == 0) return -1;
            nx = x + fx_mul(fx_div(fx_, l), FX_FROM_INT(300)); ny = y + fx_mul(fx_div(fy_, l), FX_FROM_INT(300));
        }
        /* the first ball this chord touches, and where */
        segq_t s; seg_set(&s, Q(x), Q(y), Q(nx), Q(ny));
        int hit = -1; int along_best = 0x7FFFFFFF;
        for (int i = 1; i < NUM_BALLS; i++) {
            const ball_t *q = &t->balls[i];
            if (q->state != BALL_ON_TABLE) continue;
            if (!seg_hits(&s, Q(q->x), Q(q->y), Q(CUE_R + BALL_R))) continue;
            int al = (Q(q->x) - s.ax) * (s.bx - s.ax) + (Q(q->y) - s.ay) * (s.by - s.ay);
            if (al < along_best) { along_best = al; hit = i; }
        }
        if (hit > 0) {
            if (hit != p->id) return hit;
            /* contact: back along the chord from the ball's nearest point by the overlap */
            const ball_t *q = &t->balls[hit];
            fx cx_ = nx - x, cy_ = ny - y, cl = fx_len(cx_, cy_);
            if (cl == 0) return -1;
            fx ex = fx_div(cx_, cl), ey = fx_div(cy_, cl);
            fx along = fx_mul(q->x - x, ex) + fx_mul(q->y - y, ey);
            fx across = fx_mul(q->x - x, -ey) + fx_mul(q->y - y, ex);
            fx rr = BALL_R + CUE_R;
            fx back = fx_isqrt32((uint32_t)((fx_mul(rr, rr) - fx_mul(across, across)) >> 0)) << 8;
            fx hx = x + fx_mul(ex, along - back), hy = y + fx_mul(ey, along - back);
            fx ox = q->x - hx, oy = q->y - hy, ol = fx_len(ox, oy);
            fx wx = p->want_x - q->x, wy = p->want_y - q->y, wl = fx_len(wx, wy);
            if (ol == 0 || wl == 0) return -1;
            *err = fx_mul(fx_div(wx, wl), fx_div(oy, ol)) - fx_mul(fx_div(wy, wl), fx_div(ox, ol));
            return hit;
        }
        x = nx; y = ny;
        if (x < CUE_R || x > TABLE_W - CUE_R || y < CUE_R || y > TABLE_H - CUE_R) return -1;   /* a cushion first */
    }
    return -1;
}

/* the curl's aim from the guide's curve: swing it away from the ball in the way until the path reaches the
 * object ball, then close in on the aim whose contact sends it at the pocket. False if none does. */
static bool curl_aim(cpu_t *c, const table_t *t, fx *out)
{
    fx prev_a = 0, prev_e = 0; bool have_prev = false;
    for (int k = 0; k <= 16; k++) {
        fx a = (fx)c->curl_dir * FX_FROM_FLOAT(0.03) * k, e;
        if (curl_read(c, t, a, &e) != c->pl.id) { have_prev = false; continue; }
        if (have_prev && ((e < 0) != (prev_e < 0))) {
            fx lo = prev_a, hi = a, elo = prev_e;
            for (int i = 0; i < 10; i++) {            /* halve the bracket on the guide's curve */
                fx m = (lo + hi) / 2, em;
                if (curl_read(c, t, m, &em) != c->pl.id) break;
                if ((em < 0) == (elo < 0)) { lo = m; elo = em; } else hi = m;
            }
            *out = (lo + hi) / 2;
            return true;
        }
        have_prev = true; prev_a = a; prev_e = e;
    }
    return false;
}

/* -- PRO's other shots -- */

/* a one-cushion bank of ball `id` into `pocket` off cushion k (0 left, 1 right, 2 top, 3 bottom), read from how
 * a ball really comes off a cushion. Fills the plan and returns its chance (percent), 0 if it isn't on, -1 if that
 * was plain at a glance. */
static int bank_geom(const cpu_t *c, const table_t *t, int id, int pocket, int k, cpu_plan_t *pl)
{
    static const uint8_t on_cushion[4] = { 0x05, 0x0A, 0x13, 0x2C };   /* pockets lying on each cushion */
    if (!(c->pocket_mask & (1u << pocket)) || (c->avoid_mask & (1u << id))) return -1;
    if (on_cushion[k] & (1u << pocket)) return -1;
    const ball_t *cue = &t->balls[BALL_CUE], *o = &t->balls[id];
    fx px, py;
    pocket_point(pocket, &px, &py);
    /* a rough look first, with an image a little behind the mirror's: most aren't on at all */
    {
        const int ox = o->x >> 16, oy = o->y >> 16, cx = ox - (cue->x >> 16), cy = oy - (cue->y >> 16);
        const int line = k == 0 || k == 2 ? BALL_R >> 16 : ((k == 1 ? TABLE_W : TABLE_H) - BALL_R) >> 16;
        int dx = (px >> 16) - ox, dy = (py >> 16) - oy;
        if (k < 2) dx = line - ox + ((line - (px >> 16)) * 5 >> 2); else dy = line - oy + ((line - (py >> 16)) * 5 >> 2);
        const int dot = dx * cx + dy * cy;
        if (dot <= 0) return -1;
        const int ll = (int)fx_isqrt32((uint32_t)(dx * dx + dy * dy)) * (int)fx_isqrt32((uint32_t)(cx * cx + cy * cy));
        if (dot < ll * 7 >> 4) return -1;               /* too sharp a cut */
    }
    const fx gap = BALL_R + CUE_R;
    const fx d0 = fx_len(o->x - cue->x, o->y - cue->y);
    int n = BANK_N + (int)(d0 >> 16) / 120;
    const fx power = (fx)(n > 6 ? 6 : n) * 8192;
    fx v, r; at_contact(d0, power, SPIN_ROLL_TOP, &v, &r);
    fx cosv = FX_FROM_FLOAT(0.9), vx = 0, vy = 0, clen = 0, ux = 0, uy = 0;
    cush_t q;
    for (int pass = 0; pass < 2; pass++) {             /* how hard it is sent depends on the cut, and the cut on the aim */
        if (!cushion_aim(o->x, o->y, fx_mul(fx_mul(v, cosv), FX_FROM_FLOAT(0.98)), 0, BALL_R, k, px, py, &ux, &uy, &q)) return 0;
        vx = o->x - fx_mul(ux, gap) - cue->x; vy = o->y - fx_mul(uy, gap) - cue->y;
        clen = fx_len(vx, vy);
        if (clen == 0) return 0;
        cosv = fx_div(fx_mul(vx, ux) + fx_mul(vy, uy), clen);
        if (cosv < FX_FROM_FLOAT(0.5)) return 0;       /* only gentle cuts into a bank */
    }
    if (k < 2 ? (q.by < CORNER_NOSE + BALL_R || q.by > TABLE_H - CORNER_NOSE - BALL_R)
              : (q.bx < CORNER_NOSE + BALL_R || q.bx > TABLE_W - CORNER_NOSE - BALL_R || fx_abs(q.bx - TABLE_W / 2) < POCKET_MOUTH / 2 + BALL_R)) return 0;
    if (!table_cushion_clear(cue->x + vx, cue->y + vy, CUE_R)) return 0;
    if (leg_blocked(t, cue->x, cue->y, cue->x + vx, cue->y + vy, id, CUE_R + BALL_R)) return 0;
    if (leg_blocked(t, o->x, o->y, q.bx, q.by, id, BALL_D) || leg_blocked(t, q.bx, q.by, px, py, id, BALL_D)) return 0;
    {                                                  /* coming back it would kiss the cue ball, which follows it in */
        segq_t s; seg_set(&s, Q(q.bx), Q(q.by), Q(px), Q(py));
        const fx in = fx_mul(fx_mul(v, FX_FROM_FLOAT(0.286)), FX_FROM_INT(KISS));
        const fx ax = fx_div(vx, clen), ay = fx_div(vy, clen);
        if (seg_hits(&s, Q(cue->x + vx), Q(cue->y + vy), Q(CUE_R + BALL_R))) return 0;
        if (KISS && seg_hits(&s, Q(cue->x + vx + fx_mul(ax, in)), Q(cue->y + vy + fx_mul(ay, in)), Q(CUE_R + BALL_R))) return 0;
    }
    const fx l1 = fx_len(q.bx - o->x, q.by - o->y), l2 = fx_len(px - q.bx, py - q.by);
    pot_geom_t g;
    g.cosv = cosv; g.clen_px = (int)(clen >> 16); g.len_px = (int)((l1 + l2) >> 16);
    g.ap = pocket >= 4 ? fx_abs(q.ey) : (fx)(((fx_abs(q.ex) + fx_abs(q.ey)) >> 8) * 181);
    pl->id = (int8_t)id; pl->elev = 0; pl->all_balls = false;
    pl->ux = vx; pl->uy = vy;
    pl->want_x = o->x + fx_mul(ux, FX_FROM_INT(100)); pl->want_y = o->y + fx_mul(uy, FX_FROM_INT(100));
    pl->power = power; pl->side = 0; pl->top = SPIN_ROLL_TOP;
    return pot_chance(&g, pocket) * BANK_PC / 100;
}

/* the test of a cushion shot came past its target by c->miss: how far to turn the ball's heading to put that right */
static fx cushion_turn(const cpu_t *c, const table_t *t, int mover, fx ux, fx uy, fx v, fx r, fx rad, fx tx, fx ty)
{
    const ball_t *m = &t->balls[mover];
    const fx s0 = FX_FROM_FLOAT(0.01);
    cush_t a, b;
    if (!cushion_read(m->x, m->y, ux, uy, v, r, rad, c->wall, tx, ty, &a)) return 0;
    fx wx = ux, wy = uy; turn_dir(&wx, &wy, s0);
    if (!cushion_read(m->x, m->y, wx, wy, v, r, rad, c->wall, tx, ty, &b)) return 0;
    const fx dm = b.miss - a.miss;
    if (fx_abs(dm) < 1024) return 0;
    fx turn = -fx_mul(fx_div(c->miss, dm), s0);
    const fx cap = FX_FROM_FLOAT(0.12);
    return turn > cap ? cap : turn < -cap ? -cap : turn;
}

/* -- every ball it may hit is hidden behind another: PRO looks for a way to reach one. First any part of a ball it can
 *    see past the one in the way, then a curl round it, then one cushion. The best two are kept: the best gets the
 *    test, and if that shows it hitting the wrong ball the other is played. -- */
#define ESC_SEEN 3000                      /* score of a part seen (+ how much), a curl, a kick (- its length) */
#define ESC_CURL 2000
#define ESC_KICK 1500
#define ESC_OFFS 13                        /* aims across the ball: -0.9 .. 0.9 of touching it */
#define ESC_CURLS 4                        /* two sides, two strengths */
#define ESC_CURL_AIMS 15
#define ESC_STEPS (1 + ESC_CURLS * 3 + 4 * 3)   /* a ball's steps: seen, curls (in thirds), 4 cushions x 3 parts of the ball */

static void esc_add(cpu_t *c, const cpu_esc_t *e)
{
    /* the second is there for when the first won't work, so it has to be a different sort of shot or ball */
    if (e->score > c->esc[0].score) {
        const cpu_esc_t was = c->esc[0];
        c->esc[0] = *e;
        if (was.score && (was.id != e->id || was.kick != e->kick || was.elev != e->elev || was.wall != e->wall)) c->esc[1] = was;
    } else if (e->score > c->esc[1].score && (c->esc[0].id != e->id || c->esc[0].kick != e->kick || c->esc[0].elev != e->elev || c->esc[0].wall != e->wall)) c->esc[1] = *e;
}

/* the aims across the ball whose way is clear: take the middle of the widest gap */
static void esc_seen(cpu_t *c, const table_t *t, int id)
{
    const ball_t *cue = &t->balls[BALL_CUE], *o = &t->balls[id];
    const fx dx = o->x - cue->x, dy = o->y - cue->y, d = fx_len(dx, dy), rr = BALL_R + CUE_R;
    if (d <= rr) return;
    const fx ux = fx_div(dx, d), uy = fx_div(dy, d);
    int run = 0, best = 0, at = 0;
    for (int k = 0; k < ESC_OFFS; k++) {
        const fx f = (k - ESC_OFFS / 2) * FX_FROM_FLOAT(0.15), off = fx_mul(f, rr);
        const fx back = fx_mul(rr, fx_isqrt32((uint32_t)(FX_ONE - fx_mul(f, f))) << 8);
        const fx ax = dx - fx_mul(uy, off), ay = dy + fx_mul(ux, off), l = fx_len(ax, ay);
        const fx k1 = fx_div(l - back, l);
        segq_t s; seg_set(&s, Q(cue->x), Q(cue->y), Q(cue->x + fx_mul(ax, k1)), Q(cue->y + fx_mul(ay, k1)));
        if (path_blocked(t, &s, id, Q(rr) + 4)) run = 0;
        else if (++run > best) { best = run; at = 2 * k - run + 1; }        /* twice the middle */
    }
    if (!best) return;
    const fx off = fx_mul((at - (ESC_OFFS - 1)) * FX_FROM_FLOAT(0.075), rr);
    cpu_esc_t e = { dx - fx_mul(uy, off), dy + fx_mul(ux, off), 0, 0, ESC_SEEN + best * 60 - (int)(d >> 17), (int8_t)id, -1, 0, false };
    int n = 3 + (int)(d >> 16) / 110;
    const int thin = at - (ESC_OFFS - 1);
    if (thin > 6 || thin < -6) n++;                       /* a thin touch: enough pace for something to reach a cushion */
    e.power = (fx)(n > 6 ? 6 : n) * 8192;
    esc_add(c, &e);
}

/* round the ball in the way: swing the aim off to one side with the side that brings it back */
static fx esc_a; static int esc_run, esc_best;
static void esc_curl(cpu_t *c, const table_t *t, int id, int how, int part)
{
    const ball_t *cue = &t->balls[BALL_CUE], *o = &t->balls[id];
    const int dir = (how & 1) ? 1 : -1;
    cpu_plan_t *p = &c->pl;
    p->id = (int8_t)id; p->elev = 4; p->all_balls = true;
    p->ux = o->x - cue->x; p->uy = o->y - cue->y;
    p->want_x = o->x + p->ux; p->want_y = o->y + p->uy;
    p->power = (how & 2) ? FX_FROM_FLOAT(0.34) : CURL_POWER; p->top = SPIN_ROLL_TOP; p->side = dir > 0 ? -CURL_SIDE : CURL_SIDE;
    if (!part) { esc_run = esc_best = 0; esc_a = 0; }
    for (int k = part * (ESC_CURL_AIMS / 3); k < (part + 1) * (ESC_CURL_AIMS / 3); k++) {
        fx e; const fx a = (fx)dir * FX_FROM_FLOAT(0.025) * (k + 1);
        if (curl_read(c, t, a, &e) != id) { esc_run = 0; continue; }
        if (++esc_run > esc_best) { esc_best = esc_run; esc_a = a - (fx)dir * FX_FROM_FLOAT(0.0125) * (esc_run - 1); }
    }
    if (part < 2 || !esc_best) return;
    cpu_esc_t e = { p->ux, p->uy, p->power, p->side, ESC_CURL + esc_best * 50, (int8_t)id, -1, 4, false };
    turn_dir(&e.dx, &e.dy, esc_a);
    esc_add(c, &e);
}

/* one cushion, read the same way as a bank, with the cue ball running: at the middle of the ball or either side of it */
static void esc_kick(cpu_t *c, const table_t *t, int id, int k, int part)
{
    const ball_t *cue = &t->balls[BALL_CUE], *o = &t->balls[id];
    const fx span = k == 0 ? cue->x + o->x : k == 1 ? 2 * TABLE_W - cue->x - o->x : k == 2 ? cue->y + o->y : 2 * TABLE_H - cue->y - o->y;
    const int len = (int)(fx_len(span, k < 2 ? o->y - cue->y : o->x - cue->x) >> 16);
    const int n = 4 + len / 130;
    const fx p = (fx)(n > 6 ? 6 : n) * 8192, v = fx_mul(MAX_SHOT_SPEED, p), gap = BALL_R + CUE_R;
    const fx slip = part == 0 ? 0 : part == 1 ? gap / 2 : -gap / 2;
    const fx tx = o->x + (k < 2 ? 0 : slip), ty = o->y + (k < 2 ? slip : 0);
    cpu_esc_t e = { 0, 0, p, 0, ESC_KICK - len - (part ? 150 : 0), (int8_t)id, (int8_t)k, 0, true };
    if (e.score <= c->esc[1].score) return;
    cush_t q;
    if (!cushion_aim(cue->x, cue->y, v, v, CUE_R, k, tx, ty, &e.dx, &e.dy, &q)) return;
    if (k < 2 ? (q.by < CORNER_NOSE + CUE_R || q.by > TABLE_H - CORNER_NOSE - CUE_R)
              : (q.bx < CORNER_NOSE + CUE_R || q.bx > TABLE_W - CORNER_NOSE - CUE_R || fx_abs(q.bx - TABLE_W / 2) < POCKET_MOUTH / 2 + CUE_R)) return;
    if (leg_blocked(t, cue->x, cue->y, q.bx, q.by, -1, gap)) return;
    if (leg_blocked(t, q.bx, q.by, tx - fx_mul(q.ex, gap), ty - fx_mul(q.ey, gap), id, gap)) return;
    esc_add(c, &e);
}

static bool esc_step(cpu_t *c, const table_t *t)       /* true: it has looked everywhere it needs to */
{
    /* the parts seen of every ball first; the curls and cushions only if there are none */
    if (c->scan < c->n_targets) { esc_seen(c, t, c->targets[c->scan++]); return false; }
    if (c->esc[0].score >= ESC_SEEN && c->esc[1].score) return true;
    const int s = c->scan - c->n_targets, per = ESC_STEPS - 1;
    if (s >= c->n_targets * per || (s % per == 0 && s && c->esc[1].score)) return true;    /* two ways will do */
    const int id = c->targets[s / per], k = s % per;
    c->scan++;
    if (k < ESC_CURLS * 3) esc_curl(c, t, id, k / 3, k % 3);
    else esc_kick(c, t, id, (k - ESC_CURLS * 3) / 3, (k - ESC_CURLS * 3) % 3);
    return false;
}

/* aim n of 288 (1.25 degrees apart), turned from the game's own 256-step directions */
static void aim_of(int n, fx *dx, fx *dy)
{
    const int k = n * 8;                                   /* in 1/2304ths of a turn: 9 to a 256th */
    aim_dir((uint8_t)(k / 9), dx, dy);
    turn_dir(dx, dy, (fx)(k % 9) * FX_FROM_FLOAT(0.0027271));   /* 2 pi / 2304 */
}
/* the last resort: where does a ball struck this way end up, off up to three cushions? The first ball it meets, -1 none */
#define TRACE_AIMS 144                     /* 2.5 degrees apart */
static int first_on_leg(const table_t *t, fx x0, fx y0, fx x1, fx y1)
{
    segq_t s; seg_set(&s, Q(x0), Q(y0), Q(x1), Q(y1));
    int hit = -1, near = 0x7FFFFFFF;
    for (int i = 1; i < NUM_BALLS; i++) {
        const ball_t *b = &t->balls[i];
        if (b->state != BALL_ON_TABLE || !seg_hits(&s, Q(b->x), Q(b->y), Q(CUE_R + BALL_R))) continue;
        const int al = (Q(b->x) - s.ax) * (s.bx - s.ax) + (Q(b->y) - s.ay) * (s.by - s.ay);
        if (al < near) { near = al; hit = i; }
    }
    return hit;
}
static int esc_trace(const table_t *t, int aim, fx power)
{
    run_t b; b.x = t->balls[BALL_CUE].x; b.y = t->balls[BALL_CUE].y;
    fx dx = FX_ONE, dy = 0;
    aim_of(aim, &dx, &dy);
    b.vx = b.rx = fx_mul(fx_mul(dx, power), MAX_SHOT_SPEED); b.vy = b.ry = fx_mul(fx_mul(dy, power), MAX_SHOT_SPEED);
    for (int leg = 0; leg < 4; leg++) {
        const run_t from = b;
        const fx sx = b.vx - b.rx, sy = b.vy - b.ry, S = fx_len(sx, sy);
        const int w = run_leg(&b, CUE_R);
        fx x0 = from.x, y0 = from.y;
        if (S > FX_ONE / 32) {                             /* the bend after a cushion, in chords */
            const fx sxu = fx_div(sx, S), syu = fx_div(sy, S), T = fx_div(S, SLIDE_DECEL * 7 / 2);
            for (int i = 1; i <= BEND_CHORDS; i++) {
                fx x1, y1; slide_at(&from, sxu, syu, i * (T >> BEND_SHIFT), &x1, &y1);
                if (x1 < CUE_R || x1 > TABLE_W - CUE_R || y1 < CUE_R || y1 > TABLE_H - CUE_R) break;
                const int h = first_on_leg(t, x0, y0, x1, y1);
                if (h > 0) return h;
                x0 = x1; y0 = y1;
            }
        }
        const int h = first_on_leg(t, x0, y0, b.x, b.y);
        if (h > 0 || w < 0) return h;
        for (int p = 0; p < CPU_POCKETS; p++) {            /* a cushion that isn't there: a pocket */
            fx px, py; pocket_point(p, &px, &py);
            if (fx_abs(px - b.x) < POCKET_MOUTH * 3 / 4 && fx_abs(py - b.y) < POCKET_MOUTH * 3 / 4) return -1;
        }
    }
    return -1;
}
/* two aims a step, all the way round; the middle of the widest run of aims that reach a ball it may hit */
static bool trace_step(cpu_t *c, const table_t *t)
{
    static int run, best, at;
    static const fx power = FX_FROM_FLOAT(0.55);
    if (c->scan == 0) { run = best = 0; at = -1; }
    for (int n = 0; n < 2; n++) {
        if (c->scan >= TRACE_AIMS + 8) {
            if (!best) return true;
            cpu_esc_t e = { 0, 0, power, 0, 1, 0, -1, 0, false };
            aim_of(at, &e.dx, &e.dy);                          /* `at` counts half steps */
            e.id = (int8_t)c->esc_id;
            c->esc[0] = e;
            return true;
        }
        const int h = esc_trace(t, (c->scan % TRACE_AIMS) * 2, power);
        bool ok = false;
        for (int i = 0; h > 0 && i < c->n_targets; i++) ok = ok || c->targets[i] == h;
        if (!ok) run = 0;
        else if (++run > best) { best = run; at = (2 * c->scan - run + 1) % (TRACE_AIMS * 2); c->esc_id = (int8_t)h; }
        c->scan++;
    }
    return false;
}

static void esc_take(cpu_t *c, int i)                  /* one of them becomes the safety */
{
    const cpu_esc_t *e = &c->esc[i];
    c->fb.dx = e->dx; c->fb.dy = e->dy; c->fb.power = e->power; c->fb.side = e->side; c->fb.top = SPIN_ROLL_TOP;
    c->fb.elev = e->elev; c->fb_id = e->id; c->wall = e->wall; c->kick = e->kick; c->have_fb = true;
}

/* PRO: the shots besides the straightforward pots, a few looks a step; true when it has been round them all */
#define LOOK_WORK 10
#ifndef LOOK_MOST
#define LOOK_MOST 40
#endif
/* PRO: the shots besides the straightforward pots, one ball a step; true when it has been round them all */
static bool find_alternatives(cpu_t *c, const table_t *t)
{
    const ball_t *cue = &t->balls[BALL_CUE];
    for (int work = 0; c->scan < c->n_targets * CPU_POCKETS * 5; ) {      /* ball by pocket by cushion (and the curl) */
        const int id = c->targets[c->scan / (CPU_POCKETS * 5)], p = c->scan / 5 % CPU_POCKETS, k = (int)(c->scan % 5) - 1;
        if (c->looked >= LOOK_MOST) { c->scan = 0xFFFF; break; }       /* long enough: the others want their turn */
        if (work >= LOOK_WORK) return false;
        c->scan++; work++;
        if (k < 0) {
            /* curl: a pot whose only problem is a ball in the cue ball's way */
            pot_geom_t g; bool blocked = false;
            int sc = pot_geom2(t, id, p, c->pocket_mask, c->avoid_mask, &g, &blocked);
            const int cc = sc != POT_NONE && blocked ? pot_chance(&g, p) * CURL_PC / 100 : 0;
            if (cc > c->curl_chance && g.cosv > FX_FROM_FLOAT(0.6)) {
                /* which side of the line is the ball in the way? curl round it: aim the other way, side towards it */
                int side_sum = 0;
                for (int b = 1; b < NUM_BALLS; b++) {
                    const ball_t *q = &t->balls[b];
                    if (b == id || q->state != BALL_ON_TABLE) continue;
                    segq_t s; seg_set(&s, Q(cue->x), Q(cue->y), Q(cue->x + g.vx), Q(cue->y + g.vy));
                    if (!seg_hits(&s, Q(q->x), Q(q->y), Q(CUE_R + BALL_R) + 12)) continue;
                    fx cr = fx_mul(g.vx, q->y - cue->y) - fx_mul(g.vy, q->x - cue->x);   /* < 0: left of the line */
                    side_sum += cr < 0 ? -1 : 1;
                }
                c->curl_chance = (uint8_t)cc; c->have_curl = true; c->curl_pocket = (int8_t)p;
                c->curl_dir = (int8_t)(side_sum < 0 ? 1 : -1);          /* blocker left: aim right, curl left */
                cpu_plan_t *pl = &c->curl;
                pl->id = (int8_t)id; pl->elev = 4; pl->all_balls = true;
                pl->ux = g.vx; pl->uy = g.vy; pl->want_x = g.px; pl->want_y = g.py;
                pl->power = CURL_POWER; pl->top = SPIN_ROLL_TOP;
                pl->side = side_sum < 0 ? -CURL_SIDE : CURL_SIDE;
            }
        } else {                                       /* banks: keep the best CPU_BANKS, best first */
            cpu_plan_t pl;
            const int bc = bank_geom(c, t, id, p, k, &pl);
            if (bc < 0) continue;                      /* not on at a glance */
            work += LOOK_WORK / 2; c->looked++;                     /* that one took some working out */
            if (!bc) continue;
            int at = c->n_bank;
            if (at == CPU_BANKS) { if (bc <= c->bank_chance[--at]) continue; } else c->n_bank++;
            while (at > 0 && c->bank_chance[at - 1] < bc) {
                c->bank[at] = c->bank[at - 1]; c->bank_chance[at] = c->bank_chance[at - 1];
                c->bank_pocket[at] = c->bank_pocket[at - 1]; c->bank_wall[at] = c->bank_wall[at - 1]; at--;
            }
            c->bank[at] = pl; c->bank_chance[at] = (uint8_t)bc; c->bank_pocket[at] = (int8_t)p; c->bank_wall[at] = (int8_t)k;
        }
    }
    /* push-out: roll the cue ball to a spot about 45 px from the first legal ball, on a line that leaves a
       middling cut on it (about 40 degrees) - a shot the other player may not want to take on */
    if (c->push_ok && c->n_targets > 0) {
        const ball_t *o = &t->balls[c->targets[0]];
        for (int p = 0; p < CPU_POCKETS && !c->have_push; p++) {
            if (!(c->pocket_mask & (1u << p))) continue;
            fx px, py; pocket_point(p, &px, &py);
            fx dx = o->x - px, dy = o->y - py, l = fx_len(dx, dy);
            if (l == 0) continue;
            for (int sgn = -1; sgn <= 1 && !c->have_push; sgn += 2) {
                fx ux = fx_div(dx, l), uy = fx_div(dy, l);
                turn_dir(&ux, &uy, (fx)sgn * FX_FROM_FLOAT(0.7));      /* about 40 degrees off the pot line */
                fx sx = o->x + fx_mul(ux, FX_FROM_INT(45)), sy = o->y + fx_mul(uy, FX_FROM_INT(45));
                if (!table_cushion_clear(sx, sy, CUE_R + FX_FROM_INT(4))) continue;
                segq_t s; seg_set(&s, Q(cue->x), Q(cue->y), Q(sx), Q(sy));
                if (path_blocked(t, &s, -1, Q(CUE_R + BALL_R) + 12)) continue;
                fx d = fx_len(sx - cue->x, sy - cue->y);
                if (d < FX_FROM_INT(10)) continue;
                /* rolling distance goes as power squared: about 18160 px at full power (measured) */
                fx pw = fx_isqrt32((uint32_t)fx_div(d, FX_FROM_INT(18160))) << 8;
                if (pw < FX_ONE / 64) pw = FX_ONE / 64;
                cpu_plan_t *pl = &c->push_plan;
                pl->id = -1; pl->elev = 0; pl->all_balls = true;
                pl->ux = sx - cue->x; pl->uy = sy - cue->y; pl->power = pw; pl->side = 0; pl->top = SPIN_ROLL_TOP;
                pl->want_x = sx; pl->want_y = sy;
                c->have_push = true;
            }
        }
    }
    return true;
}

bool cpu_worth_playing(const table_t *t, uint16_t legal, uint8_t pockets, uint16_t avoid)
{
    for (int id = 1; id < NUM_BALLS; id++) {
        if (!(legal & (1u << id))) continue;
        for (int p = 0; p < CPU_POCKETS; p++) {
            pot_geom_t g;
            if (pot_geom(t, id, p, pockets, avoid, &g) != POT_NONE && g.cosv > FX_FROM_FLOAT(0.7) && g.total_px < 200) return true;
        }
    }
    return false;
}

/* -- the stages -- */
enum { ST_START, ST_TEST, ST_DONE, ST_LOOK, ST_READ, ST_CHOOSE, ST_KICK, ST_SAFETY, ST_TRACE };
static const fx pos_top[3] = { SPIN_ROLL_TOP, 0, -FX_FROM_FLOAT(0.45) };   /* follow, stun, screw */
#ifndef SPIN_COST
#define SPIN_COST 1                            /* stun and screw are a little harder to pot with (percent) */
#endif

static void plan_from_pot(cpu_t *c, fx top)
{
    cpu_plan_t *p = &c->pl;
    p->id = c->pot_id; p->ux = c->pot_ux; p->uy = c->pot_uy;
    p->want_x = c->want_x; p->want_y = c->want_y;
    p->power = c->pot.power; p->side = 0; p->top = top; p->elev = 0; p->all_balls = false;
    if (c->pro && top < 0 && p->power < FX_FROM_FLOAT(0.5)) p->power += FX_ONE / 8;   /* screw needs pace */
}

static void take_plan(cpu_t *c, fx ang)        /* the plan becomes the shot (before the aiming error) */
{
    c->pot.dx = c->pl.ux; c->pot.dy = c->pl.uy;
    turn_dir(&c->pot.dx, &c->pot.dy, ang);
    c->pot.power = c->pl.power; c->pot.side = c->pl.side; c->pot.top = c->pl.top;
    c->pot.elev = c->pl.elev; c->pot.push = false;
}

/* the plan's geometry: cut and distance to contact, for the learned bias and the turn gain */
static void plan_geom(const cpu_t *c, const table_t *t, fx *cosv, fx *d)
{
    const ball_t *cue = &t->balls[BALL_CUE], *o = &t->balls[c->pl.id];
    fx gx = cue->x + c->pl.ux, gy = cue->y + c->pl.uy;
    fx ul = fx_len(c->pl.ux, c->pl.uy), wl = fx_len(c->pl.want_x - o->x, c->pl.want_y - o->y);
    *d = ul;
    /* which way the ball is cut: the pocket line to the left (-1) or right (+1) of the cue's line */
    ((cpu_t *)c)->cut_sign = (int8_t)((fx_mul(c->pl.ux, c->pl.want_y - o->y) - fx_mul(c->pl.uy, c->pl.want_x - o->x)) >= 0 ? 1 : -1);
    *cosv = (ul && wl) ? fx_mul(fx_div(c->pl.ux, ul), fx_div(c->pl.want_x - o->x, wl)) + fx_mul(fx_div(c->pl.uy, ul), fx_div(c->pl.want_y - o->y, wl)) : FX_ONE;
    (void)gx; (void)gy;
}

/* -- PRO choosing: every shot is worth its chance of going in, times half for the pot and half for the chance of
 *    the next one from where the cue ball will be. One reading a step: 4 pots x 3 spins x 2 strengths. -- */
#ifndef GOOD_POT
#define GOOD_POT 4400
#endif
#define READS (3 * 2)
static int worth(int chance, int leave) { return chance * (100 + leave) / 2; }     /* 0..10000 */

static fx cand_power(const cpu_cand_t *k, fx top, int extra)
{
    fx p = pick_power(k->g.total_px) + (fx)extra * 8192;
    if (top < 0 && p < FX_FROM_FLOAT(0.5)) p += FX_ONE / 8;
    return p;
}

static void take_cand(cpu_t *c, const table_t *t, const cpu_cand_t *k, fx top, fx power)
{
    (void)t;
    c->have_pot = true; c->pot_id = k->id; c->pot_pocket = k->pocket;
    c->pot_ux = k->g.vx; c->pot_uy = k->g.vy; c->want_x = k->g.px; c->want_y = k->g.py;
    c->pot.power = power; c->pot.top = top;
}

/* read the table: false until every candidate has been looked at */
static bool read_step(cpu_t *c, const table_t *t)
{
    if (c->scan >= c->n_cand * READS) return true;
    const cpu_cand_t *k = &c->cand[c->scan / READS];
    const int i = c->scan % READS;
    c->scan++;
    const fx top = pos_top[i % 3], power = cand_power(k, top, i / 3);
    if (worth(k->chance, 100) <= c->best_val) { return false; }        /* can't beat what it has */
    const int leave = read_position(c, t, k, top, power);
    if (leave == READ_SCRATCH) return false;
    const int ch = k->chance - (top == SPIN_ROLL_TOP ? 0 : SPIN_COST) - (i / 3) * 2;
    const int v = worth(ch < 0 ? 0 : ch, leave);
    if (v > c->best_val) { c->best_val = v; c->best_cand = (int8_t)(k - c->cand); c->best_top = top; c->best_power = power; c->best_chance = k->chance; }
    return false;
}

static bool final_step(cpu_t *c, const table_t *t)
{
    switch (c->ps) {
    case ST_START: {
        if (c->is_break) { c->ps = ST_DONE; return true; }
        c->test_kind = TR_CONTACT;
        if (c->pro) { c->scan = 0; c->ps = ST_READ; return false; }
        if (!c->have_pot) { c->ps = ST_DONE; return true; }      /* a safety: played as it is */
        plan_from_pot(c, c->pot.top);
        c->kind = K_POT;
    first_aim: {
        fx cosv, d; plan_geom(c, t, &cosv, &d);
        c->slot = learn_slot(cosv, c->pl.power, c->pl.top);
        c->gain = turn_gain(d, cosv);
        c->a0 = -cue_turn(learned_bias(c, c->slot), c->gain);   /* what it has learned about such shots */
        }
    test:
        trial_start(c, t, c->a0, c->test_kind);
        c->ps = ST_TEST;
        return false; }

    case ST_LOOK:                                      /* PRO: curls, banks, a push-out */
        if (find_alternatives(c, t)) c->ps = ST_CHOOSE;
        return false;

    case ST_READ:                                      /* PRO: position */
        if (read_step(c, t)) {                         /* with a pot this good on there is no call for anything clever */
            c->scan = 0; c->ps = c->best_val >= GOOD_POT && !c->push_ok ? ST_CHOOSE : ST_LOOK;
        }
        return false;

    case ST_CHOOSE: {
        c->test_kind = TR_REST;
        if (c->best_cand < 0 && c->n_cand) {           /* every way of playing them scratches: the best pot, stunned */
            c->best_cand = 0; c->best_top = 0; c->best_power = cand_power(&c->cand[0], 0, 0);
            c->best_chance = c->cand[0].chance; c->best_val = worth(c->best_chance, 0) / 2;
        }
        /* a curl or a bank instead, when it is the better shot (its leave is anyone's guess: call it 40) */
        const int cv = c->have_curl ? worth(c->curl_chance, 40) : -1, bv = c->n_bank ? worth(c->bank_chance[0], 40) : -1;
        if (cv > c->best_val && cv >= bv && c->curl_chance >= SAFE_BELOW) {
            fx a; c->pl = c->curl;
            if (curl_aim(c, t, &a)) { c->a0 = a; c->kind = K_CURL; goto test; }
            c->have_curl = false; return false;        /* there is no way round after all: look at the rest again */
        }
        if (bv > c->best_val && c->bank_chance[0] >= SAFE_BELOW) {
            c->pl = c->bank[0]; c->kind = K_BANK; c->wall = c->bank_wall[0];
            pocket_point(c->bank_pocket[0], &c->aim_x, &c->aim_y);
            goto first_aim;
        }
        if (c->push_ok && c->have_push && (c->best_cand < 0 || c->best_chance < 45)) {   /* a push-out: no test needed, it hits nothing on purpose */
            c->fb.dx = c->push_plan.ux; c->fb.dy = c->push_plan.uy; c->fb.power = c->push_plan.power;
            c->fb.side = 0; c->fb.top = SPIN_ROLL_TOP; c->fb.elev = 0; c->fb.push = true; c->have_fb = true;
            c->ps = ST_DONE; return true;
        }
        if (c->best_cand >= 0 && (c->best_chance >= SAFE_BELOW || !c->have_fb)) {
            take_cand(c, t, &c->cand[c->best_cand], c->best_top, c->best_power);
            plan_from_pot(c, c->best_top); c->pl.power = c->best_power;
            c->kind = K_POT;
            goto first_aim;
        }
        if (!c->have_fb) { c->ps = ST_DONE; return true; }
        c->esc[0].score = c->esc[1].score = 0; c->kick = false;
        c->scan = 0; c->ps = c->fb_score <= -1000 ? ST_KICK : ST_SAFETY;      /* every ball is hidden: look for a way in off a cushion */
        return false; }

    case ST_KICK:
        if (esc_step(c, t)) { c->scan = 0; c->ps = c->esc[0].score ? ST_SAFETY : ST_TRACE; if (c->esc[0].score) esc_take(c, 0); }
        return false;

    case ST_TRACE:                                     /* nothing simple reaches one: all the way round the table */
        if (trace_step(c, t)) {
            if (c->esc[0].score) esc_take(c, 0);
            if (c->tested) { jitter_dir(c, &c->fb.dx, &c->fb.dy); c->ps = ST_DONE; return true; }
            c->ps = ST_SAFETY;
        }
        return false;

    case ST_SAFETY: {
        c->test_kind = TR_REST;
                                                       /* the safety is tested too: a safety must hit its ball and reach a cushion */
        c->have_pot = false;
        c->kind = c->kick ? K_KICK : K_SAFE; c->test_kind = TR_REST; c->a0 = 0;
        c->pl.id = c->fb_id; c->pl.elev = c->fb.elev; c->pl.all_balls = true;
        c->pl.ux = c->fb.dx; c->pl.uy = c->fb.dy; c->pl.power = c->fb.power; c->pl.side = c->fb.side; c->pl.top = c->fb.top;
        c->aim_x = c->pl.want_x = t->balls[c->fb_id].x; c->aim_y = c->pl.want_y = t->balls[c->fb_id].y;
        goto test; }

    case ST_TEST: {
        if (!trial_run(c)) return false;
        fx a = c->a0;
        if (c->kind == K_KICK || c->kind == K_SAFE) {
            if (c->kind == K_KICK && c->tr_hit != c->pl.id && c->near2 != 0x7FFFFFFF) {
                fx dx = c->pl.ux, dy = c->pl.uy;
                const fx v = fx_mul(MAX_SHOT_SPEED, c->pl.power);
                turn_dir(&dx, &dy, cushion_turn(c, t, BALL_CUE, c->pl.ux, c->pl.uy, v, v, CUE_R, c->aim_x, c->aim_y));
                c->fb.dx = dx; c->fb.dy = dy;
            }
            if (c->tr_hit > 0 && c->tr_hit != c->pl.id && c->fb_score <= -1000) {      /* the wrong ball: the other way, then */
                if (!c->esc[1].score) { c->esc[0].score = 0; c->tested = true; c->scan = 0; c->ps = ST_TRACE; return false; }
                esc_take(c, 1); jitter_dir(c, &c->fb.dx, &c->fb.dy); c->ps = ST_DONE; return true;
            }
            if (c->tr_hit == c->pl.id && !c->fb.elev && !c->sim.ev.potted_count && !c->sim.ev.cushion_after_contact_mask && c->fb.power < FX_FROM_FLOAT(0.7))
                c->fb.power += FX_ONE / 4;             /* nothing reached a cushion: firmer */
            if (c->kind == K_KICK) jitter_dir(c, &c->fb.dx, &c->fb.dy);
            c->ps = ST_DONE; return true;
        }
        if (c->tr_hit == c->pl.id && c->pl.id > 0) {
            if (c->kind == K_CURL) {                   /* the guide's curve and the real one: turn by the slope seen there */
                fx e2, s0 = FX_FROM_FLOAT(0.004);
                if (curl_read(c, t, c->a0 + s0, &e2) == c->pl.id) {
                    fx e1; if (curl_read(c, t, c->a0, &e1) == c->pl.id && e2 != e1) a = c->a0 - fx_mul(c->tr_err, fx_div(s0, e2 - e1));
                }
            } else if (c->kind == K_BANK) {            /* turn it by how far it passed from the pocket off the cushion */
                const bool in = c->sim.balls[c->pl.id].state != BALL_ON_TABLE;
                learn_from(c, c->slot, c->tr_err + fx_mul(c->gain, c->a0));
                if (!in && c->near2 != 0x7FFFFFFF) {
                    const ball_t *o = &t->balls[c->pl.id];
                    fx ux = (c->pl.want_x - o->x) / 100, uy = (c->pl.want_y - o->y) / 100, cosv, d, v, r;
                    plan_geom(c, t, &cosv, &d); at_contact(d, c->pl.power, c->pl.top, &v, &r);
                    turn_dir(&ux, &uy, c->tr_err);
                    a = c->a0 + cue_turn(cushion_turn(c, t, c->pl.id, ux, uy, fx_mul(fx_mul(v, cosv), FX_FROM_FLOAT(0.98)), 0, BALL_R, c->aim_x, c->aim_y), c->gain);
                } else if (!in) a = c->a0 - cue_turn(c->tr_err, c->gain);
            } else {
                learn_from(c, c->slot, c->tr_err + fx_mul(c->gain, c->a0));   /* the bias it would have had unturned */
                a = c->a0 - cue_turn(c->tr_err, c->gain);
            }
        }
        if (c->pro && c->kind == K_POT && c->tr_hit > 0 && c->tr_hit != c->pl.id) {
            /* the test met another ball first: that pot isn't on after all. The next best that goes another way */
            for (int k = 0; k < c->n_cand; k++) {
                const cpu_cand_t *q = &c->cand[k];
                if (q->id == c->pl.id || q->chance < SAFE_BELOW) continue;
                take_cand(c, t, q, 0, cand_power(q, 0, 0));
                plan_from_pot(c, 0); c->pl.power = c->pot.power;
                fx cosv, d; plan_geom(c, t, &cosv, &d);
                a = -cue_turn(learned_bias(c, learn_slot(cosv, c->pl.power, c->pl.top)), turn_gain(d, cosv));
                break;
            }
        }
        if (c->pro && c->kind == K_POT && c->tr_hit == c->pl.id && c->sim.balls[BALL_CUE].state != BALL_ON_TABLE) {
            /* the test scratched: the next best leave's spin for the real shot, aimed as corrected */
            int best = -100; fx bt = c->pl.top;
            for (int k = 0; k < 3; k++) if (pos_top[k] != c->pl.top) { const int s = read_position(c, t, &c->cand[c->best_cand], pos_top[k], c->pl.power); if (s > best) { best = s; bt = pos_top[k]; } }
            c->pl.top = bt;
        }
        if (((c->kind == K_BANK || c->kind == K_CURL) && c->tr_hit != c->pl.id) ||
            (c->kind == K_BANK && c->sim.balls[c->pl.id].state == BALL_ON_TABLE && c->near2 > FX_FROM_INT(60))) {   /* (or it met another ball on the way) */
            /* it didn't even reach the ball: the best plain pot, from what it knows of such shots, or the safety */
            if (c->best_cand >= 0 && c->best_chance >= SAFE_BELOW) {
                take_cand(c, t, &c->cand[c->best_cand], c->best_top, c->best_power);
                plan_from_pot(c, c->best_top); c->pl.power = c->best_power; c->kind = K_POT;
                fx cosv, d; plan_geom(c, t, &cosv, &d);
                take_plan(c, -cue_turn(learned_bias(c, learn_slot(cosv, c->pl.power, c->pl.top)), turn_gain(d, cosv)));
                jitter_dir(c, &c->pot.dx, &c->pot.dy);
            }
            c->ps = ST_DONE; return true;
        }
        take_plan(c, a);
        if (c->kind != K_POT) { c->have_pot = true; c->pot_id = c->pl.id; c->pot_pocket = c->kind == K_CURL ? c->curl_pocket : c->bank_pocket[0]; }
        jitter_dir(c, &c->pot.dx, &c->pot.dy);
        c->ps = ST_DONE;
        return true; }
    default:
        return true;
    }
}

bool cpu_think(cpu_t *c, const match_t *m, const table_t *t)
{
    (void)m;
    if (c->done) return final_step(c, t);
    if (c->step < c->n_targets * CPU_POCKETS) {
        think_pot(c, t, c->targets[c->step / CPU_POCKETS], c->step % CPU_POCKETS);
    } else {
        think_safe(c, t, c->targets[c->step - c->n_targets * CPU_POCKETS]);
    }
    if (++c->step >= c->steps_total) c->done = true;
    return c->done && final_step(c, t);
}

void cpu_get_shot(const cpu_t *c, cpu_shot_t *out)
{
    if (c->have_pot)     *out = c->pot;
    else if (c->have_fb) *out = c->fb;
    else {                                   /* nothing legal to aim at: a gentle shot down the table */
        out->dx = FX_ONE; out->dy = 0; out->power = (fx)2 * 8192; out->side = 0; out->top = SPIN_ROLL_TOP;
        out->elev = 0; out->push = false;
    }
}

/* Ball in hand anywhere: for each legal ball and allowed pocket, put the cue ball on the pot line a
 * short way behind the ghost ball (a straight-in shot) and keep the shortest clear one. */
bool cpu_place_free(const table_t *t, uint16_t legal, uint8_t pockets, fx *x, fx *y)
{
    int best = 0x7fffffff;
    bool found = false;
    for (int id = 1; id < NUM_BALLS; id++) {
        if (!(legal & (1u << id)) || t->balls[id].state != BALL_ON_TABLE) continue;
        const ball_t *o = &t->balls[id];
        for (int p = 0; p < CPU_POCKETS; p++) {
            if (!(pockets & (1u << p))) continue;
            fx px, py;
            pocket_point(p, &px, &py);
            fx dx = px - o->x, dy = py - o->y, len = fx_len(dx, dy);
            if (len == 0) continue;
            int lpx = (int)(len >> 16);
            if (lpx >= best) continue;
            fx ux = fx_div(dx, len), uy = fx_div(dy, len);
            /* ghost ball, then back 26 px along the pot line turned 15 degrees (a slight cut, so the cue
             * ball does not follow the object ball in) */
            const fx gap = BALL_R + CUE_R, back = FX_FROM_INT(26);
            const fx cs = FX_FROM_FLOAT(0.9659), sn = FX_FROM_FLOAT(0.2588);
            fx rx = fx_mul(ux, cs) - fx_mul(uy, sn), ry = fx_mul(ux, sn) + fx_mul(uy, cs);
            fx gx = o->x - fx_mul(ux, gap), gy = o->y - fx_mul(uy, gap);
            fx cx = gx - fx_mul(rx, back), cy = gy - fx_mul(ry, back);
            if (!table_cushion_clear(cx, cy, CUE_R)) continue;
            bool clear = true;
            for (int i = 1; i < NUM_BALLS && clear; i++)
                if (t->balls[i].state == BALL_ON_TABLE && fx_len(t->balls[i].x - cx, t->balls[i].y - cy) < CUE_R + BALL_R + FX_ONE)
                    clear = false;
            if (!clear) continue;
            segq_t s;
            seg_set(&s, Q(cx), Q(cy), Q(gx), Q(gy));
            if (path_blocked(t, &s, id, Q(CUE_R + BALL_R) + 12)) continue;
            seg_set(&s, Q(o->x), Q(o->y), Q(px), Q(py));
            if (path_blocked(t, &s, id, Q(BALL_D) + 12)) continue;
            best = lpx; *x = cx; *y = cy; found = true;
        }
    }
    if (found) return true;
    /* no pot anywhere: at least a clear, straight line to a legal ball */
    for (int id = 1; id < NUM_BALLS; id++) {
        if (!(legal & (1u << id)) || t->balls[id].state != BALL_ON_TABLE) continue;
        const ball_t *o = &t->balls[id];
        for (int a = 0; a < 256; a += 16) {
            fx dx, dy;
            aim_dir((uint8_t)a, &dx, &dy);
            const fx back = BALL_R + CUE_R + FX_FROM_INT(24);
            fx cx = o->x + fx_mul(dx, back), cy = o->y + fx_mul(dy, back);
            if (!table_cushion_clear(cx, cy, CUE_R)) continue;
            bool clear = true;
            for (int i = 1; i < NUM_BALLS && clear; i++)
                if (t->balls[i].state == BALL_ON_TABLE && fx_len(t->balls[i].x - cx, t->balls[i].y - cy) < CUE_R + BALL_R + FX_ONE)
                    clear = false;
            if (!clear) continue;
            segq_t s;                                    /* up to the contact point, not the centre */
            const fx gap = BALL_R + CUE_R;
            seg_set(&s, Q(cx), Q(cy), Q(o->x + fx_mul(dx, gap)), Q(o->y + fx_mul(dy, gap)));
            if (path_blocked(t, &s, id, Q(CUE_R + BALL_R) + 12)) continue;
            *x = cx; *y = cy;
            return true;
        }
    }
    return false;
}
