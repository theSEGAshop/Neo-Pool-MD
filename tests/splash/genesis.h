/* minimal stand-in for SGDK 2.00's genesis.h: only what src/splash.c uses (signatures as in SGDK v2.00), for tests/splash */
#include <stdint.h>
typedef uint8_t u8; typedef int8_t s8; typedef uint16_t u16; typedef int16_t s16; typedef uint32_t u32; typedef int32_t s32;
typedef u8 bool;
#define TRUE 1
#define FALSE 0
typedef enum { CPU = 0, DMA = 1, DMA_QUEUE = 2, DMA_QUEUE_COPY = 3 } TransferMethod;
typedef enum { BG_B = 0, BG_A = 1, WINDOW = 2 } VDPPlane;
typedef struct { s16 y; u16 size_link; u16 attribut; s16 x; } VDPSprite;
extern VDPSprite vdpSpriteCache[80];
extern const u16 palette_black[64];
#define PAL0 0
#define PAL1 1
#define PAL2 2
#define PAL3 3
#define HSCROLL_PLANE 0
#define HSCROLL_TILE 2
#define HSCROLL_LINE 3
#define VSCROLL_PLANE 0
#define BUTTON_A 0x0040
#define BUTTON_B 0x0010
#define BUTTON_C 0x0020
#define BUTTON_START 0x0080
#define JOY_1 0
#define TILE_USER_INDEX 16
#define TILE_USER_MAX_INDEX 1503
#define SPRITE_SIZE(w, h) ((((w) - 1) << 2) | ((h) - 1))
#define TILE_ATTR_FULL(pal, prio, flipV, flipH, index) ((((u16)(prio)) << 15) | (((u16)(pal)) << 13) | (((u16)(flipV)) << 12) | (((u16)(flipH)) << 11) | ((u16)(index)))
void VDP_setScreenWidth320(void);
void VDP_setPlaneSize(u16 w, u16 h, bool setupVram);
bool PAL_setColors(u16 index, const u16 *pal, u16 count, TransferMethod tm);
void VDP_setHilightShadow(u8 value);
void VDP_setBackgroundColor(u8 value);
void VDP_clearPlane(VDPPlane plane, bool wait);
void VDP_resetSprites(void);
void VDP_setScrollingMode(u16 hscroll, u16 vscroll);
void VDP_setVerticalScroll(VDPPlane plane, s16 value);
void VDP_setHorizontalScroll(VDPPlane plane, s16 value);
void VDP_setHorizontalScrollLine(VDPPlane plane, u16 line, s16 *values, u16 len, TransferMethod tm);
bool VDP_loadTileData(const u32 *data, u16 index, u16 num, TransferMethod tm);
void VDP_setTileMapDataRow(VDPPlane plane, const u16 *data, u16 row, u16 x, u16 w, TransferMethod tm);
void SYS_die(char *err);
void SYS_doVBlankProcess(void);
void XGM2_setLoopNumber(s8 value);
void XGM2_play(const u8 *song);
void XGM2_stop(void);
void XGM2_setFMVolume(u16 value);
void XGM2_setPSGVolume(u16 value);
u16 JOY_readJoypad(u16 joy);
void VDP_setSpriteFull(u16 index, s16 x, s16 y, u8 size, u16 attribut, u8 link);
void VDP_setSpriteLink(u16 index, u8 link);
void VDP_updateSprites(u16 num, TransferMethod tm);
u16 SYS_isPAL(void);
bool XGM2_isPlaying(void);
u32 XGM2_getElapsed(void);
/* used by title.c / audio.c (for tests/splash's wider compile check) */
#define _TYPES_H_
#define NULL ((void *)0)
#ifndef FAKEVDP_HOST_LIBC            /* fakevdp.c uses the host's own string.h */
void *memcpy(void *to, const void *from, u16 len);
void memset(void *to, u8 value, u16 len);
#endif
typedef enum { SOUND_PCM_CH_AUTO = -1, SOUND_PCM_CH1 = 0, SOUND_PCM_CH2 = 1, SOUND_PCM_CH3 = 2 } SoundPCMChannel;
void XGM2_loadDriver(bool waitReady);
void XGM2_playPCMEx(const u8 *sample, const u32 len, const SoundPCMChannel channel, const u8 priority, const bool halfRate, const bool loop);
void XGM2_fadeTo(const u16 fmVolume, const u16 psgVolume, const u16 numFrame);
void XGM2_fadeOutAndStop(const u16 numFrame);
void VDP_setTileMapDataRect(VDPPlane plane, const u16 *data, u16 x, u16 y, u16 w, u16 h, u16 wm, TransferMethod tm);
