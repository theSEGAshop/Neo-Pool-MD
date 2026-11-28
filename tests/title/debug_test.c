/* Host test for DEBUG MODE (src/title.c): the code, LINK TEST, the computer in the first seat */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../../src/title.c"
#include "../../src/link.c"
#include "../../src/net.c"
/* port 2 with nothing plugged in: every line pulled up */
link_t md_link;
net_t md_net;
u8 md_net_stage[NET_STATE_BYTES];
static bool link_open;
static uint8_t no_cable_read(void *c) { (void)c; return 0x1F; }
static void no_cable_set(void *c, uint8_t low) { (void)c; (void)low; }
void link_md_open(void) { link_init(&md_link, no_cable_read, no_cable_set, 0); link_open = TRUE; }
void link_md_close(void) { link_stop(&md_link); link_open = FALSE; }
bool link_md_active(void) { return link_open; }
void link_md_idle(void) {}
uint8_t link_md_lines(void) { return 0x1F; }
static bool pad_in_port2;
bool link_md_device(void) { return pad_in_port2; }
uint32_t link_md_build(void) { return 1234; }
void link_md_net_open(bool host) { link_md_open(); net_init(&md_net, &md_link, 1234, md_net_stage, (u16)NET_STATE_BYTES); net_open(&md_net, host); }

VDPSprite vdpSpriteCache[80];
const u16 palette_black[64];
u8 PAL_setColors(u16 i, const u16 *p, u16 n, TransferMethod t) { (void)i; (void)p; (void)n; (void)t; return 1; }
void SYS_die(char *e) { printf("SYS_die %s\n", e); }
void VDP_clearPlane(VDPPlane p, u8 w) { (void)p; (void)w; }
u8 VDP_loadTileData(const u32 *d, u16 i, u16 n, TransferMethod t) { (void)d; (void)i; (void)n; (void)t; return 1; }
void VDP_resetSprites(void) {}
static s16 vscrollA;
void VDP_setVerticalScroll(VDPPlane p, s16 v) { if (p == BG_A) vscrollA = v; }
void VDP_setScrollingMode(u16 h, u16 v) { (void)h; (void)v; }
void VDP_setBackgroundColor(u8 c) { (void)c; }
void VDP_setHilightShadow(u8 v) { (void)v; }
void VDP_setPlaneSize(u16 w, u16 h, u8 s) { (void)w; (void)h; (void)s; }
void VDP_setScreenWidth320(void) {}
void VDP_setSpriteFull(u16 i, s16 x, s16 y, u8 s, u16 a, u8 l) { (void)i; (void)x; (void)y; (void)s; (void)a; (void)l; }
void VDP_setTileMapDataRect(VDPPlane p, const u16 *d, u16 x, u16 y, u16 w, u16 h, u16 ww, TransferMethod t) { (void)p; (void)d; (void)x; (void)y; (void)w; (void)h; (void)ww; (void)t; }
static int row_writes;               /* text rows written to the screen (a still screen writes none) */
void VDP_setTileMapDataRow(VDPPlane p, const u16 *d, u16 r, u16 x, u16 w, TransferMethod t) { (void)p; (void)d; (void)r; (void)x; (void)w; (void)t; row_writes++; }
void VDP_updateSprites(u16 n, TransferMethod t) { (void)n; (void)t; }
__attribute__((weak)) void aim_dir(uint8_t a, fx *dx, fx *dy) { (void)a; *dx = 0; *dy = 0; }   /* the real one when aim.c is linked */
const char *lib_genre_name(u8 g) { (void)g; return "HOUSE"; }
u8 lib_genre_of(u8 i) { (void)i; return 0; }
u8 lib_genres(void) { return 7; }
u8 lib_in_genre(u8 g, u8 *ids) { for (u8 i = 0; i < 13; i++) ids[i] = (u8)(g * 13 + i); return 13; }
const char *lib_name(u8 i) { (void)i; return "SONG"; }
bool lib_on(u8 i) { (void)i; return TRUE; }
void lib_toggle(u8 i) { (void)i; }
void music_apply(void) {}
u8 music_now(void) { return 0xFF; }
void music_play(u8 i) { (void)i; }
void sfx_ui(u8 k) { (void)k; }
static uint8_t sram[0x10000];
void np_sram_read(uint16_t off, uint8_t *dst, uint16_t n) { memcpy(dst, sram + off, n); }
void np_sram_write(uint16_t off, const uint8_t *src, uint16_t n) { memcpy(sram + off, src, n); }

