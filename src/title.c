/* Title screen, ported from the Neo Geo original (reference/neogeo-src/main.c).
 *
 * Neo Geo                                   Mega Drive
 *   background sprites (argyle, panel, band)  BG_B, low priority (res/title_art.h, PAL0/PAL1)
 *   16 ball + 16 shadow sprites, ring         32 16x16 sprites, low priority (PAL3)
 *   logo: 14 shrinkable sprite columns        BG_A, high priority; the 40-frame zoom pre-rendered
 *   fix layer text                            BG_A, high priority (unscii8 + shadow, PAL2)
 * Neon studs (bg palette slots 14/15) and the logo's chrome ramp are animated exactly as in
 * animate_palettes(); the ring is draw_title()'s code line for line. */
#include <stdint.h>
#include <genesis.h>
#include "aim.h"
#include "title.h"
#include "version.h"
#include "audio.h"
#include "minifmt.h"
#include "link_md.h"
#include "linetest.h"
#include "../res/title_art.h"
#include "items.h"
#include "tourney.h"

#define NUM_RING     16
#define LOGO_INTRO   TA_LOGO_FRAMES

static u16 anim_tick, logo_t;
static u8 setup_row;
static bool ring_on;
static bool panel_tall;               /* the stats/name screens' taller panel is drawn (set_panel) */
typedef enum { TS_MENU, TS_PLAYERS, TS_STATS, TS_NAME, TS_OPTIONS, TS_MUSIC, TS_LIBRARY, TS_GENRE,
               TS_NEW, TS_PASS, TS_EDIT, TS_MEMORY, TS_DELETE, TS_SURE, TS_LINK, TS_NET, TS_INTRO,
               TS_REWARDS, TS_ITEMS, TS_TSETUP, TS_TTABLE, TS_SAVEBAD, TS_RECOVER, TS_SAVETEST } tscreen_t;
static tscreen_t screen;
static u8 bad_row;                    /* SAVES COULDN'T BE READ: the row chosen, and what TRY AGAIN said */
static const char *bad_msg;

static s16 ring_x[NUM_RING], ring_y[NUM_RING];
static u16 t_bg, t_font, t_ball, t_logo[2];
/* Text placement, to the pixel. BG_A (the text and the logo) is scrolled down BODY_DROP pixels, so every
 * line under the header bar has a gap above it. Two kinds of row are drawn with shifted copies of the font
 * to cancel that out and more: the header (text row 8) goes up 4 (net 2 up: centred in the header bar,
 * pixel lines 60-71) and the footer rows (25 and 27, in the band at the bottom) go up 2 (net: where they
 * always were, not pushed off the bottom). A shifted row's letters are split over two tile rows: the lower
 * part on the row itself (t_font_up[k]) and the top part at the bottom of the row above (t_font_cap[k]).
 * Those rows above (7, 24, 26) carry no text of their own. */
#define BODY_DROP 2
#define HDR_ROW 8
#define FOOT_A 25
#define FOOT_B 27
#define FOOT_0 23                     /* the main menu's TOURNAMENT row: lifted like 25 and 27, so the three are evenly spaced */
static u16 t_font_up[2], t_font_cap[2];               /* [0]: up 4 (the header), [1]: up 2 (the footer) */
static u8 row_shift(u16 row) { return row == HDR_ROW ? 1 : (row == FOOT_0 || row == FOOT_A || row == FOOT_B) ? 2 : 0; }   /* 0: none, else set+1 */
static bool cap_row(u16 row) { return row == HDR_ROW - 1 || row == FOOT_0 - 1 || row == FOOT_A - 1 || row == FOOT_B - 1; }
static char text_cache[28][39];

/* ------------------------------------------------------------------ text (the Neo Geo fix layer) */

/* "Important" lines (put_hi: the warnings and notes on the Memory, Delete, Edit and ARE YOU SURE?
 * screens) are drawn in PAL3, whose font colours (12 text, 15 shadow) shimmer on those screens (the
 * ball ring, PAL3's usual user, is hidden there), with a bright sweep (characters in plain PAL2 white)
 * that runs diagonally down through them now and then. A row is only written when its text or the
 * sweep over it changes, and never blanked first. */
static u32 hi_rows;                   /* rows drawn as important */
static s16 hi_sweep_at[28];           /* sweep column each important row was last drawn with */
static s16 hi_sweep;                  /* the sweep's column on the first row (off the line: no sweep) */
#define HI_BAND 4                     /* characters lit by the sweep */
#define HI_STAGGER 3                  /* columns the sweep trails per row down the screen */

static s16 sweep_col(u16 row) { return (s16)(hi_sweep - ((s16)row - 8) * HI_STAGGER); }   /* row 8: the panel's top */

static void write_row(u16 row)
{
    static u16 attr[38];
    const bool hi = (hi_rows >> row) & 1;
    const s16 sc = sweep_col(row);
    for (u16 i = 0; i < 38; i++) {
        u8 c = (u8)text_cache[row][i];
        if (c < TA_FONT_FIRST || c >= TA_FONT_FIRST + TA_FONT_TILES) c = ' ';
        const bool lit = hi && (s16)i >= sc && (s16)i < sc + HI_BAND;
        attr[i] = TILE_ATTR_FULL(hi && !lit ? PAL3 : PAL2, TRUE, FALSE, FALSE, t_font + c - TA_FONT_FIRST);
    }
    hi_sweep_at[row] = sc;
    const u8 sh = row_shift(row);
    if (sh) {                                         /* a shifted row: its font, and its letters' tops on the row above */
        static u16 cap[38];
        for (u16 i = 0; i < 38; i++) {
            const u16 g = (u16)((attr[i] & 0x07FF) - t_font);
            cap[i] = (u16)((attr[i] & ~0x07FF) | (t_font_cap[sh - 1] + g));
            attr[i] = (u16)((attr[i] & ~0x07FF) | (t_font_up[sh - 1] + g));
        }
        VDP_setTileMapDataRow(BG_A, cap, row - 1, 1, 38, CPU);
    }
    VDP_setTileMapDataRow(BG_A, attr, row, 1, 38, CPU);
}

/* the shifted fonts (see BODY_DROP), made from ta_font a few glyphs at a time */
static void load_shifted_fonts(void)
{
    static u32 up[8 * 16], cap[8 * 16];
    for (u16 k = 0; k < 2; k++) {
        const u16 n = k == 0 ? 4 : 2;                 /* pixels up */
        for (u16 g0 = 0; g0 < TA_FONT_TILES; g0 += 16) {
            for (u16 g = 0; g < 16; g++) {
                const u32 *t = &ta_font[(g0 + g) * 8];
                for (u16 y = 0; y < 8; y++) {
                    up[g * 8 + y] = y + n < 8 ? t[y + n] : 0;
                    cap[g * 8 + y] = y >= 8 - n ? t[y - (8 - n)] : 0;
                }
            }
            VDP_loadTileData(up, t_font_up[k] + g0, 16, CPU);
            VDP_loadTileData(cap, t_font_cap[k] + g0, 16, CPU);
        }
    }
}

/* SAVING... in the bottom row's left corner, over whatever the screen put there, while save_flash runs
 * (save_write sets it; the main loop counts it down). Row 27's own text is kept so it comes back after. */
static char row27_plain[39];
static bool row27_saving;

static void put_text(u16 row, const char *s, bool hi)
{
    char buf[39];
    u16 n = 0;
    while (s[n] && n < 38) { buf[n] = s[n]; n++; }
    while (n < 38) buf[n++] = ' ';
    buf[38] = 0;
    if (row == 27) {
        memcpy(row27_plain, buf, 39);
        row27_saving = save_flash != 0;
        if (row27_saving) { static const char sv[] = "SAVING..."; for (u16 k = 0; k < 9; k++) buf[k] = sv[k]; }
    }
    if (cap_row(row)) return;                         /* the tops of the shifted row below live here */
    bool same = (((hi_rows >> row) & 1) == hi);         /* SGDK has no memcmp */
    for (u16 i = 0; same && i < 39; i++) if (text_cache[row][i] != buf[i]) same = FALSE;
    if (same) return;
    memcpy(text_cache[row], buf, 39);
    if (hi) hi_rows |= 1ul << row; else hi_rows &= ~(1ul << row);
    write_row(row);
}

static void put_line(u16 row, const char *s) { put_text(row, s, FALSE); }
static void put_hi(u16 row, const char *s) { put_text(row, s, TRUE); }

/* once a frame: the shimmer and flicker (PAL3 font colours, only while the ring is hidden) and the sweep */
static void hi_update(bool ring)
{
    const u16 t = anim_tick;
    hi_sweep = (s16)((t % 240) / 2) - HI_BAND;         /* a line crossed in about 1.3 s, down to row 21, then a rest */
    if (hi_rows) for (u16 r = 0; r < 28; r++) {
        if (!((hi_rows >> r) & 1)) continue;
        s16 sc = sweep_col(r);
        if (sc < -HI_BAND || sc > 38) sc = -64;          /* off the line: drawn the same */
        s16 was = hi_sweep_at[r];
        if (was < -HI_BAND || was > 38) was = -64;
        if (sc != was) write_row(r);
    }
    if (ring || (t & 1)) return;
    /* amber -> gold -> white-hot -> back (MD 0BGR), and a stutter of 2-3 bright flashes every few seconds (they
       used to blink near-black, which on a screenshot looked like the wrong colour) */
    static const u16 glow[8] = { 0x004E, 0x006E, 0x028E, 0x02AE, 0x04CE, 0x08EE, 0x04CE, 0x02AE };
    static u16 col[1];                                /* static: the queued DMA reads it later, at the vblank (on the stack it was gone by then: near-black text) */
    col[0] = glow[(t >> 3) & 7];
    const u16 f = t % 337;
    if (f == 40 || f == 46 || f == 220 || f == 224 || f == 230) col[0] = 0x0EEE;
    static const u16 shadow[1] = { 0x0420 };
    PAL_setColors(3 * 16 + 12, col, 1, DMA_QUEUE);
    PAL_setColors(3 * 16 + 15, shadow, 1, DMA_QUEUE);
}

static void hi_reset_palette(void)                     /* the ring's own colours back */
{
    PAL_setColors(3 * 16 + 12, &ta_pal3[12], 1, DMA_QUEUE);
    PAL_setColors(3 * 16 + 15, &ta_pal3[15], 1, DMA_QUEUE);
}

/* draw_text and the other menu screens: further down (they need the input state) */

/* ------------------------------------------------------------------ palettes */

static u16 c12_to_md(u16 w)       /* Neo Geo 0x0RGB (4 bits each) -> MD 0x0BGR (3 bits each) */
{
    return (u16)((ta_c4to3[w & 15] << 9) | (ta_c4to3[(w >> 4) & 15] << 5) | (ta_c4to3[(w >> 8) & 15] << 1));
}

static void animate_palettes(void)
{
    const u16 t = anim_tick;
    if ((t & 3) == 0) {
        static u16 neon[2];
        u8 p = (u8)((t >> 2) & 15), tri = p < 8 ? p : (u8)(15 - p);       /* 0..7..0 */
        u16 a = (u16)(((tri >> 2) << 8) | ((8 + tri) << 4) | (10 + (tri >> 1)));
        u16 b = (u16)(((8 + (7 - tri)) << 8) | (((7 - tri) >> 2) << 4) | (9 + ((7 - tri) >> 1)));
        neon[0] = c12_to_md(a); neon[1] = c12_to_md(b);
        PAL_setColors(0 * 16 + TA_NEON_A, neon, 2, DMA_QUEUE);           /* both background palettes */
        PAL_setColors(1 * 16 + TA_NEON_A, neon, 2, DMA_QUEUE);
    }
    if ((t % 3) == 0) {
        static u16 ramp[11];
        u8 ph = (u8)((t / 3) % 11);
        for (u8 i = 0; i < 11; i++) ramp[i] = ta_logo_ramp[(i + ph) % 11];
        PAL_setColors(2 * 16 + 1, ramp, 11, DMA_QUEUE);
    }
}

/* ------------------------------------------------------------------ logo zoom */

static void logo_show(u16 frame)       /* frame 0..LOGO_INTRO-1 of the pre-rendered shrink */
{
    static u32 tiles[TA_LOGO_SLOT * 8];
    static u16 map[TA_LOGO_TW * TA_LOGO_TH];
    const u16 buf = t_logo[frame & 1];                 /* double buffered: the shown frame's tiles stay put */
    const u16 first = ta_logo_foff[frame], n = ta_logo_foff[frame + 1] - first;
    for (u16 i = 0; i < n; i++)
        memcpy(&tiles[i * 8], &ta_logo_tiles[ta_logo_ftiles[first + i] * 8], 32);
    if (n) VDP_loadTileData(tiles, buf + 1, n, DMA_QUEUE);
    const u8 *m = ta_logo_fmap[frame];
    for (u16 i = 0; i < TA_LOGO_TW * TA_LOGO_TH; i++)
        map[i] = m[i] ? TILE_ATTR_FULL(PAL2, TRUE, FALSE, FALSE, buf + m[i]) : 0;
    VDP_setTileMapDataRect(BG_A, map, TA_LOGO_TX, TA_LOGO_TY, TA_LOGO_TW, TA_LOGO_TH, TA_LOGO_TW, DMA_QUEUE);
}

/* ------------------------------------------------------------------ ring of balls */

/* The hidden demo countdown: while the menu sits untouched, the ring loses a ball every 1/16 of the wait
 * (main.c: title_idle), colours first, then the black, the cue ball last - when it goes, the demo starts.
 * Any press brings them all back. Nothing says so on screen. */
static u8 ring_gone;                                   /* balls gone, 0..16 */
static const u8 ring_order[NUM_RING] = { 1, 8, 2, 9, 3, 10, 4, 11, 5, 12, 6, 13, 7, 14, 15, 0 };   /* red, yellow in turn */
void title_idle(u16 idle, u16 total)
{
    ring_gone = (u8)(total ? (u32)idle * NUM_RING / total : 0);
    if (ring_gone > NUM_RING) ring_gone = NUM_RING;
}

static void ring_update(void)
{
    /* draw_title(): the orbit advances every other frame; ball id sits id/16 of a turn round (aim_dir's
     * 256-step circle), so the 16 balls are 22.5 degrees apart and the ring turns 1/256 every 2 frames
     * (a full turn in 512 frames, 8.5 s); ellipse 138 x 84 px around (160, 104) */
    if ((anim_tick & 1) == 0) {
        for (u8 id = 0; id < NUM_RING; id++) {
            fx dx, dy;
            aim_dir((u8)((anim_tick >> 1) + id * 16), &dx, &dy);
            ring_x[id] = (s16)(160 + (s16)(((int16_t)(dx >> 8) * 138) >> 8));
            ring_y[id] = (s16)(104 + (s16)(((int16_t)(dy >> 8) * 84) >> 8));
        }
    }
    /* sprite list: the balls in front, then their shadows (the Neo Geo puts the shadow sprites in lower
     * slots, i.e. behind every ball); both at x - 7, y - 7 as in the original */
    bool gone[NUM_RING];
    for (u8 id = 0; id < NUM_RING; id++) gone[id] = FALSE;
    for (u8 k = 0; k < ring_gone; k++) gone[ring_order[k]] = TRUE;
    VDPSprite *sp = vdpSpriteCache;
    for (u16 pass = 0; pass < 2; pass++) {
        for (u8 id = 0; id < NUM_RING; id++, sp++) {
            u16 kind = pass ? 4 : id == 0 ? 0 : id == 15 ? 3 : id <= 7 ? 1 : 2;   /* cue, red, yellow, black */
            sp->y = (u16)(ring_y[id] - 7 + 0x80);
            sp->size_link = (u16)((SPRITE_SIZE(2, 2) << 8) | (u16)(sp - vdpSpriteCache + 1));
            sp->attribut = TILE_ATTR_FULL(PAL3, FALSE, FALSE, FALSE, t_ball + kind * 4);
            sp->x = (u16)(ring_x[id] - 7 + 0x80);
            if (gone[id]) { sp->y = 0; sp->x = 1; }  /* off the top (x 0 would mask other sprites) */
        }
    }
    sp[-1].size_link &= 0xFF00;                        /* end of the list */
    VDP_updateSprites(2 * NUM_RING, DMA_QUEUE);
}

/* ------------------------------------------------------------------ entry points */

static void go(tscreen_t s);

/* The main menu's bottom rows are centred on whole characters, so a word with an even number of letters
 * sits half a letter (4 px) right of one with an odd number. TOURNAMENT is moved back by scrolling its
 * screen band (lines 184-191: row 23 with its lifted letters; nothing else of BG_A is there) 4 px left, so it
 * lines up with LINK PLAY and OPTIONS. 0 on every other screen. */
static s16 row23_hs;
static void row23_nudge(s16 px)
{
    if (px == row23_hs) return;
    row23_hs = px;
    VDP_setHorizontalScrollTile(BG_A, 23, &row23_hs, 1, CPU);
}

void title_enter(void)
{
    VDP_setScreenWidth320();
    VDP_setPlaneSize(64, 32, TRUE);
    VDP_setHilightShadow(FALSE);
    PAL_setColors(0, palette_black, 64, CPU);
    VDP_clearPlane(BG_A, TRUE);
    VDP_clearPlane(BG_B, TRUE);
    VDP_resetSprites();
    VDP_setScrollingMode(HSCROLL_TILE, VSCROLL_PLANE);   /* by 8-line band: the menu's TOURNAMENT row (row23_nudge) */
    {
        static s16 zero[28];
        VDP_setHorizontalScrollTile(BG_A, 0, zero, 28, CPU);
        VDP_setHorizontalScrollTile(BG_B, 0, zero, 28, CPU);
    }
    row23_hs = 0;
    VDP_setVerticalScroll(BG_A, -BODY_DROP);          /* the text BODY_DROP pixels lower (main.c's load_graphics puts it back) */

    u16 idx = TILE_USER_INDEX;
    t_bg = idx;     idx += TA_BG_TILES;
    t_font = idx;   idx += TA_FONT_TILES;
    t_ball = idx;   idx += 5 * 4;
    t_logo[0] = idx; idx += TA_LOGO_SLOT;
    t_logo[1] = idx; idx += TA_LOGO_SLOT;
    for (u16 k = 0; k < 2; k++) { t_font_up[k] = idx; idx += TA_FONT_TILES; t_font_cap[k] = idx; idx += TA_FONT_TILES; }
    if (idx > TILE_USER_MAX_INDEX) SYS_die("VRAM: title tiles");
    VDP_loadTileData(ta_bg_tiles, t_bg, TA_BG_TILES, DMA);
    VDP_loadTileData(ta_font, t_font, TA_FONT_TILES, DMA);
    load_shifted_fonts();
    VDP_loadTileData(ta_ball_tiles, t_ball, 5 * 4, DMA);

    /* background on BG_B: generated map entries carry the palette (0/1) in bits 13-14 */
    static u16 row[40];
    for (u16 y = 0; y < 28; y++) {
        for (u16 x = 0; x < 40; x++) row[x] = (u16)(ta_bg_map[y * 40 + x] + t_bg);
        VDP_setTileMapDataRow(BG_B, row, y, 0, 40, CPU);
    }
    VDP_setBackgroundColor(0);                         /* PAL0 colour 0: the carpet's base navy */

    memset(text_cache, 0, sizeof text_cache);
    hi_rows = 0;
    panel_tall = FALSE;
    screen = TS_MENU;
    anim_tick = 0; logo_t = 0; setup_row = 0; ring_on = TRUE;
    for (u8 id = 0; id < NUM_RING; id++) { ring_x[id] = -64; ring_y[id] = -64; }

    PAL_setColors(0, ta_bg_pal, 32, CPU);
    PAL_setColors(32, ta_pal2, 16, CPU);
    PAL_setColors(48, ta_pal3, 16, CPU);
    if (tourney.on && tourney.playing) go(TS_TTABLE);  /* back from a tournament game: its table (not at power-on) */
    if (save_locked()) { bad_row = 0; bad_msg = 0; go(TS_SAVEBAD); }   /* saves there but unreadable: the player decides first */
}


