/* TSS Studios boot splash ("Trick Shot").
 *
 * Everything that moves comes from a per-frame table made by tools/gen_splash.py (res/splash_art.h),
 * so this file only shows frames:
 *   BG_A   the table; the name and PRESENTS are tiles composited over the felt, swapped in per word
 *   sprites balls (16x16 / 24x24, PAL1 solids, PAL3 cue + 8-ball), ball shadows and the shine use the
 *          shadow/highlight operators (PAL3 colours 15 / 14), the cue stick is 18 strips at one angle
 *   palette the lamp (flicker on, flicker off) and the table dimming are palette scaling
 *   rewind the forward frames played backwards (spl_rewind) with a per-line H-scroll wobble and tear
 * The jingle (res/music/splash.vgm, XGM2, FM 1-5 + PSG, no PCM) starts on frame 0 and is timed to it. */
#include <stdint.h>
#include <genesis.h>
#include "splash.h"
#include "resources.h"
#include "../res/splash_art.h"

#define SKIP_BUTTONS (BUTTON_START | BUTTON_A | BUTTON_B | BUTTON_C)

static u16 t_bg, t_spr, t_shine;
static u32 shine_buf[20 * 8];           /* the shine sprites' 20 tiles, drawn each frame */
static u16 spr_n;
static u8 pal_role[64];                 /* 0 full, 1 dims at the felt rate, 2 at the wood rate */
static u16 pal_now[64];
static s16 hscroll[224];
static u16 row_buf[40];

/* round(1.6 * sin(2 pi k / 64)): the rewind's line wobble */
static const s8 WOBBLE[64] = {
    0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0,
    0, 0, 0, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -2, -2, -2, -2, -2, -2, -2, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0, 0, 0 };

/* ------------------------------------------------------------------ palettes */

static u16 scale_col(u16 c, u16 f)     /* f: 0..64 */
{
    u16 r = (c >> 1) & 7, g = (c >> 5) & 7, b = (c >> 9) & 7;
    r = (u16)((r * f + 32) >> 6); g = (u16)((g * f + 32) >> 6); b = (u16)((b * f + 32) >> 6);
    return (u16)((b << 9) | (g << 5) | (r << 1));
}

static void set_palettes(u8 lamp, u8 dim)
{
    const u16 base = (u16)((lamp * 64 + 3) / 7);
    const u16 felt = (u16)(base * (64 - (dim * 51 + 3) / 7) / 64);      /* the felt keeps 20% when dimmed */
    const u16 wood = (u16)(base * (64 - (dim * 64 + 3) / 7) / 64);
    for (u16 i = 0; i < 64; i++) {
        const u16 f = pal_role[i] == 1 ? felt : pal_role[i] == 2 ? wood : base;
        pal_now[i] = scale_col(spl_pal[i], f);
    }
    PAL_setColors(0, pal_now, 64, DMA_QUEUE);
}

/* ------------------------------------------------------------------ planes */

static u16 cell_attr(u16 m)
{
    return (u16)(0x8000 | (m & 0x6000) | (t_bg + (m & 0x07FF)));   /* high priority: normal brightness in S/H mode */
}

/* the logo rows (10-14) and PRESENTS (22): a cell shows its logo tile when its word is lit */
static void draw_logo_rows(u8 words, u8 presents)
{
    static const u8 rows[6] = { 10, 11, 12, 13, 14, 22 };
    for (u16 k = 0; k < 6; k++) {
        const u16 y = rows[k];
        for (u16 x = 0; x < 40; x++) {
            const u16 i = (u16)(y * 40 + x);
            const u8 w = spl_cell_word[i];
            bool on = FALSE;
            if (w < 3) on = (words >> w) & 1;
            else if (w != 0xFF) on = (u8)(w & 15) < presents;
            row_buf[x] = cell_attr(on ? spl_logo_map[i] : spl_bg_map[i]);
        }
        VDP_setTileMapDataRow(BG_A, row_buf, y, 0, 40, CPU);
    }
}

