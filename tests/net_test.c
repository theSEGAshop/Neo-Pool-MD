/* net_test.c - two consoles play whole games over the simulated link cable (src/net.c on src/link.c,
 * the real rules and physics):
 *   cc -O2 -std=gnu11 -I../src -o net_test net_test.c ../src/net.c ../src/link.c ../src/stats.c \
 *      ../src/modes.c ../src/rules.c ../src/physics.c ../src/cpu.c ../src/aim.c
 *
 * Each console is a coroutine with its own clock and frame length (they drift), polling the cable in its
 * idle time like the Mega Drive (link_md_idle). It runs the lobby (the host picks the mode and how many
 * seats each console has, each picks its own players: saves, guests, CPUs), then the game the way
 * src/main.c does: only its own seats are played (here by the CPU, after a random pause), every action
 * is sent and the other's applied, a checksum after each one. Checked: both tables identical after every
 * action, the same winner, each console's statistics only for its own saves, a desync repaired from the
 * host, a QUIT, the cable pulled for good (game lost on both), and two different builds refused. */
#define _XOPEN_SOURCE 700
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include "net.h"
#include "stats.h"
#include "cpu.h"

void np_sram_read(uint16_t off, uint8_t *dst, uint16_t n) { (void)off; memset(dst, 0xFF, n); }
void np_sram_write(uint16_t off, const uint8_t *src, uint16_t n) { (void)off; (void)src; (void)n; }

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t rng = 1;
static uint32_t rnd(uint32_t n) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng % n; }

/* ---- the cable (as in link_test.c) ---- */
typedef struct { bool low[2]; uint64_t released; uint8_t rise; } line_t;
static line_t lines[6];
static bool unplugged;

typedef struct {
    game_t g; table_t t; uint8_t breaker;
} gstate_t;

typedef struct console {
    int id;
    link_t L; net_t N;
    ucontext_t ctx;
    uint64_t clock, frame_len, next_vbl, frames;
    bool host, done_flag;
    uint32_t build;
    /* the game */
    gstate_t s;
    save_t sv;
    stats_ctx_t sx;
    uint8_t stage[sizeof(gstate_t)];
    int wait;                         /* frames before the CPU acts */
    bool moving_shot;                 /* a shot of either console is being played out */
    uint32_t aims_got, aims_stale;    /* watching messages from the other console; ones for another action */
    int games, games_target, shots;
    bool started, quit_after, quit_sent, ended;
    uint32_t mismatched_tables;       /* compared with the other console after each settle */
    /* the lobby choices the test makes */
    uint8_t mode, n, h;
    net_seat_t pick[GM_MAX_PLAYERS];
} console_t;
static console_t C[2];
static ucontext_t sched_ctx;
static console_t *cur;
static bool in_console;
static int corrupt_joiner_at = -1;    /* make the joiner's table differ after this action (a desync) */

static void yield(void) { if (!in_console) return; cur->clock++; swapcontext(&cur->ctx, &sched_ctx); }

static int level(int i, int me, uint64_t t)
{
    line_t *ln = &lines[i];
    if (unplugged) return i < 4 ? !ln->low[me] : 1;
    if (ln->low[0] || ln->low[1]) return 0;
    return t >= ln->released + ln->rise;
}
static uint8_t hw_read(void *p)
{
    console_t *c = p;
    yield();
    uint8_t v = 0;
    for (int i = 0; i < 4; i++) v |= (uint8_t)(level(i, c->id, c->clock) << i);
    v |= (uint8_t)(level(c->id ? 4 : 5, c->id, c->clock) << 4);
    return v;
}
static void pull(int i, int me, bool low, uint64_t t)
{
    line_t *ln = &lines[i];
    if (ln->low[me] == low) return;
    ln->low[me] = low;
    if (!low) { ln->released = t; ln->rise = (uint8_t)(1 + rnd(6)); }
}
static void hw_set(void *p, uint8_t low)
{
    console_t *c = p;
    yield();
    for (int i = 0; i < 4; i++) pull(i, c->id, (low >> i) & 1, c->clock);
    pull(c->id ? 5 : 4, c->id, (low >> 4) & 1, c->clock);
}

/* ---- the game side, as main.c does it ---- */
static uint32_t hash_of(const console_t *c) { return net_hash(&c->s.g, &c->s.t, c->s.breaker); }