/* The background's panel (rows 7-16) holds a header and five text rows. The stats and name screens
 * need more, so for them it is rebuilt taller from its own rows: top edge (7), header bar (8), the
 * interior's 4-row texture repeated over rows 9-19, one interior row for the page label (20) and the
 * panel's two bottom rows (21-22: the corner rivets, then the outer edge), just above the band. (It used
 * to keep the separator line above the label and drop the outer edge, so the panel looked cut off at the
 * bottom.) Only the panel's columns (2-37) change. */
#define TALL_LAST_TEXT 19
#define TALL_LABEL 20                 /* the label row under the text (the page, OPTIONS > ..., hints) */


static void bg_row(u16 y, u16 src)
{
    static u16 row[40];
    for (u16 x = 0; x < 40; x++) row[x] = (u16)(ta_bg_map[y * 40 + x] + t_bg);
    if (src != y) for (u16 x = 2; x < 38; x++) row[x] = (u16)(ta_bg_map[src * 40 + x] + t_bg);
    VDP_setTileMapDataRow(BG_B, row, y, 0, 40, CPU);
}

static void set_panel(bool tall)
{
    if (tall == panel_tall) return;
    panel_tall = tall;
    for (u16 y = 9; y <= 23; y++) {
        u16 src = y;
        if (tall) {
            if (y <= TALL_LAST_TEXT) src = (u16)(9 + (y - 9) % 4);
            else if (y == 20) src = 14;
            else if (y == 21) src = 15;
            else if (y == 22) src = 16;
        }
        bg_row(y, src);
    }
}

/* ------------------------------------------------------------------ menus (not in the original) */

/* The original menu was the English 8-ball rules panel. Here its header bar names the game mode (row 0,
 * LEFT/RIGHT changes it) and the four rows below hold that mode's options, in the original's layout. */
static u8 prow, stats_slot, stats_page, name_len, grid_x, grid_y, name_slot;
static bool name_cpu, name_new;
static char name_buf[NAME_LEN + 1];

enum { O_BIH, O_SHOTS, O_BLACK, O_OPP, O_PUSH, O_THREE, O_TARGET, O_PLAYERS, O_CPUS, O_LEVEL, O_END = 0xFF };
static const u8 mode_opts[GM_COUNT][5] = {
    { O_BIH, O_SHOTS, O_BLACK, O_OPP, O_END },        /* English: the original four rows */
    { O_OPP, O_END },                                 /* US 8-ball */
    { O_OPP, O_PUSH, O_THREE, O_END },                /* 9-ball */
    { O_OPP, O_PUSH, O_THREE, O_END },                /* 10-ball */
    { O_OPP, O_PUSH, O_THREE, O_END },                /* 7-ball */
    { O_OPP, O_END },                                 /* rotation */
    { O_OPP, O_TARGET, O_THREE, O_END },              /* 14.1 */
    { O_OPP, O_TARGET, O_THREE, O_END },              /* one pocket */
    { O_CPUS, O_LEVEL, O_END },                       /* cut-throat */
    { O_PLAYERS, O_CPUS, O_TARGET, O_LEVEL },         /* killer */
    { O_PLAYERS, O_CPUS, O_TARGET, O_LEVEL },         /* 3-ball */
    { O_TARGET, O_END },                              /* practice */
};
static const char *const mode_desc[GM_COUNT] = {
    "REDS V YELLOWS - BLACK TO FINISH", "SOLIDS V STRIPES - THEN THE 8", "LOWEST BALL FIRST - POT THE 9",
    "CALL YOUR BALL - POT THE 10", "LOWEST BALL FIRST - POT THE 7", "LOWEST FIRST - FIRST TO 61 POINTS",
    "CALL A BALL - A POINT A BALL", "8 BALLS IN YOUR FOOT POCKET", "KEEP YOURS, POT THEIRS - 3 PLAYERS",
    "ONE SHOT EACH - POT OR LOSE A LIFE", "3 BALLS IN THE FEWEST STROKES", "FREE PLAY - NO FOULS",
};
static const char *const level_name[CPU_LEVELS] = { "BEGINNER", "EASY", "NORMAL", "PRO" };

static u8 n_opts(u8 mode) { u8 n = 0; while (n < 5 && mode_opts[mode][n] != O_END) n++; return n > 4 ? 4 : n; }

static const u8 t141[] = { 25, 50, 75, 100, 150 }, t1p[] = { 8, 6, 4 }, t3b[] = { 6, 8, 10, 15, 20 };

static void cycle_target(game_config_t *c, s8 d)
{
    const u8 *tab = 0; u8 n = 0;
    if (c->mode == GM_STRAIGHT) { tab = t141; n = 5; }
    else if (c->mode == GM_ONEPOCKET) { tab = t1p; n = 3; }
    else if (c->mode == GM_THREEBALL) { tab = t3b; n = 5; }
    if (tab) {
        u8 i = 0; while (i < n && tab[i] != c->target) i++;
        if (i >= n) i = 0;
        c->target = tab[(i + n + d) % n];
    } else if (c->mode == GM_KILLER) c->target = (u8)(1 + (c->target - 1 + 5 + d) % 5);
    else if (c->mode == GM_PRACTICE) c->target = (u8)((c->target + 3 + d) % 3);
}

/* DEBUG MODE (until power off): on the main menu, after the 2nd ball of the ring has gone and before the
 * 3rd goes, pad 1 presses UP, DOWN, LEFT, RIGHT (the same again turns it off). It shows LINK TEST under
 * OPTIONS and lets the computer take the first seat (P1 here, each console's first seat on LINK PLAY);
 * without it the first seat is always a person or a guest and CPUs only fill the other seats. */
bool debug_mode;

static void set_cpus(game_config_t *c, u8 cpus)       /* the last `cpus` seats are the computer */
{
    u8 seats = c->mode == GM_CUTTHROAT ? 3 : c->players;
    if (cpus > seats) cpus = seats;
    if (!debug_mode && cpus >= seats) cpus = seats - 1;   /* P1 stays a person */
    c->cpu_mask = 0;
    for (u8 s = seats - cpus; s < seats; s++) c->cpu_mask |= (u8)(1u << s);
}
static u8 count_cpus(const game_config_t *c) { u8 n = 0; for (u8 s = 0; s < GM_MAX_PLAYERS; s++) n += (c->cpu_mask >> s) & 1; return n; }

/* out of debug mode: a CPU left in the first seat (set in debug, kept in the save) goes back to a person */
static void p1_person(save_t *sv)
{
    if (debug_mode) return;
    for (u8 m = 0; m < GM_COUNT; m++) {
        game_config_t *c = &sv->cfg[m];
        if (c->cpu_mask & 1) set_cpus(c, count_cpus(c));
    }
}

static void change_opt(game_config_t *c, u8 opt, s8 d)
{
    switch (opt) {
    case O_BIH:   c->eng.ball_in_hand = !c->eng.ball_in_hand; break;
    case O_SHOTS: c->eng.shots_after_foul = c->eng.shots_after_foul == 1 ? 2 : 1; break;
    case O_BLACK: c->eng.black_on_break = c->eng.black_on_break == BLACK_BREAK_RESPOT ? BLACK_BREAK_RERACK : BLACK_BREAK_RESPOT; break;
    case O_OPP: {                                     /* 2 PLAYERS, CPU BEGINNER .. CPU PRO; debug: 2 CPU BEGIN .. 2 CPU PRO */
        const u8 nv = debug_mode ? 2 * CPU_LEVELS + 1 : CPU_LEVELS + 1;
        u8 v = (c->cpu_mask & 1) ? (u8)(CPU_LEVELS + 1 + c->cpu_level) : (c->cpu_mask & 2) ? (u8)(c->cpu_level + 1) : 0;
        if (v >= nv) v = 0;
        v = (u8)((v + nv + d) % nv);
        c->cpu_mask = v == 0 ? 0 : v <= CPU_LEVELS ? 2 : 3;
        if (v) c->cpu_level = (u8)((v - 1) % CPU_LEVELS);
        break; }
    case O_PUSH:  c->push_out = !c->push_out; break;
    case O_THREE: c->three_foul = !c->three_foul; break;
    case O_TARGET: cycle_target(c, d); break;
    case O_PLAYERS: {
        u8 lo = c->mode == GM_THREEBALL ? 1 : 2, cpus = count_cpus(c);
        c->players = (u8)(lo + (c->players - lo + (GM_LOCAL_PLAYERS - lo + 1) + d) % (GM_LOCAL_PLAYERS - lo + 1));
        set_cpus(c, cpus);
        break; }
    case O_CPUS: {
        u8 seats = c->mode == GM_CUTTHROAT ? 3 : c->players;
        const u8 nv = debug_mode ? (u8)(seats + 1) : seats;    /* debug: every seat can be the computer */
        set_cpus(c, (u8)((count_cpus(c) + nv + d) % nv));
        break; }
    case O_LEVEL: c->cpu_level = (u8)((c->cpu_level + CPU_LEVELS + d) % CPU_LEVELS); break;
    }
}

static void opt_text(const game_config_t *c, u8 opt, const char **label, char *val)
{
    static const char *const tlabel[GM_COUNT] = { "", "", "", "", "", "", "POINTS TO WIN", "BALLS TO WIN", "", "LIVES", "STROKE LIMIT", "RACK" };
    val[0] = 0;
    switch (opt) {
    case O_BIH:   *label = "BALL IN HAND";     mini_snprintf(val, 12, "%s", c->eng.ball_in_hand ? "ON" : "OFF"); break;
    case O_SHOTS: *label = "SHOTS AFTER FOUL"; mini_snprintf(val, 12, "%d", c->eng.shots_after_foul); break;
    case O_BLACK: *label = "BLACK ON BREAK";   mini_snprintf(val, 12, "%s", c->eng.black_on_break == BLACK_BREAK_RESPOT ? "RESPOT" : "RE-RACK"); break;
    case O_OPP:   *label = "OPPONENT";
        if (c->cpu_mask & 1) mini_snprintf(val, 16, "2 CPU %s", c->cpu_level ? level_name[c->cpu_level] : "BEGIN");   /* 12 at most: the value column */
        else if (c->cpu_mask & 2) mini_snprintf(val, 16, "CPU %s", level_name[c->cpu_level]); else mini_snprintf(val, 16, "2 PLAYERS");
        break;
    case O_PUSH:  *label = "PUSH-OUT";         mini_snprintf(val, 12, "%s", c->push_out ? "ON" : "OFF"); break;
    case O_THREE: *label = "THREE FOULS";      mini_snprintf(val, 12, "%s", !c->three_foul ? "OFF" : c->mode == GM_STRAIGHT ? "-15" : "LOSE"); break;
    case O_TARGET: *label = tlabel[c->mode];
        if (c->mode == GM_PRACTICE) mini_snprintf(val, 12, "%s", c->target == 1 ? "9-BALL" : c->target == 2 ? "3 BALLS" : "15 BALLS");
        else mini_snprintf(val, 12, "%d", c->target);
        break;
    case O_PLAYERS: *label = "PLAYERS";        mini_snprintf(val, 12, "%d", c->players); break;
    case O_CPUS:  *label = "CPU PLAYERS";      mini_snprintf(val, 12, "%d", count_cpus(c)); break;
    default:      *label = "CPU LEVEL";        mini_snprintf(val, 12, "%s", level_name[c->cpu_level]); break;
    }
}

static void centre_text(u16 row, const char *s, bool hi)
{
    char l[40];
    u16 n = 0; while (s[n]) n++;
    u16 pad = n < 38 ? (38 - n) / 2 : 0, i = 0;
    for (; i < pad; i++) l[i] = ' ';
    for (u16 k = 0; k < n && i < 38; k++) l[i++] = s[k];
    l[i] = 0;
    put_text(row, l, hi);
}
static void put_centre(u16 row, const char *s) { centre_text(row, s, FALSE); }

static void put_centre_hi(u16 row, const char *s) { centre_text(row, s, TRUE); }

static void clear_rows(u16 a, u16 b) { for (u16 r = a; r <= b; r++) put_line(r, ""); }

static void name_of(const save_t *sv, u8 p, char *out)    /* trimmed profile name */
{
    u8 n = NAME_LEN;
    while (n && sv->prof[p].name[n - 1] == ' ') n--;
    for (u8 i = 0; i < n; i++) out[i] = sv->prof[p].name[i];
    out[n] = 0;
}

static void draw_menu(const save_t *sv)
{
    char l[48], v[16];
    const u8 mode = sv->mode;
    const game_config_t *c = &sv->cfg[mode];
    mini_snprintf(l, sizeof l, setup_row == 0 ? "< %s >" : "%s", game_mode_name(mode));
    put_centre(8, l);
    u8 n = n_opts(mode);
    for (u8 r = 0; r < 4; r++) {
        if (r < n) {
            const char *label;
            opt_text(c, mode_opts[mode][r], &label, v);
            mini_snprintf(l, sizeof l, "    %c%-16s: %s", setup_row == r + 1 ? '>' : ' ', label, v);
            put_line(9 + r, l);
        } else put_line(9 + r, "");
    }
    if (debug_mode) put_line(14, "        PRESS A TO START   DEBUG"); else put_line(14, "           PRESS A TO START");
    put_centre(17, mode_desc[mode]);
    /* TOURNAMENT, LINK PLAY and OPTIONS: the last rows of the menu, reached with up/down like the others;
       each centred on the screen (the chosen one as "> NAME <"), evenly spaced (rows 23, 25, 27) */
    const u8 tr = (u8)(n + 1);                         /* then LINK PLAY (n + 2) and OPTIONS (n + 3) */
    const char *lab[3] = { tourney.on ? "TOURNAMENT (ON)" : "TOURNAMENT", "LINK PLAY", "OPTIONS" };
    for (u8 k = 0; k < 3; k++) {
        const bool sel = setup_row == tr + k;
        char t[24], r[40];
        mini_snprintf(t, sizeof t, sel ? "> %s <" : "%s", lab[k]);
        u8 m = 0; while (t[m]) m++;
        for (u8 i = 0; i < 38; i++) r[i] = ' ';
        r[38] = 0;
        const u8 x0 = (u8)((38 - m) / 2);
        for (u8 i = 0; i < m; i++) r[x0 + i] = t[i];
        if (k == 0) row23_nudge((m & 1) ? 0 : -4);     /* an even length: half a letter left, in line with the others */
        if (k == 2) {                                   /* bottom left: the console's mode; bottom right: the version */
            const char *tv = SYS_isPAL() ? "PAL" : "NTSC";
            for (u8 i = 0; tv[i]; i++) r[i] = tv[i];
            u16 vl = 0; while (NP_VERSION[vl]) vl++;
            for (u16 i = 0; i < vl; i++) r[38 - vl + i] = NP_VERSION[i];
        }
        put_text((u16)(23 + 2 * k), r, sel);
    }
}

/* ---- player select: a save (or guest) for every seat; CPU seats take CPU saves ---- */
static u8 game_seat_count(const save_t *sv)
{
    game_t tmp; tmp.cfg = sv->cfg[sv->mode];
    return (u8)game_seats(&tmp);
}
static bool seat_is_cpu(const save_t *sv, u8 s) { return (sv->cfg[sv->mode].cpu_mask >> s) & 1; }
static bool save_fits(const save_t *sv, u8 p, u8 seat)      /* a person's save in a person's seat, a CPU's in a CPU's */
{
    return p < NUM_PROFILES && sv->prof[p].used && (sv->prof[p].kind == PK_CPU) == seat_is_cpu(sv, seat);
}
static u8 human_seats(const save_t *sv, u8 *seat)
{
    const game_config_t *c = &sv->cfg[sv->mode];
    game_t tmp; tmp.cfg = *c;
    u8 n = 0, seats = (u8)game_seats(&tmp);
    for (u8 s = 0; s < seats; s++) if (!((c->cpu_mask >> s) & 1)) seat[n++] = s;
    return n;
}

static bool profile_taken(const save_t *sv, u8 p, u8 except_seat)
{
    for (u8 s = 0; s < GM_LOCAL_PLAYERS; s++) if (s != except_seat && sv->seat_profile[s] == p) return TRUE;
    return FALSE;
}

static void cycle_profile(save_t *sv, u8 seat, s8 d)
{
    s16 p = sv->seat_profile[seat] == 0xFF ? -1 : sv->seat_profile[seat];
    for (u8 k = 0; k < NUM_PROFILES + 1; k++) {
        p += d;
        if (p >= NUM_PROFILES) p = -1;
        if (p < -1) p = NUM_PROFILES - 1;
        if (p == -1) break;
        if (save_fits(sv, (u8)p, seat) && !profile_taken(sv, (u8)p, seat)) break;
    }
    sv->seat_profile[seat] = p < 0 ? 0xFF : (u8)p;
}

static void draw_players(const save_t *sv)
{
    char l[48], nm[NAME_LEN + 1];
    const game_config_t *c = &sv->cfg[sv->mode];
    u8 seats = game_seat_count(sv);
    put_centre(8, "WHO IS PLAYING?");
    for (u8 r = 0; r < 4; r++) {
        if (r < seats) {
            const bool cpu = seat_is_cpu(sv, r);
            const u8 p = sv->seat_profile[r];
            char lab[12], v[20]; mini_snprintf(lab, sizeof lab, "PLAYER %d", r + 1);
            if (save_fits(sv, p, r)) {
                name_of(sv, p, nm);
                if (cpu) mini_snprintf(v, sizeof v, "%s %s", nm, level_name[sv->prof[p].cpu_level]); else mini_snprintf(v, sizeof v, "%s", nm);
            } else if (cpu) mini_snprintf(v, sizeof v, "CPU %s", level_name[c->cpu_level]);
            else mini_snprintf(v, sizeof v, "GUEST");
            mini_snprintf(l, sizeof l, "    %c%-8s: %s", r == prow ? '>' : ' ', lab, v);
            put_line(9 + r, l);
        } else put_line(9 + r, "");
    }
    put_line(14, "           PRESS A TO START");
    put_centre(17, seat_is_cpu(sv, prow) ? "LEFT/RIGHT: A CPU SAVE OR PLAIN CPU" : "LEFT/RIGHT: A SAVE OR GUEST");
    put_line(25, "UP/DOWN SELECT  LEFT/RIGHT CHANGE");
    put_line(27, "            B BACK");
}

