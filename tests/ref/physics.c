#include "physics.h"
#include <string.h>

/* Cushion faces as axis-aligned segments from nose to nose. The gaps between them are the pocket
 * mouths. A ball touching the end of a segment is hitting a cushion nose (jaw). */
typedef struct { fx x0, y0, x1, y1; } seg_t;

#define SIDE_LO ((TABLE_W - POCKET_MOUTH) / 2)
#define SIDE_HI ((TABLE_W + POCKET_MOUTH) / 2)

static const seg_t cushions[6] = {
    { CORNER_NOSE, 0,        SIDE_LO,            0        },   /* top, left of the side pocket   */
    { SIDE_HI,     0,        TABLE_W-CORNER_NOSE, 0       },   /* top, right                     */
    { CORNER_NOSE, TABLE_H,  SIDE_LO,            TABLE_H  },   /* bottom, left                   */
    { SIDE_HI,     TABLE_H,  TABLE_W-CORNER_NOSE, TABLE_H },   /* bottom, right                  */
    { 0,        CORNER_NOSE, 0,       TABLE_H-CORNER_NOSE },   /* head (baulk) end               */
    { TABLE_W,  CORNER_NOSE, TABLE_W, TABLE_H-CORNER_NOSE },   /* foot end                       */
};

static void reset_events(table_t *t)
{
    memset(&t->ev, 0, sizeof t->ev);
    t->ev.first_contact = -1;
}

void table_clear(table_t *t)
{
    memset(t, 0, sizeof *t);
    for (int i = 0; i < NUM_BALLS; i++) t->balls[i].state = BALL_POTTED;
    reset_events(t);
}

void table_set_ball(table_t *t, int id, fx x, fx y)
{
    ball_t *b = &t->balls[id];
    b->x = x; b->y = y; b->vx = 0; b->vy = 0;
    b->rx = 0; b->ry = 0; b->sz = 0;
    b->state = BALL_ON_TABLE;
}

void table_place_cue(table_t *t, fx x, fx y) { table_set_ball(t, BALL_CUE, x, y); }

/* Rack layout, row by row from the apex. R = red, Y = yellow, K = black.
 * Black in the centre (on the black spot); one red and one yellow in the back corners.
 * The balls touch exactly: the rack uses the real ball diameter, no gaps. */
void table_rack(table_t *t)
{
    static const char pattern[15] = {
        'R',
        'Y','R',
        'Y','K','R',
        'R','Y','R','Y',
        'Y','R','Y','Y','R'
    };
    int idx = 0, next_red = BALL_FIRST_RED, next_yellow = BALL_FIRST_YELLOW;

    for (int row = 0; row < 5; row++) {
        for (int k = 0; k <= row; k++, idx++) {
            int id;
            switch (pattern[idx]) {
                case 'R': id = next_red++;    break;
                case 'Y': id = next_yellow++; break;
                default:  id = BALL_BLACK;    break;
            }
            fx x = RACK_APEX_X + (fx)row * RACK_ROW_DX;
            fx y = TABLE_H / 2 + (fx)(2 * k - row) * BALL_R;
            table_set_ball(t, id, x, y);
        }
    }
}

/* Spin arithmetic uses only fixed-point multiplies and the 32-bit-only fx_div: no runtime division
 * by non-powers of two (the 68000 build had trouble with 64-bit division). */
#define ONE_SEVENTH  ((fx)9362)     /* 65536 / 7   */
#define TWO_SEVENTHS ((fx)18725)    /* 65536 * 2/7 */
#define SLIDE_END    (SLIDE_DECEL / 2 * 7)   /* 3.5 x SLIDE_DECEL: slip this small is gone within a frame */


static inline fx times_2_5(fx a) { return 2 * a + a / 2; }

bool table_shoot_spin(table_t *t, fx dir_x, fx dir_y, fx power, fx side, fx top)
{
    ball_t *c = &t->balls[BALL_CUE];
    if (c->state != BALL_ON_TABLE) return false;
    fx len = fx_len(dir_x, dir_y);
    if (len == 0) return false;
    if (power > FX_ONE) power = FX_ONE;
    if (power < 0) power = 0;
    fx speed = fx_mul(MAX_SHOT_SPEED, power);

    /* a strike point outside the miscue circle is pulled back onto it */
    if (fx_mul(side, side) + fx_mul(top, top) > fx_mul(SPIN_MAX_OFFSET, SPIN_MAX_OFFSET)) {
        fx k = fx_div(SPIN_MAX_OFFSET, fx_len(side, top));
        side = fx_mul(side, k);
        top  = fx_mul(top, k);
    }

    fx ux = fx_div(dir_x, len), uy = fx_div(dir_y, len);
    c->vx = fx_mul(ux, speed);
    c->vy = fx_mul(uy, speed);
    if (top == SPIN_ROLL_TOP) {                 /* natural roll: exactly no slip */
        c->rx = c->vx; c->ry = c->vy;
    } else {
        fx roll = times_2_5(fx_mul(speed, top));
        c->rx = fx_mul(ux, roll);
        c->ry = fx_mul(uy, roll);
    }
    /* striking right of centre spins the ball anticlockwise seen from above (negative sz) */
    c->sz = -times_2_5(fx_mul(speed, side));
    reset_events(t);
    return true;
}

