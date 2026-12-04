#include "stats.h"
#include <string.h>

static bool same_bytes(const void *a, const void *b, uint16_t n)   /* SGDK has no memcmp */
{
    const uint8_t *x = a, *y = b;
    for (uint16_t i = 0; i < n; i++) if (x[i] != y[i]) return false;
    return true;
}

static void sat16(uint16_t *v, unsigned add) { unsigned n = *v + add; *v = n > 0xFFFF ? 0xFFFF : (uint16_t)n; }
static void sat32(uint32_t *v, uint32_t add) { uint32_t n = *v + add; *v = n < *v ? 0xFFFFFFFFu : n; }

void profile_init(profile_t *p, const char *name)
{
    memset(p, 0, sizeof *p);
    for (int i = 0; i < NAME_LEN; i++) p->name[i] = ' ';
    for (int i = 0; i < NAME_LEN && name[i]; i++) p->name[i] = name[i];
    p->used = 1;
}

int save_count(const save_t *s)
{
    int n = 0;
    for (int i = 0; i < NUM_PROFILES; i++) n += s->prof[i].used != 0;
    return n;
}

void profile_create(save_t *s, uint8_t slot, const char *name, uint8_t kind, uint8_t cpu_level,
                    const uint8_t *pass, uint8_t pass_len)
{
    if (slot >= NUM_PROFILES) return;
    profile_t *p = &s->prof[slot];
    profile_init(p, name);
    p->kind = kind == PK_CPU ? PK_CPU : PK_PERSON;
    p->cpu_level = cpu_level >= CPU_LEVELS ? CPU_LEVELS - 1 : cpu_level;
    if (pass_len > PASS_MAX) pass_len = PASS_MAX;
    p->pass_len = pass_len;
    for (int i = 0; i < pass_len; i++) p->pass[i] = pass[i];
    if (s->master >= NUM_PROFILES || !s->prof[s->master].used) s->master = slot;   /* the first save made */
}

void profile_erase(save_t *s, uint8_t slot)
{
    if (slot >= NUM_PROFILES || slot == s->master) return;    /* the master goes only with every save */
    memset(&s->prof[slot], 0, sizeof s->prof[slot]);
    for (int i = 0; i < GM_LOCAL_PLAYERS; i++) if (s->seat_profile[i] == slot) s->seat_profile[i] = 0xFF;
}

void saves_wipe(save_t *s)
{
    memset(s->prof, 0, sizeof s->prof);
    for (int i = 0; i < GM_LOCAL_PLAYERS; i++) s->seat_profile[i] = 0xFF;
    s->master = 0xFF;
}

bool pass_match(const profile_t *p, const uint8_t *pass, uint8_t n)
{
    if (!p->used || n != p->pass_len || n < PASS_MIN) return false;
    for (int i = 0; i < n; i++) if (pass[i] != p->pass[i]) return false;
    return true;
}

int profile_pot_pct(const profile_t *p)
{
    return p->shots ? (int)((p->pot_shots * 100u + p->shots / 2) / p->shots) : 0;
}

void save_defaults(save_t *s)
{
    memset(s, 0, sizeof *s);
    s->magic = SAVE_MAGIC; s->version = SAVE_VERSION; s->size = (uint16_t)sizeof *s;
    s->mode = GM_ENGLISH;
    s->pad = SETTINGS_REV;
    s->master = 0xFF;
    for (int m = 0; m < GM_COUNT; m++) game_config_default(&s->cfg[m], m);
    for (int i = 0; i < GM_LOCAL_PLAYERS; i++) s->seat_profile[i] = 0xFF;
    music_cfg_default(&s->mus);
}

void music_cfg_default(music_cfg_t *m)
{
    memset(m, 0, sizeof *m);                       /* every song on */
    m->volume = MV_HIGH; m->sfx = MV_HIGH; m->shuffle = 1; m->timer = 3;   /* random play by default */
}

static uint16_t fletcher16(const uint8_t *b, uint16_t n)
{
    uint16_t a = 0, c = 0;
    for (uint16_t i = 0; i < n; i++) {                 /* Fletcher-16; no divides (slow on a 68000) */
        a += b[i]; if (a >= 255) a -= 255;
        c += a;    if (c >= 255) c -= 255;
    }
    return (uint16_t)((c << 8) | a);
}

/* Fletcher-16 over everything before the checksum field */
uint16_t save_checksum(const save_t *s)
{
    return fletcher16((const uint8_t *)s, (uint16_t)((const uint8_t *)&s->checksum - (const uint8_t *)s));
}