/* ---- statistics ---- */
/* Every row sits inside the tall panel: text from column 4 to 35 (32 characters). Two label/value pairs
 * a row, labels 10 wide, values right-aligned in 5: "GAMES        12  WON           5". */
static void fmt_pct(char *b, int n, u32 a, u32 t) { mini_snprintf(b, n, "%d%%", t ? (int)((a * 100u + t / 2) / t) : 0); }
static void fmt_num(char *b, int n, u32 v) { mini_snprintf(b, n, "%u", (unsigned)(v > 99999 ? 99999 : v)); }

static void stat_pair(char *out, const char *l1, const char *v1, const char *l2, const char *v2)
{
    mini_snprintf(out, 40, "   %-10s%5s %-10s%5s", l1, v1, l2 ? l2 : "", v2 ? v2 : "");
}

static void stat_nums(char *out, const char *l1, u32 n1, const char *l2, u32 n2)
{
    char a[8], b[8];
    fmt_num(a, sizeof a, n1); fmt_num(b, sizeof b, n2);
    stat_pair(out, l1, a, l2, b);
}

#define STAT_ROWS (TALL_LAST_TEXT - 9 + 1)        /* 11 rows, 9-19 */
#define STATS_PAGES 5                             /* overall, fouls and CPU, games 1/2, games 2/2, rankings */

/* rankings order: placed saves (RANK_MIN+ ranked games) first, then by win percentage, wins, games */
static bool rank_before(const profile_t *a, const profile_t *b)
{
    const bool pa = a->rank_played >= RANK_MIN, pb = b->rank_played >= RANK_MIN;
    if (pa != pb) return pa;
    const u32 l = (u32)a->rank_won * b->rank_played, r = (u32)b->rank_won * a->rank_played;
    if (a->rank_played && b->rank_played && l != r) return l > r;
    if (!a->rank_played != !b->rank_played) return a->rank_played != 0;
    if (a->rank_won != b->rank_won) return a->rank_won > b->rank_won;
    return a->rank_played > b->rank_played;
}

static bool stats_dirty = TRUE;       /* the stats text only changes with the slot, page or a profile edit */

static void draw_stats(const save_t *sv)
{
    static u8 last_key;
    const u8 key = (u8)(stats_slot | (stats_page << 4));
    if (!stats_dirty && key == last_key) return;      /* formatting it all costs more than a frame */
    stats_dirty = FALSE; last_key = key;
    char l[48], a[12], b[12], nm[NAME_LEN + 1];
    const profile_t *p = &sv->prof[stats_slot];
    if (p->used) {
        name_of(sv, stats_slot, nm);
        /* 26 characters fit between the header bar's rivets: a CPU save's level goes on the page label */
        mini_snprintf(l, sizeof l, "< %d %s%s >", stats_slot + 1, nm, sv->master == stats_slot ? " - MASTER" : "");
    } else mini_snprintf(l, sizeof l, "< %d EMPTY SAVE >", stats_slot + 1);
    put_centre(8, l);
    static const char *const page_name[STATS_PAGES] = { "OVERALL", "FOULS AND CPU", "GAMES 1/2", "GAMES 2/2", "RANKINGS" };
    if (p->used && stats_page == STATS_PAGES - 1) mini_snprintf(l, sizeof l, "%d/%d RANKINGS: %d GAMES TO RANK", STATS_PAGES, STATS_PAGES, RANK_MIN);
    else if (p->used && p->kind == PK_CPU) mini_snprintf(l, sizeof l, "%d/%d %s - CPU %s", stats_page + 1, STATS_PAGES, page_name[stats_page], level_name[p->cpu_level]);
    else if (p->used) mini_snprintf(l, sizeof l, "PAGE %d/%d: %s", stats_page + 1, STATS_PAGES, page_name[stats_page]);
    else l[0] = 0;
    put_centre(TALL_LABEL, l);
    char row[STAT_ROWS][40];
    for (u8 i = 0; i < STAT_ROWS; i++) row[i][0] = 0;
    s8 hi_row = -1;                                   /* the shown save's line in the rankings (shimmers) */
    if (!p->used) {
        mini_snprintf(row[3], 40, "        NO SAVE IN THIS SLOT");
        mini_snprintf(row[5], 40, "       PRESS A TO CREATE ONE");
        if (sv->master >= NUM_PROFILES) mini_snprintf(row[7], 40, "     THE FIRST SAVE IS THE MASTER");
    } else if (stats_page == 0) {
        u32 games = 0, won = 0, lost = 0;
        for (u8 m = 0; m < GM_COUNT; m++) { games += p->mode[m].played; won += p->mode[m].won; lost += p->mode[m].lost; }
        stat_nums(row[0], "GAMES", games, "WON", won);
        fmt_num(a, sizeof a, lost); fmt_pct(b, sizeof b, won, games);
        stat_pair(row[1], "LOST", a, "WIN RATE", b);
        stat_nums(row[2], "STREAK", p->streak, "BEST STRK", p->best_streak);
        stat_nums(row[3], "SHOTS", p->shots, "POTTED", p->pots);
        fmt_pct(a, sizeof a, p->pot_shots, p->shots); fmt_num(b, sizeof b, p->best_run);
        stat_pair(row[4], "POT RATE", a, "BEST RUN", b);
        stat_nums(row[5], "BREAKS", p->breaks, "BREAK POTS", p->break_pots);
        stat_nums(row[6], "BREAK+RUN", p->break_runs, "WON ON BRK", p->break_dishes);
        u32 in10 = (u32)p->longest_pot * 780u / 4096u;   /* 1/16 px -> 1/10 inch (256 px = 78 in) */
        mini_snprintf(a, sizeof a, "%d.%d", (int)(in10 / 10), (int)(in10 % 10));
        u32 h10 = p->time_s / 360; if (h10 > 9999) h10 = 9999;   /* tenths of an hour */
        mini_snprintf(b, sizeof b, "%d.%d", (int)(h10 / 10), (int)(h10 % 10));
        stat_pair(row[7], "LONGEST IN", a, "HOURS", b);
        fmt_num(a, sizeof a, p->safeties); fmt_pct(b, sizeof b, p->safety_wins, p->safeties);
        stat_pair(row[8], "SAFE/MISS", a, "OPP FAILED", b);
        stat_nums(row[9], "PUSH-OUTS", p->pushouts, "V PEOPLE", p->games_vs_humans);
        fmt_num(a, sizeof a, p->abandoned);
        stat_pair(row[10], "ABANDONED", a, 0, 0);
    } else if (stats_page == STATS_PAGES - 1) {
        /* Rankings: every save by win percentage in ranked games (finished games against another save).
         * Saves with RANK_MIN or more ranked games are placed 1, 2, 3...; the rest follow unplaced ("--"),
         * in the same order. Ties: more wins, then more games, then the lower slot. */
        u8 ord[NUM_PROFILES], n = 0;
        for (u8 k = 0; k < NUM_PROFILES; k++) if (sv->prof[k].used) ord[n++] = k;
        for (u8 i = 1; i < n; i++) {                  /* insertion sort, best first */
            u8 v = ord[i]; s8 j = (s8)(i - 1);
            while (j >= 0 && rank_before(&sv->prof[v], &sv->prof[ord[j]])) { ord[j + 1] = ord[j]; j--; }
            ord[j + 1] = v;
        }
        mini_snprintf(row[0], 40, "   %-4s%-9s%6s%6s%7s", "POS", "NAME", "GAMES", "WON", "WIN");
        u8 place = 0;
        for (u8 i = 0; i < n; i++) {
            const profile_t *q = &sv->prof[ord[i]];
            char pos[4];
            if (q->rank_played >= RANK_MIN) mini_snprintf(pos, sizeof pos, "%d", ++place); else mini_snprintf(pos, sizeof pos, "--");
            name_of(sv, ord[i], nm);
            fmt_pct(a, sizeof a, q->rank_won, q->rank_played);
            mini_snprintf(row[1 + i], 40, "   %-4s%-9s%6u%6u%7s", pos, nm, q->rank_played, q->rank_won, q->rank_played ? a : "-");
            if (ord[i] == stats_slot) hi_row = (s8)(1 + i);
        }
    } else if (stats_page == 1) {
        mini_snprintf(row[0], 40, "   FOULS");
        stat_nums(row[1], "SCRATCH", p->fouls[SF_SCRATCH], "NO HIT", p->fouls[SF_NO_CONTACT]);
        stat_nums(row[2], "WRONG BALL", p->fouls[SF_WRONG_FIRST], "NO CUSHION", p->fouls[SF_NO_RAIL]);
        stat_nums(row[3], "BAD BREAK", p->fouls[SF_BAD_BREAK], "3 IN A ROW", p->fouls[SF_THREE]);
        mini_snprintf(row[5], 40, "   %-11s%6s%6s%8s", "V CPU", "WON", "LOST", "WIN");
        for (u8 lv = 0; lv < CPU_LEVELS; lv++) {
            fmt_pct(a, sizeof a, p->cpu_won[lv], (u32)p->cpu_won[lv] + p->cpu_lost[lv]);
            mini_snprintf(row[6 + lv], 40, "   %-11s%6u%6u%8s", level_name[lv], p->cpu_won[lv], p->cpu_lost[lv], a);
        }
    } else {
        mini_snprintf(row[0], 40, "   %-11s%5s%5s%5s%5s", "GAME", "PLAY", "WON", "LOST", "BEST");
        for (u8 k = 0; k < 6; k++) {
            u8 m = (u8)((stats_page - 2) * 6 + k);
            if (m == GM_PRACTICE) {                   /* the last row: link games (any mode) instead of practice */
                mini_snprintf(row[1 + k], 40, "   %-11s%5u%5u%5u%5s", "LINK", p->link_played, p->link_won, p->link_lost, "-");
                continue;
            }
            static const char *const shortn[GM_COUNT] = { "ENGLISH 8", "US 8-BALL", "9-BALL", "10-BALL", "7-BALL", "ROTATION",
                                                         "STRAIGHT", "ONE POCKET", "CUT-THROAT", "KILLER", "3-BALL", "PRACTICE" };
            const mode_stat_t *ms = &p->mode[m];
            mini_snprintf(row[1 + k], 40, "   %-11s%5u%5u%5u%5u", shortn[m], ms->played, ms->won, ms->lost, ms->best);
        }
        if (stats_page == 3)                          /* tournaments: finished as an entrant, won, lost */
            mini_snprintf(row[7], 40, "   %-11s%5u%5u%5u%5s", "TOURNAMENT", p->tourney_played, p->tourney_won,
                          p->tourney_played > p->tourney_won ? p->tourney_played - p->tourney_won : 0, "-");
        mini_snprintf(row[8], 40, "   BEST: TOP SCORE ROT/14.1/1P");
        mini_snprintf(row[9], 40, "   FEWEST STROKES 3-BALL, ELSE");
        mini_snprintf(row[10], 40, stats_page == 3 ? "   BEST RUN. LINK: CABLE + ONLINE" : "   BEST RUN");
    }
    for (u8 i = 0; i < STAT_ROWS; i++) put_text(9 + i, row[i], (s8)i == hi_row);
    put_line(25, p->used ? "  L/R SAVE  U/D PAGE  A EDIT  B BACK" : "  L/R SAVE   A CREATE   B BACK");
    put_line(27, "");
}

/* ---- how saves work: shown the first time the stats are opened on a save (sv->intro_seen), so nobody
 * starts making saves without knowing about passcodes and the master. Two pages; the buttons do nothing
 * for INTRO_WAIT frames on each, so a press meant for the menu can't skip it. ---- */
#define INTRO_WAIT 120                /* 2 seconds */
static u8 intro_page, intro_wait;
#define INTRO_PAGES 3
static const char *const intro_text[INTRO_PAGES][11] = {   /* 29 characters at most: inside the panel */
    { "YOU HAVE 10 SAVE SLOTS.", "", "A SAVE IS A PERSON OR A CPU", "PLAYER, WITH ITS OWN STATS", "AND RANKING.", "",
      "ANYONE CAN PLAY AS ANY SAVE,", "AND CPU SAVES CAN TAKE THE", "CPU SEATS.", "", "" },
    { "STATS ARE SAVED WHEN A GAME", "ENDS. QUITTING A GAME COUNTS", "AS ABANDONED, NOT LOST.", "", "",
      "EVERY SAVE HAS A PASSCODE OF", "4 TO 6 PRESSES (D-PAD, A, B,", "C). IT IS ONLY NEEDED TO", "EDIT OR ERASE THAT SAVE.", "", "" },
    { "THE FIRST SAVE MADE IS THE", "MASTER. THE MASTER PASSCODE", "CAN DELETE ANY SAVE, OR WIPE", "THEM ALL FROM", "OPTIONS > MEMORY.", "",
      "", "WRITE YOUR PASSCODES DOWN!", "", "", "" },
};
#define INTRO_HI 7                    /* the last page's shimmering line */
static const char *const intro_head[INTRO_PAGES] = { "HOW SAVES WORK  1/3", "STATS AND PASSCODES  2/3", "THE MASTER SAVE  3/3" };   /* 26 at most: between the bar's rivets */

static void draw_intro(void)
{
    put_centre(8, intro_head[intro_page]);
    for (u8 i = 0; i < 11; i++) {
        const char *t = intro_text[intro_page][i];
        if (intro_page == INTRO_PAGES - 1 && i == INTRO_HI) put_centre_hi((u16)(9 + i), t); else put_centre((u16)(9 + i), t);
    }
    put_centre(TALL_LABEL, intro_wait ? "PLEASE READ..." : intro_page < INTRO_PAGES - 1 ? "A: NEXT PAGE" : "A: GO TO THE SAVES");
    put_line(25, "");
    put_line(27, "");
}

/* ---- name entry ---- */
/* A QWERTY keyboard: the number row, the three letter rows staggered as on a real keyboard, and a bottom
 * row of SPACE / DEL / END. Each key is 3 columns wide ('>' marks the selected one). UP/DOWN moves to the
 * key nearest above or below; LEFT/RIGHT wraps along the row. */
#define KB_ROWS 5
#define KB_BOTTOM 4                   /* SPACE, DEL, END */
#define KB_LEFT 4                     /* text column of the keyboard's left edge */
static const char *const kb_rows[KB_ROWS] = { "1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM", " <." };
static const u8 kb_off[KB_ROWS] = { 0, 1, 2, 4, 0 };
static const u8 kb_bottom_x[3] = { 4, 14, 22 };
static const char *const kb_bottom_name[3] = { "SPACE", "DEL", "END" };
static u8 kb_len(u8 y) { u8 n = 0; while (kb_rows[y][n]) n++; return n; }
static u8 kb_x(u8 y, u8 x) { return y == KB_BOTTOM ? kb_bottom_x[x] : (u8)(kb_off[y] + x * 3); }   /* key's column */
static u8 kb_mid(u8 y, u8 x) { return (u8)(kb_x(y, x) + (y == KB_BOTTOM ? 3 : 1)); }              /* its middle */
static u8 kb_nearest(u8 y, u8 col)
{
    u8 best = 0, bd = 255;
    for (u8 x = 0; x < kb_len(y); x++) { u8 m = kb_mid(y, x); u8 dd = (u8)(m > col ? m - col : col - m); if (dd < bd) { bd = dd; best = x; } }
    return best;
}

static void draw_name(void)
{
    char l[48];
    put_centre(8, name_cpu ? "NAME YOUR CPU PLAYER" : "ENTER YOUR NAME");
    char shown[NAME_LEN * 2 + 1];
    for (u8 i = 0; i < NAME_LEN; i++) { shown[i * 2] = i < name_len ? name_buf[i] : (i == name_len && (anim_tick & 16) ? ' ' : '-'); shown[i * 2 + 1] = ' '; }
    shown[NAME_LEN * 2] = 0;
    put_centre(10, shown);
    put_line(11, "");
    static const u8 kb_screen_row[KB_ROWS] = { 12, 13, 14, 15, 17 };
    for (u8 y = 0; y < KB_ROWS; y++) {
        for (u8 i = 0; i < 38; i++) l[i] = ' ';
        l[38] = 0;
        for (u8 x = 0; x < kb_len(y); x++) {
            u8 c = (u8)(KB_LEFT + kb_x(y, x));
            l[c] = (grid_y == y && grid_x == x) ? '>' : ' ';
            if (y == KB_BOTTOM) { const char *n = kb_bottom_name[x]; for (u8 k = 0; n[k]; k++) l[c + 1 + k] = n[k]; }
            else l[c + 1] = kb_rows[y][x];
        }
        put_line(kb_screen_row[y], l);
    }
    put_line(16, ""); put_line(18, ""); put_line(19, "");
    put_centre(TALL_LABEL, "D-PAD MOVE   A TYPE");
    put_line(25, "    A TYPE   B DELETE   START DONE");
    put_line(27, "");
}

/* ---- options (C on the title): MUSIC for now ---- */
static u8 opt_row, mus_row, lib_row, lib_top, gen_row, gen_top, cur_genre;
static const char *const OPT_ITEM[] = { "MUSIC", "MEMORY", "STATS", "REWARDS", "LINK TEST" };
static const char *const OPT_DESC[] = { "ON/OFF, PLAY MODE AND SONGS", "SAVES: DELETE ONE, OR WIPE THEM ALL",
                                        "SAVES, THEIR STATS AND RANKINGS",
                                        "PRIZES FROM NEO-POOL-MD-LINK",
                                        "CHECK THE LINK CABLE (PORT 2)" };
enum { OR_MUSIC, OR_MEMORY, OR_STATS, OR_REWARDS, OR_LINK };
#define OPT_N (debug_mode ? 5 : 4)                    /* LINK TEST: debug mode only */
#define LIST_ROWS 11                                  /* the tall panel's text rows, 9-19 */

static void draw_options(void)
{
    char l[48];
    put_centre(8, "OPTIONS");
    if (opt_row >= OPT_N) opt_row = 0;
    for (u8 r = 0; r < 5; r++) {
        if (r < OPT_N) { mini_snprintf(l, sizeof l, "    %c%s", opt_row == r ? '>' : ' ', OPT_ITEM[r]); put_line(9 + r, l); }
        else put_line(9 + r, "");
    }
    put_line(14, "           PRESS A TO OPEN");
    put_centre(17, OPT_DESC[opt_row]);
    put_line(25, "UP/DOWN SELECT  A OPEN");
    put_line(27, "            B BACK");
}


static u8 songs_on(u8 g, u8 *total)                  /* g = 0xFF: the whole library */
{
    static u8 ids[MUS_LIB_MAX];
    if (g == 0xFF) {                                   /* every genre (the title music is in none of them) */
        u8 on = 0, n = 0, t;
        for (u8 k = 0; k < lib_genres(); k++) { on += songs_on(k, &t); n += t; }
        if (total) *total = n;
        return on;
    }
    u8 n = lib_in_genre(g, ids), on = 0;
    for (u8 i = 0; i < n; i++) on += lib_on(ids[i]);
    if (total) *total = n;
    return on;
}

