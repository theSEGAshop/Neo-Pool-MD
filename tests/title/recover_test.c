/* recover_test.c - the save protection screens (SAVES COULDN'T BE READ, Memory > RECOVER SAVES, a backup from
 * the link page restored on Options > REWARDS): the real src/title.c driven by presses, text read back. */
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

static void dump_all(void) { for (int r = 8; r < 28; r++) if (text_cache[r][0]) printf("   %2d|%.38s|\n", r, text_cache[r]); }
static void frames(int n) { for (int i = 0; i < n; i++) title_frame(0, &SV); }
/* every text row inside the panel: nothing before column 4 or after column 35 on rows 9-20 */
static int wide_rows(void)
{
    int bad = 0;
    for (int r = 9; r <= 20; r++) {
        const char *t = text_cache[r]; int n = (int)strnlen(t, 38);
        for (int c = 0; c < n; c++) if (t[c] != ' ' && t[c] && (c < 4 || c > 35)) { bad++; printf("row %d col %d outside the panel: |%s|\n", r, c, t); break; }
    }
    return bad;
}
static const uint8_t CODE[4] = { PB_UP, PB_UP, PB_A, PB_C };
static const u16 CODE_KEYS[4] = { K_UP, K_UP, K_A, K_C };
static void make_saves(int shots)
{
    save_defaults(&SV);
    profile_create(&SV, 0, "DANIEL", PK_PERSON, 0, CODE, 4);
    profile_create(&SV, 1, "SARAH", PK_PERSON, 0, CODE, 4);
    profile_create(&SV, 2, "ROBO", PK_CPU, 1, CODE, 4);
    SV.prof[0].shots = (uint32_t)shots;
}

