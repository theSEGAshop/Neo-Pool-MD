#include "cpu.h"

/* Aiming error: the direction is nudged sideways by up to +-CPU_AIM_JITTER (about 0.6 degrees).
 * Raise it for a weaker opponent, lower it for a stronger one. */
#ifndef CPU_AIM_JITTER
#define CPU_AIM_JITTER FX_FROM_FLOAT(0.010)
#endif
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
    fx e = (fx)((int)(rnd(c) % 2001u) - 1000) * (CPU_AIM_JITTER / 1000);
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

void cpu_begin(cpu_t *c, const match_t *m, const table_t *t, uint32_t seed)
{
    c->n_targets = 0; c->step = 0; c->done = false;
    c->have_pot = c->have_fb = false;
    c->pot_score = c->fb_score = 0;
    c->rng = seed * 2654435761u + 12345u;

    const ball_t *cue = &t->balls[BALL_CUE];
    if (m->is_break) {                       /* the break: full power at the apex of the rack */
        fx dx = RACK_APEX_X - cue->x, dy = TABLE_H / 2 - cue->y;
        jitter_dir(c, &dx, &dy);
        c->pot.dx = dx; c->pot.dy = dy; c->pot.power = FX_ONE;
        c->pot.side = 0; c->pot.top = SPIN_ROLL_TOP;
        c->have_pot = true;
        c->steps_total = 0; c->done = true;
        return;
    }
    for (int id = 1; id < NUM_BALLS && c->n_targets < CPU_MAX_TARGETS; id++)
        if (rules_legal_target(m, t, id)) c->targets[c->n_targets++] = (uint8_t)id;
    c->steps_total = c->n_targets * (CPU_POCKETS + 1);   /* every ball/pocket pair, then a safety look at every ball */
    if (c->steps_total == 0) c->done = true;
}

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
    if (c->have_pot && score <= c->pot_score) return;

    c->have_pot = true; c->pot_score = score;
    c->pot.dx = vx; c->pot.dy = vy;
    jitter_dir(c, &c->pot.dx, &c->pot.dy);
    c->pot.power = pick_power(total_px);
    c->pot.side = 0; c->pot.top = SPIN_ROLL_TOP;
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
    if (path_blocked(t, &s, id, Q(CUE_R + BALL_R) + 12)) score -= 1000;   /* another ball would be hit first */
    if (c->have_fb && score <= c->fb_score) return;
    c->have_fb = true; c->fb_score = score;
    c->fb.dx = vx; c->fb.dy = vy;
    jitter_dir(c, &c->fb.dx, &c->fb.dy);
    c->fb.power = (fx)3 * 8192;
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
