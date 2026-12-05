/* Host test for the title screen's save, passcode and memory screens: the real src/title.c driven by
 * button presses, its text read back from the screen.   cc ... (see README in this folder) */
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
u16 SYS_isPAL(void) { return 0; }   /* the title shows NTSC / PAL in its bottom row */
void VDP_clearPlane(VDPPlane p, u8 w) { (void)p; (void)w; }
u8 VDP_loadTileData(const u32 *d, u16 i, u16 n, TransferMethod t) { (void)d; (void)i; (void)n; (void)t; return 1; }
void VDP_resetSprites(void) {}
static s16 vscrollA;
void VDP_setVerticalScroll(VDPPlane p, s16 v) { if (p == BG_A) vscrollA = v; }
void VDP_setScrollingMode(u16 h, u16 v) { (void)h; (void)v; }
static s16 hscroll_band[28];
void VDP_setHorizontalScrollTile(VDPPlane p, u16 t, s16 *v, u16 n, TransferMethod tm) { (void)tm; if (p == BG_A) for (u16 i = 0; i < n && t + i < 28; i++) hscroll_band[t + i] = v[i]; }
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
static void type_name(const char *s)          /* on the name grid: letters from the top row only (A-M) */
{
    for (const char *c = s; *c; c++) {
        while (grid_y) press(K_UP);
        while (grid_x) press(K_LEFT);
        for (int i = 0; i < *c - 'A'; i++) press(K_RIGHT);
        press(K_A);
    }
    press(K_START);
}