static void draw_music(const save_t *sv)
{
    char l[48], v[16];
    const music_cfg_t *m = &sv->mus;
    put_centre(8, "MUSIC");
    for (u8 r = 0; r < 5; r++) {
        const char *label;
        switch (r) {
        case 0: label = "MUSIC";         mini_snprintf(v, sizeof v, "%s", m->volume == MV_OFF ? "OFF" : "ON"); break;
        case 1: label = "SOUND EFFECTS"; mini_snprintf(v, sizeof v, "%s", m->sfx == MV_OFF ? "OFF" : "ON"); break;
        case 2: label = "PLAY MODE";     mini_snprintf(v, sizeof v, "%s", m->shuffle ? "RANDOM" : "SEQUENTIAL"); break;
        case 3: label = "PLAY TIMER";    mini_snprintf(v, sizeof v, "%d MINUTE%s", m->timer, m->timer == 1 ? "" : "S"); break;
        default: { u8 t, on = songs_on(0xFF, &t); label = "LIBRARY"; mini_snprintf(v, sizeof v, "%d/%d ON", on, t); break; }
        }
        mini_snprintf(l, sizeof l, "    %c%-16s: %s", mus_row == r ? '>' : ' ', label, v);
        put_line(9 + r, l);
    }
    put_line(14, "");
    put_centre(15, "NOW PLAYING");
    const u8 now = music_now();
    put_centre(16, m->volume == MV_OFF ? "MUSIC OFF" : now != 0xFF ? lib_name(now) : songs_on(0xFF, 0) ? "" : "NO SONGS SWITCHED ON");
    for (u8 r = 17; r <= 19; r++) put_line(r, "");
    put_centre(TALL_LABEL, "OPTIONS > MUSIC");
    put_line(25, mus_row == 4 ? "UP/DOWN SELECT  A OPEN LIBRARY" : "UP/DOWN SELECT  LEFT/RIGHT CHANGE");
    put_line(27, "            B BACK");
}

static void keep_visible(u8 row, u8 *top, u8 n)
{
    if (row < *top) *top = row;
    if (row >= *top + LIST_ROWS) *top = (u8)(row - LIST_ROWS + 1);
    if (n <= LIST_ROWS) *top = 0;
}

static void draw_library(void)
{
    char l[48], v[16];
    const u8 n = lib_genres();
    keep_visible(lib_row, &lib_top, n);
    put_centre(8, "LIBRARY");
    for (u8 r = 0; r < LIST_ROWS; r++) {
        const u8 g = (u8)(lib_top + r);
        if (g < n) {
            u8 t, on = songs_on(g, &t);
            mini_snprintf(v, sizeof v, "%d/%d ON", on, t);
            const u8 now = music_now();             /* '*': the genre the song playing is from */
            mini_snprintf(l, sizeof l, "    %c%c%-15s : %-10s", lib_row == g ? '>' : ' ', now != 0xFF && lib_genre_of(now) == g ? '*' : ' ',
                          lib_genre_name(g), v);
            put_line(9 + r, l);
        } else put_line(9 + r, "");
    }
    u8 t, on = songs_on(0xFF, &t);
    mini_snprintf(l, sizeof l, "%d OF %d SONGS ON", on, t);
    put_centre(TALL_LABEL, l);
    put_line(25, music_now() != 0xFF ? "UP/DOWN SELECT  A OPEN  * PLAYING" : "UP/DOWN SELECT  A OPEN GENRE");
    put_line(27, "            B BACK");
}

static void draw_genre(void)
{
    char l[48];
    u8 ids[MUS_LIB_MAX];
    const u8 n = lib_in_genre(cur_genre, ids), now = music_now();
    keep_visible(gen_row, &gen_top, n);
    put_centre(8, lib_genre_name(cur_genre));
    for (u8 r = 0; r < LIST_ROWS; r++) {
        const u8 k = (u8)(gen_top + r);
        if (k < n) {
            mini_snprintf(l, sizeof l, "   %c%c%-18s : %s", gen_row == k ? '>' : ' ', ids[k] == now ? '*' : ' ',
                          lib_name(ids[k]), lib_on(ids[k]) ? "ON" : "OFF");
            put_line(9 + r, l);
        } else put_line(9 + r, "");
    }
    put_centre(TALL_LABEL, now != 0xFF && lib_genre_of(now) == cur_genre ? "* NOW PLAYING" : "");
    put_line(25, " A OR LEFT/RIGHT: ON/OFF  C PLAY");
    put_line(27, "            B BACK");
}

static void go(tscreen_t s);

/* ---- making a save: a person or a CPU (and its level), then the name, then the passcode ---- */
static bool new_demo = TRUE;              /* a new CPU save plays in the attract demo's games */
static u8 new_row, new_kind, new_level, edit_slot, edit_row, sure_row, sure_act, del_row;
static u8 pass_mode, pass_n, pass_buf[PASS_MAX], pass_first[PASS_MAX], pass_first_n;
static const char *pass_msg; static u16 pass_msg_t;
enum { PM_EDIT, PM_SET, PM_AGAIN, PM_MASTER };        /* own code to edit; choose a code; repeat it; the master's */
enum { SA_ERASE, SA_DELETE, SA_WIPE, SA_RECOVER, SA_FRESH, SA_RESTORE };
static const char PASS_SYM[8] = { ' ', 'U', 'D', 'L', 'R', 'A', 'B', 'C' };

/* ---- Options > REWARDS: items from neo-pool-md-link (src/items.h). The console opens the link as JOIN;
 * the page joins its adapter (or the browser game's) in a room of its own and sends what each save has
 * earned. ---- */
static rewards_t rw;
static bool rw_blocked, rw_live;
static u8 rw_check, it_row;
static bool rw_send(void *x, const uint8_t *p, uint8_t n) { (void)x; return link_send(&md_link, p, n); }
static int rw_recv(void *x, uint8_t *p) { (void)x; return link_recv(&md_link, p); }

static void rw_open(void)
{
    link_md_open();
    rw_check = 0; rw_live = FALSE;
    rw.msg[0] = 0;
    rw_blocked = link_md_device();
    if (!rw_blocked) link_start(&md_link, FALSE);
}

static void rw_frame(save_t *sv)
{
    link_t *l = &md_link;
    if (rw_blocked) {
        if (++rw_check >= 30) { rw_check = 0; if (!link_md_device()) { rw_blocked = FALSE; link_start(l, FALSE); } }
        return;
    }
    link_frame(l);
    if (link_connected(l)) {
        if (!rw_live) { rw_live = TRUE; rewards_begin(&rw, sv, rw_send, rw_recv, 0); }
        rewards_poll(&rw);
    } else if (rw_live) {
        rw_live = FALSE;
        if (rw.state != RW_DONE) mini_snprintf(rw.msg, sizeof rw.msg, "THE LINK WENT - WAITING AGAIN");
        link_start(l, FALSE);
    } else if (l->state == LK_OFF) link_start(l, FALSE);
}

static void draw_rewards(void)
{
    char l[48];
    put_centre(8, "REWARDS");
    put_centre(9, "1 ADAPTER IN PORT 2, OR PLAY IN");
    put_centre(10, "THE BROWSER ON THE LINK PAGE");
    put_centre(11, "2 ON NEO-POOL-MD-LINK PRESS");
    put_centre(12, "\"SEND MY REWARDS\"");
    put_line(13, "");
    if (!items_ok()) { put_centre_hi(15, "THIS CARTRIDGE HAS NO ROOM"); put_centre_hi(16, "FOR ITEMS (8 KB SAVE MEMORY)"); }
    else if (rw_blocked) { put_centre_hi(15, "UNPLUG THE PAD FROM PORT 2"); put_line(16, ""); }
    else {
        put_centre_hi(15, rw.msg[0] ? rw.msg : "WAITING FOR THE LINK PAGE...");
        mini_snprintf(l, sizeof l, "%d ITEMS KEPT - %d KB ROOM LEFT", items_count(), items_free() / 1024);
        put_centre(16, l);
    }
    for (u8 r = 17; r <= 19; r++) put_line(r, "");
    put_centre(TALL_LABEL, "CHOOSE THEM: A SAVE > MY ITEMS");
    put_line(25, rw.restore_ready ? " A SEE THE BACKUP  C TURN IT DOWN" : "");
    put_line(27, "            B BACK");
}

/* a save's items: table (a colour or a skin), cue, carpet */
static void draw_items(const save_t *sv)
{
    char l[48], nm[NAME_LEN + 1];
    const profile_t *p = &sv->prof[edit_slot];
    name_of(sv, edit_slot, nm);
    mini_snprintf(l, sizeof l, "%s'S ITEMS", nm);
    put_centre(8, l);
    static const char *const label[3] = { "TABLE", "CUE", "CARPET" };
    const u8 v[3] = { p->it_table, p->it_cue, p->it_carpet };
    for (u8 r = 0; r < 3; r++) {
        const item_t *it = v[r] ? items_get(v[r]) : 0;
        char n[ITEM_NAME + 1];
        if (it) { u8 k = 0; for (; k < ITEM_NAME && it->name[k]; k++) n[k] = it->name[k]; while (k && n[k - 1] == ' ') k--; n[k] = 0; }
        mini_snprintf(l, sizeof l, "    %c%-8s : %-16s", it_row == r ? '>' : ' ', label[r], it ? n : "STANDARD");
        put_line(9 + r, l);
    }
    int own = 0;
    for (int k = 0; k < items_count(); k++) if ((items_at(k)->owners >> edit_slot) & 1) own++;
    mini_snprintf(l, sizeof l, "%d ITEM%s EARNED", own, own == 1 ? "" : "S");
    put_line(12, ""); put_centre(13, l);
    for (u8 r = 14; r <= 19; r++) put_line(r, "");
    put_centre(15, own ? "" : "EARN THEM: OPTIONS > REWARDS");
    put_centre(TALL_LABEL, "TABLE AND CARPET: SEAT 1'S SAVE");
    put_line(25, "UP/DOWN SELECT  LEFT/RIGHT CHANGE");
    put_line(27, "            B BACK");
}

static void draw_new(void)
{
    char l[48];
    put_centre(8, "NEW SAVE");
    mini_snprintf(l, sizeof l, "    %c%-16s: %s", new_row == 0 ? '>' : ' ', "PLAYER", new_kind == PK_CPU ? "CPU" : "PERSON");
    put_line(9, l);
    if (new_kind == PK_CPU) {
        mini_snprintf(l, sizeof l, "    %c%-16s: %s", new_row == 1 ? '>' : ' ', "CPU LEVEL", level_name[new_level]);
        put_line(10, l);
        mini_snprintf(l, sizeof l, "    %c%-16s: %s", new_row == 2 ? '>' : ' ', "DEMO GAMES", new_demo ? "PLAYS" : "STAYS OUT");
        put_line(11, l);
    } else { put_line(10, ""); put_line(11, ""); }
    for (u8 r = 12; r <= 13; r++) put_line(r, "");
    put_centre(15, new_kind == PK_CPU ? "A CPU PLAYER WITH ITS OWN STATS" : "A PERSON WITH THEIR OWN STATS");
    put_centre(16, new_kind == PK_CPU ? "IT CAN TAKE ANY CPU SEAT" : "");
    put_centre(17, new_kind == PK_CPU && new_row == 2 ? "DEMO: THE CPUS PLAY THEMSELVES" : "");
    put_centre(18, new_kind == PK_CPU && new_row == 2 ? "WHEN THE MENU IS LEFT ALONE" : "");
    put_line(19, "");
    put_centre(TALL_LABEL, "NEXT: A NAME, THEN A PASSCODE");
    put_line(25, "UP/DOWN SELECT  LEFT/RIGHT CHANGE");
    put_line(27, "        A NEXT     B BACK");
}

static void pass_start(u8 mode)
{
    pass_mode = mode; pass_n = 0; pass_msg = 0;
    go(TS_PASS);
}

static void draw_pass(const save_t *sv)
{
    char l[48], nm[NAME_LEN + 1];
    static const char *const title[4] = { "ENTER YOUR PASSCODE", "CHOOSE A PASSCODE", "ENTER IT AGAIN", "MASTER PASSCODE" };
    put_centre(8, title[pass_mode]);
    const u8 who = pass_mode == PM_MASTER ? sv->master : pass_mode == PM_EDIT ? edit_slot : 0xFF;
    if (who < NUM_PROFILES) { name_of(sv, who, nm); put_centre(9, nm); } else put_line(9, "");
    const bool show = pass_mode == PM_SET || pass_mode == PM_AGAIN;   /* your own new code is shown; a check is not */
    u16 i = 0;
    for (u8 k = 0; k < PASS_MAX; k++) {
        l[i++] = k < pass_n ? (show ? PASS_SYM[pass_buf[k]] : '*') : '-';
        l[i++] = ' ';
    }
    l[i] = 0;
    put_centre(12, l);
    put_line(13, "");
    if (pass_msg && pass_msg_t) { put_centre(15, pass_msg); pass_msg_t--; } else put_line(15, "");
    put_centre(17, show ? "4 TO 6 PRESSES OF U D L R A B C" : "");
    put_centre(18, show ? "MAKE IT ONE YOU WILL REMEMBER" : "");
    put_line(19, "");
    put_centre(TALL_LABEL, pass_mode == PM_MASTER ? "ONLY THE MASTER CAN DO THIS" : "");
    put_line(25, "  PRESS U D L R A B C FOR THE CODE");
    put_line(27, pass_n ? "     START DONE (CLEARS IF SHORT)" : "        START WITH NO CODE: BACK");
}

static void draw_edit(const save_t *sv)
{
    char l[48], nm[NAME_LEN + 1];
    const profile_t *p = &sv->prof[edit_slot];
    name_of(sv, edit_slot, nm);
    mini_snprintf(l, sizeof l, "EDIT %s", nm);
    put_centre(8, l);
    const bool cpu = p->kind == PK_CPU;
    const char *rows[6] = { "RENAME", "CHANGE PASSCODE", cpu ? "CPU LEVEL" : 0, cpu ? "DEMO GAMES" : 0, "MY ITEMS", "ERASE THIS SAVE" };
    u8 r = 0;
    for (u8 k = 0; k < 6; k++) {
        if (!rows[k]) continue;
        if (k == 2) mini_snprintf(l, sizeof l, "    %c%-16s: %s", edit_row == k ? '>' : ' ', rows[k], level_name[p->cpu_level]);
        else if (k == 3) mini_snprintf(l, sizeof l, "    %c%-16s: %s", edit_row == k ? '>' : ' ', rows[k], p->no_demo ? "STAYS OUT" : "PLAYS");
        else mini_snprintf(l, sizeof l, "    %c%s", edit_row == k ? '>' : ' ', rows[k]);
        put_line(9 + r++, l);
    }
    while (r < 6) put_line(9 + r++, "");
    /* every row written once a frame (blanking a row and then writing it again made the text flicker) */
    const bool master_note = edit_row == 5 && sv->master == edit_slot;
    for (u8 y = 15; y <= 19; y++) if (!master_note || y < 15 || y > 17) put_line(y, "");
    if (master_note) { put_centre_hi(15, "THIS IS THE MASTER SAVE"); put_centre_hi(16, "IT GOES ONLY WITH OPTIONS >"); put_centre_hi(17, "MEMORY > WIPE ALL SAVES"); }
    put_centre(TALL_LABEL, cpu ? "A CPU SAVE" : "");
    put_line(25, edit_row == 2 || edit_row == 3 ? "UP/DOWN SELECT  LEFT/RIGHT CHANGE" : "UP/DOWN SELECT  A CHOOSE");
    put_line(27, "            B BACK");
}

/* ---- Options > LINK TEST: two consoles on a Zero Tolerance link cable in port 2 (src/link.c). One is
 * HOST, the other JOIN; once connected they swap numbered test packets and check every one. ---- */
static bool link_host = TRUE;
#ifdef NP_LINKDBG
extern bool stress_req, report_req;
bool stress_host(void) { return link_host; }
#endif
static u32 lt_sent, lt_got, lt_wrong, lt_expect;
static u16 lt_tick;
static u32 lt_bytes0, lt_speed;                       /* bytes a second, over the last second */
static bool lt_blocked;                               /* a pad (or other device) is in port 2: the link waits */
static u8 lt_check;
#define LT_LEN 24

static u8 lt_pat(u32 n, u8 i) { return (u8)(n * 31 + i * 7 + (n >> 8)); }

static void link_test_start(void)
{
    link_start(&md_link, link_host);
    lt_sent = lt_got = lt_wrong = lt_expect = 0; lt_tick = 0; lt_bytes0 = 0; lt_speed = 0;
}

/* safety: the link only runs while nothing in port 2 answers the TH line (a pad drives its lines high,
 * the link pulls them low). Checked on opening, every half second while blocked, and every second while
 * not connected (a connected link means the cable is in the port) */
static void link_test_open(void)
{
    link_md_open();
    lt_check = 0;
    lt_blocked = link_md_device();
    if (!lt_blocked) link_test_start();
}

static void link_test_frame(void)
{
    link_t *l = &md_link;
    if (lt_blocked) {
        if (++lt_check >= 30) { lt_check = 0; if (!link_md_device()) { lt_blocked = FALSE; link_test_start(); } }
        if (++lt_tick >= 60) lt_tick = 0;
        return;
    }
    if (l->state != LK_RUN && ++lt_check >= 60) {
        lt_check = 0;
        if (link_md_device()) { link_stop(l); lt_blocked = TRUE; return; }
    }
    link_frame(l);
    if (link_connected(l)) {
        u8 b[LINK_MAX];
        int n;
        while ((n = link_recv(l, b)) >= 0) {
            const u32 k = (u32)b[0] << 24 | (u32)b[1] << 16 | (u32)b[2] << 8 | b[3];
            bool ok = n == LT_LEN;
            for (u8 i = 4; ok && i < LT_LEN; i++) ok = b[i] == lt_pat(k, i);
            if (!ok || (lt_got && k != lt_expect)) lt_wrong++;
            lt_expect = k + 1; lt_got++;
        }
        if (link_can_send(l)) {
            b[0] = (u8)(lt_sent >> 24); b[1] = (u8)(lt_sent >> 16); b[2] = (u8)(lt_sent >> 8); b[3] = (u8)lt_sent;
            for (u8 i = 4; i < LT_LEN; i++) b[i] = lt_pat(lt_sent, i);
            if (link_send(l, b, LT_LEN)) lt_sent++;
        }
    }
    if (++lt_tick >= 60) { lt_tick = 0; lt_speed = l->bytes - lt_bytes0; lt_bytes0 = l->bytes; }
}

/* START on LINK TEST: the link adapter's six wires one at a time (linetest.h) */
static bool lnt_on;
static lines_t lnt;
static u32 lnt_ms(void) { return SYS_isPAL() ? vtimer * 20 : vtimer * 50 / 3; }