static void settle(console_t *c)
{
    if (c->N.ev == (uint16_t)corrupt_joiner_at && !c->host) { c->s.t.balls[0].x += 3; corrupt_joiner_at = -1; }
    net_settle(&c->N, hash_of(c));
}

static int actor(const console_t *c)
{
    if (game_phase(&c->s.g) == PHASE_FRAME_OVER) return -2;          /* the host starts the next frame */
    if (game_choosing(&c->s.g)) return game_choose_seat(&c->s.g);
    return game_current(&c->s.g);
}

static void begin_stats(console_t *c)
{
    int8_t sp[GM_MAX_PLAYERS];
    for (int i = 0; i < GM_MAX_PLAYERS; i++) sp[i] = net_seat_local(&c->N, i) && c->N.seat[i].save != 0xFF ? (int8_t)c->N.seat[i].save : -1;
    stats_game_begin(&c->sx, &c->s.g, sp);
}

/* apply an action (ours or theirs); returns true if it settles at once (not a shot) */
static bool apply(console_t *c, const net_act_t *a)
{
    game_t *g = &c->s.g; table_t *t = &c->s.t;
    switch (a->kind) {
    case NA_PLACE: game_place_cue(g, t, a->a, a->b); return true;
    case NA_SHOT:
        if (game_needs_call(g)) game_set_call_pocket(g, a->call_pocket);
        if (game_take_shot(g, t, a->a, a->b, a->c, a->d, a->e, a->called, a->flag)) { c->moving_shot = true; c->shots++; return false; }
        return true;
    case NA_DECIDE: game_decide(g, a->flag); return true;
    case NA_CHOOSE: game_choose(g, t, a->flag); if (game_phase(g) == PHASE_FRAME_OVER) stats_game_end(&c->sv, &c->sx, g); return true;
    case NA_NEXT:
        c->s.breaker = (uint8_t)((c->s.breaker + 1) % game_seats(g));
        game_new_frame(g, t, c->s.breaker);
        begin_stats(c);
        return true;
    }
    return true;
}

/* the CPU in one of our seats picks the next action */
static bool decide(console_t *c, net_act_t *a)
{
    game_t *g = &c->s.g; table_t *t = &c->s.t;
    memset(a, 0, sizeof *a);
    a->called = -1; a->call_pocket = -1;
    if (game_phase(g) == PHASE_FRAME_OVER) {
        if (!c->host) return false;
        if (++c->games >= c->games_target) { c->quit_after = true; return false; }
        a->kind = NA_NEXT; return true;
    }
    if (game_choosing(g)) { a->kind = NA_CHOOSE; a->flag = (uint8_t)game_cpu_choice(g, t); return true; }
    if (game_phase(g) == PHASE_PLACE_CUE) {
        fx x, y;
        game_cpu_place(g, t, &x, &y);
        if (!game_place_ok(g, t, x, y)) game_default_cue_pos(g, t, &x, &y);
        a->kind = NA_PLACE; a->a = x; a->b = y; return true;
    }
    if (game_phase(g) != PHASE_AIM) return false;
    if (game_deciding(g)) { a->kind = NA_DECIDE; a->flag = 1; return true; }
    static cpu_t cp; cpu_shot_t sh;
    game_cpu_begin(g, &cp, t, (uint32_t)(c->frames * 2654435761u + c->id));
    while (!cpu_think(&cp, &g->eng, t)) {}
    cpu_get_shot(&cp, &sh);
    a->kind = NA_SHOT;
    a->a = sh.dx; a->b = sh.dy; a->c = sh.power; a->d = sh.side; a->e = sh.top;
    a->called = (int8_t)cpu_target(&cp);
    const int pk = cpu_target_pocket(&cp);
    a->call_pocket = (int8_t)(pk >= 0 ? pk : 0);
    return true;
}

static int seat_checks_done;
static void start_game(console_t *c)
{
    if (seat_checks_done < 4) {                            /* the other console's seats: CPU flag, level and cue */
        bool ok = true;
        for (int p = 0; p < c->N.n; p++) {
            if (net_seat_local(&c->N, p)) continue;
            const net_seat_t *s = &c->N.seat[p];
            if (s->cpu > 1 || s->level > 3 || (s->cue != 10 + s->level + (s->cpu ? 4 : 0) && s->cue != 0)) ok = false;
        }
        CHECK(ok, "seats: the other console's CPU flag, level and cue arrive packed in 10 bytes a seat");
        seat_checks_done++;
    }
    game_config_t cfg;
    net_game_config(&c->N, &cfg);
    game_init(&c->s.g, &cfg);
    for (int p = 0; p < GM_MAX_PLAYERS; p++) if (p < c->N.n && c->N.seat[p].cpu) c->s.g.cpu_seat_level[p] = (int8_t)c->N.seat[p].level;
    table_clear(&c->s.t);
    c->s.breaker = 0;
    game_new_frame(&c->s.g, &c->s.t, 0);
    begin_stats(c);
    c->started = true;
    settle(c);                                          /* action 0: the first rack */
}