static bool bank_ok(const save_t *s)
{
    return s->magic == SAVE_MAGIC && s->version == SAVE_VERSION && s->size == sizeof *s && s->checksum == save_checksum(s);
}

static save_t bank_buf;
static int newest_bank = -1;         /* bank holding the newest good copy, -1 none */

static void settings_upgrade(save_t *s)
{
    if (s->pad >= SETTINGS_REV) return;
    for (int m = 0; m < GM_COUNT; m++) game_config_default(&s->cfg[m], m);
    s->pad = SETTINGS_REV;
}

static bool read_bank(uint16_t off, save_t *dst)
{
    np_sram_read(off, (uint8_t *)dst, sizeof *dst);
    return bank_ok(dst);                           /* older versions: not read, the game starts fresh */
}

bool save_load(save_t *s)
{
    save_t *a = s;
    bool ok0, ok1;
    uint16_t seq0 = 0;
    ok0 = read_bank(0, a);
    if (ok0) seq0 = a->seq;
    ok1 = read_bank(SAVE_BANK_SIZE, &bank_buf);
    if (ok1 && (!ok0 || (int16_t)(bank_buf.seq - seq0) > 0)) { memcpy(s, &bank_buf, sizeof *s); newest_bank = 1; settings_upgrade(s); return true; }
    if (ok0) { newest_bank = 0; settings_upgrade(s); return true; }
    newest_bank = -1;
    save_defaults(s);
    return false;
}

uint16_t save_flash;
void (*save_before_write)(save_t *s);

bool save_write(save_t *s)
{
    if (save_before_write) save_before_write(s);
    _Static_assert(sizeof(save_t) <= SAVE_BANK_SIZE, "save does not fit a bank");
    s->magic = SAVE_MAGIC; s->version = SAVE_VERSION; s->size = (uint16_t)sizeof *s;
    s->seq++;
    s->checksum = save_checksum(s);
    save_flash = SAVE_FLASH_FRAMES;
    int bank = newest_bank == 0 ? 1 : 0;
    uint16_t off = (uint16_t)(bank * SAVE_BANK_SIZE);
    np_sram_write(off, (const uint8_t *)s, sizeof *s);
    np_sram_read(off, (uint8_t *)&bank_buf, sizeof bank_buf);
    if (!same_bytes(&bank_buf, s, sizeof *s) || !bank_ok(&bank_buf)) return false;
    newest_bank = bank;
    return true;
}

/* ------------------------------------------------------------------ statistics */

static profile_t *seat_prof(save_t *s, const stats_ctx_t *x, int seat)
{
    if (seat < 0 || seat >= GM_MAX_PLAYERS) return 0;
    int p = x->profile[seat];
    return (p >= 0 && p < NUM_PROFILES && s->prof[p].used) ? &s->prof[p] : 0;
}

void stats_game_begin(stats_ctx_t *x, const game_t *g, const int8_t *seat_profile)
{
    for (int i = 0; i < GM_MAX_PLAYERS; i++)
        x->profile[i] = i < game_seats(g) ? seat_profile[i] : -1;   /* the caller passes -1 for no save */
    x->breaker = g->breaker;
    x->others_shot = false;
    x->started = false;
    x->safety_seat = -1;
    x->frames = 0;
    x->link = false;
}

void stats_shot(save_t *s, stats_ctx_t *x, const game_t *g)
{
    const int seat = g->last_shooter;
    x->started = true;
    if (seat != x->breaker) x->others_shot = true;
    const bool failed = g->last_foul || !g->last_pots;
    /* the previous player's safety worked if this reply failed */
    if (x->safety_seat >= 0 && x->safety_seat != seat) {
        profile_t *q = seat_prof(s, x, x->safety_seat);
        if (q && failed) sat16(&q->safety_wins, 1);
        x->safety_seat = -1;
    }
    profile_t *p = seat_prof(s, x, seat);
    if (!p) return;
    sat32(&p->shots, 1);
    sat32(&p->pots, g->last_pots);
    if (g->last_pots && !g->last_foul) sat32(&p->pot_shots, 1);
    if (g->last_break) { sat16(&p->breaks, 1); sat16(&p->break_pots, g->last_pots); }
    const uint8_t f = g->last_foul;
    if (f & FOUL_SCRATCH)     sat16(&p->fouls[SF_SCRATCH], 1);
    if (f & FOUL_NO_CONTACT)  sat16(&p->fouls[SF_NO_CONTACT], 1);
    if (f & FOUL_WRONG_FIRST) sat16(&p->fouls[SF_WRONG_FIRST], 1);
    if (f & FOUL_BAD_BREAK)   sat16(&p->fouls[SF_BAD_BREAK], 1);
    if (f & FOUL_NO_RAIL)     sat16(&p->fouls[SF_NO_RAIL], 1);
    if (f & FOUL_THREE)       sat16(&p->fouls[SF_THREE], 1);
    if (g->last_flags & GL_PUSH) sat16(&p->pushouts, 1);
    if (g->visit_run > p->best_run && g->cfg.mode != GM_PRACTICE) p->best_run = g->visit_run;
    if (g->last_pots && !g->last_foul && g->last_longest > p->longest_pot) p->longest_pot = g->last_longest;
    mode_stat_t *ms = &p->mode[g->cfg.mode];
    if (g->cfg.mode != GM_ROTATION && g->cfg.mode != GM_STRAIGHT && g->cfg.mode != GM_ONEPOCKET &&
        g->cfg.mode != GM_THREEBALL && g->cfg.mode != GM_PRACTICE && g->visit_run > ms->best) ms->best = g->visit_run;
    if (!g->last_foul && !g->last_pots && !g->last_break && game_seats(g) > 1 && !(g->last_flags & GL_PUSH)) {
        sat16(&p->safeties, 1);
        x->safety_seat = (int8_t)seat;
    }
}

