/* adapter_test.c - two consoles play over the internet through two link adapters (adapter/bridge.c) and the
 * message server, simulated: console A - cable - adapter A - server - adapter B - cable - console B. The
 * server is a bad one on purpose: it loses 5% of the messages, repeats 3%, and delivers them 2-8 frames
 * later in any order, so the adapters' numbered, acknowledged channel (adapter/chan.c) has work to do.
 *   cc -O2 -std=gnu11 -I../src -o adapter_test adapter_test.c ../adapter/chan.c ../adapter/bridge.c ../src/net.c ../src/link.c \
 *      ../src/stats.c ../src/modes.c ../src/rules.c ../src/physics.c ../src/cpu.c ../src/aim.c
 * The consoles run exactly as in net_test.c (lobby, then the game, CPUs in their seats); each adapter
 * polls its cable all the time and runs bridge_frame 60 times a second, like the Pico's core 1. Checked:
 * whole games with identical tables, statistics per console, the consoles meeting late, both set to
 * HOST (never linked), and the relay dropping mid-game (lost on both, not counted). */
#define _XOPEN_SOURCE 700
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include <stdint.h>
#include "net.h"
#include "../adapter/bridge.h"
#include "../adapter/chan.h"
#include "stats.h"
#include "cpu.h"

void np_sram_read(uint16_t off, uint8_t *dst, uint16_t n) { (void)off; memset(dst, 0xFF, n); }
void np_sram_write(uint16_t off, const uint8_t *src, uint16_t n) { (void)off; (void)src; (void)n; }

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t rng = 1;
static uint32_t rnd(uint32_t n) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng % n; }

/* ---- the cable (as in link_test.c) ---- */
typedef struct { bool low[2]; uint64_t released; uint32_t rise; } line_t;
static line_t lines[2][6];            /* cable 0: console A - adapter A; cable 1: console B - adapter B */
static bool unplugged;
static bool one_way;                  /* cable 0: the adapter's pulls never reach console A (its read side works) */

typedef struct {
    game_t g; table_t t; uint8_t breaker;
} gstate_t;

typedef struct console {
    int id;                           /* 0, 1 consoles; 2, 3 adapters */
    int cable, side;                  /* the cable it's on, and which end */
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
    int games, games_target, shots;
    bool started, quit_after, quit_sent, ended;
    uint32_t mismatched_tables;       /* compared with the other console after each settle */
    /* the lobby choices the test makes */
    uint8_t mode, n, h;
    net_seat_t pick[GM_MAX_PLAYERS];
} console_t;
static console_t C[4];
static ucontext_t sched_ctx;
static console_t *cur;
static bool in_console;
static int corrupt_joiner_at = -1;    /* make the joiner's table differ after this action (a desync) */

/* time: a console's read of its port takes S ticks, an adapter's AR ticks. S = AR = 1 is the old test (an adapter
   as slow as a console); a Pico 2 W reads its pins ~50-100 times faster than a Mega Drive (S = 60, AR = 1). A
   released line rises within RISE ticks (pull-ups and cable). */
static uint32_t S = 1, AR = 1, RISE = 6;
static void yield(void) { if (!in_console) return; cur->clock += cur->id < 2 ? S : AR; swapcontext(&cur->ctx, &sched_ctx); }

static int level(int cab, int i, int me, uint64_t t)
{
    line_t *ln = &lines[cab][i];
    if (unplugged) return i < 4 ? !ln->low[me] : 1;
    if (one_way && cab == 0 && me == 0) { if (ln->low[0]) return 0; }
    else if (ln->low[0] || ln->low[1]) return 0;
    return t >= ln->released + ln->rise;
}
static uint8_t hw_read(void *p)
{
    console_t *c = p;
    yield();
    uint8_t v = 0;
    for (int i = 0; i < 4; i++) v |= (uint8_t)(level(c->cable, i, c->side, c->clock) << i);
    v |= (uint8_t)(level(c->cable, c->side ? 4 : 5, c->side, c->clock) << 4);
    return v;
}
static void pull(int cab, int i, int me, bool low, uint64_t t)
{
    line_t *ln = &lines[cab][i];
    if (ln->low[me] == low) return;
    ln->low[me] = low;
    if (!low) { ln->released = t; ln->rise = 1 + rnd(RISE); }
}
static void hw_set(void *p, uint8_t low)
{
    console_t *c = p;
    yield();
    for (int i = 0; i < 4; i++) pull(c->cable, i, c->side, (low >> i) & 1, c->clock);
    pull(c->cable, c->side ? 5 : 4, c->side, (low >> 4) & 1, c->clock);
}

