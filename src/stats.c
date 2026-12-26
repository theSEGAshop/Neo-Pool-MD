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
static uint8_t load_status = SL_NEW; /* what the last save_load found (SL_*) */
static bool locked;                  /* saves were there but couldn't be read: nothing is written until the
                                        player recovers them or chooses to start fresh (save_unlock) */
static bool force_next;              /* the next save_write writes even if nothing changed (after a recovery) */
static uint8_t scratch_tag;          /* bank_buf holds a restore image (1), or anything else (0) */

static void settings_upgrade(save_t *s)
{
    if (s->pad >= SETTINGS_REV) return;
    for (int m = 0; m < GM_COUNT; m++) game_config_default(&s->cfg[m], m);
    s->pad = SETTINGS_REV;
}

/* what a bank holds, read into dst (BK_*) */
static uint8_t read_bank_state(int bank, save_t *dst)
{
    np_sram_read((uint16_t)(bank * SAVE_BANK_SIZE), (uint8_t *)dst, sizeof *dst);
    scratch_tag = 0;
    if (bank_ok(dst)) return BK_GOOD;
    const uint8_t *b = (const uint8_t *)dst, f = b[0];
    bool same = f == 0x00 || f == 0xFF;
    for (uint16_t i = 1; same && i < sizeof *dst; i++) same = b[i] == f;
    if (same) return BK_EMPTY;
    if (dst->magic != SAVE_MAGIC) return BK_JUNK;
    if (dst->version != SAVE_VERSION) return BK_OLD;
    return BK_DAMAGED;
}

bool save_load(save_t *s)
{
    uint8_t st0 = BK_EMPTY, st1 = BK_EMPTY;
    for (int attempt = 0; attempt < 3; attempt++) {    /* a read that comes back wrong once gets two more goes */
        st0 = read_bank_state(0, s);
        const uint16_t seq0 = s->seq;
        st1 = read_bank_state(1, &bank_buf);
        if (st1 == BK_GOOD && (st0 != BK_GOOD || (int16_t)(bank_buf.seq - seq0) > 0)) {
            memcpy(s, &bank_buf, sizeof *s); newest_bank = 1;
        } else if (st0 == BK_GOOD) newest_bank = 0;
        else continue;
        settings_upgrade(s);
        load_status = SL_OK; locked = false; force_next = false;
        return true;
    }
    newest_bank = -1;
    save_defaults(s);
    /* nothing there at all: a new cartridge, saves start here. Something there that can't be read: keep
       it, write nothing over it until the player has chosen (title.c's SAVES COULDN'T BE READ screen) */
    load_status = st0 == BK_EMPTY && st1 == BK_EMPTY ? SL_NEW : SL_DAMAGED;
    locked = load_status == SL_DAMAGED;
    force_next = false;
    return false;
}

uint8_t save_status(void) { return load_status; }
int save_newest_bank(void) { return newest_bank; }
bool save_locked(void) { return locked; }
void save_unlock(void) { locked = false; force_next = true; load_status = SL_NEW; }

uint16_t save_flash;
void (*save_before_write)(save_t *s);

bool save_write(save_t *s)
{
    if (locked) return false;                      /* the unreadable saves are still waiting for the player */
    if (save_before_write) save_before_write(s);
    _Static_assert(sizeof(save_t) <= SAVE_BANK_SIZE, "save does not fit a bank");
    s->magic = SAVE_MAGIC; s->version = SAVE_VERSION; s->size = (uint16_t)sizeof *s;
    /* nothing changed since the newest copy: no write at all */
    if (newest_bank >= 0 && !force_next) {
        const uint16_t seq = s->seq, sum = s->checksum;
        if (read_bank_state(newest_bank, &bank_buf) == BK_GOOD) {
            s->seq = bank_buf.seq;
            s->checksum = save_checksum(s);
            if (same_bytes(&bank_buf, s, sizeof *s)) return true;
        }
        s->seq = seq; s->checksum = sum;
    }
    s->seq++;
    s->checksum = save_checksum(s);
    save_flash = SAVE_FLASH_FRAMES;
    int bank = newest_bank == 0 ? 1 : 0;
    uint16_t off = (uint16_t)(bank * SAVE_BANK_SIZE);
    np_sram_write(off, (const uint8_t *)s, sizeof *s);
    np_sram_read(off, (uint8_t *)&bank_buf, sizeof bank_buf);
    scratch_tag = 0;
    if (!same_bytes(&bank_buf, s, sizeof *s) || !bank_ok(&bank_buf)) return false;
    newest_bank = bank;
    force_next = false;
    return true;
}

