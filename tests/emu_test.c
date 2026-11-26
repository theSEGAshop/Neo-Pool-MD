/* emu_test.c - two copies of the browser emulator (adapter/emu: Genesis Plus GX with the link adapter in
 * port 2) play LINK PLAY against each other through a simulated message server that delays, loses and
 * repeats messages. Each runs the real game ROM. The emulator keeps its state in globals, so the test
 * loads the same shared library twice under two names (dlopen), which gives two independent consoles.
 *
 * Build and run (from the repository's top folder; needs gcc, zlib and git; the ROM's symbol.txt must be
 * next to it, for the game's variables):
 *   sh adapter/emu/build.sh native
 *   cc -O1 -o tests/emu_test tests/emu_test.c -ldl
 *   tests/emu_test adapter/emu/out/npl_emu.so out/rom.bin [screenshots-folder]
 *
 * It checks: both reach the LINK PLAY lobby; the adapters connect (status 3); the host picks a CPU for its
 * seat, the joiner too, both press START and the game starts on both (netplay); a minute of play stays
 * linked on both; then the joiner's messages stop reaching the host (its internet fails one way): both
 * consoles show the link lost (not counted) and go back to the menu. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <dlfcn.h>

/* addresses from the ROM's symbol.txt (looked up at start) */
static uint32_t A_SCREEN, A_NETPLAY;

typedef struct {
    void *h;
    int (*load)(const uint8_t *, int, int);
    int (*frame)(int, uint32_t);
    const uint8_t *(*video)(void);
    int (*w)(void), (*hgt)(void);
    uint8_t (*ram)(uint32_t);
    void (*room)(int, int, uint32_t);
    void (*in)(const char *, const uint8_t *, int);
    int (*status)(void);
    void (*set_out)(int (*)(const uint8_t *, int));
    const char *id;
} emu_t;

static int pass, fail;
static void check(int ok, const char *what) { if (ok) pass++; else { fail++; printf("FAIL: %s\n", what); } }

static void *sym(void *h, const char *n)
{
    void *p = dlsym(h, n);
    if (!p) { fprintf(stderr, "missing %s\n", n); exit(2); }
    return p;
}

static void open_emu(emu_t *e, const char *lib, const char *copy, const char *id)
{
    char cmd[512];
    snprintf(cmd, sizeof cmd, "cp '%s' '%s'", lib, copy);
    if (system(cmd)) exit(2);
    e->h = dlopen(copy, RTLD_NOW | RTLD_LOCAL);
    if (!e->h) { fprintf(stderr, "%s\n", dlerror()); exit(2); }
    e->load = sym(e->h, "emu_load"); e->frame = sym(e->h, "emu_frame"); e->video = sym(e->h, "emu_video");
    e->w = sym(e->h, "emu_width"); e->hgt = sym(e->h, "emu_height"); e->ram = sym(e->h, "emu_ram");
    e->room = sym(e->h, "emu_room"); e->in = sym(e->h, "emu_in"); e->status = sym(e->h, "emu_link_status");
    e->set_out = sym(e->h, "emu_set_out");
    e->id = id;
}

/* ---- the message server: each message is delivered to the other emulator after a delay, sometimes
 * lost or repeated ---- */
#define QMAX 4096
typedef struct { int to, at, n; char from[9]; uint8_t m[256]; } msg_t;
static msg_t q[QMAX]; static int qn;
static int frame_no, cut_b;
static uint32_t rng = 12345;
static uint32_t rnd(void) { rng = rng * 1103515245u + 12345u; return (rng >> 8) & 0xFFFF; }
static emu_t E[2];

static void post(int from, const uint8_t *m, int n)
{
    if (from == 1 && cut_b) return;                    /* B's browser has closed */
    int copies = (rnd() % 100) < 3 ? 2 : 1;
    if ((rnd() % 100) < 5) copies = 0;                 /* lost */
    for (int c = 0; c < copies && qn < QMAX && n <= 256; c++) {
        msg_t *x = &q[qn++];
        x->to = 1 - from; x->at = frame_no + 3 + (int)(rnd() % 6); x->n = n;
        memcpy(x->from, E[from].id, 9); memcpy(x->m, m, n);
    }
}
static int out_a(const uint8_t *m, int n) { post(0, m, n); return 1; }
static int out_b(const uint8_t *m, int n) { post(1, m, n); return 1; }

static void deliver(void)
{
    int k = 0;
    for (int i = 0; i < qn; i++) {
        if (q[i].at <= frame_no) E[q[i].to].in(q[i].from, q[i].m, q[i].n);
        else q[k++] = q[i];
    }
    qn = k;
}

static uint8_t screen_of(emu_t *e) { return e->ram(A_SCREEN + 3); }   /* an enum: 4 bytes, big-endian */
static uint8_t netplay_of(emu_t *e) { return e->ram(A_NETPLAY); }

static int pad[2];
static void step(int frames)
{
    for (int f = 0; f < frames; f++) {
        const uint32_t now = (uint32_t)(frame_no * 1000 / 60);
        deliver();
        E[0].frame(pad[0], now);
        E[1].frame(pad[1], now);
        frame_no++;
    }
}
static void press(int who, int bits) { pad[who] = bits; step(3); pad[who] = 0; step(12); }

