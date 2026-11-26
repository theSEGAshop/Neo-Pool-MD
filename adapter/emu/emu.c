/* emu.c - Neo-Pool MD in the browser: a small front end for Genesis Plus GX, with the link adapter
 * (nplink.c) in port 2 so a browser player can play LINK PLAY against a real Mega Drive with a Pico
 * adapter, or another browser.
 *
 * Built to WebAssembly by .github/workflows/adapter.yml (Emscripten), and natively by tests/emu_test.c.
 * The page (../web/neopool_link.html) does the rest: the canvas, sound, keys and pads, saves, and the
 * message server. Everything here is driven by the page, one call per video frame:
 *
 *   emu_load(rom, size, rate)  the game (the page has it) and the sound's sample rate; 1 = ok
 *   emu_frame(pad, now_ms)     runs one frame with pad 1 held as given (INPUT_* bits); returns the number
 *                              of stereo sound samples made (emu_audio())
 *   emu_video()                the picture as RGBA, emu_width() x emu_height()
 *   emu_sram() / emu_sram_dirty()   the 64 KB save memory, to keep in the browser
 *   emu_room(in, epoch, now)   the page paired us into a room (or ended it)
 *   emu_in(sender, msg, n)     a message from the room; messages for it come through npl_out (JS)
 *   emu_link_status()          0-3, as the adapter's LED
 *
 * Genesis Plus GX is (c) Charles MacDonald and Eke-Eke, under its own non-commercial licence: free
 * to share, not to sell; changed source must go with it (adapter/emu/README.md). */
#include "shared.h"
#include "nplink.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#define EXPORT EMSCRIPTEN_KEEPALIVE
/* the room's outbox: the page publishes it to room/<room>/<our id> */
EM_JS(int, npl_out, (const uint8_t *m, int n), { return Module.nplOut ? Module.nplOut(m, n) : 0; });
#else
#define EXPORT
static int (*out_fn)(const uint8_t *m, int n);
void emu_set_out(int (*fn)(const uint8_t *, int)) { out_fn = fn; }   /* the native test's outbox */
static int npl_out(const uint8_t *m, int n) { return out_fn ? out_fn(m, n) : 0; }
#endif

t_config config;
static const uint8_t *rom_data;
static int rom_size;
static uint16_t pad1;
static uint32_t frame_ms;

#define BMP_W 320
#define BMP_H 240
static uint32_t pixels[BMP_W * BMP_H];      /* the core draws here (32 bpp, 0x00RRGGBB) */
static uint32_t rgba[BMP_W * BMP_H];        /* the same as RGBA bytes, for a canvas */
static int16_t sound[4096 * 2];          /* a frame of sound: up to 96 kHz / 50 Hz stereo samples */
static uint8_t sram_copy[0x10000];

void error(char *format, ...) { (void)format; }
int emu_input_update(void) { input.pad[0] = pad1; return 1; }

/* the core asks for the ROM by file name; it is already in memory */
int load_archive(char *filename, unsigned char *buffer, int maxsize, char *extension)
{
    if (!rom_data || strcmp(filename, "neopool.bin") != 0) return 0;
    const int n = rom_size < maxsize ? rom_size : maxsize;
    memcpy(buffer, rom_data, n);
    if (extension) strcpy(extension, "BIN");
    return n;
}

static bool link_out(void *ctx, const uint8_t *m, uint16_t n) { (void)ctx; return npl_out(m, n) != 0; }

static void defaults(void)
{
    memset(&config, 0, sizeof config);
    config.psg_preamp = 150; config.fm_preamp = 100; config.cdda_volume = 100; config.pcm_volume = 100;
    config.hq_fm = 1; config.hq_psg = 1; config.filter = 1;
    config.low_freq = 200; config.high_freq = 8000; config.lg = 100; config.mg = 100; config.hg = 100;
    config.lp_range = 0x9999;
    config.ym2612 = YM2612_DISCRETE; config.ym2413 = 2;
    config.addr_error = 1;
    config.enhanced_vscroll_limit = 8;
    config.overscan = 0;
    input.system[0] = SYSTEM_GAMEPAD;
    input.system[1] = SYSTEM_NPLINK;                 /* port 2: the link adapter */
    for (int i = 0; i < MAX_INPUTS; i++) config.input[i].padtype = DEVICE_PAD3B;
}

