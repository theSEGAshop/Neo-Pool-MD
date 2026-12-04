/* tourney.c - TOURNAMENT's brackets, league schedule and table (see tourney.h) */
#include "tourney.h"

tourney_t tourney;

static void zero(void *p, uint16_t n) { uint8_t *b = (uint8_t *)p; while (n--) *b++ = 0; }

uint8_t tn_need(const tourney_t *t) { return (uint8_t)((t->best_of + 1) / 2); }
bool tn_match_done(const tn_match_t *m, uint8_t need) { return m->wa >= need || m->wb >= need; }
bool tn_over(const tourney_t *t) { return t->on && t->champion != TN_NONE; }

/* standard seeding: 1 meets the lowest seed, and the top two can only meet in the final */
static void seeds(uint8_t size, uint8_t *out)
{
    out[0] = 1;
    uint8_t k = 1;
    while (k < size) {
        for (int i = k - 1; i >= 0; i--) { out[2 * i] = out[i]; out[2 * i + 1] = (uint8_t)(2 * k + 1 - out[i]); }
        k = (uint8_t)(k * 2);
    }
}

/* the matches of the knockout round in t->bracket; byes go straight through */
static void ko_round(tourney_t *t)
{
    t->round_first = t->nm;
    for (uint8_t p = 0; p < t->size / 2; p++) {
        const uint8_t a = t->bracket[2 * p], b = t->bracket[2 * p + 1];
        t->adv[p] = TN_NONE;
        if (a == TN_NONE || b == TN_NONE) { t->adv[p] = a == TN_NONE ? b : a; continue; }
        tn_match_t *m = &t->m[t->nm++];
        zero(m, sizeof *m);
        m->a = a; m->b = b; m->round = t->round; m->slot = p;
    }
}

static void ko_next_round(tourney_t *t)
{
    for (;;) {
        t->size = (uint8_t)(t->size / 2);
        for (uint8_t p = 0; p < t->size; p++) t->bracket[p] = t->adv[p];
        if (t->size == 1) { t->champion = t->bracket[0]; return; }
        t->round++;
        ko_round(t);
        if (t->nm > t->round_first) return;          /* a round with matches in it */
    }
}

void tn_start(tourney_t *t, uint8_t mode, uint8_t format, uint8_t best_of, uint8_t n, const uint8_t *slots)
{
    zero(t, sizeof *t);
    t->on = true; t->mode = mode; t->format = format;
    t->best_of = (uint8_t)(best_of < 1 ? 1 : best_of);
    t->n = (uint8_t)(n > TN_MAX ? TN_MAX : n);
    for (uint8_t i = 0; i < t->n; i++) t->ent[i] = slots[i];
    t->champion = TN_NONE;
    if (t->n < 2) { t->champion = 0; return; }
    if (format == TN_KNOCKOUT) {
        t->size = 2;
        while (t->size < t->n) t->size = (uint8_t)(t->size * 2);
        uint8_t s[TN_MAX];
        seeds(t->size, s);
        for (uint8_t i = 0; i < t->size; i++) t->bracket[i] = (uint8_t)(s[i] <= t->n ? s[i] - 1 : TN_NONE);
        t->rounds = 0;
        for (uint8_t k = t->size; k > 1; k = (uint8_t)(k / 2)) t->rounds++;
        ko_round(t);
        if (t->nm == t->round_first) ko_next_round(t);   /* (can't happen with standard seeding) */
    } else {
        /* the circle method: every round everyone plays once (a bye for one when n is odd) */
        const uint8_t np = (uint8_t)(t->n + (t->n & 1));
        uint8_t ring[TN_MAX];
        for (uint8_t i = 0; i < np; i++) ring[i] = i;
        for (uint8_t r = 0; r + 1 < np; r++) {
            for (uint8_t i = 0; i < np / 2; i++) {
                uint8_t a = ring[i], b = ring[np - 1 - i];
                if (a >= t->n || b >= t->n) continue;
                if (r & 1) { uint8_t x = a; a = b; b = x; }   /* fair turns at being first (the breaker) */
                tn_match_t *m = &t->m[t->nm++];
                zero(m, sizeof *m);
                m->a = a; m->b = b; m->round = r;
            }
            const uint8_t last = ring[np - 1];             /* rotate all but the first */
            for (uint8_t i = (uint8_t)(np - 1); i > 1; i--) ring[i] = ring[i - 1];
            ring[1] = last;
        }
    }
}

const tn_match_t *tn_current_match(const tourney_t *t)
{
    return (t->on && t->champion == TN_NONE && t->cur < t->nm) ? &t->m[t->cur] : 0;
}

bool tn_current(const tourney_t *t, uint8_t *a, uint8_t *b)
{
    const tn_match_t *m = tn_current_match(t);
    if (!m) return false;
    *a = m->a; *b = m->b;
    return true;
}

static void sort_rows(tn_row_t *r, uint8_t n)
{
    for (uint8_t i = 1; i < n; i++) {
        tn_row_t x = r[i];
        int j = i - 1;
        while (j >= 0) {
            const tn_row_t *y = &r[j];
            const bool before = x.won != y->won ? x.won > y->won : x.gd != y->gd ? x.gd > y->gd :
                                x.gw != y->gw ? x.gw > y->gw : x.who < y->who;
            if (!before) break;
            r[j + 1] = r[j]; j--;
        }
        r[j + 1] = x;
    }
}

uint8_t tn_table(const tourney_t *t, tn_row_t *rows)
{
    for (uint8_t i = 0; i < t->n; i++) { zero(&rows[i], sizeof rows[i]); rows[i].who = i; }
    const uint8_t need = tn_need(t);
    for (uint8_t k = 0; k < t->nm; k++) {
        const tn_match_t *m = &t->m[k];
        tn_row_t *ra = &rows[m->a], *rb = &rows[m->b];
        ra->gw = (uint8_t)(ra->gw + m->wa); rb->gw = (uint8_t)(rb->gw + m->wb);
        ra->gd = (int8_t)(ra->gd + m->wa - m->wb); rb->gd = (int8_t)(rb->gd + m->wb - m->wa);
        if (!tn_match_done(m, need)) continue;
        ra->played++; rb->played++;
        if (m->wa > m->wb) { ra->won++; rb->lost++; } else { rb->won++; ra->lost++; }
    }
    if (t->format == TN_LEAGUE) sort_rows(rows, t->n);
    return t->n;
}

bool tn_record(tourney_t *t, bool a_won)
{
    if (!tn_current_match(t)) return false;
    tn_match_t *m = &t->m[t->cur];
    if (a_won) m->wa++; else m->wb++;
    if (!tn_match_done(m, tn_need(t))) return false;
    t->cur++;
    if (t->format == TN_KNOCKOUT) {
        t->adv[m->slot] = m->wa > m->wb ? m->a : m->b;
        if (t->cur == t->nm) ko_next_round(t);         /* the round is over */
    } else if (t->cur == t->nm) {
        tn_row_t rows[TN_MAX];
        tn_table(t, rows);
        t->champion = rows[0].who;
    }
    return true;
}