bool table_shoot(table_t *t, fx dir_x, fx dir_y, fx power)
{
    return table_shoot_spin(t, dir_x, dir_y, power, 0, SPIN_ROLL_TOP);
}

/* Cloth friction. While the ball slips (v != r) sliding friction pulls v and r together: v loses
 * SLIDE_DECEL per frame against the slip direction and r gains 2.5 x that (a solid ball), so the slip
 * closes at 3.5 x SLIDE_DECEL per frame and they meet 2/7 of the way from v's side. Once rolling, the
 * ordinary rolling resistance slows the ball and r follows v. */
static void apply_friction(ball_t *b, bool roll_turn)
{
    if ((b->vx | b->vy | b->rx | b->ry | b->sz) == 0) return;      /* at rest */

    fx ux = b->vx - b->rx, uy = b->vy - b->ry;                      /* slip */
    if (ux != 0 || uy != 0) {
        fx us = fx_len(ux, uy);
        if (us <= SLIDE_END) {                                      /* slip ends this frame */
            b->vx -= fx_mul(ux, TWO_SEVENTHS);
            b->vy -= fx_mul(uy, TWO_SEVENTHS);
            b->rx = b->vx; b->ry = b->vy;
        } else {
            fx k = fx_div(SLIDE_DECEL, us);
            fx dx = fx_mul(ux, k), dy = fx_mul(uy, k);              /* SLIDE_DECEL along the slip */
            b->vx -= dx; b->vy -= dy;
            b->rx += times_2_5(dx); b->ry += times_2_5(dy);
        }
    } else {
        if (roll_turn) {                                            /* this ball's turn for rolling resistance */
            fx sp = fx_len(b->vx, b->vy);
            if (sp < STOP_SPEED) { b->vx = b->vy = b->rx = b->ry = b->sz = 0; return; }
            fx scale = fx_div(sp - FRICTION_DECEL * FRICTION_PERIOD, sp);
            if (scale < 0) scale = 0;
            b->vx = fx_mul(b->vx, scale);
            b->vy = fx_mul(b->vy, scale);
        }
        b->rx = b->vx; b->ry = b->vy;
    }

    if (b->sz > 0)      { b->sz -= SIDE_SPIN_DECAY; if (b->sz < 0) b->sz = 0; }
    else if (b->sz < 0) { b->sz += SIDE_SPIN_DECAY; if (b->sz > 0) b->sz = 0; }
}

static fx clamp_abs(fx v, fx lim) { return v > lim ? lim : (v < -lim ? -lim : v); }

static void collide_pair(table_t *t, int i, int j)
{
    ball_t *a = &t->balls[i], *b = &t->balls[j];
    const fx rsum = ball_radius(i) + ball_radius(j);
    fx dx = b->x - a->x, dy = b->y - a->y;
    if (fx_abs(dx) >= rsum || fx_abs(dy) >= rsum) return;
    {   /* cheap pre-filter: a squared distance in 1/256-unit steps (two 16x16 multiplies) rejects every pair
         * that is not overlapping by more than about 0.01 of a pixel - near misses and balls resting against
         * each other - so the square root below only runs for real collisions */
        int sx = (int16_t)(dx >> 8), sy = (int16_t)(dy >> 8), sr = (int16_t)((rsum >> 8) - 2);
        if (sx * sx + sy * sy >= sr * sr) return;
    }
    fx dist = fx_len(dx, dy);
    if (dist >= rsum) return;

    fx nx, ny;   /* unit normal from a to b */
    if (dist == 0) { nx = FX_ONE; ny = 0; }
    else           { nx = fx_div(dx, dist); ny = fx_div(dy, dist); }

    /* Positional correction: push apart equally. */
    fx push = (rsum - dist) / 2;
    a->x -= fx_mul(nx, push); a->y -= fx_mul(ny, push);
    b->x += fx_mul(nx, push); b->y += fx_mul(ny, push);

    fx van = fx_mul(a->vx, nx) + fx_mul(a->vy, ny);
    fx vbn = fx_mul(b->vx, nx) + fx_mul(b->vy, ny);
    fx rel = van - vbn;                 /* > 0: approaching */
    if (rel <= 0) return;

    if (i == BALL_CUE && t->ev.first_contact < 0) t->ev.first_contact = (int8_t)j;

    /* Equal masses (the cue ball is slightly smaller but weighs the same in practice),
     * restitution e: each ball gets (1+e)/2 * rel along the normal. */
    fx p = fx_mul((FX_ONE + BALL_E) / 2, rel);
    a->vx -= fx_mul(p, nx); a->vy -= fx_mul(p, ny);
    b->vx += fx_mul(p, nx); b->vy += fx_mul(p, ny);

    /* Friction between the two surfaces: "throw", and spin passed from one ball to the other.
     * With t the tangent, the surfaces slip at u = (va - vb).t + sa + sb. A friction impulse g
     * (limited to BALL_FRIC x the normal impulse) moves a by -g and b by +g along t and turns both
     * balls by -2.5 g, which changes u by -7 g, so g = u / 7 would remove the slip altogether. */
    const fx tx = -ny, ty = nx;
    fx u = fx_mul(a->vx - b->vx, tx) + fx_mul(a->vy - b->vy, ty) + a->sz + b->sz;
    fx g = clamp_abs(fx_mul(u, ONE_SEVENTH), fx_mul(BALL_FRIC, p));
    a->vx -= fx_mul(g, tx); a->vy -= fx_mul(g, ty);
    b->vx += fx_mul(g, tx); b->vy += fx_mul(g, ty);
    a->sz -= times_2_5(g);  b->sz -= times_2_5(g);
}