static void console_frame(console_t *c)
{
    net_t *N = &c->N;
    net_frame(N);
    if (N->st == NS_LOBBY && !c->started) {
        if (c->host) {
            game_config_t cfg; game_config_default(&cfg, c->mode);
            cfg.players = c->n;
            net_set_game(N, &cfg, c->n, c->h);
        }
        if (c->host || N->setup_seen) {
            for (uint8_t k = 0; k < net_my_count(N); k++) net_set_seat(N, (uint8_t)(net_my_first(N) + k), &c->pick[k]);
            if (c->frames % 97 == 50) net_set_ready(N, true);
        }
        if (net_go(N)) start_game(c);
        return;
    }
    if (N->st != NS_PLAY || c->ended) return;
    if (N->lost || N->peer_quit) { c->ended = true; return; }
    {   /* watching: the other console's aim, tagged with its action count when it was sent */
        uint8_t w[NET_AIM_MAX];
        if (net_aim(N, w) == 3) { c->aims_got++; if ((uint16_t)(w[1] << 8 | w[2]) != N->ev) c->aims_stale++; }
    }
    if (net_need_state(N)) { memcpy(c->stage, &c->s, sizeof c->s); net_send_state(N); }
    if (net_state_ready(N)) { memcpy(&c->s, N->stage, sizeof c->s); net_state_taken(N, hash_of(c)); }
    if (c->moving_shot) {
        if (game_update(&c->s.g, &c->s.t)) {
            c->moving_shot = false;
            if (c->s.g.last_shooter >= 0) stats_shot(&c->sv, &c->sx, &c->s.g);
            if (game_phase(&c->s.g) == PHASE_FRAME_OVER) stats_game_end(&c->sv, &c->sx, &c->s.g);
            settle(c);
        }
        return;
    }
    net_act_t a;
    if (net_remote(N, &a)) { if (apply(c, &a)) settle(c); return; }
    const int who = actor(c);
    const bool mine = who == -2 ? c->host : net_seat_local(N, who);
    if (!mine || !net_can_act(N)) { c->wait = 0; return; }
    if (c->quit_after) { if (!c->quit_sent) { net_send_quit(N); c->quit_sent = true; } c->ended = true; return; }
    if (c->wait == 0) c->wait = 1 + (int)rnd(20);
    {   /* lining up: tell the other console every frame (the net layer sends only the latest, when idle) */
        const uint8_t w[3] = { 1, (uint8_t)(N->ev >> 8), (uint8_t)N->ev };
        net_send_aim(N, w, 3);
    }
    if (--c->wait > 0) return;
    if (decide(c, &a)) { const bool now = apply(c, &a); net_act(N, &a); if (now) settle(c); }
}

static void console_main(void)
{
    console_t *c = cur;
    net_open(&c->N, c->host);
    for (;;) {
        console_frame(c);
        const uint64_t work_end = c->clock + c->frame_len * (20 + rnd(51)) / 100;
        while (c->clock < work_end) yield();
        while (c->clock < c->next_vbl) { const uint64_t t = c->clock; link_service(&c->L, 8); if (c->clock == t) yield(); }
        c->next_vbl += c->frame_len;
        c->frames++;
    }
}

static char stacks[2][1 << 17];

static void make_saves(save_t *sv, int who)
{
    save_defaults(sv);
    static const uint8_t code[4] = { PB_UP, PB_UP, PB_A, PB_B };
    if (who == 0) { profile_create(sv, 0, "ACE", PK_PERSON, 0, code, 4); profile_create(sv, 3, "ROBO", PK_CPU, 2, code, 4); }
    else          { profile_create(sv, 1, "BOB", PK_PERSON, 0, code, 4); profile_create(sv, 5, "CHIP", PK_CPU, 0, code, 4); }
}

