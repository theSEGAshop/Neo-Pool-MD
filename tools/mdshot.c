/* mdshot - tiny headless libretro harness: runs a Mega Drive ROM in a libretro core (tested with
 * Genesis Plus GX), feeds scripted pad input and saves screenshots as PPM.
 *
 * Build: cc -O2 -o mdshot tools/mdshot.c -ldl -I<libretro-common/include>
 * Use:   mdshot core.so rom.bin script.txt outdir
 * Script lines (pad buttons: U D L R A B C S):
 *   wait N            run N frames with nothing pressed
 *   hold BUTTONS N    hold the buttons for N frames
 *   tap BUTTONS       hold for 2 frames, then release for 2
 *   shot NAME         save outdir/NAME.ppm
 *   trace ADDR N STEP [BUTTONS]  run N frames (holding BUTTONS if given), printing the 32-bit value at 68000 RAM address ADDR (hex, e.g. from
 *                     out/symbol.txt) every STEP frames with the frame count: game frames vs vblanks
 *   wav FILE          start recording the audio output to FILE (16-bit stereo WAV at the core's rate)
 *   wavend            stop recording (also done at the end of the script)
 *   sramsave FILE     write the cartridge's battery RAM (RETRO_MEMORY_SAVE_RAM) to FILE
 *   sramload FILE     load FILE into the battery RAM (follow with "reset" so the game boots with it:
 *                     a load + reset in a fresh run is a power cycle with the battery kept)
 *   sramclear         fill the battery RAM with 0xFF (blank SRAM)
 *   reset             press the console's reset button (retro_reset)
 *   # comment
 */
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdint.h>
#include "libretro.h"

static unsigned pad;                     /* bit per MD button */
static const void *fb; static unsigned fbw, fbh; static size_t fbpitch;
static enum retro_pixel_format pixfmt = RETRO_PIXEL_FORMAT_0RGB1555;