static const char *shots;
static void shot(const char *name)
{
    if (!shots) return;
    for (int k = 0; k < 2; k++) {
        char fn[512]; snprintf(fn, sizeof fn, "%s/%s_%c.ppm", shots, name, 'a' + k);
        FILE *f = fopen(fn, "wb"); if (!f) return;
        const int w = E[k].w(), h = E[k].hgt(); const uint8_t *v = E[k].video();
        fprintf(f, "P6 %d %d 255\n", w, h);
        for (int i = 0; i < w * h; i++) fwrite(v + i * 4, 1, 3, f);
        fclose(f);
    }
}

static int wait_until(int (*cond)(void), int max)
{
    for (int i = 0; i < max; i++) { if (cond()) return 1; step(1); }
    return cond();
}
static int both_lobby(void) { return screen_of(&E[0]) == 15 && screen_of(&E[1]) == 15; }
static int both_linked(void) { return E[0].status() == 3 && E[1].status() == 3; }
static void show(const char *what)
{
    if (!getenv("DBG")) return;
    printf("%-10s frame %5d  screen %2d/%2d  netplay %d/%d  adapter %d/%d\n", what, frame_no, screen_of(&E[0]),
           screen_of(&E[1]), netplay_of(&E[0]), netplay_of(&E[1]), E[0].status(), E[1].status());
}
static int both_playing(void) { return netplay_of(&E[0]) && netplay_of(&E[1]); }
static int both_stopped(void) { return !netplay_of(&E[0]) && !netplay_of(&E[1]); }

static uint32_t lookup(const char *symfile, const char *name)
{
    FILE *f = fopen(symfile, "r"); char line[256];
    if (!f) { fprintf(stderr, "no %s\n", symfile); exit(2); }
    while (fgets(line, sizeof line, f)) {
        unsigned long a; char t[8], n[200];
        if (sscanf(line, "%lx %7s %199s", &a, t, n) == 3 && (strcmp(n, name) == 0 || (strncmp(n, name, strlen(name)) == 0 && n[strlen(name)] == '.'))) {
            fclose(f); return (uint32_t)a;
        }
    }
    fclose(f); fprintf(stderr, "no symbol %s\n", name); exit(2);
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: emu_test npl_emu.so rom.bin [shots-dir]\n"); return 2; }
    shots = argc > 3 ? argv[3] : NULL;
    char symfile[512]; snprintf(symfile, sizeof symfile, "%s", argv[2]);
    char *slash = strrchr(symfile, '/'); snprintf(slash ? slash + 1 : symfile, 64, "symbol.txt");
    A_SCREEN = lookup(symfile, "screen"); A_NETPLAY = lookup(symfile, "netplay");

    static uint8_t rom[4 << 20];
    FILE *f = fopen(argv[2], "rb"); if (!f) { perror(argv[2]); return 2; }
    const int n = (int)fread(rom, 1, sizeof rom, f); fclose(f);

    open_emu(&E[0], argv[1], "/tmp/npl_emu_a.so", "aaaa0001");
    open_emu(&E[1], argv[1], "/tmp/npl_emu_b.so", "bbbb0002");
    E[0].set_out(out_a); E[1].set_out(out_b);
    check(E[0].load(rom, n, 48000) && E[1].load(rom, n, 48000), "both emulators load the ROM");

    /* the page pairs them into a room */
    E[0].room(1, 0x1111, 0); E[1].room(1, 0x2222, 0);

    /* power on, splash, title; Options (C), down to LINK PLAY, A */
    step(600);
    for (int k = 0; k < 2; k++) press(k, 0x80);       /* START: past the title */
    step(60);
    for (int k = 0; k < 2; k++) { press(k, 0x20); press(k, 0x02); press(k, 0x02); press(k, 0x40); }
    check(wait_until(both_lobby, 900), "both reach the LINK PLAY lobby");
    step(60);
    press(1, 0x08);                                    /* B: RIGHT = JOIN */
    shot("1_lobby"); show("lobby");
    check(wait_until(both_linked, 600), "the two link adapters connect both consoles");
    step(120);
    shot("2_connected"); show("connected");

    /* host: its seat (row 2) -> CPU PRO, START; joiner: its seat (row 0) -> CPU PRO, START */
    press(0, 0x02); press(0, 0x02); press(0, 0x04); press(0, 0x80);
    press(1, 0x04); press(1, 0x80);
    check(wait_until(both_playing, 900), "the game starts on both consoles");
    step(60);
    shot("3_game"); show("game");

    int ok = 1;
    for (int s = 0; s < 60 && ok; s++) { step(60); ok = both_playing() && both_linked(); }
    check(ok, "a minute of play, still linked on both");
    shot("4_minute"); show("minute");

    /* B's browser closes: no more messages from it */
    cut_b = 1;
    step(60 * 25);                                     /* the adapters notice (9 s), the consoles' link (5 s) */
    shot("5_lost"); show("lost");
    press(0, 0x40); press(1, 0x40);                    /* "LINK LOST - NOT COUNTED. A: MENU" on both */
    check(wait_until(both_stopped, 120), "both consoles show the link lost and go back to the menu");
    shot("6_menu"); show("menu");

    printf("emu_test: %d passed, %d failed (%d frames)\n", pass, fail, frame_no);
    return fail ? 1 : 0;
}