int main(void)
{
    /* 1. saves there but unreadable at power-on: the player is asked, nothing is written */
    memset(sram, 0xFF, sizeof sram); save_load(&SV);
    make_saves(100); save_write(&SV); SV.prof[0].shots = 101; save_write(&SV);
    sram[300] ^= 0x40; sram[SAVE_BANK_SIZE + 300] ^= 0x40;   /* both copies hit */
    sram[SAVE_BANK_SIZE + 0x20 + 2 * sizeof(profile_t) + 4] = 1;   /* ROBO's name in copy B unreadable */
    static uint8_t keep[0x2000]; memcpy(keep, sram, sizeof keep);
    save_load(&SV);
    title_enter(); frames(10);
    CHECK(screen == TS_SAVEBAD && on_screen("SAVES COULDN'T BE READ") && on_screen("NOTHING WRITTEN OVER IT YET"), "power-on: the unreadable saves screen");
    CHECK(!wide_rows(), "it fits the panel");
    CHECK(!title_idle_screen(), "no idle demo from it");
    press(K_A);
    CHECK(screen == TS_SAVEBAD && on_screen("STILL COULDN'T READ THEM"), "TRY AGAIN: still unreadable");
    press(K_B); press(K_C); press(K_START & 0);
    CHECK(screen == TS_SAVEBAD, "no way past it but its own rows");
    press(K_DOWN); press(K_A);
    CHECK(screen == TS_RECOVER && on_screen("COPY A") && on_screen("COPY B") && on_screen("DAMAGED"), "RECOVER: both copies shown");
    CHECK(!wide_rows(), "recover fits the panel");
    CHECK(memcmp(keep, sram, sizeof keep) == 0, "nothing written so far");
    if (!on_screen("DANIEL")) press(K_DOWN);
    CHECK(on_screen("DANIEL") && on_screen("SARAH"), "the readable saves are listed");
    const u8 picked = rec_row;
    press(K_A);
    CHECK(screen == TS_SURE && on_screen("TAKE BACK COPY") && !on_screen("MASTER PASSCODE"), "are you sure (no passcode: nothing readable to protect)");
    CHECK(!wide_rows(), "sure fits the panel");
    press(K_RIGHT); press(K_A);
    CHECK(screen == TS_MENU && !save_locked() && SV.prof[0].used && SV.prof[1].used, "taken back: on to the menu");
    save_t L; save_load(&L);
    CHECK(save_status() == SL_OK && L.prof[0].used && memcmp(L.prof[1].name, "SARAH", 5) == 0, "and it is what loads next time");
    (void)picked;

    /* 2. START FRESH */
    for (int i = 0; i < 0x2000; i++) sram[i] = (uint8_t)(i * 37 + 11);
    save_load(&SV); title_enter(); frames(3);
    CHECK(screen == TS_SAVEBAD, "junk: asked");
    press(K_DOWN); press(K_A);
    CHECK(screen == TS_RECOVER && on_screen("UNREADABLE"), "junk: nothing to take");
    press(K_A); CHECK(screen == TS_RECOVER, "A does nothing on an unreadable copy");
    press(K_B); CHECK(screen == TS_SAVEBAD, "B: back");
    press(K_DOWN); press(K_A);
    CHECK(screen == TS_SURE && on_screen("START FRESH"), "start fresh: are you sure");
    press(K_A); CHECK(screen == TS_SAVEBAD, "NO: back");
    press(K_A); press(K_RIGHT); press(K_A);
    CHECK(screen == TS_MENU && !save_locked() && save_load(&L) && save_count(&L) == 0, "fresh saves");

    /* 3. Options > Memory > RECOVER SAVES: the copy before the last, with the master passcode */
    memset(sram, 0xFF, sizeof sram); save_load(&SV);
    make_saves(500); save_write(&SV); SV.prof[0].shots = 600; save_write(&SV);
    save_load(&SV); title_enter(); frames(3);
    CHECK(screen == TS_MENU, "good saves: straight to the menu");
    opt_row = 0; go(TS_MEMORY); frames(2);
    press(K_DOWN); press(K_DOWN);
    CHECK(on_screen("RECOVER SAVES") && on_screen("TAKE BACK AN EARLIER ONE"), "memory: the RECOVER SAVES row");
    CHECK(!wide_rows(), "memory fits the panel");
    press(K_A);
    CHECK(screen == TS_RECOVER && on_screen("BACKUP") && on_screen("IN USE") && on_screen("THE SAVE BEFORE THE LAST ONE"), "the older copy offered first");
    press(K_A);
    CHECK(screen == TS_SURE && on_screen("MASTER PASSCODE"), "needs the master's code");
    press(K_RIGHT); press(K_A);
    CHECK(screen == TS_PASS, "passcode");
    presses(CODE_KEYS, 4); press(K_START);
    CHECK(screen == TS_MEMORY && SV.prof[0].shots == 500, "older copy taken back: 500 shots");
    save_load(&L);
    CHECK(L.prof[0].shots == 500, "and it stays");

    /* 4. a backup from the link page on Options > REWARDS */
    save_t img = SV; img.prof[1].shots = 4242; memset(&img.prof[2], 0, sizeof img.prof[2]);
    img.magic = SAVE_MAGIC; img.version = SAVE_VERSION; img.size = sizeof img; img.seq = 9; img.checksum = save_checksum(&img);
    memcpy(save_restore_buffer(), &img, sizeof img); save_restore_check();
    rw_open(); go(TS_REWARDS); rw.restore_ready = TRUE; frames(2);
    CHECK(on_screen("A SEE THE BACKUP"), "rewards: a backup waiting");
    press(K_A);
    CHECK(screen == TS_SURE && on_screen("RESTORE THE BACKUP (2 SAVES)"), "restore: are you sure");
    press(K_A);
    CHECK(screen == TS_REWARDS && rw.reply_n == 2 && rw.reply[1] == RO_NO && SV.prof[2].used, "NO: turned down, saves kept");
    memcpy(save_restore_buffer(), &img, sizeof img); save_restore_check(); rw.restore_ready = TRUE; rw.reply_n = 0;
    press(K_A); press(K_RIGHT); press(K_A);
    CHECK(screen == TS_PASS, "YES: master passcode");
    presses(CODE_KEYS, 4); press(K_START);
    CHECK(screen == TS_REWARDS && rw.reply[1] == RO_DONE && SV.prof[1].shots == 4242 && !SV.prof[2].used, "restored");
    save_load(&L);
    CHECK(L.prof[1].shots == 4242 && !L.prof[2].used, "restored for good");

    printf("%d checks, %d failed%s\n", checks, fails, flicker_screens ? " (some screens rewrite rows every frame)" : "");
    (void)dump_all;
    return fails != 0;
}