/* ------------------------------------------------------------------ sprites */

static void spr(s16 x, s16 y, u16 w, u16 h, u16 attr)
{
    if (spr_n >= 80) return;
    if (x <= -(s16)(w * 8) || x >= 320 || y <= -(s16)(h * 8) || y >= 224) return;
    VDPSprite *sp = &vdpSpriteCache[spr_n];
    sp->y = (u16)(y + 0x80);
    sp->size_link = (u16)((SPRITE_SIZE(w, h) << 8) | (spr_n + 1));
    sp->attribut = attr;
    sp->x = (u16)(x + 0x80);
    spr_n++;
}

static void spr_end(void)
{
    if (spr_n == 0) { VDP_setSpriteFull(0, -32, -32, SPRITE_SIZE(1, 1), 0, 0); spr_n = 1; }
    else VDP_setSpriteLink(spr_n - 1, 0);
    VDP_updateSprites(spr_n, DMA_QUEUE);
}

/* The shine: a 7 px band slanted 0.6 px a line (32x40, two sprites), highlight operator (PAL3 colour 14),
 * drawn only where it crosses a letter face (spl_shine_mask), so the felt and the shadow stay as they are.
 * sh: the band's x from the logo's left. Sprite tiles go down each column first: 4x4, then 4x1. */
static void shine_build(s16 sh)
{
    u8 *b = (u8 *)shine_buf;
    memset(b, 0, sizeof shine_buf);
    for (u16 ly = 0; ly < 40; ly++) {
        const u16 st = (u16)((3 * ly + 4) / 5);                 /* ceil(0.6 ly) */
        const u8 *row = &spl_shine_mask[ly * SPL_MASK_W];
        for (u16 lx = st; lx < st + 7 && lx < 32; lx++) {
            const s16 mx = (s16)(sh + (s16)lx);
            if (mx < 0 || mx >= SPL_MASK_W * 8 || !(row[mx >> 3] & (0x80 >> (mx & 7)))) continue;
            const u16 tile = ly < 32 ? (u16)((lx >> 3) * 4 + (ly >> 3)) : (u16)(16 + (lx >> 3));
            u8 *px = &b[tile * 32 + (ly & 7) * 4 + ((lx & 7) >> 1)];
            *px |= (lx & 1) ? 0x0E : 0xE0;
        }
    }
}

#define SPR_ATTR(pal, t) TILE_ATTR_FULL((pal), TRUE, FALSE, FALSE, (u16)(t_spr + (t)))