EXPORT int emu_load(const uint8_t *rom, int size, int rate)
{
    rom_data = rom; rom_size = size;
    defaults();
    memset(&bitmap, 0, sizeof bitmap);
    bitmap.width = BMP_W; bitmap.height = BMP_H; bitmap.pitch = BMP_W * 4;
    bitmap.data = (uint8 *)pixels;
    bitmap.viewport.changed = 3;
    if (!load_rom("neopool.bin")) return 0;
    audio_init(rate > 0 ? rate : 48000, 0);
    nplink_init(link_out, 0);
    system_init();
    system_reset();
    memcpy(sram_copy, sram.sram, sizeof sram_copy);
    return 1;
}

EXPORT int emu_frame(int pad, uint32_t now_ms)
{
    pad1 = (uint16_t)pad;
    frame_ms = now_ms;
    system_frame_gen(0);
    nplink_frame(now_ms);
    return audio_update(sound);
}

EXPORT void emu_reset(void) { system_reset(); }

EXPORT const uint8_t *emu_video(void)
{
    const int w = bitmap.viewport.w, h = bitmap.viewport.h, x0 = bitmap.viewport.x, y0 = bitmap.viewport.y;
    for (int y = 0; y < h; y++) {
        const uint32_t *s = &pixels[(y + y0) * BMP_W + x0];
        uint32_t *d = &rgba[y * w];
        for (int x = 0; x < w; x++) {
            const uint32_t p = s[x];
            d[x] = 0xFF000000u | ((p & 0xFF) << 16) | (p & 0xFF00) | ((p >> 16) & 0xFF);   /* little-endian RGBA */
        }
    }
    return (const uint8_t *)rgba;
}
EXPORT int emu_width(void) { return bitmap.viewport.w; }
EXPORT int emu_height(void) { return bitmap.viewport.h; }
EXPORT const int16_t *emu_audio(void) { return sound; }

EXPORT uint8_t *emu_sram(void) { return sram.sram; }
EXPORT int emu_sram_size(void) { return sram.on ? 0x10000 : 0; }
EXPORT int emu_sram_dirty(void)              /* changed since the last call (the page then keeps a copy) */
{
    if (!sram.on || memcmp(sram_copy, sram.sram, sizeof sram_copy) == 0) return 0;
    memcpy(sram_copy, sram.sram, sizeof sram_copy);
    return 1;
}
EXPORT void emu_sram_loaded(void) { memcpy(sram_copy, sram.sram, sizeof sram_copy); }   /* after the page restores it */

/* the 68000's work RAM, for tests (the game's variables, from symbol.txt) */
EXPORT uint8_t emu_ram(uint32_t addr) { return work_ram[(addr & 0xFFFF) ^ 1]; }

EXPORT void emu_room(int in_room, int epoch, uint32_t now_ms) { nplink_room(in_room != 0, (uint16_t)epoch, now_ms); }
EXPORT void emu_in(const char *sender, const uint8_t *m, int n) { nplink_in(sender, m, (uint16_t)n); }
EXPORT int emu_link_status(void) { return nplink_status(); }

/* where emu_in's arguments go: the page writes the sender and message here */
static uint8_t inbox[512];
static char inbox_from[16];
EXPORT uint8_t *emu_inbox(void) { return inbox; }
EXPORT char *emu_inbox_from(void) { return inbox_from; }
EXPORT void emu_in_box(int n) { if (n > 0 && n <= (int)sizeof inbox) nplink_in(inbox_from, inbox, (uint16_t)n); }

/* the 68000's program counter (tests) */
EXPORT uint32_t emu_pc(void) { return m68k_get_reg(M68K_REG_PC); }
const char *nplink_debug(void);
EXPORT const char *emu_link_debug(void) { return nplink_debug(); }