static void line_test_open(void)
{
    link_stop(&md_link);
    link_md_six_pull(0);
    lines_only(&lnt, lnt.only);
    lnt_on = TRUE;
}
static void line_test_close(void)
{
    link_md_six_pull(0);
    lnt_on = FALSE;
    link_test_open();
}
static void line_test_frame(void)
{
    link_md_six_pull(lines_frame(&lnt, lnt_ms(), link_md_six()));
    if (lnt.news == 1) sfx_ui(UI_CHANGE);              /* one line: a tick for every contact, to watch the lead and not the screen */
    lnt.news = 0;
}

static void draw_lines(void)
{
    static const char *const nm[LT6] = { "D0 PIN 1 GP2", "D1 PIN 2 GP3", "D2 PIN 3 GP4", "D3 PIN 4 GP5", "TR PIN 9 GP6", "TH PIN 7 GP7" };
    char l[48], w[14], c[10];
    u8 dead = 0, good = 0, seen = 0;
    put_centre(8, "LINE TEST");
    for (u8 i = 0; i < LT6; i++) {
        const u8 r = lnt.r[i].res;
        const char *s = r == LR_OK ? "OK" : r == LR_DEAD ? "NO ANSWER" : r == LR_LOOSE ? "LOOSE" : r == LR_STUCK ? "STUCK LOW" : "...";
        if (r == LR_CROSSED || r == LR_JOINED) {
            mini_snprintf(w, sizeof w, "%s %c%c", r == LR_CROSSED ? "SWAP" : "JOINED", nm[lnt.r[i].other][0], nm[lnt.r[i].other][1]);
            s = w;
        }
        if (r != LR_NONE) seen++;
        if (r == LR_OK) good++;
        if (r == LR_DEAD) dead++;
        mini_snprintf(c, sizeof c, "%u/%u", (unsigned)lnt.r[i].ok, (unsigned)lnt.r[i].tries);
        mini_snprintf(l, sizeof l, "  %c %s  %-9s %s", lnt.only == i + 1 ? '>' : ' ', nm[i], s, c);
        if (r > LR_OK) put_hi((u16)(9 + i), l); else put_line((u16)(9 + i), l);
    }
    put_line(15, "");
    if (lnt.only) {
        for (u8 i = 0; i < 24; i++) l[i] = i >= lnt.hist_n ? ' ' : (lnt.hist >> i) & 1 ? 'O' : '-';   /* newest on the left */
        l[24] = 0;
        const bool on = lnt.hist & 1;
        if (lnt.hist_n && !on) put_centre_hi(16, "NO CONTACT"); else put_centre(16, lnt.hist_n ? "* CONTACT *" : "TESTING...");
        put_centre(17, l);
        put_centre(18, "A TICK = CONTACT");
    } else {
        put_centre_hi(16, seen < LT6 ? "TESTING..." : good == LT6 ? "ALL SIX WIRES GOOD" : dead == LT6 ? "ADAPTER NOT ANSWERING" : "CHECK THE WIRES IN COLOUR");
        put_centre(17, dead == LT6 ? "NEEDS POWER AND TEST 10" : "BEND THE LEAD GENTLY:");
        put_centre(18, dead == LT6 ? "OR NEWER FIRMWARE" : "A MISS SHOWS AS LOOSE");
    }
    put_line(19, "");
    put_centre(TALL_LABEL, "LINK TEST > LINE TEST");
    put_line(25, "UP/DOWN ONE WIRE   START COUNT AGAIN");
    put_line(27, "            B BACK");
}

static void draw_link(void)
{
    char l[48];
    const link_t *k = &md_link;
    put_centre(8, "LINK TEST");
    mini_snprintf(l, sizeof l, "    THIS CONSOLE    : < %s >", link_host ? "HOST" : "JOIN");
    put_line(9, l);
    put_line(10, "");
    const u8 ln = link_md_lines();
    mini_snprintf(l, sizeof l, "    LINES D0-D3 TH  : %d%d%d%d %d", ln & 1, (ln >> 1) & 1, (ln >> 2) & 1, (ln >> 3) & 1, (ln >> 4) & 1);
    put_line(11, l);
    const char *st = lt_blocked ? "UNPLUG THE PAD FROM PORT 2" : link_connected(k) ? "CONNECTED" : k->state == LK_RUN ? "STARTING" :
                     k->state == LK_READY || k->state == LK_QUIET ? "FOUND, GETTING READY" : "WAITING FOR THE OTHER";
    put_centre_hi(12, st);
    mini_snprintf(l, sizeof l, "    SENT %-7u  RECEIVED %-7u", (unsigned)(lt_sent > 9999999 ? 9999999 : lt_sent), (unsigned)(lt_got > 9999999 ? 9999999 : lt_got));
    put_line(13, l);
    mini_snprintf(l, sizeof l, "    WRONG %-6u  BAD FRAMES %-5u", (unsigned)(lt_wrong > 999999 ? 999999 : lt_wrong), (unsigned)(k->frames_bad > 99999 ? 99999 : k->frames_bad));
    put_line(14, l);
    mini_snprintf(l, sizeof l, "    RECONNECTS %-4u SPEED %u B/S", (unsigned)(k->resyncs > 9999 ? 9999 : k->resyncs), (unsigned)(lt_speed > 99999 ? 99999 : lt_speed));
    put_line(15, l);
    put_line(16, "");
    put_centre(17, "CABLE IN PORT 2 ON BOTH CONSOLES");
#ifndef NP_LINKDBG
    put_centre(18, "ONE HOST, ONE JOIN");
#endif
#ifdef NP_LINKDBG
    put_centre(18, "A: STRESS TEST (PRESS IT ON BOTH)");
    put_centre(19, "C: REPORT ON THE LAST LINK GAME");
#else
    put_centre(19, "NO CABLE: THE LINES READ 1");
#endif
    put_centre(TALL_LABEL, "OPTIONS > LINK TEST");
    put_line(25, "LEFT/RIGHT HOST/JOIN   START LINE TEST");
    put_line(27, "            B BACK");
}

/* ---- Options > LINK PLAY: the lobby for a game on two consoles (src/net.h). One console is HOST, the
 * other JOIN. The host picks the mode (its own rules for it, as set on its menu) and how many seats each
 * console has; each console picks the players for its own seats: a save (a person or a CPU save), a guest,
 * or a CPU at a level. START: ready; when both are ready the game starts on both. ---- */
static bool nl_host = TRUE;
static bool nl_blocked;                               /* a pad (or other device) in port 2 */
static u8 nl_check, nl_row;
static u8 nl_mode = GM_NINE, nl_n = 2, nl_h = 1;
static u8 nl_pick[GM_MAX_PLAYERS];                    /* our seats: 0 guest, 1..10 save slot+1, 11-13 CPU easy..pro */
#define NL_CPU0 (NUM_PROFILES + 1)
#define NL_OPTS (NUM_PROFILES + 4)

/* killer takes up to 8 seats over the link (4 a console: a Team Player in port 1 gives each person a pad) */
static u8 nl_seat_max(u8 mode) { return mode == GM_KILLER ? GM_MAX_PLAYERS : mode == GM_THREEBALL ? 4 : mode == GM_CUTTHROAT ? 3 : 2; }
static bool nl_split_ok(u8 n, u8 h) { return h >= 1 && h < n && h <= GM_LOCAL_PLAYERS && n - h <= GM_LOCAL_PLAYERS; }
static u8 nl_seat_min(u8 mode) { return mode == GM_CUTTHROAT ? 3 : 2; }

static bool nl_pick_ok(const save_t *sv, u8 k, u8 v)  /* an option for our k-th seat */
{
    if (v == 0) return TRUE;
    if (k == 0 && !debug_mode && (v >= NL_CPU0 || sv->prof[v - 1].kind == PK_CPU)) return FALSE;   /* our first seat: a person */
    if (v >= NL_CPU0) return TRUE;
    if (!sv->prof[v - 1].used) return FALSE;
    for (u8 o = 0; o < GM_MAX_PLAYERS; o++) if (o != k && o < net_my_count(&md_net) && nl_pick[o] == v) return FALSE;   /* one seat each */
    return TRUE;
}

static void nl_pick_step(const save_t *sv, u8 k, s8 d)
{
    u8 v = nl_pick[k];
    for (u8 i = 0; i < NL_OPTS; i++) { v = (u8)((v + NL_OPTS + d) % NL_OPTS); if (nl_pick_ok(sv, k, v)) break; }
    nl_pick[k] = v;
}

static void nl_seat_of(const save_t *sv, u8 v, net_seat_t *o)
{
    for (u8 i = 0; i < NET_NAME; i++) o->name[i] = ' ';
    o->save = 0xFF; o->cpu = 0; o->level = 0; o->cue = 0;
    if (v >= NL_CPU0) { o->cpu = 1; o->level = (u8)(v - NL_CPU0); }
    else if (v > 0 && sv->prof[v - 1].used) {
        const profile_t *p = &sv->prof[v - 1];
        for (u8 i = 0; i < NET_NAME; i++) o->name[i] = p->name[i];
        o->save = (u8)(v - 1); o->cpu = p->kind == PK_CPU; o->level = p->cpu_level >= CPU_LEVELS ? CPU_LEVELS - 1 : p->cpu_level;
        o->cue = p->it_cue;
    }
}

static void lobby_open(const save_t *sv)
{
    link_md_net_open(nl_host);
    nl_check = 0; nl_row = 0;
    nl_blocked = link_md_device();
    if (nl_blocked) link_stop(&md_link);
    for (u8 k = 0; k < GM_MAX_PLAYERS; k++) nl_pick[k] = (u8)(NL_CPU0 + 1);   /* CPU, normal */
    nl_pick[0] = 0;                                    /* the first seat: the first person's save, or a guest */
    for (u8 p = 0; p < NUM_PROFILES; p++) if (sv->prof[p].used && sv->prof[p].kind == PK_PERSON) { nl_pick[0] = (u8)(p + 1); break; }
}

static void lobby_close(void) { net_close(&md_net); link_md_close(); }

/* the lobby's frame; TRUE when the game starts */
static bool lobby_input(u16 pressed, s8 d, save_t *sv)
{
    net_t *t = &md_net;
    if (pressed & K_B) {
        if (t->ready_me) { net_set_ready(t, FALSE); sfx_ui(UI_MOVE); }
        else { lobby_close(); sfx_ui(UI_MOVE); go(TS_MENU); return FALSE; }   /* (the main menu's LINK PLAY) */
    }
    /* safety, as on LINK TEST: never with a pad in port 2 */
    if (nl_blocked) {
        if (++nl_check >= 30) { nl_check = 0; if (!link_md_device()) { nl_blocked = FALSE; net_open(t, nl_host); } }
        if (d) { nl_host = !nl_host; sfx_ui(UI_CHANGE); }
        return FALSE;
    }
    if (!link_connected(&md_link) && ++nl_check >= 60) {
        nl_check = 0;
        if (link_md_device()) { link_stop(&md_link); nl_blocked = TRUE; return FALSE; }
    }
    net_frame(t);
    if (!net_connected(t)) {                           /* waiting: HOST or JOIN can still be changed */
        if (d && t->st != NS_LOBBY) { nl_host = !nl_host; sfx_ui(UI_CHANGE); net_open(t, nl_host); }
        return FALSE;
    }
    const u8 mine = net_my_count(t), first = net_my_first(t);
    const u8 rows = (u8)((t->host ? 2 : 0) + mine);
    if (nl_row >= rows) nl_row = 0;
    if (rows == 0) return FALSE;                       /* the joiner, before the host's setup has arrived */
    if (!t->ready_me) {
        if (pressed & K_UP)   { nl_row = (u8)((nl_row + rows - 1) % rows); sfx_ui(UI_MOVE); }
        if (pressed & K_DOWN) { nl_row = (u8)((nl_row + 1) % rows); sfx_ui(UI_MOVE); }
        if (d) {
            sfx_ui(UI_CHANGE);
            if (t->host && nl_row == 0) {
                do nl_mode = (u8)((nl_mode + GM_COUNT + d) % GM_COUNT); while (nl_mode == GM_PRACTICE);
                if (nl_n < nl_seat_min(nl_mode)) nl_n = nl_seat_min(nl_mode);
                if (nl_n > nl_seat_max(nl_mode)) nl_n = nl_seat_max(nl_mode);
                if (nl_h >= nl_n) nl_h = (u8)(nl_n - 1);
                while (!nl_split_ok(nl_n, nl_h)) nl_h = nl_h > GM_LOCAL_PLAYERS ? GM_LOCAL_PLAYERS : (u8)(nl_h + 1);
            } else if (t->host && nl_row == 1) {       /* every split of every seat count the mode allows */
                u8 nmin = nl_seat_min(nl_mode), nmax = nl_seat_max(nl_mode);
                do {
                    if (d > 0) { if (++nl_h >= nl_n) { nl_n = nl_n >= nmax ? nmin : (u8)(nl_n + 1); nl_h = 1; } }
                    else if (--nl_h == 0) { nl_n = nl_n <= nmin ? nmax : (u8)(nl_n - 1); nl_h = (u8)(nl_n - 1); }
                } while (!nl_split_ok(nl_n, nl_h));    /* at most 4 seats a console */
            } else nl_pick_step(sv, (u8)(nl_row - (t->host ? 2 : 0)), d);
        }
        if (pressed & K_START) { net_set_ready(t, TRUE); sfx_ui(UI_SELECT); }
    } else if (pressed & K_START) { net_set_ready(t, FALSE); sfx_ui(UI_MOVE); }
    if (t->host) {
        game_config_t cfg = sv->cfg[nl_mode];
        cfg.mode = nl_mode; cfg.players = nl_n;
        net_set_game(t, &cfg, nl_n, nl_h);
    }
    for (u8 k = 0; k < mine && k < GM_MAX_PLAYERS; k++) {
        if (!nl_pick_ok(sv, k, nl_pick[k])) nl_pick_step(sv, k, 1);   /* a save that moved to another seat */
        net_seat_t ns; nl_seat_of(sv, nl_pick[k], &ns);
        net_set_seat(t, (u8)(first + k), &ns);
    }
    if (net_go(t)) { sfx_ui(UI_SELECT); return TRUE; }
    return FALSE;
}

static void nl_seat_label(const net_seat_t *s, u8 seat, char *o, u8 n)
{
    static const char *const lv[3] = { "EASY", "NORMAL", "PRO" };
    char nm[NET_NAME + 1];
    u8 len = NET_NAME;
    while (len && (s->name[len - 1] == ' ' || !s->name[len - 1])) len--;
    for (u8 i = 0; i < len; i++) nm[i] = s->name[i];
    nm[len] = 0;
    if (len) mini_snprintf(o, n, s->cpu ? "%s (CPU)" : "%s", nm);
    else if (s->cpu) mini_snprintf(o, n, "CPU %s", lv[s->level > 2 ? 2 : s->level]);
    else mini_snprintf(o, n, "GUEST P%d", seat + 1);
}

static void draw_lobby(const save_t *sv)
{
    (void)sv;
    const net_t *t = &md_net;
    char l[48], lab[24];
    const bool conn = net_connected(t);
    put_centre(8, "LINK PLAY");
    mini_snprintf(l, sizeof l, conn ? "    THIS CONSOLE    :   %s" : "    THIS CONSOLE    : < %s >", nl_host ? "HOST" : "JOIN");
    put_line(9, l);
    const char *st = nl_blocked ? "UNPLUG THE PAD FROM PORT 2" :
                     t->build_bad ? "DIFFERENT BUILDS ON THE CONSOLES" :
                     !conn ? "WAITING FOR THE OTHER CONSOLE" : "CONNECTED";
    put_centre_hi(10, st);
    put_line(11, "");
    if (!conn) {
        for (u8 r = 12; r <= 19; r++) if (r != 17 && r != 18) put_line(r, "");   /* each row once a frame */
        put_centre(17, "CABLE IN PORT 2 ON BOTH CONSOLES");
        put_centre(18, "ONE HOST (MODE, RULES), ONE JOIN");
        put_centre(TALL_LABEL, "MAIN MENU > LINK PLAY");
        put_line(25, "LEFT/RIGHT HOST OR JOIN");
        put_line(27, "            B BACK");
        return;
    }
    const u8 base = t->host ? 2 : 0;
    const bool edit = !t->ready_me;
    const bool have = t->host || t->setup_seen;
    mini_snprintf(l, sizeof l, "   %cMODE        %s%s%s", t->host && edit && nl_row == 0 ? '>' : ' ',
                  t->host ? "< " : "  ", have ? game_mode_name(t->cfg.mode) : "...", t->host ? " >" : "");
    put_line(12, l);
    mini_snprintf(l, sizeof l, "   %cSEATS       %sHOST %d + JOIN %d%s", t->host && edit && nl_row == 1 ? '>' : ' ',
                  t->host ? "< " : "  ", t->h, t->n - t->h, t->host ? " >" : "");
    put_line(13, have ? l : "");
    put_line(14, "");
    if (have && t->n > 4) {                            /* 5-8 seats (killer): two columns, 1-4 and 5-8 */
        for (u8 r = 0; r < 4; r++) {
            char half[2][20];
            for (u8 c = 0; c < 2; c++) {
                const u8 p = (u8)(r + c * 4);
                half[c][0] = 0;
                if (p >= t->n) continue;
                const bool local = net_seat_local(t, p);
                nl_seat_label(&t->seat[p], p, lab, sizeof lab);
                lab[12] = 0;
                const bool sel = local && edit && nl_row == base + (p - net_my_first(t));
                mini_snprintf(half[c], sizeof half[c], "%c%d%c %s", sel ? '>' : ' ', p + 1, p < t->h ? 'H' : 'J', lab);
            }
            mini_snprintf(l, sizeof l, " %-18s %s", half[0], half[1]);
            put_line((u16)(15 + r), l);
        }
    } else for (u8 p = 0; p < 4; p++) {
        if (!have || p >= t->n) { put_line((u16)(15 + p), ""); continue; }
        const bool local = net_seat_local(t, p);
        nl_seat_label(&t->seat[p], p, lab, sizeof lab);
        const bool sel = local && edit && nl_row == base + (p - net_my_first(t));
        mini_snprintf(l, sizeof l, "   %c%d %s  %s%s%s", sel ? '>' : ' ', p + 1, p < t->h ? "HOST" : "JOIN",
                      local && edit ? "< " : "  ", lab, local && edit ? " >" : "");
        put_line((u16)(15 + p), l);
    }
    put_line(19, t->host ? "    RULES: THIS CONSOLE'S MENU" : "    RULES: THE HOST'S MENU");
    put_centre_hi(TALL_LABEL, t->ready_me ? (net_peer_ready(t) ? "STARTING..." : "READY - WAITING FOR THE OTHER") :
                  net_peer_ready(t) ? "THE OTHER CONSOLE IS READY" : "PRESS START WHEN READY");   /* in the label's place */
    put_line(25, edit ? "UP/DOWN SELECT  LEFT/RIGHT CHANGE" : "");
    put_line(27, t->ready_me ? "START/B NOT READY" : "START READY      B BACK");
}

/* ---- TOURNAMENT (src/tourney.h): up to 8 saves play head-to-head matches in one mode, as a knockout or
 * a league, each match 1 game or the best of 3, 5 or 7. Set up here, then the table between matches; the
 * game plays each match's games (main.c) and comes back here. ---- */