static void seat_pick(net_seat_t *p, const save_t *sv, int slot, bool cpu, uint8_t level)
{
    memset(p, 0, sizeof *p);
    for (int i = 0; i < NET_NAME; i++) p->name[i] = ' ';
    p->save = 0xFF; p->cpu = cpu; p->level = level;
    p->cue = (uint8_t)(10 + level + (cpu ? 4 : 0));        /* a made-up reward cue id: it must reach the other side */
    if (slot >= 0) { memcpy(p->name, sv->prof[slot].name, NET_NAME); p->save = (uint8_t)slot; p->cpu = sv->prof[slot].kind == PK_CPU; p->level = sv->prof[slot].cpu_level; }
}

static void setup(uint32_t seed, uint8_t mode, uint8_t n, uint8_t h, int games)
{
    rng = seed;
    memset(lines, 0, sizeof lines);
    unplugged = false;
    for (int i = 0; i < 2; i++) {
        console_t *c = &C[i];
        memset(c, 0, sizeof *c);
        c->id = i; c->host = i == 0;
        c->frame_len = i ? 1001 : 999;
        c->clock = i ? 4000 + rnd(9000) : 0;
        c->next_vbl = c->clock + c->frame_len;
        c->build = 0xC0FFEE;
        c->mode = mode; c->n = n; c->h = h; c->games_target = games;
        make_saves(&c->sv, i);
        link_init(&c->L, hw_read, hw_set, c);
        net_init(&c->N, &c->L, c->build, c->stage, sizeof c->stage);
        /* the players: host seats ACE / ROBO / CPU..., joiner seats BOB / CHIP / CPU... (all CPU-driven here,
           but marked as people or computers like the real lobby) */
        const int mine = i ? n - h : h;
        for (int k = 0; k < mine; k++) {
            if (k == 0) seat_pick(&c->pick[k], &c->sv, i ? 1 : 0, false, 0);
            else if (k == 1) seat_pick(&c->pick[k], &c->sv, i ? 5 : 3, true, 0);
            else seat_pick(&c->pick[k], &c->sv, -1, true, (uint8_t)rnd(3));
        }
        getcontext(&c->ctx);
        c->ctx.uc_stack.ss_sp = stacks[i]; c->ctx.uc_stack.ss_size = sizeof stacks[i];
        c->ctx.uc_link = &sched_ctx;
        makecontext(&c->ctx, console_main, 0);
    }
}

/* run until both have ended (or `frames` pass); after every frame of either, if both consoles have settled
   the same action, their tables must be identical (unless a desync is being repaired) */
static void run(uint64_t frames)
{
    uint64_t last0 = 0, last1 = 0;
    for (;;) {
        console_t *n = C[0].clock <= C[1].clock ? &C[0] : &C[1];
        if ((C[0].ended && C[1].ended) || (C[0].frames > frames && C[1].frames > frames)) break;
        cur = n; in_console = true;
        swapcontext(&sched_ctx, &n->ctx);
        in_console = false;
        if (C[0].frames != last0 || C[1].frames != last1) {
            last0 = C[0].frames; last1 = C[1].frames;
            const net_t *a = &C[0].N, *b = &C[1].N;
            if (a->st == NS_PLAY && b->st == NS_PLAY && a->settled && b->settled && a->ev == b->ev &&
                !b->resync_wait && a->checked_ev == a->ev && b->checked_ev == b->ev && hash_of(&C[0]) != hash_of(&C[1]) && !b->desyncs)
                C[1].mismatched_tables++;
        }
    }
}

static uint32_t games_played(const save_t *sv, int slot)
{
    uint32_t n = 0;
    for (int m = 0; m < GM_COUNT; m++) n += sv->prof[slot].mode[m].played;
    return n;
}