/* ---- recovery (Options > Memory > RECOVER SAVES) ---- */

static bool name_ok(const char *n)
{
    bool any = false;
    for (int i = 0; i < NAME_LEN; i++) {
        const char c = n[i];
        if (c < ' ' || c > 'Z') return false;
        if (c != ' ') any = true;
    }
    return any;
}

static bool profile_sane(const profile_t *p)
{
    return p->used == 1 && p->kind <= PK_CPU && name_ok(p->name) && p->pass_len >= 4 && p->pass_len <= PASS_MAX &&
           p->cpu_level < CPU_LEVELS;
}

void save_bank_info(int bank, bank_info_t *out)
{
    memset(out, 0, sizeof *out);
    out->state = read_bank_state(bank, &bank_buf);
    out->newest = bank == newest_bank;
    if (out->state != BK_GOOD && out->state != BK_DAMAGED) return;
    out->seq = bank_buf.seq;
    for (int i = 0; i < NUM_PROFILES; i++) {
        const profile_t *p = &bank_buf.prof[i];
        if (out->state == BK_GOOD ? !p->used : !profile_sane(p)) continue;
        for (int k = 0; k < NAME_LEN; k++) out->names[out->saves][k] = p->name[k];
        out->names[out->saves][NAME_LEN] = 0;
        out->slot[out->saves++] = (uint8_t)i;
    }
}

/* a copy taken back: damaged ones keep only the saves that still look right, the settings go back to the
   game's own, and nothing half-read is left pointing anywhere */
static void salvage(save_t *s)
{
    for (int i = 0; i < NUM_PROFILES; i++) if (!profile_sane(&s->prof[i])) memset(&s->prof[i], 0, sizeof s->prof[i]);
    if (s->master >= NUM_PROFILES || !s->prof[s->master].used) {
        s->master = 0xFF;
        for (int i = 0; i < NUM_PROFILES; i++) if (s->prof[i].used) { s->master = (uint8_t)i; break; }
    }
    for (int i = 0; i < GM_LOCAL_PLAYERS; i++) s->seat_profile[i] = 0xFF;
    for (int m = 0; m < GM_COUNT; m++) game_config_default(&s->cfg[m], m);
    s->pad = SETTINGS_REV;
    if (s->mode >= GM_COUNT) s->mode = GM_ENGLISH;
    s->intro_seen = s->intro_seen ? 1 : 0;
    const music_cfg_t *m = &s->mus;
    if (m->volume > MV_HIGH || m->sfx > MV_HIGH || m->shuffle > 1 || m->timer < 1 || m->timer > 4) music_cfg_default(&s->mus);
    memset(&s->tn, 0, sizeof s->tn);
}

static void taken(int from_bank)
{
    newest_bank = from_bank;                       /* the next write goes to the other bank: this copy stays */
    locked = false; force_next = true; load_status = SL_OK;
}

bool save_take_bank(save_t *s, int bank)
{
    const uint8_t st = read_bank_state(bank, &bank_buf);
    if (st != BK_GOOD && st != BK_DAMAGED) return false;
    memcpy(s, &bank_buf, sizeof *s);
    if (st == BK_DAMAGED) salvage(s); else settings_upgrade(s);
    taken(bank);
    return save_count(s) > 0;
}

/* a backup from neo-pool-md-link (items.c, Options > REWARDS): received into bank_buf, then taken */
uint8_t *save_restore_buffer(void) { scratch_tag = 0; return (uint8_t *)&bank_buf; }
bool save_restore_check(void)
{
    if (!bank_ok(&bank_buf)) return false;
    scratch_tag = 1;
    return true;
}
const save_t *save_restore_image(void) { return scratch_tag == 1 ? &bank_buf : 0; }
bool save_restore_take(save_t *s)
{
    if (scratch_tag != 1 || !bank_ok(&bank_buf)) return false;
    memcpy(s, &bank_buf, sizeof *s);
    scratch_tag = 0;
    settings_upgrade(s);
    taken(newest_bank);
    force_next = true;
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