static u8 tsu_row, tsu_top, tsu_mode = GM_NINE, tsu_fmt = TN_KNOCKOUT, tsu_bo;   /* tsu_bo: 0..3 = 1, 3, 5, 7 */
static u8 tsu_ent[TN_MAX], tsu_n;                     /* the entrants, in the order picked (the seeding) */
static bool tn_quit_ask;                              /* the table: B once, then B again ends it */
#define TSU_ROWS 7                                    /* saves on show at once (rows 13-19) */

static bool tsu_mode_ok(u8 m) { return m != GM_PRACTICE && m != GM_CUTTHROAT; }   /* head to head: not 3-player cut-throat */

static u8 tsu_saves(const save_t *sv, u8 *list)       /* the saves there are, in slot order */
{
    u8 n = 0;
    for (u8 p = 0; p < NUM_PROFILES; p++) if (sv->prof[p].used) list[n++] = p;
    return n;
}

static void tsu_open(const save_t *sv)
{
    tsu_row = 0; tsu_top = 0;
    if (tsu_mode_ok(sv->mode)) tsu_mode = sv->mode;
    tsu_n = 0;
    for (u8 p = 0; p < NUM_PROFILES; p++)                /* a start: the people's saves */
        if (sv->prof[p].used && sv->prof[p].kind == PK_PERSON && tsu_n < TN_MAX) tsu_ent[tsu_n++] = p;
}

static s8 tsu_seed(u8 slot) { for (u8 i = 0; i < tsu_n; i++) if (tsu_ent[i] == slot) return (s8)i; return -1; }

static void tsu_toggle(u8 slot)
{
    const s8 k = tsu_seed(slot);
    if (k >= 0) { for (u8 i = (u8)k; i + 1 < tsu_n; i++) tsu_ent[i] = tsu_ent[i + 1]; tsu_n--; sfx_ui(UI_MOVE); }
    else if (tsu_n < TN_MAX) { tsu_ent[tsu_n++] = slot; sfx_ui(UI_CHANGE); }
    else sfx_ui(UI_MOVE);
}

static void draw_tsetup(const save_t *sv)
{
    static const char *const fmt[2] = { "KNOCKOUT", "LEAGUE" };
    static const char *const bo[4] = { "1 GAME", "BEST OF 3", "BEST OF 5", "BEST OF 7" };
    char l[48], nm[NAME_LEN + 1];
    put_centre(8, "TOURNAMENT");
    mini_snprintf(l, sizeof l, "   %cMODE      < %s >", tsu_row == 0 ? '>' : ' ', game_mode_name(tsu_mode)); put_line(9, l);
    mini_snprintf(l, sizeof l, "   %cFORMAT    < %s >", tsu_row == 1 ? '>' : ' ', fmt[tsu_fmt]); put_line(10, l);
    mini_snprintf(l, sizeof l, "   %cMATCH     < %s >", tsu_row == 2 ? '>' : ' ', bo[tsu_bo]); put_line(11, l);
    mini_snprintf(l, sizeof l, "ENTRANTS %d OF %d", tsu_n, TN_MAX);
    put_centre_hi(12, l);
    u8 list[NUM_PROFILES], n = tsu_saves(sv, list);
    for (u8 r = 0; r < TSU_ROWS; r++) {
        const u8 i = (u8)(tsu_top + r);
        if (i >= n) { put_line((u16)(13 + r), ""); continue; }
        name_of(sv, list[i], nm);
        const s8 k = tsu_seed(list[i]);
        char seed[4] = "   ";
        if (k >= 0) mini_snprintf(seed, sizeof seed, "%d", k + 1);
        mini_snprintf(l, sizeof l, "   %c%-2s %-10s %s", tsu_row == 3 + i ? '>' : ' ', seed, nm,
                      sv->prof[list[i]].kind == PK_CPU ? "CPU" : "");
        put_line((u16)(13 + r), l);
    }
    put_centre(TALL_LABEL, n < 2 ? "MAKE TWO SAVES: OPTIONS > STATS" : "MAIN MENU > TOURNAMENT");
    put_line(25, tsu_row >= 3 ? "UP/DOWN SELECT  A IN OR OUT" : "UP/DOWN SELECT  LEFT/RIGHT CHANGE");
    put_line(27, tsu_n >= 2 ? "START BEGIN       B BACK" : "            B BACK");
}

static void tsu_input(u16 pressed, s8 d, save_t *sv)
{
    u8 list[NUM_PROFILES], n = tsu_saves(sv, list);
    const u8 rows = (u8)(3 + n);
    if (pressed & K_B) { sfx_ui(UI_MOVE); go(TS_MENU); return; }
    if (pressed & K_UP)   { tsu_row = (u8)((tsu_row + rows - 1) % rows); sfx_ui(UI_MOVE); }
    if (pressed & K_DOWN) { tsu_row = (u8)((tsu_row + 1) % rows); sfx_ui(UI_MOVE); }
    if (tsu_row >= 3) {                                /* keep the cursor's save on show */
        const u8 i = (u8)(tsu_row - 3);
        if (i < tsu_top) tsu_top = i;
        if (i >= tsu_top + TSU_ROWS) tsu_top = (u8)(i - TSU_ROWS + 1);
    } else tsu_top = 0;
    if (d) {
        if (tsu_row == 0) { do tsu_mode = (u8)((tsu_mode + GM_COUNT + d) % GM_COUNT); while (!tsu_mode_ok(tsu_mode)); sfx_ui(UI_CHANGE); }
        else if (tsu_row == 1) { tsu_fmt = (u8)(1 - tsu_fmt); sfx_ui(UI_CHANGE); }
        else if (tsu_row == 2) { tsu_bo = (u8)((tsu_bo + 4 + d) % 4); sfx_ui(UI_CHANGE); }
    }
    if (tsu_row >= 3 && (pressed & K_A)) tsu_toggle(list[tsu_row - 3]);
    if ((pressed & K_START) && tsu_n >= 2) {
        tn_start(&tourney, tsu_mode, tsu_fmt, (u8)(1 + 2 * tsu_bo), tsu_n, tsu_ent);
        tn_quit_ask = FALSE;
        save_write(sv);                                /* kept from the start (save_t.tn, via main.c's hook) */
        sfx_ui(UI_SELECT);
        go(TS_TTABLE);
    }
}

static void tn_name(const save_t *sv, u8 who, char *out)
{
    if (who >= tourney.n) { out[0] = 0; return; }
    name_of(sv, tourney.ent[who], out);
}

static void draw_ttable(const save_t *sv)
{
    static const char *const bo[4] = { "1 GAME", "BEST OF 3", "BEST OF 5", "BEST OF 7" };
    char l[48], a[NAME_LEN + 1], b[NAME_LEN + 1];
    const tourney_t *t = &tourney;
    mini_snprintf(l, sizeof l, "TOURNAMENT - %s", game_mode_name(t->mode));
    put_centre(8, l);
    mini_snprintf(l, sizeof l, "%s - %s", t->format == TN_KNOCKOUT ? "KNOCKOUT" : "LEAGUE", bo[(t->best_of - 1) / 2]);
    put_centre(9, l);
    const tn_match_t *cm = tn_current_match(t);
    if (t->format == TN_LEAGUE) {
        tn_row_t rows[TN_MAX];
        tn_table(t, rows);
        put_line(10, "    NAME        P   W   L   +/-");
        for (u8 r = 0; r < TN_MAX; r++) {
            if (r >= t->n) { put_line((u16)(11 + r), ""); continue; }
            tn_name(sv, rows[r].who, a);
            mini_snprintf(l, sizeof l, "  %d %-10s %2d  %2d  %2d  %3d", r + 1, a, rows[r].played, rows[r].won, rows[r].lost, rows[r].gd);
            put_line((u16)(11 + r), l);
        }
        put_line(19, "");
    } else {
        /* the current round's matches (the final round's when it is over) */
        const u8 left = (u8)(t->rounds - t->round);
        const char *rn = left == 1 ? "FINAL" : left == 2 ? "SEMI-FINALS" : left == 3 ? "QUARTER-FINALS" : "ROUND 1";
        put_centre(10, tn_over(t) ? "FINAL" : rn);
        /* every pair of the round's bracket: a match (with its score), or a seed through on a bye */
        for (u8 r = 0; r < 4; r++) {
            const tn_match_t *m = NULL;
            if (tn_over(t)) { if (r == 0) m = &t->m[t->nm - 1]; }
            else if (r < t->size / 2) {
                const u8 pa = t->bracket[2 * r], pb = t->bracket[2 * r + 1];
                if (pa == TN_NONE || pb == TN_NONE) {
                    tn_name(sv, pa == TN_NONE ? pb : pa, a);
                    mini_snprintf(l, sizeof l, "  %10s  BYE", a);
                    put_line((u16)(11 + 2 * r), l); put_line((u16)(12 + 2 * r), "");
                    continue;
                }
                for (u8 k = t->round_first; k < t->nm; k++) if (t->m[k].slot == r) m = &t->m[k];
            }
            if (!m) { put_line((u16)(11 + 2 * r), ""); put_line((u16)(12 + 2 * r), ""); continue; }
            tn_name(sv, m->a, a); tn_name(sv, m->b, b);
            const bool done = tn_match_done(m, tn_need(t));
            mini_snprintf(l, sizeof l, " %c%10s %d - %d %-10s%c", done && m->wa > m->wb ? '*' : ' ', a, m->wa, m->wb, b,
                          done && m->wb > m->wa ? '*' : ' ');
            put_line((u16)(11 + 2 * r), l);
            put_line((u16)(12 + 2 * r), "");
        }
        put_line(19, "");
    }
    if (tn_over(t)) {
        tn_name(sv, t->champion, a);
        mini_snprintf(l, sizeof l, "CHAMPION: %s", a);
        put_centre_hi(TALL_LABEL, l);
        put_line(25, "");
        put_line(27, "A/B BACK TO THE MENU");
        return;
    }
    if (cm) {
        tn_name(sv, cm->a, a); tn_name(sv, cm->b, b);
        if (cm->wa || cm->wb) mini_snprintf(l, sizeof l, "NEXT: %s V %s (%d-%d)", a, b, cm->wa, cm->wb);
        else mini_snprintf(l, sizeof l, "NEXT: %s V %s", a, b);
        put_centre_hi(TALL_LABEL, l);
    }
    put_line(25, tn_quit_ask ? "B AGAIN: END THE TOURNAMENT" : "A PLAY THE MATCH");
    put_line(27, tn_quit_ask ? "A CARRY ON" : "            B END IT");
}

/* the table's frame: TRUE when a game of the next match starts (main.c plays it with tourney.playing) */
static bool ttable_input(u16 pressed, save_t *sv)
{
    if (tn_over(&tourney)) {
        if (pressed & (K_A | K_B | K_START)) { tourney.on = FALSE; save_write(sv); sfx_ui(UI_MOVE); go(TS_MENU); }
        return FALSE;
    }
    if (tn_quit_ask) {
        if (pressed & K_B) { tourney.on = FALSE; tn_quit_ask = FALSE; save_write(sv); sfx_ui(UI_MOVE); go(TS_MENU); }
        else if (pressed & (K_A | K_START)) { tn_quit_ask = FALSE; sfx_ui(UI_MOVE); }
        return FALSE;
    }
    if (pressed & K_B) { tn_quit_ask = TRUE; sfx_ui(UI_MOVE); return FALSE; }
    if ((pressed & (K_A | K_START)) && tn_current_match(&tourney)) {
        tourney.playing = TRUE;
        sfx_ui(UI_SELECT);
        return TRUE;
    }
    return FALSE;
}

/* ---- saves that couldn't be read at power-on, and Options > Memory > RECOVER SAVES ---- */
static u8 rec_row;
static bool rec_from_bad;                 /* RECOVER SAVES opened from the COULDN'T BE READ screen */
static bank_info_t rec[2];

static void rec_open(bool from_bad)
{
    save_bank_info(0, &rec[0]); save_bank_info(1, &rec[1]);
    rec_from_bad = from_bad;
    rec_row = rec[0].newest || (rec[0].state != BK_GOOD && rec[1].state == BK_GOOD) ? 1 : 0;   /* the other copy first */
    if (rec[rec_row].state != BK_GOOD && rec[rec_row].state != BK_DAMAGED && (rec[!rec_row].state == BK_GOOD || rec[!rec_row].state == BK_DAMAGED)) rec_row ^= 1;
    go(TS_RECOVER);
}

static bool rec_takeable(u8 b) { return rec[b].saves && ((rec[b].state == BK_GOOD && !rec[b].newest) || rec[b].state == BK_DAMAGED); }

/* after the save in memory was replaced (a recovered copy, a backup from the page): the rest follows it */
static void save_replaced(save_t *sv)
{
    tourney = sv->tn;
    tourney.playing = FALSE;
    if (tourney.on && (tourney.n < 2 || tourney.n > TN_MAX || tourney.nm > TN_MATCHES || tourney.cur > tourney.nm)) tourney.on = FALSE;
    save_write(sv);
    music_apply();
    stats_slot = 0;
}

static void draw_savebad(void)
{
    char l[48];
    put_centre(8, "SAVES COULDN'T BE READ");
    put_centre(9, "THE SAVE MEMORY ISN'T EMPTY,");
    put_centre(10, "BUT IT DOESN'T CHECK OUT.");
    put_centre_hi(11, "NOTHING WRITTEN OVER IT YET");
    put_line(12, "");
    static const char *const rows[3] = { "TRY AGAIN", "RECOVER SAVES", "START FRESH" };
    for (u8 r = 0; r < 3; r++) { mini_snprintf(l, sizeof l, "        %c%s", bad_row == r ? '>' : ' ', rows[r]); put_line(13 + r, l); }
    put_line(16, "");
    static const char *const desc[3][2] = { { "READ THE SAVE MEMORY AGAIN", "(TRY THIS FIRST)" },
                                            { "SEE WHAT IS IN BOTH COPIES", "AND TAKE BACK WHAT YOU CAN" },
                                            { "NEW SAVES FROM NOTHING:", "THE OLD ONES ARE GONE FOR GOOD" } };
    put_centre(17, desc[bad_row][0]); put_centre(18, desc[bad_row][1]);
    if (bad_msg) put_centre_hi(19, bad_msg); else put_line(19, "");
    put_centre(TALL_LABEL, "LINK PAGE BACKUP? USE REWARDS");
    #ifdef NP_LINKDBG
    put_line(25, "UP/DOWN SELECT  A CHOOSE  C TEST");
#else
    put_line(25, "UP/DOWN SELECT  A CHOOSE");
#endif
    put_line(27, "");
}

static const char *bank_word(const bank_info_t *b)
{
    switch (b->state) {
    case BK_GOOD: return b->newest ? "IN USE" : "BACKUP";
    case BK_DAMAGED: return "DAMAGED";
    case BK_OLD: return "OTHER VERSION";
    case BK_JUNK: return "UNREADABLE";
    default: return "EMPTY";
    }
}

static void draw_recover(void)
{
    char l[48];
    put_centre(8, "RECOVER SAVES");
    for (u8 b = 0; b < 2; b++) {
        if (rec[b].state == BK_GOOD || rec[b].state == BK_DAMAGED)
            mini_snprintf(l, sizeof l, "    %cCOPY %c  %-13s%2d SAVE%s", rec_row == b ? '>' : ' ', 'A' + b, bank_word(&rec[b]), rec[b].saves, rec[b].saves == 1 ? "" : "S");
        else mini_snprintf(l, sizeof l, "    %cCOPY %c  %s", rec_row == b ? '>' : ' ', 'A' + b, bank_word(&rec[b]));
        put_line(9 + b, l);
    }
    put_line(11, "");
    const bank_info_t *r = &rec[rec_row];
    for (u8 i = 0; i < 5; i++) {                   /* the saves in that copy, two columns */
        const u8 a = (u8)(i * 2), c = (u8)(i * 2 + 1);
        mini_snprintf(l, sizeof l, "      %-8s      %-8s", a < r->saves ? r->names[a] : "", c < r->saves ? r->names[c] : "");
        put_line(12 + i, l);
    }
    put_line(17, "");
    const char *why = r->state == BK_GOOD ? (r->newest ? "THIS IS THE COPY IN USE NOW" : "THE SAVE BEFORE THE LAST ONE") :
                      r->state == BK_DAMAGED ? (r->saves ? "ONLY THE SAVES SHOWN COME BACK" : "NOTHING IN IT CAN BE READ") :
                      r->state == BK_OLD ? "FROM ANOTHER GAME VERSION" :
                      r->state == BK_JUNK ? "NOTHING IN IT CAN BE READ" : "NOTHING HAS BEEN SAVED IN IT";
    put_centre_hi(18, why);
    put_centre_hi(19, rec_takeable(rec_row) ? (rec_from_bad ? "A: TAKE THIS COPY BACK" : "A TAKES IT: MASTER PASSCODE") : "");
    put_centre(TALL_LABEL, rec_from_bad ? "" : "OPTIONS > MEMORY > RECOVER");
    put_line(25, "UP/DOWN SELECT  A TAKE IT BACK");
    put_line(27, "            B BACK");
}

#ifdef NP_LINKDBG
#define MEM_ROWS 4
savetest_t svt;
static const char *svt_word(u8 st, u8 fill, u16 seq)
{
    static char w[24];
    if (st == BK_GOOD) mini_snprintf(w, sizeof w, "GOOD, NUMBER %u", (unsigned)seq);
    else if (st == BK_EMPTY) mini_snprintf(w, sizeof w, "EMPTY (ALL %s)", fill ? "FF" : "00");
    else return st == BK_DAMAGED ? "DAMAGED" : st == BK_OLD ? "OTHER VERSION" : "UNREADABLE";
    return w;
}
static void draw_savetest(void)
{
    char l[48];
    put_centre(8, "SAVE TEST");
    put_line(9, "    WHEN THE CONSOLE STARTED:");
    for (u8 b = 0; b < 2; b++) {
        mini_snprintf(l, sizeof l, "    COPY %c: %s", 'A' + b, svt_word(svt.bank[b], svt.bfill[b], svt.seq[b]));
        if (svt.bank[b] == BK_GOOD || svt.bank[b] == BK_EMPTY) put_line((u16)(10 + b), l); else put_hi((u16)(10 + b), l);
    }
    if (svt.res == SV_BLANK) mini_snprintf(l, sizeof l, "    TEST  : BLANK (ALL %c%c)", "0123456789ABCDEF"[svt.fill >> 4], "0123456789ABCDEF"[svt.fill & 15]);
    else mini_snprintf(l, sizeof l, "    TEST  : %u%c RIGHT", (unsigned)svt.pct, '%');
    put_line(12, l);
    put_line(13, "");
    put_centre_hi(14, svt.res == SV_KEPT ? "THE MEMORY KEPT EVERYTHING" : svt.res == SV_BLANK ? "NOT WRITTEN YET, OR WIPED" :
                      svt.res == SV_FADED ? "THE MEMORY HAS FADED" : "NOT WRITTEN YET, OR LOST");
    put_line(15, "");
    put_centre(16, "A WRITES THE TEST DATA. THEN");
    put_centre(17, "RESET, OR POWER OFF, AND LOOK");
    put_centre(18, "HERE AGAIN");
    if (svt.wrote == SW_NONE) put_line(19, "");
    else put_centre_hi(19, svt.wrote == SW_OK ? "WRITTEN AND READ BACK: GOOD" : svt.wrote == SW_BAD ? "WRITTEN BUT READ BACK WRONG" : "NO ROOM (REWARD ITEMS)");
    put_centre(TALL_LABEL, "OPTIONS > MEMORY > SAVE TEST");
    put_line(25, "A WRITE THE TEST DATA");
    put_line(27, "            B BACK");
}
#else
#define MEM_ROWS 3
#endif