static void logcb(enum retro_log_level l, const char *f, ...) { va_list ap; if (l < RETRO_LOG_WARN && !getenv("MDSHOT_VERBOSE")) return; va_start(ap, f); vfprintf(stderr, f, ap); va_end(ap); }
static bool env(unsigned cmd, void *data)
{
    switch (cmd) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: pixfmt = *(enum retro_pixel_format *)data; return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)data = "/tmp"; return true;
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback *)data)->log = logcb; return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool *)data = true; return true;
    default: return false;
    }
}
static void video(const void *d, unsigned w, unsigned h, size_t p) { if (d) { fb = d; fbw = w; fbh = h; fbpitch = p; } }
static FILE *wavf; static uint32_t wav_frames; static unsigned wav_rate = 44100;
static void audio(int16_t l, int16_t r) { if (wavf) { int16_t s[2] = { l, r }; fwrite(s, 4, 1, wavf); wav_frames++; } }
static size_t audiob(const int16_t *d, size_t n) { if (wavf) { fwrite(d, 4, n, wavf); wav_frames += (uint32_t)n; } return n; }
static void wr32(FILE *f, uint32_t v) { fputc(v, f); fputc(v >> 8, f); fputc(v >> 16, f); fputc(v >> 24, f); }
static void wav_header(FILE *f, uint32_t frames)
{
    fseek(f, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, f); wr32(f, 36 + frames * 4); fwrite("WAVEfmt ", 1, 8, f);
    wr32(f, 16); wr32(f, 1 | (2u << 16)); wr32(f, wav_rate); wr32(f, wav_rate * 4); wr32(f, 4 | (16u << 16));
    fwrite("data", 1, 4, f); wr32(f, frames * 4);
}
static void wav_close(void)
{
    if (!wavf) return;
    wav_header(wavf, wav_frames); fclose(wavf); wavf = NULL;
    printf("wav: %u samples (%.2f s)\n", wav_frames, wav_frames / (double)wav_rate);
}
static void poll(void) {}
static int16_t input(unsigned port, unsigned dev, unsigned idx, unsigned id)
{
    (void)dev; (void)idx;
    if (port != 0) return 0;
    switch (id) {
    case RETRO_DEVICE_ID_JOYPAD_UP: return !!(pad & 1);
    case RETRO_DEVICE_ID_JOYPAD_DOWN: return !!(pad & 2);
    case RETRO_DEVICE_ID_JOYPAD_LEFT: return !!(pad & 4);
    case RETRO_DEVICE_ID_JOYPAD_RIGHT: return !!(pad & 8);
    case RETRO_DEVICE_ID_JOYPAD_Y: return !!(pad & 16);      /* MD A */
    case RETRO_DEVICE_ID_JOYPAD_B: return !!(pad & 32);      /* MD B */
    case RETRO_DEVICE_ID_JOYPAD_A: return !!(pad & 64);      /* MD C */
    case RETRO_DEVICE_ID_JOYPAD_START: return !!(pad & 128);
    default: return 0;
    }
}
static unsigned parse_btn(const char *s)
{
    unsigned b = 0;
    for (; *s; s++) switch (*s) {
        case 'U': b |= 1; break; case 'D': b |= 2; break; case 'L': b |= 4; break; case 'R': b |= 8; break;
        case 'A': b |= 16; break; case 'B': b |= 32; break; case 'C': b |= 64; break; case 'S': b |= 128; break;
    }
    return b;
}
static void save(const char *dir, const char *name)
{
    char path[512]; snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f || !fb) { fprintf(stderr, "cannot save %s\n", path); return; }
    fprintf(f, "P6\n%u %u\n255\n", fbw, fbh);
    for (unsigned y = 0; y < fbh; y++) {
        const unsigned char *row = (const unsigned char *)fb + y * fbpitch;
        for (unsigned x = 0; x < fbw; x++) {
            unsigned char rgb[3];
            if (pixfmt == RETRO_PIXEL_FORMAT_XRGB8888) {
                unsigned v = ((const unsigned *)row)[x];
                rgb[0] = v >> 16; rgb[1] = v >> 8; rgb[2] = v;
            } else {
                unsigned v = ((const unsigned short *)row)[x];
                if (pixfmt == RETRO_PIXEL_FORMAT_RGB565) { rgb[0] = (v >> 11) << 3; rgb[1] = ((v >> 5) & 63) << 2; rgb[2] = (v & 31) << 3; }
                else { rgb[0] = ((v >> 10) & 31) << 3; rgb[1] = ((v >> 5) & 31) << 3; rgb[2] = (v & 31) << 3; }
            }
            fwrite(rgb, 1, 3, f);
        }
    }
    fclose(f);
    printf("saved %s (%ux%u)\n", path, fbw, fbh);
}
#define SYM(n) n = dlsym(h, #n); if (!n) { fprintf(stderr, "missing %s\n", #n); return 1; }
int main(int argc, char **argv)
{
    if (argc < 5) { fprintf(stderr, "usage: mdshot core.so rom.bin script outdir\n"); return 1; }
    void *h = dlopen(argv[1], RTLD_NOW);
    if (!h) { fprintf(stderr, "%s\n", dlerror()); return 1; }
    void (*retro_set_environment)(retro_environment_t); void (*retro_set_video_refresh)(retro_video_refresh_t);
    void (*retro_set_audio_sample)(retro_audio_sample_t); void (*retro_set_audio_sample_batch)(retro_audio_sample_batch_t);
    void (*retro_set_input_poll)(retro_input_poll_t); void (*retro_set_input_state)(retro_input_state_t);
    void (*retro_init)(void); bool (*retro_load_game)(const struct retro_game_info *); void (*retro_run)(void);
    void *(*retro_get_memory_data)(unsigned); size_t (*retro_get_memory_size)(unsigned);
    void (*retro_get_system_av_info)(struct retro_system_av_info *);
    void (*retro_reset)(void);
    SYM(retro_reset)
    SYM(retro_set_environment) SYM(retro_set_video_refresh) SYM(retro_set_audio_sample) SYM(retro_set_audio_sample_batch)
    SYM(retro_set_input_poll) SYM(retro_set_input_state) SYM(retro_init) SYM(retro_load_game) SYM(retro_run)
    SYM(retro_get_memory_data) SYM(retro_get_memory_size) SYM(retro_get_system_av_info)
    retro_set_environment(env); retro_init();
    retro_set_video_refresh(video); retro_set_audio_sample(audio); retro_set_audio_sample_batch(audiob);
    retro_set_input_poll(poll); retro_set_input_state(input);
    FILE *rf = fopen(argv[2], "rb"); if (!rf) { perror("rom"); return 1; }
    fseek(rf, 0, SEEK_END); long sz = ftell(rf); fseek(rf, 0, SEEK_SET);
    void *rom = malloc(sz); if (fread(rom, 1, sz, rf) != (size_t)sz) return 1; fclose(rf);
    struct retro_game_info gi = { argv[2], rom, (size_t)sz, NULL };
    if (!retro_load_game(&gi)) { fprintf(stderr, "load failed\n"); return 1; }
    { struct retro_system_av_info av; retro_get_system_av_info(&av); if (av.timing.sample_rate > 0) wav_rate = (unsigned)(av.timing.sample_rate + 0.5); }
    FILE *sf = fopen(argv[3], "r"); if (!sf) { perror("script"); return 1; }
    char line[256]; long frames = 0;
    while (fgets(line, sizeof line, sf)) {
        char cmd[32] = "", a[64] = ""; int n = 0;
        if (line[0] == '#' || sscanf(line, "%31s", cmd) != 1) continue;
        if (!strcmp(cmd, "wait")) { sscanf(line, "%*s %d", &n); pad = 0; for (int i = 0; i < n; i++) retro_run(); frames += n; }
        else if (!strcmp(cmd, "hold")) { sscanf(line, "%*s %63s %d", a, &n); pad = parse_btn(a); for (int i = 0; i < n; i++) retro_run(); pad = 0; frames += n; }
        else if (!strcmp(cmd, "tap")) { sscanf(line, "%*s %63s", a); pad = parse_btn(a); retro_run(); retro_run(); pad = 0; retro_run(); retro_run(); frames += 4; }
        else if (!strcmp(cmd, "trace")) {
            unsigned addr = 0; int step = 1;
            a[0] = 0;
            sscanf(line, "%*s %x %d %d %63s", &addr, &n, &step, a);
            pad = a[0] ? parse_btn(a) : 0;                 /* optional: buttons held while tracing */
            const uint8_t *ram = retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM);
            size_t rs = retro_get_memory_size(RETRO_MEMORY_SYSTEM_RAM);
            unsigned off = addr & 0xFFFF;
            for (int i = 0; i <= n; i++) {
                if (i % (step > 0 ? step : 1) == 0 && ram && off + 3 < rs) {
                    /* Genesis Plus GX keeps work RAM as host-order 16-bit words */
                    unsigned hi = *(const uint16_t *)(ram + off), lo = *(const uint16_t *)(ram + off + 2);
                    printf("trace frame %ld value %u\n", frames, (hi << 16) | lo);
                }
                if (i < n) { retro_run(); frames++; }
            }
            pad = 0;
        }
        else if (!strcmp(cmd, "wav")) {
            wav_close(); sscanf(line, "%*s %63s", a);
            char path[512]; snprintf(path, sizeof path, "%s/%s", argv[4], a);
            wavf = fopen(path, "wb"); wav_frames = 0;
            if (wavf) wav_header(wavf, 0); else perror(path);
        }
        else if (!strcmp(cmd, "wavend")) wav_close();
        else if (!strcmp(cmd, "reset")) { retro_reset(); printf("reset at frame %ld\n", frames); }
        else if (!strcmp(cmd, "sramsave") || !strcmp(cmd, "sramload") || !strcmp(cmd, "sramclear")) {
            uint8_t *sr = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
            size_t ss = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
            sscanf(line, "%*s %63s", a);
            if (!sr || !ss) { fprintf(stderr, "no battery RAM\n"); return 1; }
            if (cmd[4] == 'c') memset(sr, 0xFF, ss);
            else {
                FILE *f = fopen(a, cmd[4] == 's' ? "wb" : "rb");
                if (!f) { perror(a); return 1; }
                size_t got = cmd[4] == 's' ? fwrite(sr, 1, ss, f) : fread(sr, 1, ss, f);
                fclose(f);
                printf("%s %s: %zu of %zu bytes\n", cmd, a, got, ss);
            }
        }
        else if (!strcmp(cmd, "shot")) { sscanf(line, "%*s %63s", a); retro_run(); frames++; save(argv[4], a); }
    }
    wav_close();
    printf("ran %ld frames\n", frames);
    return 0;
}