void stats_add_time(save_t *s, stats_ctx_t *x, const game_t *g)
{
    for (int seat = 0; seat < game_seats(g); seat++) {
        profile_t *p = seat_prof(s, x, seat);
        if (p) sat32(&p->time_s, x->frames / 60);
    }
    x->frames = 0;
}

void stats_game_abandon(save_t *s, stats_ctx_t *x, const game_t *g)
{
    if (x->started)
        for (int seat = 0; seat < game_seats(g); seat++) {
            profile_t *p = seat_prof(s, x, seat);
            if (p) sat16(&p->abandoned, 1);
        }
    stats_add_time(s, x, g);
    x->started = false;
}

void stats_game_end(save_t *s, stats_ctx_t *x, const game_t *g)
{
    const int w = game_winner(g), n = game_seats(g), mode = g->cfg.mode;
    bool any_human_other = false;
    stats_add_time(s, x, g);
    int saves_here = 0;                                 /* seats with a save: 2 or more makes it a ranked game */
    for (int seat = 0; seat < n; seat++) if (seat_prof(s, x, seat)) saves_here++;
    for (int seat = 0; seat < n; seat++) {
        profile_t *p = seat_prof(s, x, seat);
        if (!p) continue;
        mode_stat_t *ms = &p->mode[mode];
        sat16(&ms->played, 1);
        bool won = (seat == w);
        if (n == 1) won = true;                         /* solo: a finished rack counts as a win */
        if (won) { sat16(&ms->won, 1); sat16(&p->streak, 1); if (p->streak > p->best_streak) p->best_streak = p->streak; }
        else     { sat16(&ms->lost, 1); p->streak = 0; }
        if (saves_here >= 2 && n > 1) { sat16(&p->rank_played, 1); if (won) sat16(&p->rank_won, 1); }
        if (x->link) { sat16(&p->link_played, 1); if (won) sat16(&p->link_won, 1); else sat16(&p->link_lost, 1); }
        any_human_other = false;
        for (int o = 0; o < n; o++) if (o != seat && !game_seat_cpu(g, o)) any_human_other = true;
        if (any_human_other) sat16(&p->games_vs_humans, 1);
        int lv = -1;                                    /* the strongest computer at the table, besides this seat */
        for (int o = 0; o < n; o++) if (o != seat && game_seat_cpu(g, o) && game_seat_level(g, o) > lv) lv = game_seat_level(g, o);
        if (lv >= 0 && n > 1) {
            if (lv >= CPU_LEVELS) lv = CPU_LEVELS - 1;
            if (won) sat16(&p->cpu_won[lv], 1); else sat16(&p->cpu_lost[lv], 1);
        }
        if (won && seat == x->breaker && !x->others_shot && n > 1) sat16(&p->break_runs, 1);
        if (won && g->last_break && g->last_shooter == seat && n > 1) sat16(&p->break_dishes, 1);
        int sc = g->score[seat];
        if (mode == GM_ROTATION || mode == GM_STRAIGHT || mode == GM_ONEPOCKET) { if (sc > (int)ms->best) ms->best = (uint16_t)sc; }
        else if (mode == GM_THREEBALL || mode == GM_PRACTICE) {
            if (sc > 0 && (mode == GM_PRACTICE ? g->end_reason == GE_CLEARED : true) && (ms->best == 0 || sc < ms->best)) ms->best = (uint16_t)sc;
        }
    }
}