static void draw_memory(const save_t *sv)
{
    char l[48], nm[NAME_LEN + 1];
    put_centre(8, "MEMORY");
    static const char *const rows[4] = { "DELETE A SAVE", "WIPE ALL SAVES", "RECOVER SAVES", "SAVE TEST" };
    for (u8 r = 0; r < MEM_ROWS; r++) { mini_snprintf(l, sizeof l, "    %c%s", opt_row == r ? '>' : ' ', rows[r]); put_line(9 + r, l); }
    /* every row written once a frame (blanking a row and then writing it again made the text flicker) */
    if (MEM_ROWS < 4) put_line(12, "");
    put_line(15, ""); put_line(18, "");
    mini_snprintf(l, sizeof l, "%d OF %d SAVES IN USE", save_count(sv), NUM_PROFILES);
    put_centre_hi(13, l);
    if (sv->master < NUM_PROFILES) { name_of(sv, sv->master, nm); mini_snprintf(l, sizeof l, "MASTER SAVE: %s", nm); put_centre_hi(14, l); }
    else put_line(14, "");
    put_centre_hi(16, opt_row == 0 ? "THE MASTER CAN DELETE ANY SAVE" : opt_row == 1 ? "EVERY SAVE AND ITS STATS" : opt_row == 2 ? "BOTH COPIES OF THE SAVES:" : "DOES THE CARTRIDGE'S MEMORY");
    put_centre_hi(17, opt_row == 0 ? "WITHOUT THAT PLAYER'S PASSCODE" : opt_row == 1 ? "MUSIC AND GAME RULES ARE KEPT" : opt_row == 2 ? "TAKE BACK AN EARLIER ONE" : "KEEP WHAT IT IS GIVEN?");
    if (opt_row < 3) put_centre_hi(19, "NEEDS THE MASTER PASSCODE"); else put_line(19, "");
    put_centre(TALL_LABEL, "OPTIONS > MEMORY");
    put_line(25, "UP/DOWN SELECT  A CHOOSE");
    put_line(27, "            B BACK");
}

static void draw_delete(const save_t *sv)
{
    char l[48], nm[NAME_LEN + 1];
    put_centre(8, "DELETE A SAVE");
    for (u8 r = 0; r < LIST_ROWS; r++) {
        if (r < NUM_PROFILES) {
            const profile_t *p = &sv->prof[r];
            if (p->used) {
                name_of(sv, r, nm);
                mini_snprintf(l, sizeof l, "   %c%2d %-8s  %s", del_row == r ? '>' : ' ', r + 1, nm,
                              r == sv->master ? "MASTER" : p->kind == PK_CPU ? "CPU" : "PLAYER");
            } else mini_snprintf(l, sizeof l, "   %c%2d -", del_row == r ? '>' : ' ', r + 1);
            put_line(9 + r, l);
        } else put_line(9 + r, "");
    }
    put_centre_hi(TALL_LABEL, sv->prof[del_row].used && del_row == sv->master ? "THE MASTER GOES WITH WIPE ALL" : "");
    put_line(25, "UP/DOWN SELECT  A DELETE");
    put_line(27, "            B BACK");
}

/* YES on ARE YOU SURE? asks for the master's code when there is a master to ask for */
static bool sure_needs_master(const save_t *sv)
{
    if (sure_act == SA_ERASE || sure_act == SA_FRESH) return FALSE;
    if (sure_act == SA_RECOVER && save_locked()) return FALSE;   /* nothing readable to protect */
    return sv->master < NUM_PROFILES && sv->prof[sv->master].used;
}

static void sure_back(void)               /* NO / B: where ARE YOU SURE? came from */
{
    switch (sure_act) {
    case SA_ERASE: go(TS_EDIT); break;
    case SA_DELETE: go(TS_DELETE); break;
    case SA_RECOVER: go(TS_RECOVER); break;
    case SA_FRESH: go(TS_SAVEBAD); break;
    case SA_RESTORE: rewards_restore_answer(&rw, RO_NO); go(TS_REWARDS); break;
    default: go(TS_MEMORY); break;
    }
}

/* YES (and the master passcode where asked): do it */
static void sure_apply(save_t *sv)
{
    switch (sure_act) {
    case SA_ERASE: profile_erase(sv, edit_slot); items_drop_owner(edit_slot); save_write(sv); go(TS_STATS); return;
    case SA_WIPE: saves_wipe(sv); items_wipe(); save_write(sv); stats_slot = 0; go(TS_MEMORY); return;
    case SA_DELETE: profile_erase(sv, del_row); items_drop_owner(del_row); save_write(sv); stats_slot = 0; go(TS_MEMORY); return;
    case SA_FRESH: save_unlock(); save_defaults(sv); save_replaced(sv); go(TS_MENU); return;
    case SA_RECOVER:
        if (save_take_bank(sv, rec_row)) { save_replaced(sv); opt_row = 2; go(rec_from_bad ? TS_MENU : TS_MEMORY); }
        else { save_bank_info(0, &rec[0]); save_bank_info(1, &rec[1]); go(TS_RECOVER); }
        return;
    case SA_RESTORE:
        if (save_restore_take(sv)) { save_replaced(sv); rewards_restore_answer(&rw, RO_DONE); }
        else rewards_restore_answer(&rw, RO_BAD);
        go(TS_REWARDS);
        return;
    default: return;
    }
}

static void draw_sure(const save_t *sv)
{
    char l[48], nm[NAME_LEN + 1];
    put_centre(8, "ARE YOU SURE?");
    /* every row written once a frame (blanking a row and then writing it again made the text flicker) */
    put_line(9, ""); put_line(10, ""); put_line(13, ""); put_line(15, ""); put_line(16, ""); put_line(18, ""); put_line(19, "");
    if (sure_act == SA_WIPE) { mini_snprintf(l, sizeof l, "WIPE ALL %d SAVES", save_count(sv)); put_centre(11, l); put_centre(12, "AND ALL THEIR STATS?"); }
    else if (sure_act == SA_RECOVER) {
        mini_snprintf(l, sizeof l, "TAKE BACK COPY %c (%d SAVE%s)?", 'A' + rec_row, rec[rec_row].saves, rec[rec_row].saves == 1 ? "" : "S"); put_centre(11, l);
        put_centre(12, save_locked() ? "IN PLACE OF THE UNREADABLE ONE" : "IN PLACE OF THE SAVES IN USE");
    } else if (sure_act == SA_FRESH) { put_centre(11, "START FRESH WITH NO SAVES?"); put_centre(12, "THE UNREADABLE ONES ARE LOST"); }
    else if (sure_act == SA_RESTORE) {
        const save_t *im = save_restore_image();
        mini_snprintf(l, sizeof l, "RESTORE THE BACKUP (%d SAVE%s)", im ? save_count(im) : 0, im && save_count(im) == 1 ? "" : "S"); put_centre(11, l);
        put_centre(12, "IN PLACE OF THE SAVES HERE?");
    } else {
        name_of(sv, sure_act == SA_ERASE ? edit_slot : del_row, nm);
        mini_snprintf(l, sizeof l, "%s %s", sure_act == SA_ERASE ? "ERASE" : "DELETE", nm);
        put_centre(11, l); put_centre(12, "AND ALL ITS STATS?");
    }
    put_centre_hi(14, sure_act == SA_RECOVER || sure_act == SA_RESTORE ? "THE SAVES IN USE ARE REPLACED" : "THIS CANNOT BE UNDONE");
    mini_snprintf(l, sizeof l, "%cNO       %cYES", sure_row == 0 ? '>' : ' ', sure_row == 1 ? '>' : ' ');
    put_centre(17, l);
    put_centre_hi(TALL_LABEL, sure_act == SA_ERASE || sure_act == SA_FRESH || !sure_needs_master(sv) ? "" : "YES ASKS FOR THE MASTER PASSCODE");
    put_line(25, "LEFT/RIGHT SELECT  A CHOOSE");
    put_line(27, "            B BACK");
}

static void hide_ring(void)
{
    VDP_setSpriteFull(0, -32, -32, SPRITE_SIZE(1, 1), 0, 0);
    VDP_updateSprites(1, DMA_QUEUE);
    ring_on = FALSE;
}

static void go(tscreen_t s)
{
    screen = s;
    if (s != TS_MENU) row23_nudge(0);
    clear_rows(8, 27);
    stats_dirty = TRUE;
    const bool tall = s != TS_MENU && s != TS_PLAYERS && s != TS_OPTIONS;
    set_panel(tall);
    if (tall) hide_ring(); else { ring_on = TRUE; hi_reset_palette(); }
}

static void name_done(save_t *sv)
{
    while (name_len && name_buf[name_len - 1] == ' ') name_len--;
    if (!name_len) { go(name_new ? TS_NEW : TS_EDIT); return; }
    name_buf[name_len] = 0;
    sfx_ui(UI_SELECT);
    if (name_new) { pass_start(PM_SET); return; }      /* a new save: its passcode next */
    for (u8 i = 0; i < NAME_LEN; i++) sv->prof[name_slot].name[i] = i < name_len ? name_buf[i] : ' ';
    save_write(sv);
    go(TS_EDIT);
}

static void open_name(const save_t *sv, u8 slot, bool is_new, bool cpu)
{
    name_slot = slot; name_new = is_new; name_cpu = cpu; name_len = 0; grid_x = 0; grid_y = 1;   /* on Q */
    if (!is_new) { name_of(sv, slot, name_buf); while (name_buf[name_len]) name_len++; }
    go(TS_NAME);
}

static u8 pass_key(u16 pressed)                       /* the first code button in this frame's presses, 0 none */
{
    if (pressed & K_UP) return PB_UP;
    if (pressed & K_DOWN) return PB_DOWN;
    if (pressed & K_LEFT) return PB_LEFT;
    if (pressed & K_RIGHT) return PB_RIGHT;
    if (pressed & K_A) return PB_A;
    if (pressed & K_B) return PB_B;
    if (pressed & K_C) return PB_C;
    return 0;
}

static void pass_say(const char *m) { pass_msg = m; pass_msg_t = 120; pass_n = 0; }

/* START on the passcode screen: what the code just typed does */
static void pass_done(save_t *sv)
{
    if (!pass_n) {                                    /* nothing typed: back out */
        sfx_ui(UI_MOVE);
        if (pass_mode == PM_EDIT) go(TS_STATS);
        else if (pass_mode == PM_MASTER) go(TS_SURE);
        else if (pass_mode == PM_AGAIN) pass_start(PM_SET);
        else go(name_new ? TS_NAME : TS_EDIT);
        return;
    }
    switch (pass_mode) {
    case PM_EDIT:
        if (pass_match(&sv->prof[edit_slot], pass_buf, pass_n)) { edit_row = 0; sfx_ui(UI_SELECT); go(TS_EDIT); }
        else { pass_say("WRONG PASSCODE"); sfx_ui(UI_CHANGE); }
        break;
    case PM_MASTER:
        if (sv->master < NUM_PROFILES && pass_match(&sv->prof[sv->master], pass_buf, pass_n)) {
            sfx_ui(UI_SELECT);
            sure_apply(sv);
        } else { pass_say("WRONG MASTER PASSCODE"); sfx_ui(UI_CHANGE); }
        break;
    case PM_SET:
        if (pass_n < PASS_MIN) { pass_say("AT LEAST 4 PRESSES"); sfx_ui(UI_CHANGE); break; }
        for (u8 i = 0; i < pass_n; i++) pass_first[i] = pass_buf[i];
        pass_first_n = pass_n; sfx_ui(UI_SELECT);
        pass_start(PM_AGAIN);
        break;
    default: {                                         /* PM_AGAIN: the same code twice, then it is kept */
        bool same = pass_n == pass_first_n;
        for (u8 i = 0; same && i < pass_n; i++) same = pass_buf[i] == pass_first[i];
        if (!same) { pass_start(PM_SET); pass_say("THE CODES DID NOT MATCH"); sfx_ui(UI_CHANGE); break; }
        if (name_new) {
            profile_create(sv, name_slot, name_buf, new_kind, new_level, pass_buf, pass_n);
            if (new_kind == PK_CPU) sv->prof[name_slot].no_demo = (u8)!new_demo;
        }
        else { profile_t *p = &sv->prof[edit_slot]; p->pass_len = pass_n; for (u8 i = 0; i < pass_n; i++) p->pass[i] = pass_buf[i]; }
        save_write(sv); sfx_ui(UI_SELECT);
        if (name_new) { stats_slot = name_slot; stats_page = 0; go(TS_STATS); } else go(TS_EDIT);
        break; }
    }
}

static bool start_game(save_t *sv)
{
    save_write(sv);                                   /* remember the settings */
    sfx_ui(UI_SELECT);
    return TRUE;
}

/* the screens the idle demo may start from: the main menu and the options screens (not while a
 * passcode, a name or an ARE YOU SURE? is being entered) */
bool title_idle_screen(void)
{
    return screen == TS_MENU || screen == TS_OPTIONS || screen == TS_MUSIC || screen == TS_LIBRARY ||
           screen == TS_GENRE || screen == TS_MEMORY;
}

/* the debug code (see debug_mode). UP starts it only while exactly 2 balls of the ring are gone (that
 * press brings the ring back, as any press does). Every press still works as normal; anything other than
 * the next press of the code, or 3 seconds without it, voids the code, and starting again needs the ring
 * back at 2 balls gone. When the code completes, the menu goes back to how it was before its UP (the
 * code's own moves undone) and its RIGHT does nothing else. */
static u8 dbg_step, dbg_mode, dbg_row;
static u16 dbg_wait;
static game_config_t dbg_cfg;
static u16 debug_code(u16 pressed, save_t *sv)
{
    static const u16 seq[4] = { K_UP, K_DOWN, K_LEFT, K_RIGHT };
    if (screen != TS_MENU) { dbg_step = 0; return pressed; }
    if (dbg_step && ++dbg_wait > 180) dbg_step = 0;
    if (!pressed) return pressed;
    if (dbg_step == 0) {
        if (pressed == K_UP && ring_gone == 2) {
            dbg_step = 1; dbg_wait = 0;
            dbg_mode = sv->mode; dbg_cfg = sv->cfg[sv->mode]; dbg_row = setup_row;   /* the menu before the code */
        }
        return pressed;
    }
    if (pressed != seq[dbg_step]) { dbg_step = 0; return pressed; }   /* void: the press works as normal */
    dbg_wait = 0;
    if (++dbg_step < 4) return pressed;
    dbg_step = 0;
    sv->mode = dbg_mode; sv->cfg[dbg_mode] = dbg_cfg; setup_row = dbg_row;
    debug_mode = !debug_mode;
    p1_person(sv);
    sfx_ui(UI_SELECT);
    return 0;
}