static void draw_sprites(const SplFrame *fr, bool rewinding, u16 rw_i, u16 g)
{
    spr_n = 0;
    if (rewinding && g >= 8 && ((rw_i >> 3) & 1) == 0)                       /* the rewind symbol */
        spr(15, 14, 2, 1, SPR_ATTR(PAL3, SPL_VCR_T));
    if (fr->stick != 127) {                                                 /* the cue, tip first */
        const s16 back = (s16)(10 + fr->stick);
        const s16 tx = (s16)(SPL_P0_X - ((SPL_STICK_UX256 * back) >> 8));
        const s16 ty = (s16)(SPL_P0_Y - ((SPL_STICK_UY256 * back) >> 8));
        for (u16 i = 0; i < SPL_STICK_N; i++)
            spr((s16)(tx + spl_stick[i].dx), (s16)(ty + spl_stick[i].dy), spl_stick[i].w, 1, SPR_ATTR(PAL3, spl_stick[i].tile));
    }
    /* balls, the highest (front-most in the list) first */
    u8 order[SPL_BALLS], n = 0;
    for (u8 b = 0; b < SPL_BALLS; b++) {
        if (!fr->ball[b].r) continue;
        u8 j = n++;
        while (j && fr->ball[order[j - 1]].z < fr->ball[b].z) { order[j] = order[j - 1]; j--; }
        order[j] = b;
    }
    for (u8 k = 0; k < n; k++) {
        const SplBall *b = &fr->ball[order[k]];
        const u16 d = spl_ball_spr[order[k] * 12 + b->r];
        if (d == 0xFFFF) continue;
        const u16 sz = d >> 12, half = (u16)(sz * 4);
        const u16 pal = (order[k] == 0 || order[k] == SPL_BALLS - 1) ? PAL3 : PAL1;   /* cue, 8-ball */
        spr((s16)(b->x - half), (s16)(b->y - b->z - half), sz, sz, SPR_ATTR(pal, d & 0x0FFF));
    }
    if (fr->words & 8)                                                      /* where the o will land */
        spr(SPL_O_X - 12, SPL_O_Y - 12, 3, 3, SPR_ATTR(PAL3, (fr->words & 16) ? SPL_RING_T1 : SPL_RING_T0));
    for (u8 k = 0; k < n; k++) {                                            /* shadows (shadow operator) */
        const SplBall *b = &fr->ball[order[k]];
        s16 ax = (s16)(b->r + (b->r * b->z) / 60 + 1);
        if (ax < 5) ax = 5;
        if (ax > 16) ax = 16;
        const u16 d = spl_shadow_spr[ax - 5];
        const u16 w = (u16)(((d >> 12) & 3) + 1), h = (u16)((d >> 14) + 1);
        const s16 cx = (s16)(b->x + 2 + b->z / 4), cy = (s16)(b->y + ((b->r * 141) >> 8));
        spr((s16)(cx - (s16)(w * 4)), (s16)(cy - (s16)(h * 4)), w, h, SPR_ATTR(PAL3, d & 0x0FFF));
    }
    if (fr->shine != -999) {                                                /* shine (highlight operator) */
        const s16 x = (s16)(SPL_LOGO_X + fr->shine);
        shine_build(fr->shine);
        VDP_loadTileData(shine_buf, t_shine, 20, DMA_QUEUE);
        spr(x, SPL_LOGO_Y, 4, 4, TILE_ATTR_FULL(PAL3, TRUE, FALSE, FALSE, t_shine));
        spr(x, SPL_LOGO_Y + 32, 4, 1, TILE_ATTR_FULL(PAL3, TRUE, FALSE, FALSE, (u16)(t_shine + 16)));
    }
    spr_end();
}

/* ------------------------------------------------------------------ rewind wobble */

static void set_wobble(u16 i)
{
    const s16 band = (s16)(224 + 20 - (s16)((i * 7) % (224 + 40)));
    for (s16 y = 0; y < 224; y++) {
        s16 s = WOBBLE[((u16)(y * 600 + i * 2086) >> 8) & 63];
        if (y >= band && y < band + 9) s += 7;
        hscroll[y] = s;
    }
    VDP_setHorizontalScrollLine(BG_A, 0, hscroll, 224, DMA_QUEUE);
}

static void clear_wobble(void)
{
    for (u16 y = 0; y < 224; y++) hscroll[y] = 0;
    VDP_setHorizontalScrollLine(BG_A, 0, hscroll, 224, DMA_QUEUE);
}

/* ------------------------------------------------------------------ the splash */

