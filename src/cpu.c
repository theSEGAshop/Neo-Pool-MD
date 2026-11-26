#include "cpu.h"
#include "aim.h"

/* Aiming error: the direction is nudged sideways by up to +-CPU_AIM_JITTER (about 0.6 degrees).
 * Raise it for a weaker opponent, lower it for a stronger one. */
#ifndef CPU_AIM_JITTER
#define CPU_AIM_JITTER FX_FROM_FLOAT(0.010)
#endif
static fx aim_jitter = CPU_AIM_JITTER;

void cpu_set_level(int level)
{
    aim_jitter = level <= 0 ? FX_FROM_FLOAT(0.032) : level == 1 ? CPU_AIM_JITTER : FX_FROM_FLOAT(0.003);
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
    fx e = (fx)((int)(rnd(c) % 2001u) - 1000) * (aim_jitter / 1000);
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
}

void cpu_enable_kicks(cpu_t *c) { c->kicks = true; }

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

static void think_pot(cpu_t *c, const table_t *t, int id, int pocket)
{
    const ball_t *cue = &t->balls[BALL_CUE], *o = &t->balls[id];
    fx px, py;
    if (!(c->pocket_mask & (1u << pocket)) || (c->avoid_mask & (1u << id))) return;
    pocket_point(pocket, &px, &py);

    fx dx = px - o->x, dy = py - o->y;
    fx len = fx_len(dx, dy);
    if (len == 0) return;
    fx ux = fx_div(dx, len), uy = fx_div(dy, len);

    /* ghost ball: one ball-plus-cue-ball spacing behind the object ball, on the pocket line */
    const fx gap = BALL_R + CUE_R;
    fx gx = o->x - fx_mul(ux, gap), gy = o->y - fx_mul(uy, gap);

    fx vx = gx - cue->x, vy = gy - cue->y;
    fx clen = fx_len(vx, vy);
    if (clen == 0) return;
    fx cosv = fx_div(fx_mul(vx, ux) + fx_mul(vy, uy), clen);     /* 1 = straight in, 0 = 90 degree cut */
    if (cosv < CPU_MIN_COS) return;
    if (!table_cushion_clear(gx, gy, CUE_R)) return;

    segq_t s;
    seg_set(&s, Q(cue->x), Q(cue->y), Q(gx), Q(gy));
    if (path_blocked(t, &s, id, Q(CUE_R + BALL_R) + 12)) return;        /* cue ball's way to the ghost ball */
    seg_set(&s, Q(o->x), Q(o->y), Q(px), Q(py));
    if (path_blocked(t, &s, id, Q(BALL_D) + 12)) return;                /* object ball's way to the pocket */

    int total_px = (int)((clen + len) >> 16);
    int score = (int)(cosv >> 7) - total_px / 2;                        /* straight and short is best */
    if (c->prefer_mask & (1u << id)) score += 400;
    if (c->have_pot && score <= c->pot_score) return;

    c->have_pot = true; c->pot_score = score; c->pot_id = (int8_t)id; c->pot_pocket = (int8_t)pocket;
    c->pot.dx = vx; c->pot.dy = vy;
    jitter_dir(c, &c->pot.dx, &c->pot.dy);
    c->pot.power = pick_power(total_px);
    c->pot.side = 0; c->pot.top = SPIN_ROLL_TOP;
    if (c->kicks && cosv > FX_FROM_FLOAT(0.94)) c->pot.top = -FX_FROM_FLOAT(0.1);   /* nearly straight: stun, don't follow in */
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
        if (c->kicks && try_kick(t, id, &kb, &kx, &ky)) {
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
}

bool cpu_think(cpu_t *c, const match_t *m, const table_t *t)
{
    (void)m;
    if (c->done) return true;
    if (c->step < c->n_targets * CPU_POCKETS) {
        think_pot(c, t, c->targets[c->step / CPU_POCKETS], c->step % CPU_POCKETS);
    } else {
        think_safe(c, t, c->targets[c->step - c->n_targets * CPU_POCKETS]);
    }
    if (++c->step >= c->steps_total) c->done = true;
    return c->done;
}

void cpu_get_shot(const cpu_t *c, cpu_shot_t *out)
{
    if (c->have_pot)     *out = c->pot;
    else if (c->have_fb) *out = c->fb;
    else {                                   /* nothing legal to aim at: a gentle shot down the table */
        out->dx = FX_ONE; out->dy = 0; out->power = (fx)2 * 8192; out->side = 0; out->top = SPIN_ROLL_TOP;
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