static save_t SV;
static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); dump(); } } while (0)
static void dump(void) { for (int r = 8; r < 28; r++) if (text_cache[r][0]) printf("   %2d|%.38s|\n", r, text_cache[r]); }
static bool on_screen(const char *t) { for (int r = 0; r < 28; r++) if (strstr(text_cache[r], t)) return TRUE; return FALSE; }
static int flicker_screens;
/* a press, then a frame to settle; the frame after that must not write any text row again (a row
 * blanked and rewritten every frame flickers on the TV) */
static void press(u16 k)
{
    title_frame(k, &SV); title_frame(0, &SV);
    row_writes = 0; title_frame(0, &SV);
    const int w1 = row_writes;
    row_writes = 0; title_frame(0, &SV);           /* two frames running: a blinking cursor writes on one only */
    if (w1 && row_writes) { flicker_screens++; if (flicker_screens < 4) { printf("rewrites %d rows every frame:\n", row_writes); dump(); } }
}
static void presses(const u16 *k, int n) { for (int i = 0; i < n; i++) press(k[i]); }
/* the ring as main.c drives it: `gone` balls of 16 gone */
static void ring_at(int gone) { title_idle((u16)(gone * 100), 1600); }

/* the main menu's OPTIONS row (the last one), then A: C no longer jumps there */
static void open_options(void) { setup_row = (u8)(n_opts(SV.mode) + 2); press(K_A); }

static void code(void) { press(K_UP); press(K_DOWN); press(K_LEFT); press(K_RIGHT); }