/* A ball drops when its centre crosses the mouth line (the line joining the two noses). */
static bool in_pocket(fx x, fx y)
{
    fx u = x < TABLE_W / 2 ? x : TABLE_W - x;      /* distance to the nearer end cushion */
    fx v = y < TABLE_H / 2 ? y : TABLE_H - y;      /* distance to the nearer side cushion */
    if (u + v < CORNER_NOSE) return true;           /* corner: past the diagonal mouth line */
    if (fx_abs(x - TABLE_W / 2) < POCKET_MOUTH / 2 && (y < 0 || y > TABLE_H)) return true;  /* side */
    return false;
}

static void note_cushion(table_t *t, int id)
{
    t->ev.cushion_mask |= (uint16_t)(1u << id);
    if (t->ev.first_contact >= 0)
        t->ev.cushion_after_contact_mask |= (uint16_t)(1u << id);
}

static fx clampfx(fx v, fx lo, fx hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* Circle against one cushion segment. Returns true on overlap and fills in the contact. */
static bool seg_contact(fx cx, fx cy, fx r, const seg_t *g, fx *px, fx *py, fx *nx, fx *ny, fx *dist)
{
    *px = clampfx(cx, g->x0, g->x1);
    *py = clampfx(cy, g->y0, g->y1);
    fx dx = cx - *px, dy = cy - *py;
    if (fx_abs(dx) >= r || fx_abs(dy) >= r) return false;
    *dist = fx_len(dx, dy);
    if (*dist >= r) return false;
    if (*dist == 0) {              /* centre exactly on the face: push inwards */
        if (g->y0 == g->y1) { *nx = 0; *ny = (g->y0 < TABLE_H / 2) ? FX_ONE : -FX_ONE; }
        else                { *ny = 0; *nx = (g->x0 < TABLE_W / 2) ? FX_ONE : -FX_ONE; }
    } else {
        *nx = fx_div(dx, *dist); *ny = fx_div(dy, *dist);
    }
    return true;
}

/* One pass over the balls near the cushions: a ball that has crossed a mouth line drops, otherwise it
 * bounces off whatever cushion or nose it overlaps. A ball further from every edge than a corner
 * pocket's mouth is reach (CORNER_NOSE) can neither drop nor touch a cushion, so it is skipped. */
static void edges_pass(table_t *t)
{
    for (int i = 0; i < NUM_BALLS; i++) {
        ball_t *b = &t->balls[i];
        if (b->state != BALL_ON_TABLE) continue;
        const fx r = ball_radius(i);
        if (b->x > CORNER_NOSE && b->x < TABLE_W - CORNER_NOSE && b->y > CORNER_NOSE && b->y < TABLE_H - CORNER_NOSE) {
            if (b->x + r < TABLE_W / 2) t->ev.crossed_centre_mask |= (uint16_t)(1u << i);
            continue;
        }
        if (in_pocket(b->x, b->y)) {
            b->state = BALL_POTTED; b->vx = 0; b->vy = 0; b->rx = 0; b->ry = 0; b->sz = 0;
            t->ev.potted[t->ev.potted_count++] = (uint8_t)i;
            continue;
        }
        if (!(b->x >= r && b->x <= TABLE_W - r && b->y >= r && b->y <= TABLE_H - r)) {
            for (int s = 0; s < 6; s++) {
                const seg_t *g = &cushions[s];
                fx px, py, nx, ny, dist;
                if (!seg_contact(b->x, b->y, r, g, &px, &py, &nx, &ny, &dist)) continue;
                fx push = r - dist;
                b->x += fx_mul(nx, push); b->y += fx_mul(ny, push);
                fx vn = fx_mul(b->vx, nx) + fx_mul(b->vy, ny);
                if (vn >= 0) continue;                      /* already moving away */
                bool nose = (px == g->x0 || px == g->x1) && (py == g->y0 || py == g->y1);
                fx j = fx_mul(FX_ONE + (nose ? JAW_E : CUSHION_E), vn);
                b->vx -= fx_mul(j, nx); b->vy -= fx_mul(j, ny);

                /* Friction with the rubber. With t the tangent the contact slips at u = v.t - sz; an
                 * impulse f along t changes u by 3.5 f, so f = -2/7 u would remove it (limited by
                 * CUSHION_FRIC x the normal impulse, which is -j). It also turns the ball by -2.5 f. */
                const fx tx = -ny, ty = nx;
                fx u = fx_mul(b->vx, tx) + fx_mul(b->vy, ty) - b->sz;
                fx f = clamp_abs(-fx_mul(u, TWO_SEVENTHS), fx_mul(CUSHION_FRIC, -j));
                b->vx += fx_mul(f, tx); b->vy += fx_mul(f, ty);
                b->sz -= times_2_5(f);
                note_cushion(t, i);
            }
        }
        if (b->state == BALL_ON_TABLE && b->x + r < TABLE_W / 2) t->ev.crossed_centre_mask |= (uint16_t)(1u << i);
    }
}

bool table_cushion_clear(fx x, fx y, fx r)
{
    if (in_pocket(x, y)) return false;
    for (int s = 0; s < 6; s++) {
        fx px, py, nx, ny, dist;
        if (seg_contact(x, y, r, &cushions[s], &px, &py, &nx, &ny, &dist)) return false;
    }
    return x >= 0 && x <= TABLE_W && y >= 0 && y <= TABLE_H;
}

/* Keep t->ord sorted by x (balls off the table last). It is nearly sorted already from the last
 * substep, so this insertion sort does about one comparison per ball. */
static fx sort_key(const table_t *t, int id) { return t->balls[id].state == BALL_ON_TABLE ? t->balls[id].x : 0x7fffffff; }

static int sort_balls(table_t *t)
{
    uint8_t *o = t->ord;
    if (!t->ord_ok) { for (int i = 0; i < NUM_BALLS; i++) o[i] = (uint8_t)i; t->ord_ok = 1; }
    int on = 0;
    for (int a = 1; a < NUM_BALLS; a++) {
        uint8_t id = o[a];
        fx k = sort_key(t, id);
        int b = a - 1;
        while (b >= 0 && sort_key(t, o[b]) > k) { o[b + 1] = o[b]; b--; }
        o[b + 1] = id;
    }
    for (int a = 0; a < NUM_BALLS; a++) if (t->balls[o[a]].state == BALL_ON_TABLE) on++;
    return on;
}

void table_step(table_t *t)
{
    t->frame++;
    for (int i = 0; i < NUM_BALLS; i++)
        if (t->balls[i].state == BALL_ON_TABLE) apply_friction(&t->balls[i], ((t->frame + (uint32_t)i) % FRICTION_PERIOD) == 0);

    for (int s = 0; s < PHYS_SUBSTEPS; s++) {
        for (int i = 0; i < NUM_BALLS; i++) {
            ball_t *b = &t->balls[i];
            if (b->state != BALL_ON_TABLE) continue;
            b->x += b->vx / PHYS_SUBSTEPS;            /* a power of two: compiles to a shift */
            b->y += b->vy / PHYS_SUBSTEPS;
        }
        /* ball against ball: sweep along x, so each ball is only compared with the few next to it */
        int on = sort_balls(t);
        for (int a = 0; a < on; a++) {
            int i = t->ord[a];
            const fx xi = t->balls[i].x;
            bool mi = (t->balls[i].vx | t->balls[i].vy) != 0;
            for (int c = a + 1; c < on; c++) {
                int j = t->ord[c];
                if (t->balls[j].x - xi >= BALL_D) break;           /* everything after this is further away still */
                if (!mi && (t->balls[j].vx | t->balls[j].vy) == 0) continue;   /* two balls at rest cannot collide */
                if (i < j) collide_pair(t, i, j); else collide_pair(t, j, i);
                mi = (t->balls[i].vx | t->balls[i].vy) != 0;
            }
        }
        edges_pass(t);
    }
}

bool table_is_moving(const table_t *t)
{
    for (int i = 0; i < NUM_BALLS; i++)
        if (t->balls[i].state == BALL_ON_TABLE && (t->balls[i].vx || t->balls[i].vy || t->balls[i].rx || t->balls[i].ry))
            return true;
    return false;
}
