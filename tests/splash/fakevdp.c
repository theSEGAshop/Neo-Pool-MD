/* host stand-in for the bits of SGDK splash.c uses: a tiny VDP (plane A with per-line H-scroll, sprites
 * with the 20-per-line / 320-pixels-per-line limits, shadow/highlight operators, CRAM) that renders each
 * vblank, so the real splash code can be screenshotted and checked on the PC. */
#define FAKEVDP_HOST_LIBC
#include "genesis.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
VDPSprite vdpSpriteCache[80];
const u16 palette_black[64];
const u8 mus_splash[6400];
static u32 vram[2048][8];
static u16 mapA[32][64];
static u16 cram[64];
static s16 hs[224];
static int hmode, hl_on, nspr;
static VDPSprite sat[80];
static long frame;
static int shot_every = 0, worst_spr = 0, worst_px = 0, over_lines = 0;
static const char *outdir;
static int want[64], nwant;
void VDP_setScreenWidth320(void) {}
void VDP_setPlaneSize(u16 w, u16 h, bool s) { (void)w; (void)h; (void)s; }
bool PAL_setColors(u16 i, const u16 *p, u16 n, TransferMethod t) { (void)t; memcpy(cram + i, p, n * 2); return 1; }
void VDP_setHilightShadow(u8 v) { hl_on = v; }
void VDP_setBackgroundColor(u8 v) { (void)v; }
void VDP_clearPlane(VDPPlane p, bool w) { (void)w; if (p == BG_A) memset(mapA, 0, sizeof mapA); }
void VDP_resetSprites(void) { nspr = 0; }
void VDP_setScrollingMode(u16 h, u16 v) { (void)v; hmode = h; }
void VDP_setVerticalScroll(VDPPlane p, s16 v) { (void)p; (void)v; }
void VDP_setHorizontalScroll(VDPPlane p, s16 v) { if (p == BG_A) for (int y = 0; y < 224; y++) hs[y] = v; }
void VDP_setHorizontalScrollLine(VDPPlane p, u16 line, s16 *v, u16 len, TransferMethod t) { (void)t; if (p == BG_A) memcpy(hs + line, v, len * 2); }
bool VDP_loadTileData(const u32 *d, u16 idx, u16 n, TransferMethod t) { (void)t; if (idx + n > 2048) { printf("VRAM overflow\n"); exit(1); } memcpy(vram[idx], d, n * 32); return 1; }
void VDP_setTileMapDataRow(VDPPlane p, const u16 *d, u16 row, u16 x, u16 w, TransferMethod t) { (void)t; if (p == BG_A) memcpy(&mapA[row][x], d, w * 2); }
void SYS_die(char *e) { printf("SYS_die: %s\n", e); exit(1); }
void XGM2_setLoopNumber(s8 v) { (void)v; }
void XGM2_play(const u8 *s) { (void)s; }
void XGM2_stop(void) {}
void XGM2_setFMVolume(u16 v) { (void)v; }
void XGM2_setPSGVolume(u16 v) { (void)v; }
u16 JOY_readJoypad(u16 j) { (void)j; return 0; }
void VDP_setSpriteFull(u16 i, s16 x, s16 y, u8 size, u16 a, u8 link) { vdpSpriteCache[i].x = x + 128; vdpSpriteCache[i].y = y + 128; vdpSpriteCache[i].size_link = (u16)((size << 8) | link); vdpSpriteCache[i].attribut = a; }
void VDP_setSpriteLink(u16 i, u8 link) { vdpSpriteCache[i].size_link = (u16)((vdpSpriteCache[i].size_link & 0xFF00) | link); }
void VDP_updateSprites(u16 n, TransferMethod t) { (void)t; memcpy(sat, vdpSpriteCache, sizeof sat); nspr = n; }
static int tpix(int tile, int x, int y) { return (vram[tile & 2047][y] >> (28 - 4 * x)) & 15; }
static void rgb(u16 c, int *r, int *g, int *b) { *r = ((c >> 1) & 7) * 36; *g = ((c >> 5) & 7) * 36; *b = ((c >> 9) & 7) * 36; }
void SYS_doVBlankProcess(void)
{
    int dump = 0;
    for (int i = 0; i < nwant; i++) if (want[i] == frame) dump = 1;
    static unsigned char img[224][320][3];
    for (int y = 0; y < 224; y++) {
        /* sprites on this line, in link order, with the VDP limits */
        int sx[20], sw[20], sidx[20], ns = 0, px = 0, i = 0, guard = 0;
        while (guard++ < 80) {
            VDPSprite *s = &sat[i];
            int w = ((s->size_link >> 10) & 3) + 1, h = ((s->size_link >> 8) & 3) + 1;
            int top = s->y - 128;
            if (y >= top && y < top + h * 8 && i < nspr) {
                if (ns == 20) { over_lines++; break; }
                sidx[ns] = i; sx[ns] = s->x - 128; sw[ns] = w; ns++; px += w * 8;
                if (px > 320) { over_lines++; break; }
            }
            int link = s->size_link & 0x7F;
            if (!link || link >= nspr) break;
            i = link;
        }
        if (ns > worst_spr) worst_spr = ns;
        if (px > worst_px) worst_px = px;
        for (int x = 0; x < 320; x++) {
            int op = 0, col = -1;
            for (int k = 0; k < ns && col < 0; k++) {
                VDPSprite *s = &sat[sidx[k]];
                int lx = x - sx[k];
                if (lx < 0 || lx >= sw[k] * 8) continue;
                int h = ((s->size_link >> 8) & 3) + 1, ly = y - (s->y - 128);
                int tile = (s->attribut & 2047) + (lx >> 3) * h + (ly >> 3);
                int c = tpix(tile, lx & 7, ly & 7), pal = (s->attribut >> 13) & 3;
                if (!c) continue;
                if (hl_on && pal == 3 && c >= 14) { if (!op) op = c; continue; }
                col = pal * 16 + c;
            }
            if (col < 0) {
                int pxl = (x - hs[y]) & 511;
                u16 m = mapA[y >> 3][pxl >> 3];
                int c = tpix(m & 2047, pxl & 7, y & 7);
                col = c ? ((m >> 13) & 3) * 16 + c : 0;
            }
            int r, g, b; rgb(cram[col], &r, &g, &b);
            if (op == 15) { r /= 2; g /= 2; b /= 2; } else if (op == 14) { r = r / 2 + 126; g = g / 2 + 126; b = b / 2 + 126; }
            img[y][x][0] = r; img[y][x][1] = g; img[y][x][2] = b;
        }
    }
    if (dump) {
        char fn[256]; snprintf(fn, sizeof fn, "%s/f%04ld.ppm", outdir, frame);
        FILE *f = fopen(fn, "wb"); fprintf(f, "P6 320 224 255\n"); fwrite(img, 1, sizeof img, f); fclose(f);
    }
    frame++;
}
u16 SYS_isPAL(void) { return getenv("PAL") != NULL; }
bool XGM2_isPlaying(void) { return 1; }
u32 XGM2_getElapsed(void) { return (u32)(frame * 6 / 5); }
void splash_run(void);
int main(int argc, char **argv)
{
    outdir = argv[1];
    for (int i = 2; i < argc; i++) want[nwant++] = atoi(argv[i]);
    splash_run();
    printf("frames %ld, worst sprites/line %d, worst sprite px/line %d, lines over the limit %d\n", frame, worst_spr, worst_px, over_lines);
    return 0;
}