static void game_case(const char *name, uint32_t seed, uint8_t mode, uint8_t n, uint8_t h, int games)
{
    setup(seed, mode, n, h, games);
    run(400000);
    const console_t *a = &C[0], *b = &C[1];
    printf("  %-28s %3d shots, %2d frames, actions %4u/%4u, winner %d/%d, desyncs %u/%u, frames %llu, watched %u/%u\n", name,
           a->shots, a->games, a->N.ev, b->N.ev, game_winner(&a->s.g), game_winner(&b->s.g),
           (unsigned)a->N.desyncs, (unsigned)b->N.desyncs, (unsigned long long)a->frames, a->aims_got, b->aims_got);
    CHECK(a->started && b->started, "%s: the game never started", name);
    CHECK(a->ended && b->ended && b->N.peer_quit, "%s: did not finish (host ended %d, joiner ended %d)", name, a->ended, b->ended);
    CHECK(a->N.ev == b->N.ev, "%s: the consoles stopped at different actions", name);
    CHECK(hash_of(a) == hash_of(b), "%s: the tables differ at the end", name);
    CHECK(C[1].mismatched_tables == 0 && a->N.desyncs == 0 && b->N.desyncs == 0, "%s: tables differed during the game", name);
    CHECK(a->aims_got > 0 && b->aims_got > 0, "%s: no watching messages arrived (%u/%u)", name, a->aims_got, b->aims_got);
    CHECK(a->aims_stale == 0 && b->aims_stale == 0, "%s: watching messages for another action got through (%u/%u)", name, a->aims_stale, b->aims_stale);
    CHECK(game_phase(&a->s.g) == PHASE_FRAME_OVER && game_winner(&a->s.g) == game_winner(&b->s.g), "%s: different winners", name);
    /* statistics: each console its own saves only */
    CHECK(games_played(&a->sv, 0) == (uint32_t)games && games_played(&b->sv, 1) == (uint32_t)games, "%s: people's saves have %u/%u games, want %d",
          name, games_played(&a->sv, 0), games_played(&b->sv, 1), games);
    CHECK(games_played(&a->sv, 1) == 0 && games_played(&b->sv, 0) == 0, "%s: a console recorded the other's save", name);
    if (n - h >= 2) CHECK(games_played(&b->sv, 5) == (uint32_t)games, "%s: the joiner's CPU save missed games", name);
}

int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    printf("link play, two consoles simulated:\n");
    game_case("9-ball 1+1, 3 frames",          11, GM_NINE, 2, 1, 3);
    game_case("English 8-ball 1+1",            12, GM_ENGLISH, 2, 1, 2);
    game_case("US 8-ball 1+1",                 13, GM_US8, 2, 1, 2);
    game_case("10-ball 1+1",                   14, GM_TEN, 2, 1, 1);
    game_case("cut-throat 1+2",                15, GM_CUTTHROAT, 3, 1, 1);
    game_case("killer 2+2",                    16, GM_KILLER, 4, 2, 1);
    game_case("3-ball 1+3",                    17, GM_THREEBALL, 4, 1, 1);
    game_case("one pocket 1+1",                18, GM_ONEPOCKET, 2, 1, 1);
    game_case("7-ball 1+1",                    19, GM_SEVEN, 2, 1, 2);
    game_case("rotation 1+1",                  24, GM_ROTATION, 2, 1, 1);
    game_case("14.1 straight 1+1",             25, GM_STRAIGHT, 2, 1, 1);

    /* a desync: the joiner's cue ball nudged after action 5; the host's state is sent and taken */
    setup(21, GM_NINE, 2, 1, 2);
    corrupt_joiner_at = 5;
    run(400000);
    printf("  %-28s actions %u/%u, desyncs %u/%u\n", "desync repaired", C[0].N.ev, C[1].N.ev, (unsigned)C[0].N.desyncs, (unsigned)C[1].N.desyncs);
    CHECK(C[0].N.desyncs == 1 && C[1].N.desyncs == 1, "desync: not seen exactly once each");
    CHECK(C[0].ended && C[1].ended && hash_of(&C[0]) == hash_of(&C[1]), "desync: not repaired / game not finished");

    /* the cable pulled for good in the middle of a game: both lose the game */
    setup(22, GM_NINE, 2, 1, 50);
    run(1500);
    unplugged = true;
    run(1500 + NET_LOST_FRAMES + 200);
    printf("  %-28s lost %d/%d\n", "cable pulled for good", C[0].N.lost, C[1].N.lost);
    CHECK(C[0].N.lost && C[1].N.lost && C[0].ended && C[1].ended, "cable pulled: the game did not end on both");

    /* different builds: they link but never get past the lobby */
    setup(23, GM_NINE, 2, 1, 1);
    C[1].build = 0xBADBAD; net_init(&C[1].N, &C[1].L, C[1].build, C[1].stage, sizeof C[1].stage);
    run(900);
    printf("  %-28s build_bad %d/%d started %d/%d\n", "different builds", C[0].N.build_bad, C[1].N.build_bad, C[0].started, C[1].started);
    CHECK(C[0].N.build_bad && C[1].N.build_bad && !C[0].started && !C[1].started, "different builds: not refused");

    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
