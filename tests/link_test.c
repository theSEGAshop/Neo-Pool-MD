/* link_test.c - two consoles joined by the link cable, simulated (src/link.c):   make -C tests link
 *
 * Each console runs as a coroutine with its own clock (one tick per line access) and its own video frame
 * length (slightly different, so they drift): every frame it works for 20-70% of the frame, then polls the
 * link until the next frame, as the console does (link_idle).
 * The cable: D0-D3 shared and wired-AND, each strobe going to the other console; a line that is let go
 * rises after a random few ticks (pull-up and cable capacitance). Cases: normal play, bit errors on the
 * bus, the cable pulled out and put back, one console leaving, both set to HOST. */
#define _XOPEN_SOURCE 700
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include "link.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t rng = 1;
static uint32_t rnd(uint32_t n) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng % n; }

/* ---- the cable: 4 bus lines + strobe A->B + strobe B->A ---- */
typedef struct { bool low[2]; uint64_t released; uint8_t rise; } line_t;
static line_t lines[6];               /* 0-3 bus, 4 = A's strobe (B reads it), 5 = B's strobe (A reads it) */
static bool unplugged;
static int noise_ppm;                 /* chance per read of a glitch: one bus bit wrong for a while */
static uint64_t glitch_until; static uint8_t glitch_bit;

typedef struct console {
    int id;
    link_t L;
    ucontext_t ctx;
    uint64_t clock, frame_len, next_vbl;
    uint64_t frames;
    bool running, stopped;
    /* the test's traffic */
    uint32_t sent, got, bad, gaps;
    uint32_t expect;
    uint64_t connected_at;
    bool host;
} console_t;
static console_t C[2];
static ucontext_t sched_ctx;
static console_t *cur;

static bool in_console;              /* link_init runs outside the coroutines: no yielding there */
static void yield(void) { if (!in_console) return; cur->clock++; swapcontext(&cur->ctx, &sched_ctx); }