bool title_frame(u16 pressed, save_t *sv)
{
    pressed = debug_code(pressed, sv);
    const s8 d = (pressed & K_LEFT) ? -1 : (pressed & K_RIGHT) ? 1 : 0;
    game_config_t *c = &sv->cfg[sv->mode];
    switch (screen) {
    case TS_TSETUP: tsu_input(pressed, d, sv); break;
    case TS_TTABLE: if (ttable_input(pressed, sv)) return TRUE; break;
    case TS_MENU: {
        p1_person(sv);                                /* a first-seat CPU kept in the save, out of debug */
        const u8 nopt = n_opts(sv->mode);
        const u8 row_tour = (u8)(nopt + 1), row_link = (u8)(nopt + 2), row_opts = (u8)(nopt + 3), rows = (u8)(nopt + 4);
        if (setup_row >= rows) setup_row = 0;
        if (pressed & K_UP)   { setup_row = (u8)((setup_row + rows - 1) % rows); sfx_ui(UI_MOVE); }
        if (pressed & K_DOWN) { setup_row = (u8)((setup_row + 1) % rows); sfx_ui(UI_MOVE); }
        const bool on_tour = setup_row == row_tour, on_link = setup_row == row_link;
        const bool on_stats = on_link || on_tour, on_opts = setup_row == row_opts;   /* (no left/right on these) */
        if (on_link && (pressed & (K_A | K_START))) { sfx_ui(UI_SELECT); lobby_open(sv); go(TS_NET); break; }
        if (on_tour && (pressed & (K_A | K_START))) {   /* one in progress (saved last time): its table */
            sfx_ui(UI_SELECT);
            if (tourney.on) { tn_quit_ask = FALSE; go(TS_TTABLE); } else { tsu_open(sv); go(TS_TSETUP); }
            break;
        }
        if (on_opts && (pressed & (K_A | K_START))) { opt_row = 0; sfx_ui(UI_SELECT); go(TS_OPTIONS); break; }   /* (C no longer jumps here) */
        if (d && !on_stats && !on_opts) {
            const bool was_mode = setup_row == 0;
            sfx_ui(UI_CHANGE);
            if (was_mode) {
                sv->mode = (u8)((sv->mode + GM_COUNT + d) % GM_COUNT);
            } else change_opt(c, mode_opts[sv->mode][setup_row - 1], d);
        }
        if (pressed & (K_A | K_START)) {
            p1_person(sv);
            u8 seat[GM_MAX_PLAYERS], nh = human_seats(sv, seat);
            /* drop stale choices: seats not played by a person in this game (CPU seats, seats beyond
               the player count, left over from an earlier game) used to keep their profile, and the
               player select then skipped those profiles as taken */
            u8 human = 0;
            for (u8 k = 0; k < nh; k++) human |= (u8)(1u << seat[k]);
            const u8 seats = game_seat_count(sv);
            for (u8 s = 0; s < GM_LOCAL_PLAYERS; s++)
                if (s >= seats || (sv->seat_profile[s] != 0xFF && !save_fits(sv, sv->seat_profile[s], s)))
                    sv->seat_profile[s] = 0xFF;
            (void)human;
            for (u8 s = 1; s < GM_LOCAL_PLAYERS; s++)     /* duplicates: the first seat keeps it */
                for (u8 e = 0; e < s; e++)
                    if (sv->seat_profile[s] != 0xFF && sv->seat_profile[e] == sv->seat_profile[s]) sv->seat_profile[s] = 0xFF;
            bool can = FALSE;                             /* a save that could take one of these seats */
            for (u8 s = 0; s < seats; s++) for (u8 p = 0; p < NUM_PROFILES; p++) if (save_fits(sv, p, s)) can = TRUE;
            if (can) { prow = 0; sfx_ui(UI_SELECT); go(TS_PLAYERS); break; }
            return start_game(sv);
        }
        break; }
    case TS_PLAYERS: {
        const u8 n = game_seat_count(sv);
        if (prow >= n) prow = 0;
        if (pressed & K_UP)   { prow = (u8)((prow + n - 1) % n); sfx_ui(UI_MOVE); }
        if (pressed & K_DOWN) { prow = (u8)((prow + 1) % n); sfx_ui(UI_MOVE); }
        if (d) { cycle_profile(sv, prow, d); sfx_ui(UI_CHANGE); }
        if (pressed & K_B) { sfx_ui(UI_MOVE); go(TS_MENU); break; }
        if (pressed & (K_A | K_START)) { go(TS_MENU); return start_game(sv); }
        break; }
    case TS_STATS:
        if (d) { stats_slot = (u8)((stats_slot + NUM_PROFILES + d) % NUM_PROFILES); sfx_ui(UI_CHANGE); }
        if (sv->prof[stats_slot].used) {
            if (pressed & K_UP)   { stats_page = (u8)((stats_page + STATS_PAGES - 1) % STATS_PAGES); sfx_ui(UI_MOVE); }
            if (pressed & K_DOWN) { stats_page = (u8)((stats_page + 1) % STATS_PAGES); sfx_ui(UI_MOVE); }
        }
        if (pressed & K_B) { sfx_ui(UI_MOVE); opt_row = OR_STATS; go(TS_OPTIONS); break; }   /* (OPTIONS > STATS) */
        if (pressed & (K_A | K_START)) {
            edit_slot = stats_slot;
            sfx_ui(UI_SELECT);
            if (!sv->prof[stats_slot].used) { new_row = 0; new_kind = PK_PERSON; new_level = 1; new_demo = TRUE; go(TS_NEW); }
            else pass_start(PM_EDIT);
        }
        break;
    case TS_NEW:
        if (pressed & (K_UP | K_DOWN)) { if (new_kind == PK_CPU) { new_row = (u8)((new_row + ((pressed & K_UP) ? 2 : 1)) % 3); sfx_ui(UI_MOVE); } }
        if (d) {
            if (new_row == 0) { new_kind = new_kind == PK_CPU ? PK_PERSON : PK_CPU; new_row = 0; }
            else if (new_row == 1) new_level = (u8)((new_level + CPU_LEVELS + d) % CPU_LEVELS);
            else new_demo = !new_demo;
            sfx_ui(UI_CHANGE);
        }
        if (pressed & K_B) { sfx_ui(UI_MOVE); go(TS_STATS); break; }
        if (pressed & (K_A | K_START)) { sfx_ui(UI_SELECT); open_name(sv, stats_slot, TRUE, new_kind == PK_CPU); }
        break;
    case TS_PASS: {
        if (sure_act == SA_RESTORE && pass_mode == PM_MASTER) rw_frame(sv);   /* the page's link kept up meanwhile */
        const u8 k = pass_key(pressed);
        if (k && pass_n < PASS_MAX) { pass_buf[pass_n++] = k; pass_msg_t = 0; sfx_ui(UI_CHANGE); }
        if (pressed & K_START) pass_done(sv);
        break; }
    case TS_EDIT: {
        profile_t *p = &sv->prof[edit_slot];
        const bool cpu = p->kind == PK_CPU;
        if (pressed & K_UP)   { do edit_row = (u8)((edit_row + 5) % 6); while ((edit_row == 2 || edit_row == 3) && !cpu); sfx_ui(UI_MOVE); }
        if (pressed & K_DOWN) { do edit_row = (u8)((edit_row + 1) % 6); while ((edit_row == 2 || edit_row == 3) && !cpu); sfx_ui(UI_MOVE); }
        if (d && edit_row == 2 && cpu) { p->cpu_level = (u8)((p->cpu_level + CPU_LEVELS + d) % CPU_LEVELS); sfx_ui(UI_CHANGE); }
        if (d && edit_row == 3 && cpu) { p->no_demo = (u8)!p->no_demo; sfx_ui(UI_CHANGE); }
        if (pressed & K_B) { save_write(sv); sfx_ui(UI_MOVE); go(TS_STATS); break; }
        if (pressed & (K_A | K_START)) {
            if (edit_row == 0) { sfx_ui(UI_SELECT); open_name(sv, edit_slot, FALSE, cpu); }
            else if (edit_row == 1) { sfx_ui(UI_SELECT); name_new = FALSE; pass_start(PM_SET); }
            else if (edit_row == 4) { it_row = 0; sfx_ui(UI_SELECT); go(TS_ITEMS); }
            else if (edit_row == 5 && sv->master != edit_slot) { sure_act = SA_ERASE; sure_row = 0; sfx_ui(UI_SELECT); go(TS_SURE); }
        }
        break; }
    case TS_MEMORY:
        if (opt_row >= MEM_ROWS) opt_row = 0;
        if (pressed & K_UP)   { opt_row = (u8)((opt_row + MEM_ROWS - 1) % MEM_ROWS); sfx_ui(UI_MOVE); }
        if (pressed & K_DOWN) { opt_row = (u8)((opt_row + 1) % MEM_ROWS); sfx_ui(UI_MOVE); }
        if (pressed & K_B) { sfx_ui(UI_MOVE); opt_row = 1; go(TS_OPTIONS); break; }
        if (pressed & (K_A | K_START)) {
            if (opt_row == 2) { sfx_ui(UI_SELECT); rec_open(FALSE); break; }
#ifdef NP_LINKDBG
            if (opt_row == 3) { sfx_ui(UI_SELECT); svt.wrote = SW_NONE; go(TS_SAVETEST); break; }
#endif
            if (!save_count(sv)) { sfx_ui(UI_CHANGE); break; }
            sfx_ui(UI_SELECT);
            if (opt_row == 0) { del_row = 0; go(TS_DELETE); }
            else { sure_act = SA_WIPE; sure_row = 0; go(TS_SURE); }
        }
        break;
    case TS_SAVEBAD:
#ifdef NP_LINKDBG
        if (pressed & K_C) { sfx_ui(UI_SELECT); svt.wrote = SW_NONE; go(TS_SAVETEST); break; }
#endif
        if (pressed & K_UP)   { bad_row = (u8)((bad_row + 2) % 3); bad_msg = 0; sfx_ui(UI_MOVE); }
        if (pressed & K_DOWN) { bad_row = (u8)((bad_row + 1) % 3); bad_msg = 0; sfx_ui(UI_MOVE); }
        if (pressed & (K_A | K_START)) {
            sfx_ui(UI_SELECT);
            if (bad_row == 0) {
                if (save_load(sv)) { items_open(); save_replaced(sv); go(TS_MENU); }
                else if (!save_locked()) go(TS_MENU);     /* blank after all: nothing to keep */
                else bad_msg = "STILL COULDN'T READ THEM";
            } else if (bad_row == 1) rec_open(TRUE);
            else { sure_act = SA_FRESH; sure_row = 0; go(TS_SURE); }
        }
        break;
#ifdef NP_LINKDBG
    case TS_SAVETEST:
        if (pressed & K_B) { sfx_ui(UI_MOVE); if (save_locked()) go(TS_SAVEBAD); else { opt_row = 3; go(TS_MEMORY); } break; }
        if (pressed & K_A) { savetest_write(&svt, items_top()); sfx_ui(svt.wrote == SW_OK ? UI_SELECT : UI_CHANGE); }
        break;
#endif
    case TS_RECOVER:
        if (pressed & (K_UP | K_DOWN)) { rec_row ^= 1; sfx_ui(UI_MOVE); }
        if (pressed & K_B) { sfx_ui(UI_MOVE); if (rec_from_bad) go(TS_SAVEBAD); else { opt_row = 2; go(TS_MEMORY); } break; }
        if (pressed & (K_A | K_START)) {
            if (!rec_takeable(rec_row)) { sfx_ui(UI_CHANGE); break; }
            sure_act = SA_RECOVER; sure_row = 0; sfx_ui(UI_SELECT); go(TS_SURE);
        }
        break;
    case TS_DELETE:
        if (pressed & K_UP)   { del_row = (u8)((del_row + NUM_PROFILES - 1) % NUM_PROFILES); sfx_ui(UI_MOVE); }
        if (pressed & K_DOWN) { del_row = (u8)((del_row + 1) % NUM_PROFILES); sfx_ui(UI_MOVE); }
        if (pressed & K_B) { sfx_ui(UI_MOVE); go(TS_MEMORY); break; }
        if (pressed & (K_A | K_START)) {
            if (!sv->prof[del_row].used || del_row == sv->master) { sfx_ui(UI_CHANGE); break; }
            sure_act = SA_DELETE; sure_row = 0; sfx_ui(UI_SELECT); go(TS_SURE);
        }
        break;
    case TS_SURE:
        if (sure_act == SA_RESTORE) rw_frame(sv);
        if (d) { sure_row ^= 1; sfx_ui(UI_MOVE); }
        if ((pressed & K_B) || ((pressed & (K_A | K_START)) && sure_row == 0)) {
            sfx_ui(UI_MOVE); sure_back(); break;
        }
        if (pressed & (K_A | K_START)) {
            sfx_ui(UI_SELECT);
            /* erase: your own save, your passcode was given to get here; start fresh: nothing to protect */
            if (sure_needs_master(sv)) pass_start(PM_MASTER); else sure_apply(sv);
        }
        break;
    case TS_OPTIONS:
        if (pressed & K_UP)   { opt_row = (u8)((opt_row + OPT_N - 1) % OPT_N); sfx_ui(UI_MOVE); }
        if (pressed & K_DOWN) { opt_row = (u8)((opt_row + 1) % OPT_N); sfx_ui(UI_MOVE); }
        if (pressed & K_B)    { sfx_ui(UI_MOVE); go(TS_MENU); break; }
        if (pressed & (K_A | K_START)) {
            sfx_ui(UI_SELECT);
            if (opt_row == 0) { mus_row = 0; go(TS_MUSIC); }
            else if (opt_row == 1) { opt_row = 0; go(TS_MEMORY); }
            else if (opt_row == OR_STATS) {
                stats_slot = 0; stats_page = 0;
                if (!sv->intro_seen) { intro_page = 0; intro_wait = INTRO_WAIT; go(TS_INTRO); } else go(TS_STATS);
            }
            else if (opt_row == OR_LINK) { link_test_open(); go(TS_LINK); }
            else { rw_open(); go(TS_REWARDS); }
        }
        break;
    case TS_REWARDS:
        if (pressed & K_B) {
            if (rw.restore_ready) rewards_restore_answer(&rw, RO_NO);
            link_md_close(); sfx_ui(UI_MOVE); opt_row = OR_REWARDS; go(TS_OPTIONS); break;
        }
        if (rw.restore_ready && (pressed & (K_A | K_START)) && save_restore_image()) { sure_act = SA_RESTORE; sure_row = 0; sfx_ui(UI_SELECT); go(TS_SURE); break; }
        if (rw.restore_ready && (pressed & K_C)) { rewards_restore_answer(&rw, RO_NO); sfx_ui(UI_MOVE); }
        rw_frame(sv);
        break;
    case TS_ITEMS: {
        profile_t *p = &sv->prof[edit_slot];
        if (pressed & K_UP)   { it_row = (u8)((it_row + 2) % 3); sfx_ui(UI_MOVE); }
        if (pressed & K_DOWN) { it_row = (u8)((it_row + 1) % 3); sfx_ui(UI_MOVE); }
        if (d) {
            u8 *v = it_row == 0 ? &p->it_table : it_row == 1 ? &p->it_cue : &p->it_carpet;
            *v = items_cycle(it_row == 0 ? IT_TABLE : it_row == 1 ? IT_CUE : IT_CARPET, edit_slot, *v, d);
            sfx_ui(UI_CHANGE);
        }
        if (pressed & (K_B | K_A | K_START)) { save_write(sv); sfx_ui(UI_MOVE); go(TS_EDIT); }
        break; }
    case TS_LINK:
        if (lnt_on) {
            if (pressed & K_B) { sfx_ui(UI_MOVE); line_test_close(); break; }
            if (pressed & (K_UP | K_DOWN)) { lnt.only = (u8)((lnt.only + (pressed & K_DOWN ? 1 : LT6)) % (LT6 + 1)); sfx_ui(UI_MOVE); line_test_open(); }
            if (pressed & K_START) { sfx_ui(UI_SELECT); line_test_open(); }
            line_test_frame();
            break;
        }
        if ((pressed & K_START) && !lt_blocked) { sfx_ui(UI_SELECT); lnt.only = 0; line_test_open(); break; }
#ifdef NP_LINKDBG
        if (pressed & K_C) { report_req = TRUE; sfx_ui(UI_SELECT); break; }
        if ((pressed & K_A) && !lt_blocked) { stress_req = TRUE; sfx_ui(UI_SELECT); break; }
#endif
        if (d) { link_host = !link_host; sfx_ui(UI_CHANGE); if (!lt_blocked) link_test_start(); }
        if (pressed & K_B) { link_md_close(); sfx_ui(UI_MOVE); opt_row = OR_LINK; go(TS_OPTIONS); break; }
        link_test_frame();
        break;
    case TS_NET:
        if (lobby_input(pressed, d, sv)) return start_game(sv);
        break;
    case TS_MUSIC: {
        music_cfg_t *m = &sv->mus;
        if (pressed & K_UP)   { mus_row = (u8)((mus_row + 4) % 5); sfx_ui(UI_MOVE); }
        if (pressed & K_DOWN) { mus_row = (u8)((mus_row + 1) % 5); sfx_ui(UI_MOVE); }
        if (d) {
            switch (mus_row) {
            case 0: m->volume = m->volume == MV_OFF ? MV_HIGH : MV_OFF; music_apply(); break;
            case 1: m->sfx = m->sfx == MV_OFF ? MV_HIGH : MV_OFF; break;   /* ON / OFF (no LOW: XGM2 has no PCM volume) */
            case 2: m->shuffle = !m->shuffle; break;
            case 3: m->timer = (u8)(1 + (m->timer - 1 + 4 + d) % 4); break;
            default: break;
            }
            if (mus_row < 4) sfx_ui(UI_CHANGE);
        }
        if (mus_row == 4 && (pressed & (K_A | K_START))) { lib_row = 0; lib_top = 0; sfx_ui(UI_SELECT); go(TS_LIBRARY); break; }
        if (pressed & K_B) { save_write(sv); sfx_ui(UI_MOVE); go(TS_OPTIONS); break; }
        break; }
    case TS_LIBRARY: {
        const u8 n = lib_genres();
        if (pressed & K_UP)   { lib_row = (u8)((lib_row + n - 1) % n); sfx_ui(UI_MOVE); }
        if (pressed & K_DOWN) { lib_row = (u8)((lib_row + 1) % n); sfx_ui(UI_MOVE); }
        if (pressed & K_B)    { sfx_ui(UI_MOVE); go(TS_MUSIC); break; }
        if (pressed & (K_A | K_START)) { cur_genre = lib_row; gen_row = 0; gen_top = 0; sfx_ui(UI_SELECT); go(TS_GENRE); }
        break; }
    case TS_GENRE: {
        u8 ids[MUS_LIB_MAX];
        const u8 n = lib_in_genre(cur_genre, ids);
        if (!n) { if (pressed & K_B) { sfx_ui(UI_MOVE); go(TS_LIBRARY); } break; }
        if (pressed & K_UP)   { gen_row = (u8)((gen_row + n - 1) % n); sfx_ui(UI_MOVE); }
        if (pressed & K_DOWN) { gen_row = (u8)((gen_row + 1) % n); sfx_ui(UI_MOVE); }
        if (d || (pressed & K_A)) { lib_toggle(ids[gen_row]); sfx_ui(UI_CHANGE); }
        if (pressed & K_C) { music_play(ids[gen_row]); sfx_ui(UI_SELECT); }
        if (pressed & K_B) { save_write(sv); sfx_ui(UI_MOVE); go(TS_LIBRARY); break; }
        break; }
    case TS_INTRO:
        if (intro_wait) { intro_wait--; break; }              /* every button ignored until it runs out */
        if (pressed & (K_A | K_START)) {
            sfx_ui(UI_SELECT);
            if (intro_page < INTRO_PAGES - 1) { intro_page++; intro_wait = INTRO_WAIT; clear_rows(8, 27); break; }
            sv->intro_seen = 1; save_write(sv); go(TS_STATS);
        }
        break;
    case TS_NAME:
        if (pressed & (K_UP | K_DOWN)) {
            const u8 col = kb_mid(grid_y, grid_x);
            grid_y = (u8)((grid_y + ((pressed & K_UP) ? KB_ROWS - 1 : 1)) % KB_ROWS);
            grid_x = kb_nearest(grid_y, col);
            sfx_ui(UI_MOVE);
        }
        if (d) { const u8 n = kb_len(grid_y); grid_x = (u8)((grid_x + n + d) % n); sfx_ui(UI_MOVE); }
        if (pressed & K_START) { name_done(sv); break; }
        if (pressed & K_B) { if (name_len) { name_len--; sfx_ui(UI_CHANGE); } else { go(name_new ? TS_NEW : TS_EDIT); break; } }
        if (pressed & K_A) {
            char ch = kb_rows[grid_y][grid_x];
            if (ch == '.') { name_done(sv); break; }
            if (ch == '<') { if (name_len) name_len--; }
            else if (name_len < NAME_LEN) name_buf[name_len++] = ch;
            sfx_ui(UI_CHANGE);
        }
        break;
    }
    if ((save_flash != 0) != row27_saving && !cap_row(27))   /* SAVING... on or off: row 27 again */
        put_text(27, row27_plain, (hi_rows >> 27) & 1);
    anim_tick++;
    animate_palettes();
    hi_update(ring_on);
    if (ring_on) ring_update();
    if (logo_t < LOGO_INTRO) logo_show(logo_t++);
    switch (screen) {
    case TS_MENU: draw_menu(sv); break;
    case TS_PLAYERS: draw_players(sv); break;
    case TS_STATS: draw_stats(sv); break;
    case TS_INTRO: draw_intro(); break;
    case TS_OPTIONS: draw_options(); break;
    case TS_MUSIC: draw_music(sv); break;
    case TS_LIBRARY: draw_library(); break;
    case TS_GENRE: draw_genre(); break;
    case TS_NEW: draw_new(); break;
    case TS_PASS: draw_pass(sv); break;
    case TS_EDIT: draw_edit(sv); break;
    case TS_MEMORY: draw_memory(sv); break;
    case TS_DELETE: draw_delete(sv); break;
    case TS_SURE: draw_sure(sv); break;
    case TS_LINK: if (lnt_on) draw_lines(); else draw_link(); break;
    case TS_REWARDS: draw_rewards(); break;
    case TS_ITEMS: draw_items(sv); break;
    case TS_NET: draw_lobby(sv); break;
    case TS_TSETUP: draw_tsetup(sv); break;
    case TS_TTABLE: draw_ttable(sv); break;
    case TS_SAVEBAD: draw_savebad(); break;
    case TS_RECOVER: draw_recover(); break;
#ifdef NP_LINKDBG
    case TS_SAVETEST: draw_savetest(); break;
#endif
    default: draw_name(); break;
    }
    return FALSE;
}