int main(void)
{
    memset(sram, 0xFF, sizeof sram);
    save_load(&SV);
    title_enter();
    for (int i = 0; i < 60; i++) title_frame(0, &SV);
    const u16 code[] = { K_UP, K_UP, K_A, K_C }, code2[] = { K_B, K_LEFT, K_RIGHT, K_DOWN, K_C };

    /* a person's save: B opens the saves, A on an empty slot starts a new one */
    press(K_B);
    CHECK(screen == TS_STATS && on_screen("EMPTY SAVE") && on_screen("FIRST SAVE MADE IS THE MASTER"), "save screen, empty");
    press(K_A);
    CHECK(screen == TS_NEW && on_screen("PERSON"), "new save: person by default");
    press(K_A); CHECK(screen == TS_NAME && on_screen("ENTER YOUR NAME"), "then the name");
    type_name("ACE");
    CHECK(screen == TS_PASS && on_screen("CHOOSE A PASSCODE"), "then the passcode");
    presses(code, 3); press(K_START);
    CHECK(screen == TS_PASS && on_screen("AT LEAST 4 PRESSES"), "a 3-press code is refused");
    presses(code, 4);
    CHECK(on_screen("U U A C"), "your new code is shown as you choose it");
    if (getenv("SHOW")) { printf("--- choose passcode\n"); dump(); }
    press(K_START);
    CHECK(screen == TS_PASS && on_screen("ENTER IT AGAIN"), "then once more");
    presses(code2, 4); press(K_START);
    CHECK(on_screen("THE CODES DID NOT MATCH") && on_screen("CHOOSE A PASSCODE"), "a different second code starts over");
    presses(code, 4); press(K_START); presses(code, 4); press(K_START);
    CHECK(screen == TS_STATS && SV.prof[0].used && SV.master == 0 && on_screen("ACE - MASTER"), "made: ACE is the master");

    /* a CPU save in slot 2 */
    press(K_RIGHT); press(K_A);
    press(K_RIGHT); CHECK(on_screen("CPU LEVEL"), "new save: CPU, with a level");
    press(K_DOWN); press(K_RIGHT);                      /* NORMAL -> PRO */
    press(K_A); CHECK(on_screen("NAME YOUR CPU PLAYER"), "CPU name");
    type_name("BEB");
    presses(code2, 5); press(K_START); presses(code2, 5); press(K_START);
    CHECK(SV.prof[1].used && SV.prof[1].kind == PK_CPU && SV.prof[1].cpu_level == 2 && SV.master == 0 && on_screen("BEB - CPU PRO"),
          "CPU save made at PRO, ACE still master");

    /* editing needs the save's own passcode */
    press(K_A); CHECK(screen == TS_PASS && on_screen("ENTER YOUR PASSCODE") && on_screen("BEB"), "edit asks for BEB's code");
    presses(code2, 5);
    CHECK(on_screen("* * * * *") && !on_screen("B L R D C"), "a code being checked is hidden");
    press(K_START);
    CHECK(screen == TS_EDIT && on_screen("EDIT BEB") && on_screen("CPU LEVEL"), "the right code opens the edit menu");
    if (getenv("SHOW")) { printf("--- edit\n"); dump(); }
    press(K_DOWN); press(K_DOWN); press(K_LEFT);
    CHECK(SV.prof[1].cpu_level == 1, "CPU level changed to NORMAL");
    press(K_B); CHECK(screen == TS_STATS && on_screen("BEB - CPU NORMAL"), "saved on the way out");
    press(K_A); presses(code, 4); press(K_START);
    CHECK(screen == TS_PASS && on_screen("WRONG PASSCODE"), "ACE's code does not open BEB");
    press(K_START); CHECK(screen == TS_STATS, "START with no code backs out");

    /* the master save can't be erased from its own edit menu */
    press(K_LEFT); press(K_A); presses(code, 4); press(K_START);
    CHECK(screen == TS_EDIT && on_screen("EDIT ACE"), "ACE's edit menu");
    press(K_DOWN); press(K_DOWN);
    CHECK(on_screen("THIS IS THE MASTER SAVE"), "erase on the master explains");
    press(K_A); CHECK(screen == TS_EDIT && SV.prof[0].used, "and does nothing");
    press(K_B);

    /* a third save, erased by its owner (are you sure, NO then YES) */
    press(K_RIGHT); press(K_RIGHT); press(K_A); press(K_A); type_name("CAB");
    presses(code, 4); press(K_START); presses(code, 4); press(K_START);
    CHECK(SV.prof[2].used && SV.master == 0, "CAB made");
    press(K_A); presses(code, 4); press(K_START); press(K_DOWN); press(K_DOWN);
    press(K_A); CHECK(screen == TS_SURE && on_screen("ERASE CAB") && on_screen(">NO"), "are you sure, NO first");
    if (getenv("SHOW")) { printf("--- are you sure\n"); dump(); }
    press(K_A); CHECK(screen == TS_EDIT && SV.prof[2].used, "NO keeps it");
    press(K_A); press(K_RIGHT); press(K_A);
    CHECK(screen == TS_STATS && !SV.prof[2].used, "YES erases your own save");

    /* player select: a person's save for the person's seat, a CPU save for the CPU seat */
    press(K_B);
    SV.mode = GM_NINE; SV.cfg[GM_NINE].cpu_mask = 2; SV.cfg[GM_NINE].cpu_level = 0;
    press(K_A);
    CHECK(screen == TS_PLAYERS && on_screen("GUEST") && on_screen("CPU EASY"), "who is playing: guest and plain CPU");
    press(K_RIGHT); CHECK(SV.seat_profile[0] == 0 && on_screen("ACE"), "seat 1 takes ACE");
    press(K_RIGHT); CHECK(SV.seat_profile[0] == 0xFF, "a CPU save is not offered for a person's seat");
    press(K_RIGHT); press(K_DOWN); press(K_RIGHT);
    CHECK(SV.seat_profile[1] == 1 && on_screen("BEB NORMAL"), "the CPU seat takes BEB at BEB's own level");
    if (getenv("SHOW")) { printf("--- players\n"); dump(); }
    press(K_RIGHT); CHECK(SV.seat_profile[1] == 0xFF && on_screen("CPU EASY"), "or the plain CPU");
    press(K_B); CHECK(screen == TS_MENU, "back to the menu");

    /* Options > Memory: delete a save with the master's passcode */
    press(K_C);
    CHECK(screen == TS_OPTIONS && on_screen("MEMORY"), "options list MEMORY");
    press(K_DOWN); press(K_A);
    CHECK(screen == TS_MEMORY && on_screen("2 OF 10 SAVES IN USE") && on_screen("MASTER SAVE: ACE"), "memory tab");
    if (getenv("SHOW")) { printf("--- memory\n"); dump(); }
    press(K_A); CHECK(screen == TS_DELETE && on_screen("MASTER"), "delete list");
    if (getenv("SHOW")) { printf("--- delete\n"); dump(); }
    press(K_A); CHECK(screen == TS_DELETE, "the master is not deleted from the list");
    press(K_DOWN); press(K_A); CHECK(screen == TS_SURE && on_screen("DELETE BEB"), "are you sure: BEB");
    press(K_RIGHT); press(K_A); CHECK(screen == TS_PASS && on_screen("MASTER PASSCODE") && on_screen("ACE"), "YES asks for the master's code");
    presses(code2, 5); press(K_START); CHECK(on_screen("WRONG MASTER PASSCODE") && SV.prof[1].used, "BEB's own code is not enough");
    presses(code, 4); press(K_START);
    CHECK(screen == TS_MEMORY && !SV.prof[1].used && SV.prof[0].used, "master code: BEB deleted without BEB's code");

    /* wipe them all */
    SV.mus.timer = 2;
    press(K_DOWN); press(K_A); CHECK(screen == TS_SURE && on_screen("WIPE ALL 1 SAVES"), "wipe: are you sure");
    press(K_RIGHT); press(K_A); presses(code, 4); press(K_START);
    CHECK(save_count(&SV) == 0 && SV.master == 0xFF && SV.mus.timer == 2, "wiped: no saves, no master, music kept");
    save_t L; CHECK(save_load(&L) && save_count(&L) == 0, "and it is saved");

    /* Options > LINK TEST with nothing plugged in: waiting, lines high; B closes the port again */
    for (int i = 0; i < 8 && screen != TS_MENU; i++) press(K_B);
    press(K_C);
    for (int i = 0; i < 4 && opt_row != 3; i++) press(K_DOWN);
    press(K_A);
    CHECK(screen == TS_LINK && link_open && on_screen("WAITING FOR THE OTHER") && on_screen("11111") == FALSE && on_screen(": 1111 1"),
          "link test: waiting, lines all high");
    CHECK(on_screen("< HOST >"), "link test starts as HOST");
    press(K_RIGHT);
    CHECK(on_screen("< JOIN >") && md_link.state == LK_BEACON && !md_link.host, "link test: JOIN");
    for (int i = 0; i < 120; i++) title_frame(0, &SV);
    CHECK(!link_connected(&md_link) && on_screen("WAITING FOR THE OTHER"), "link test: no cable, never connects");
    press(K_B);
    CHECK(screen == TS_OPTIONS && !link_open, "link test: B closes the port");
    /* a pad left in port 2: the link never starts, the screen says so; unplugged, it starts */
    pad_in_port2 = TRUE;
    press(K_A);
    CHECK(screen == TS_LINK && on_screen("UNPLUG THE PAD FROM PORT 2") && md_link.state == LK_OFF, "link test: a pad in port 2 blocks the link");
    for (int i = 0; i < 90; i++) title_frame(0, &SV);
    CHECK(md_link.state == LK_OFF, "link test: still blocked while the pad is in");
    pad_in_port2 = FALSE;
    for (int i = 0; i < 40; i++) title_frame(0, &SV);
    CHECK(md_link.state != LK_OFF && on_screen("WAITING FOR THE OTHER"), "link test: pad out, the link starts");
    pad_in_port2 = TRUE;
    for (int i = 0; i < 70; i++) title_frame(0, &SV);
    CHECK(md_link.state == LK_OFF && on_screen("UNPLUG THE PAD"), "link test: a pad plugged in while waiting stops the link");
    pad_in_port2 = FALSE;
    press(K_B);
    /* Options > LINK PLAY with nothing plugged in: waiting, HOST/JOIN can be changed, B goes back */
    for (int i = 0; i < 4 && screen != TS_OPTIONS; i++) press(K_B);
    for (int i = 0; i < 4 && opt_row != 2; i++) press(K_DOWN);
    press(K_A);
    CHECK(screen == TS_NET && link_open && md_net.st == NS_LINKING && on_screen("WAITING FOR THE OTHER CONSOLE") && on_screen("< HOST >"),
          "link play: waiting as HOST");
    press(K_RIGHT);
    CHECK(on_screen("< JOIN >") && !md_net.host && md_link.state != LK_OFF, "link play: JOIN");
    for (int i = 0; i < 200; i++) title_frame(0, &SV);
    CHECK(!net_connected(&md_net) && screen == TS_NET, "link play: no cable, never connects");
    press(K_START);
    CHECK(!md_net.ready_me && screen == TS_NET, "link play: START does nothing before connecting");
    pad_in_port2 = TRUE;
    for (int i = 0; i < 70; i++) title_frame(0, &SV);
    CHECK(on_screen("UNPLUG THE PAD FROM PORT 2") && md_link.state == LK_OFF, "link play: a pad in port 2 stops the link");
    pad_in_port2 = FALSE;
    for (int i = 0; i < 40; i++) title_frame(0, &SV);
    CHECK(md_link.state != LK_OFF && on_screen("WAITING FOR THE OTHER CONSOLE"), "link play: pad out, waiting again");
    press(K_B);
    CHECK(screen == TS_OPTIONS && !link_open && md_net.st == NS_OFF, "link play: B closes the link");
    press(K_B);
    CHECK(flicker_screens == 0, "%d screens rewrite text every frame (flicker)", flicker_screens);
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