static int level(int i, int me, uint64_t t)
{
    line_t *ln = &lines[i];
    if (unplugged) {                                   /* each side sees only its own pull */
        if (i < 4) return !ln->low[me];
        return 1;                                      /* the other's strobe: nothing there, pulled up */
    }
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
    /* a single wrong read is filtered by the settle check; a glitch that lasts beats it, so the CRC is tested */
    if (noise_ppm && (int)rnd(1000000) < noise_ppm) { glitch_until = c->clock + 10 + rnd(40); glitch_bit = (uint8_t)(1u << rnd(4)); }
    if (c->clock < glitch_until) v ^= glitch_bit;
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

/* the test's packets: [counter 4 bytes][len][data...], data from the counter */
static uint8_t pat(uint32_t n, int i) { return (uint8_t)(n * 31 + i * 7 + (n >> 8)); }

static void console_main(void)
{
    console_t *c = cur;
    link_start(&c->L, c->host);
    while (!c->stopped) {
        link_frame(&c->L);
        if (link_connected(&c->L)) {
            if (!c->connected_at) c->connected_at = c->frames;
            uint8_t b[LINK_MAX];
            int n;
            while ((n = link_recv(&c->L, b)) >= 0) {
                const uint32_t k = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
                bool ok = n >= 5 && b[4] == n;
                for (int i = 5; ok && i < n; i++) ok = b[i] == pat(k, i);
                if (!ok) c->bad++;
                else { if (k != c->expect) c->gaps++; c->expect = k + 1; c->got++; }
            }
            if (link_can_send(&c->L)) {
                const uint8_t len = (uint8_t)(5 + rnd(LINK_MAX - 4));
                b[0] = (uint8_t)(c->sent >> 24); b[1] = (uint8_t)(c->sent >> 16); b[2] = (uint8_t)(c->sent >> 8); b[3] = (uint8_t)c->sent;
                b[4] = len;
                for (int i = 5; i < len; i++) b[i] = pat(c->sent, i);
                if (link_send(&c->L, b, len)) c->sent++;
            }
        }
        /* the game's work: 20-70% of the frame; then, as on the console, the link is serviced while
           waiting for the next video frame (link_idle polls until the VDP's vblank flag) */
        const uint64_t work_end = c->clock + c->frame_len * (20 + rnd(51)) / 100;
        while (c->clock < work_end) yield();
        while (c->clock < c->next_vbl) { const uint64_t t = c->clock; link_service(&c->L, 8); if (c->clock == t) yield(); }
        c->next_vbl += c->frame_len;
        c->frames++;
    }
    link_stop(&c->L);
    c->running = false;
    for (;;) yield();
}

static char stacks[2][1 << 16];

static void setup(uint32_t seed, bool host_a, bool host_b, uint64_t start_b)
{
    rng = seed;
    memset(lines, 0, sizeof lines);
    unplugged = false; noise_ppm = 0; glitch_until = 0;
    for (int i = 0; i < 2; i++) {
        console_t *c = &C[i];
        memset(c, 0, sizeof *c);
        c->id = i;
        c->host = i ? host_b : host_a;
        c->frame_len = i ? 3001 : 2999;                       /* the two crystals differ a little */
        c->clock = i ? start_b : 0;
        c->next_vbl = c->clock + c->frame_len;
        c->running = true;
        link_init(&c->L, hw_read, hw_set, c);
        getcontext(&c->ctx);
        c->ctx.uc_stack.ss_sp = stacks[i]; c->ctx.uc_stack.ss_size = sizeof stacks[i];
        c->ctx.uc_link = &sched_ctx;
        makecontext(&c->ctx, console_main, 0);
    }
}

/* run until both consoles have reached `frames` video frames */
static void run(uint64_t frames, void (*each)(uint64_t))
{
    for (;;) {
        console_t *n = C[0].clock <= C[1].clock ? &C[0] : &C[1];
        if ((C[0].frames >= frames || C[0].stopped) && (C[1].frames >= frames || C[1].stopped)) break;
        if (each) each(n->frames);
        cur = n; in_console = true;
        swapcontext(&sched_ctx, &n->ctx);
        in_console = false;
    }
}

static void report(const char *name)
{
    printf("  %-26s A: sent %5u got %5u   B: sent %5u got %5u   bad frames %u/%u  resyncs %u/%u  connected at %u/%u\n", name,
           C[0].sent, C[0].got, C[1].sent, C[1].got, (unsigned)C[0].L.frames_bad, (unsigned)C[1].L.frames_bad,
           (unsigned)C[0].L.resyncs, (unsigned)C[1].L.resyncs, (unsigned)C[0].connected_at, (unsigned)C[1].connected_at);
}

static uint64_t unplug_from, unplug_to;
static void cable(uint64_t f) { unplugged = f >= unplug_from && f < unplug_to; }

int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    printf("link cable, simulated:\n");
    /* 1: normal, B switched on later; a few seeds */
    for (uint32_t s = 1; s <= 6; s++) {
        setup(s * 7919, true, false, s * 12345);
        run(600, 0);
        char nm[40]; snprintf(nm, sizeof nm, "normal, seed %u", s);
        report(nm);
        CHECK(C[0].connected_at && C[0].connected_at < 120 && C[1].connected_at && C[1].connected_at < 120, "seed %u: slow to connect", s);
        CHECK(C[0].bad == 0 && C[1].bad == 0 && C[0].gaps == 0 && C[1].gaps == 0, "seed %u: bad or missing packets", s);
        CHECK(C[0].got > 60 && C[1].got > 60, "seed %u: too few packets (%u, %u)", s, C[0].got, C[1].got);
        CHECK(C[0].L.resyncs == 0 && C[1].L.resyncs == 0, "seed %u: resyncs", s);
        CHECK(C[0].got + 1 >= C[1].sent && C[1].got + 1 >= C[0].sent, "seed %u: packets lost", s);
    }
    /* 2: heavy glitches on the bus (about 1 frame in 3 corrupted): the CRC must catch every one, nothing wrong
       or repeated is delivered, and the link keeps going (slowly, reconnecting when a length byte is hit) */
    setup(4242, false, true, 777);
    noise_ppm = 400;
    run(900, 0);
    report("bus noise");
    CHECK(C[0].bad == 0 && C[1].bad == 0, "noise: a corrupted packet got through");
    CHECK(C[0].L.frames_bad + C[1].L.frames_bad > 0, "noise: no errors seen (test not working)");
    CHECK(C[0].got > 10 && C[1].got > 10, "noise: link stopped working (%u, %u)", C[0].got, C[1].got);
    CHECK(C[0].gaps == 0 && C[1].gaps == 0, "noise: packets lost over a reconnect (%u, %u)", C[0].gaps, C[1].gaps);
    /* 3: the cable out for 3 seconds and back in */
    setup(99, true, false, 500);
    unplug_from = 200; unplug_to = 380;
    run(800, cable);
    report("cable out and back in");
    CHECK(C[0].L.resyncs >= 1 && C[1].L.resyncs >= 1, "unplug: not noticed");
    CHECK(C[0].bad == 0 && C[1].bad == 0, "unplug: bad packets");
    CHECK(link_connected(&C[0].L) && link_connected(&C[1].L), "unplug: not connected again");
    CHECK(C[0].gaps == 0 && C[1].gaps == 0, "unplug: packets lost or repeated over the reconnect (%u, %u)", C[0].gaps, C[1].gaps);
    /* 4: both set to HOST: nothing happens, nothing breaks */
    setup(5, true, true, 0);
    run(300, 0);
    report("both HOST");
    CHECK(!link_connected(&C[0].L) && !link_connected(&C[1].L) && C[0].got == 0 && C[1].got == 0, "two hosts connected");
    /* 5: B leaves the link screen: A notices within the timeout */
    setup(31337, false, true, 100);
    run(300, 0);
    C[1].stopped = true;
    run(300 + 2 * LINK_TIMEOUT + 10, 0);
    report("B leaves");
    CHECK(!link_connected(&C[0].L), "leave: A still thinks it is connected");
    printf("bytes per frame (normal): about %u each way\n", (unsigned)(C[0].L.bytes / (C[0].frames ? C[0].frames : 1)));
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