/* ---- the adapters and the relay: frames between them arrive 2-8 frames later (internet delay) ---- */
typedef struct { uint64_t at; uint8_t n; uint8_t f[LINK_MAX + 10]; } rframe_t;
static rframe_t inbox[2][512]; static int in_n[2];
static bool relay_ok = true;          /* the server connection (false: dropped) */
static bridge_t B[2];
static chan_t CH[2];
static uint32_t lost_msgs, dup_msgs;
static uint64_t adapter_start[2];      /* when each adapter reaches the relay */
static void deliver(int to, const uint8_t *f, uint16_t n, uint64_t now)
{
    if (rnd(100) < 5) { lost_msgs++; return; }        /* lost */
    for (int copies = rnd(100) < 3 ? 2 : 1; copies--; ) {
        if (in_n[to] >= 512 || n > sizeof inbox[0][0].f) return;
        if (copies) dup_msgs++;
        rframe_t *r = &inbox[to][in_n[to]++];
        r->at = now + (2000 + rnd(6000)) * S; r->n = (uint8_t)n; memcpy(r->f, f, n);   /* any order */
    }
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

static void start_game(console_t *c)
{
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
    if (--c->wait > 0) return;
    if (decide(c, &a)) { const bool now = apply(c, &a); net_act(N, &a); if (now) settle(c); }
}

static uint64_t console_start[2];   /* when each console reaches its LINK PLAY screen */

static void console_main(void)
{
    console_t *c = cur;
    while (c->clock < console_start[c->id]) yield();   /* not on the link screen yet */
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

/* ---- the message server: each adapter's messages go to the other's room subscription ---- */
static bool joined[2];
static const char *adapter_id[2] = { "A1B2C3D4", "E5F60718" };
static bool server_out(void *ctx, const uint8_t *m, uint16_t n)
{
    const int a = (int)(intptr_t)ctx;
    if (joined[a] && joined[1 - a]) deliver(1 - a, m, n, C[2 + a].clock);
    return true;                                       /* the server takes it (and may lose it) */
}
static bool bridge_out(void *ctx, const uint8_t *f, uint16_t n) { return chan_from_bridge((chan_t *)ctx, f, n); }
static uint32_t ms_of(uint64_t clock) { return (uint32_t)(clock * 1667 / (100000ull * S)); }   /* 1000 ticks = 16.67 ms */

static void adapter_main(void)
{
    console_t *c = cur;
    const int a = c->id - 2;
    bridge_init(&B[a], hw_read, hw_set, c, bridge_out, &CH[a]);
    if (S > 1) bridge_set_timing(&B[a], (uint16_t)(S * 11 / 2 / AR), (uint8_t)(S / 5 / AR));   /* as the Pico: 60 us, 2 us */
    chan_init(&CH[a], &B[a], server_out, (void *)(intptr_t)a);
    bool up = false;
    uint64_t next = c->clock + 1000 * S;
    for (;;) {
        const bool want = relay_ok && c->clock >= adapter_start[a];
        if (want != up) {
            up = want; joined[a] = up;
            if (!up) in_n[a] = 0;
            chan_up(&CH[a], up, (uint16_t)rnd(65536), ms_of(c->clock));
        }
        for (int k = 0; k < in_n[a]; ) {               /* whatever has arrived, in whatever order */
            if (inbox[a][k].at > c->clock) { k++; continue; }
            rframe_t f = inbox[a][k];
            memmove(&inbox[a][k], &inbox[a][k + 1], sizeof inbox[a][0] * (size_t)(in_n[a] - k - 1)); in_n[a]--;
            chan_in(&CH[a], adapter_id[1 - a], f.f, f.n);
        }
        chan_tick(&CH[a], ms_of(c->clock));
        const uint64_t t = c->clock;
        bridge_service(&B[a], 8);
        if (c->clock == t) yield();
        if (c->clock >= next) { next += 1000 * S; bridge_frame(&B[a]); c->frames++; }
    }
}

static char stacks[4][1 << 17];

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
    if (slot >= 0) { memcpy(p->name, sv->prof[slot].name, NET_NAME); p->save = (uint8_t)slot; p->cpu = sv->prof[slot].kind == PK_CPU; p->level = sv->prof[slot].cpu_level; }
}

static void setup(uint32_t seed, uint8_t mode, uint8_t n, uint8_t h, int games)
{
    rng = seed;
    memset(lines, 0, sizeof lines);
    unplugged = false; one_way = false; relay_ok = true;
    in_n[0] = in_n[1] = 0; joined[0] = joined[1] = false; lost_msgs = dup_msgs = 0;
    console_start[0] = console_start[1] = 0;
    adapter_start[0] = 2000 * S; adapter_start[1] = 30000 * S;  /* the adapters reach the relay at different times */
    for (int i = 2; i < 4; i++) {                       /* the adapters: the other end of each cable */
        console_t *c = &C[i];
        memset(c, 0, sizeof *c);
        c->id = i; c->cable = i - 2; c->side = 1;
        c->clock = rnd(5000) * S;
        getcontext(&c->ctx);
        c->ctx.uc_stack.ss_sp = stacks[i]; c->ctx.uc_stack.ss_size = sizeof stacks[i];
        c->ctx.uc_link = &sched_ctx;
        makecontext(&c->ctx, adapter_main, 0);
    }
    for (int i = 0; i < 2; i++) {
        console_t *c = &C[i];
        memset(c, 0, sizeof *c);
        c->id = i; c->host = i == 0; c->cable = i; c->side = 0;
        c->frame_len = (i ? 1001 : 999) * S;
        c->clock = i ? (4000 + rnd(9000)) * S : 0;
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
        console_t *n = &C[0];
        for (int i = 1; i < 4; i++) if (C[i].clock < n->clock) n = &C[i];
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
    printf("  %-28s %3d shots, %2d frames, actions %4u/%4u, winner %d/%d, desyncs %u/%u, frames %llu\n", name,
           a->shots, a->games, a->N.ev, b->N.ev, game_winner(&a->s.g), game_winner(&b->s.g),
           (unsigned)a->N.desyncs, (unsigned)b->N.desyncs, (unsigned long long)a->frames);
    CHECK(a->started && b->started, "%s: the game never started", name);
    CHECK(a->ended && b->ended && b->N.peer_quit, "%s: did not finish (host ended %d, joiner ended %d)", name, a->ended, b->ended);
    CHECK(a->N.ev == b->N.ev, "%s: the consoles stopped at different actions", name);
    CHECK(hash_of(a) == hash_of(b), "%s: the tables differ at the end", name);
    CHECK(C[1].mismatched_tables == 0 && a->N.desyncs == 0 && b->N.desyncs == 0, "%s: tables differed during the game", name);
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
    printf("link play through two adapters and a bad message server, simulated:\n");
    game_case("9-ball 1+1",                    31, GM_NINE, 2, 1, 1);
    game_case("killer 2+2",                    32, GM_KILLER, 4, 2, 1);
    printf("    server lost %u messages and repeated %u; adapters resent %u/%u, ignored %u/%u repeats\n",
           (unsigned)lost_msgs, (unsigned)dup_msgs, (unsigned)CH[0].resent, (unsigned)CH[1].resent, (unsigned)CH[0].dups, (unsigned)CH[1].dups);
    CHECK(lost_msgs > 0 && dup_msgs > 0, "the bad server did not misbehave (test not working)");

    /* console B reaches its link screen 20 seconds after A: they meet then */
    setup(33, GM_NINE, 2, 1, 1);
    console_start[1] = 1200 * 1000;
    run(400000);
    printf("  %-28s started %d/%d ended %d/%d same table %d\n", "B arrives 20 s late", C[0].started, C[1].started,
           C[0].ended, C[1].ended, hash_of(&C[0]) == hash_of(&C[1]));
    CHECK(C[0].started && C[1].started && C[0].ended && C[1].ended && hash_of(&C[0]) == hash_of(&C[1]), "late: did not play");

    /* both consoles set to HOST: the adapters never connect them */
    setup(34, GM_NINE, 2, 1, 1);
    C[1].host = true;
    run(1500);
    printf("  %-28s connected %d/%d, adapters armed %d/%d\n", "both HOST", net_connected(&C[0].N), net_connected(&C[1].N), B[0].armed, B[1].armed);
    CHECK(!net_connected(&C[0].N) && !net_connected(&C[1].N) && !B[0].armed && !B[1].armed, "both HOST: linked anyway");

    /* Daniel's hardware log (Dec 2026): console HOST, adapter armed and stuck in READY with its lines at 0010
       (D0 the console's, D1+D3 its own, D2 high: the console never got ready), no restarts, packets from the
       other adapter piling up. Exactly what happens when the adapter's pulls don't reach its console: the
       adapter saw the console's D0 (so it is armed and READY), the console never sees D1 and stays in BEACON. */
    setup(40, GM_NINE, 2, 1, 1);
    one_way = true;
    run(900);
    {
        const uint8_t seen = (uint8_t)(level(0, 0, 1, ~0ull) | level(0, 1, 1, ~0ull) << 1 | level(0, 2, 1, ~0ull) << 2 | level(0, 3, 1, ~0ull) << 3);
        printf("  %-28s adapter A armed %d state %d lines %d%d%d%d restarts %u, console A state %d, status %u\n", "adapter's pulls lost",
               B[0].armed, B[0].L.state, seen & 1, (seen >> 1) & 1, (seen >> 2) & 1, (seen >> 3) & 1, (unsigned)B[0].L.resyncs, C[0].L.state, bridge_status(&B[0]));
        CHECK(B[0].armed && B[0].L.state == LK_READY && C[0].L.state == LK_BEACON && seen == 0x04 && B[0].L.resyncs == 0 && bridge_status(&B[0]) == 2,
              "adapter's pulls lost: not the hardware log's state");
    }

    /* the server connection drops in the middle of a game: lost on both, nothing counted */
    setup(35, GM_NINE, 2, 1, 50);
    run(2500);
    const bool playing = C[0].started && C[1].started && !C[0].ended;
    relay_ok = false;
    run(2500 + NET_LOST_FRAMES + 400);
    printf("  %-28s playing %d, lost %d/%d\n", "server drops mid-game", playing, C[0].N.lost, C[1].N.lost);
    CHECK(playing && C[0].N.lost && C[1].N.lost && C[0].ended && C[1].ended, "relay drop: the game did not end on both");
    CHECK(games_played(&C[0].sv, 0) == 0 && games_played(&C[1].sv, 1) == 0, "relay drop: a lost game was counted");

    /* a fast adapter (a Pico 2 W reads its pins ~60 times as often as the Mega Drive does: S = 60 ticks a console
       read, ~11 us) with lines that take up to RISE ticks to rise once let go: the consoles must still link
       through it. Without bridge_set_timing (12 reads = ~2 us of settling) this stalled at status 2 from a rise
       of ~3 console reads (180 ticks): the adapter read nibbles before released lines had risen, every frame
       failed its CRC and the link went back to BEACON over and over. */
    {
        static const uint32_t rises[] = { 60, 300 };
        for (unsigned k = 0; k < sizeof rises / sizeof rises[0]; k++) {
            S = 60; AR = 1; RISE = rises[k];
            setup(36 + k, GM_NINE, 2, 1, 1);
            run(700);
            const link_t *la = &B[0].L, *lb = &B[1].L;
            printf("  fast adapter, rise %3u: connected %d/%d, adapter links ok %u/%u bad %u/%u resyncs %u/%u, status %u/%u\n",
                   (unsigned)RISE, net_connected(&C[0].N), net_connected(&C[1].N), (unsigned)la->frames_ok, (unsigned)lb->frames_ok,
                   (unsigned)la->frames_bad, (unsigned)lb->frames_bad, (unsigned)la->resyncs, (unsigned)lb->resyncs,
                   bridge_status(&B[0]), bridge_status(&B[1]));
            CHECK(net_connected(&C[0].N) && net_connected(&C[1].N) && bridge_status(&B[0]) == 3 && bridge_status(&B[1]) == 3,
                  "fast adapter (rise %u): the consoles did not link", (unsigned)RISE);
        }
        S = 1; AR = 1; RISE = 6;
    }

    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