void splash_run(void)
{
#ifndef NP_NOSPLASH
    VDP_setScreenWidth320();
    VDP_setPlaneSize(64, 32, TRUE);
    PAL_setColors(0, palette_black, 64, CPU);
    VDP_setHilightShadow(TRUE);
    VDP_setBackgroundColor(0);
    VDP_clearPlane(BG_A, TRUE);
    VDP_clearPlane(BG_B, TRUE);
    VDP_resetSprites();
    VDP_setScrollingMode(HSCROLL_LINE, VSCROLL_PLANE);
    VDP_setVerticalScroll(BG_A, 0);
    clear_wobble();

    t_bg = TILE_USER_INDEX;
    t_spr = (u16)(t_bg + SPL_BG_TILES);
    t_shine = (u16)(t_spr + SPL_SPR_TILES);
    if (t_shine + 20 > TILE_USER_MAX_INDEX) SYS_die("VRAM: splash tiles");
    VDP_loadTileData(spl_bg_tiles, t_bg, SPL_BG_TILES, DMA);
    VDP_loadTileData(spl_spr_tiles, t_spr, SPL_SPR_TILES, DMA);
    for (u16 y = 0; y < 28; y++) {
        for (u16 x = 0; x < 40; x++) row_buf[x] = cell_attr(spl_bg_map[y * 40 + x]);
        VDP_setTileMapDataRow(BG_A, row_buf, y, 0, 40, CPU);
    }
    for (u16 i = 0; i < 64; i++) pal_role[i] = 0;
    for (u16 i = 0; i < sizeof spl_dim_felt; i++) pal_role[spl_dim_felt[i]] = 1;
    for (u16 i = 0; i < sizeof spl_dim_wood; i++) pal_role[spl_dim_wood[i]] = 2;

    XGM2_setLoopNumber(0);
    XGM2_play(mus_splash);
    XGM2_setFMVolume(100);
    XGM2_setPSGVolume(100);

    u8 lamp = 0xFF, dim = 0xFF, words = 0xFF, presents = 0xFF;
    bool wobbling = FALSE;
    u16 prev = JOY_readJoypad(JOY_1);            /* a button held from before doesn't skip */
    s16 fade = -1;                               /* skipping: the lamp level going down */
    /* 50 Hz consoles: the timeline is in 60 Hz frames. If the driver plays the (60 Hz) jingle in real
     * time it gets ahead of one frame per vblank, so a frame is skipped whenever the music's elapsed
     * time is ahead; if it plays at 50 ticks a second both simply run 5/6 speed together. */
    const bool pal = SYS_isPAL() != 0;
    for (u16 f = 0; f < SPL_TOTAL; f++) {
        const u16 pad = JOY_readJoypad(JOY_1);
        if (fade < 0 && (pad & ~prev & SKIP_BUTTONS)) { fade = lamp > 7 ? 0 : lamp; XGM2_stop(); }
        prev = pad;

        bool rewinding = FALSE, black = FALSE;
        u16 g, rw_i = 0;
        if (f <= SPL_FW_END) g = f;
        else {
            rw_i = (u16)(f - SPL_FW_END - 1);
            if (rw_i < SPL_RW_LEN) { g = spl_rewind[rw_i]; rewinding = TRUE; }
            else { g = 0; black = TRUE; }
        }
        const SplFrame *fr = &spl_frame[g];

        u8 l = black ? 0 : fr->lamp;
        if (fade >= 0) { l = (u8)fade; if (fade > 0) fade--; }
        if (l != lamp || fr->dim != dim) { lamp = l; dim = fr->dim; set_palettes(lamp, dim); }
        const u8 w = (u8)(fr->words & 7);
        if (w != words || fr->presents != presents) { words = w; presents = fr->presents; draw_logo_rows(words, presents); }
        if (rewinding) { set_wobble(rw_i); wobbling = TRUE; }
        else if (wobbling) { clear_wobble(); wobbling = FALSE; }
        if (black) { spr_n = 0; spr_end(); }
        else draw_sprites(fr, rewinding, rw_i, g);

        SYS_doVBlankProcess();
        if (fade == 0) break;                    /* skipped: faded out */
        if (pal && fade < 0 && f + 2 < SPL_TOTAL && XGM2_isPlaying() && XGM2_getElapsed() > (u32)f + 1) f++;
    }

    /* hand a plain VDP to the title */
    XGM2_stop();
    PAL_setColors(0, palette_black, 64, DMA_QUEUE);
    clear_wobble();
    spr_n = 0;
    spr_end();
    SYS_doVBlankProcess();
    VDP_setScrollingMode(HSCROLL_PLANE, VSCROLL_PLANE);
    VDP_setHorizontalScroll(BG_A, 0);
    VDP_setHorizontalScroll(BG_B, 0);
    VDP_setHilightShadow(FALSE);
    VDP_clearPlane(BG_A, TRUE);
    VDP_resetSprites();
#endif
}