int main(void)
{
    memset(sram, 0xFF, sizeof sram);
    save_load(&SV);
    title_enter();
    for (int i = 0; i < 60; i++) title_frame(0, &SV);

    /* B and C on the main menu do nothing now (STATS and OPTIONS are rows of the menu) */
    press(K_B); CHECK(screen == TS_MENU, "B stays on the menu");
    press(K_C); CHECK(screen == TS_MENU, "C stays on the menu");

    /* off at power on: no LINK TEST, P1 never the computer */
    CHECK(!debug_mode, "off at power on");
    open_options(); CHECK(screen == TS_OPTIONS && !on_screen("LINK TEST") && on_screen("REWARDS"), "LINK TEST hidden");
    for (int i = 0; i < 6; i++) press(K_DOWN);
    CHECK(opt_row < 4, "the cursor skips the hidden row");
    press(K_B);

    /* the window: only with exactly 2 balls gone */
    ring_at(0); code(); CHECK(!debug_mode, "no balls gone: nothing");
    ring_at(1); code(); CHECK(!debug_mode, "1 ball gone: nothing");
    ring_at(3); code(); CHECK(!debug_mode, "3 balls gone: too late");
    ring_at(2); press(K_UP); ring_at(0); press(K_DOWN); press(K_RIGHT); press(K_LEFT); CHECK(!debug_mode, "wrong order");
    /* pad 1 is the only pad title_frame hears (main.c reads JOY_1 on the title) */
    SV.mode = GM_NINE; setup_row = 1;                 /* on OPPONENT */
    game_config_t *c = &SV.cfg[GM_NINE]; c->cpu_mask = 2; c->cpu_level = 2;
    const u8 row0 = setup_row;
    ring_at(2); press(K_UP); ring_at(0); press(K_DOWN); press(K_LEFT); press(K_RIGHT);
    CHECK(debug_mode && on_screen("DEBUG"), "the code turns it on and says so");
    CHECK(setup_row == row0 && c->cpu_mask == 2 && c->cpu_level == 2, "the code changed nothing on the menu");

    /* a press outside the code voids it and works as normal; starting again needs 2 balls gone again */
    ring_at(2); press(K_UP); ring_at(0); press(K_DOWN);
    { const u8 lv = c->cpu_level; press(K_RIGHT);   /* not the code's LEFT: OPPONENT moves on as normal */
      CHECK(c->cpu_level == (lv + 1) % CPU_LEVELS || c->cpu_mask != 2, "the void press worked (level %d)", c->cpu_level); }
    press(K_LEFT); CHECK(c->cpu_level == 2 && c->cpu_mask == 2, "and LEFT works as normal");
    press(K_UP); press(K_DOWN); press(K_LEFT); press(K_RIGHT); CHECK(debug_mode, "still on: no new code without the ring");
    CHECK(c->cpu_level == 2 && c->cpu_mask == 2 && setup_row == row0, "and those were ordinary presses");
    /* 3 seconds between presses voids it too */
    ring_at(2); press(K_UP); ring_at(0); press(K_DOWN);
    for (int i = 0; i < 200; i++) title_frame(0, &SV);
    press(K_LEFT); press(K_RIGHT); CHECK(debug_mode, "too slow: void");
    CHECK(c->cpu_level == 2 && c->cpu_mask == 2, "LEFT then RIGHT: back where it was");

    /* the code on the PLAYERS row (LEFT can drop a CPU): put back exactly */
    SV.mode = GM_KILLER; game_config_t *k = &SV.cfg[GM_KILLER]; k->players = 3; set_cpus(k, 2); setup_row = 1;
    ring_at(2); press(K_UP); ring_at(0); press(K_DOWN); press(K_LEFT); press(K_RIGHT);
    CHECK(!debug_mode && k->players == 3 && count_cpus(k) == 2 && setup_row == 1, "code undone exactly (players %d cpus %d)", k->players, count_cpus(k));
    ring_at(2); press(K_UP); ring_at(0); press(K_DOWN); press(K_LEFT); press(K_RIGHT);
    CHECK(debug_mode, "on again");

    /* debug: LINK TEST, 2 CPU */
    open_options(); CHECK(on_screen("LINK TEST"), "LINK TEST shown");
    for (int i = 0; i < 4; i++) press(K_DOWN);
    CHECK(opt_row == 4, "LINK TEST is the last row"); press(K_A); CHECK(screen == TS_LINK, "and it opens");
    press(K_B); CHECK(screen == TS_OPTIONS && opt_row == 4, "back to it"); press(K_B);
    SV.mode = GM_NINE; setup_row = 1;
    for (int i = 0; i < 4; i++) press(K_RIGHT);
    CHECK(c->cpu_mask == 3 && on_screen("2 CPU"), "OPPONENT reaches 2 CPU: P1 the computer (mask %d)", c->cpu_mask);
    SV.mode = GM_KILLER; c = &SV.cfg[GM_KILLER]; c->players = 3; set_cpus(c, 2); setup_row = 2;   /* CPU PLAYERS */
    press(K_RIGHT); CHECK(count_cpus(c) == 3 && (c->cpu_mask & 1), "every seat can be a CPU");

    /* link play: our first seat can be a CPU in debug */
    nl_pick[0] = 0; nl_pick_step(&SV, 0, -1); CHECK(nl_pick[0] >= NL_CPU0, "debug: first link seat may be a CPU");

    /* off again: everything back */
    ring_at(2); press(K_UP); ring_at(0); press(K_DOWN); press(K_LEFT); press(K_RIGHT);
    CHECK(!debug_mode && !on_screen("DEBUG"), "the code again turns it off");
    CHECK(!(SV.cfg[GM_NINE].cpu_mask & 1) && SV.cfg[GM_NINE].cpu_mask == 2, "9-ball's 2 CPU back to P1 v CPU");
    CHECK(!(SV.cfg[GM_KILLER].cpu_mask & 1) && count_cpus(&SV.cfg[GM_KILLER]) == 2, "killer: P1 a person again");
    SV.mode = GM_KILLER; setup_row = 2;
    for (int i = 0; i < 5; i++) { press(K_RIGHT); CHECK(!(SV.cfg[GM_KILLER].cpu_mask & 1), "CPU PLAYERS never takes P1"); }
    SV.mode = GM_NINE; setup_row = 1;
    for (int i = 0; i < 6; i++) { press(K_RIGHT); CHECK(!(SV.cfg[GM_NINE].cpu_mask & 1), "OPPONENT never takes P1"); }
    SV.cfg[GM_NINE].cpu_mask = 3; press(0); CHECK(SV.cfg[GM_NINE].cpu_mask == 2, "a 2 CPU kept in the save is undone");
    for (int i = 0; i < NL_OPTS; i++) { nl_pick_step(&SV, 0, 1); CHECK(nl_pick[0] < NL_CPU0, "link: first seat never a plain CPU"); }
    CHECK(nl_pick_ok(&SV, 1, NL_CPU0), "link: other seats can still be CPUs");
    /* a CPU save can't take the first link seat either */
    SV.prof[3].used = 1; SV.prof[3].kind = PK_CPU;
    CHECK(!nl_pick_ok(&SV, 0, 4) && nl_pick_ok(&SV, 1, 4), "link: CPU save only in other seats");

    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
