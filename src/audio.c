/* Sound effects and music on SGDK's XGM2 driver (Z80: FM + PSG music and 3 PCM channels mixed into
 * the DAC). The music's sampled drums use PCM channel 1; the sound effects get channels 2 and 3
 * (and channel 1 too when the music is off). Nothing here touches the physics: contacts are found by
 * comparing each ball's velocity before and after the frame's physics step. */
#include <stdint.h>
#include <genesis.h>
#include "audio.h"
#include "resources.h"

/* ------------------------------------------------------------------ sample table */

/* Every effect in two loudnesses: SGDK's XGM2 driver has no PCM volume, so SOUND EFFECTS: LOW plays the
 * quiet copies (res/sfx/low, tools/gen_sfx_low.py). */
typedef struct { const u8 *data[2]; u32 len[2]; u8 frames; } sfx_t;
#define S(n, fr) { { n, n##_lo }, { sizeof(n), sizeof(n##_lo) }, fr }
/* frames: how long the sound is heard (for channel stealing), not the sample length */
static const sfx_t SFX_CLICK[5]   = { S(snd_click0, 4), S(snd_click1, 5), S(snd_click2, 6), S(snd_click3, 6), S(snd_click4, 7) };
static const sfx_t SFX_CUSHION[3] = { S(snd_cushion0, 8), S(snd_cushion1, 10), S(snd_cushion2, 12) };
static const sfx_t SFX_CUE[3]     = { S(snd_cue0, 8), S(snd_cue1, 10), S(snd_cue2, 11) };
static const sfx_t SFX_POCKET[2]  = { S(snd_pocket0, 44), S(snd_pocket1, 44) };
static const sfx_t SFX_RET        = S(snd_ret, 66);
static const sfx_t SFX_UI[3]      = { S(snd_menu_move, 4), S(snd_menu_change, 7), S(snd_menu_select, 30) };
static const sfx_t SFX_FOUL       = S(snd_foul, 32);
static const sfx_t SFX_WIN        = S(snd_win, 144);

/* ------------------------------------------------------------------ the music library */

/* Songs are numbered by their place here. Add new songs at the END (the saved on/off bits are by
 * number), in any genre; a new genre goes on the end of GENRE_NAME. Names: up to 18 characters. */
enum { G_HOUSE, G_TRANCE, G_POP, G_LOUNGE, G_FUNK, G_DNB, G_AMBIENT, G_COUNT };
#define G_HIDDEN 0xFE                 /* a slot in no genre: never listed or played from the library */
static const char *const GENRE_NAME[G_COUNT] = {
    "HOUSE", "TRANCE", "SYNTH POP", "LOUNGE", "FUNK", "DRUM AND BASS", "AMBIENT" };
typedef struct { const u8 *data; const char *name; u8 genre; } track_t;
static const track_t LIB[] = {
    { mus_house_1, "ZERO-G BREAK",       G_HOUSE },   /* slot 0 was the placeholder CORNER POCKET */
    { mus_trance_1, "VELVET HORIZON",     G_TRANCE },  /* was GREEN BAIZE DREAMS, now the title music only (TITLE_SONG) */
    { mus_pop_1,       "NEON CUSHION",       G_POP },  /* was a placeholder */
    { mus_lounge_1,    "VELVET RAIL",        G_LOUNGE },  /* was a placeholder */
    { mus_funk_1,      "BANK SHOT BOOGIE",   G_FUNK },  /* was a placeholder */
    { mus_dnb_1,       "BREAK OFF",          G_DNB },  /* was a placeholder */
    { mus_ambient_1,   "STILL TABLE",        G_AMBIENT },  /* was a placeholder */
    { mus_house_2, "BLACK HOLE POCKET",  G_HOUSE },
    { mus_house_3, "ORBIT SHOT",         G_HOUSE },
    { mus_house_4, "NEBULA CUSHION",     G_HOUSE },
    { mus_house_5, "COMET SPIN",         G_HOUSE },
    { mus_house_6, "STARLIGHT RACK",     G_HOUSE },
    { mus_house_7,  "ISLAND BREAK",      G_HOUSE },
    { mus_house_8,  "JACK THE RACK",     G_HOUSE },
    { mus_house_9,  "MIRRORBALL MASSE",  G_HOUSE },
    { mus_house_10, "LOTUS POCKET",      G_HOUSE },
    { mus_house_11, "HYPERSPACE HUSTLE", G_HOUSE },
    { mus_house_12, "GLASS TABLE",       G_HOUSE },
    { mus_trance_2,  "CUE BALL SUNRISE",   G_TRANCE },
    { mus_trance_3,  "EIGHT BALL AURORA",  G_TRANCE },
    { mus_trance_4,  "SPIN CYCLE",         G_TRANCE },
    { mus_trance_5,  "CHALK AND STARS",    G_TRANCE },
    { mus_trance_6,  "LONG POT LULLABY",   G_TRANCE },
    { mus_trance_7,  "BAIZE RUNNER",       G_TRANCE },
    { mus_trance_8,  "GOLDEN BREAK",       G_TRANCE },
    { mus_trance_9,  "SIDE POCKET SKIES",  G_TRANCE },
    { mus_trance_10, "MIRROR SHOT",        G_TRANCE },
    { mus_trance_11, "PRISM SHOT",         G_TRANCE },
    { mus_trance_12, "FINAL FRAME",        G_TRANCE },
    { mus_pop_2,       "POCKET ROCKET",      G_POP },
    { mus_pop_3,       "CHERRY SEVEN",       G_POP },
    { mus_pop_4,       "ARCADE KISS",        G_POP },
    { mus_pop_5,       "LASER RACK",         G_POP },
    { mus_lounge_2,    "MARTINI MASSE",      G_LOUNGE },
    { mus_lounge_3,    "SMOKE AND CHALK",    G_LOUNGE },
    { mus_lounge_4,    "THE LONG REST",      G_LOUNGE },
    { mus_lounge_5,    "BRASS RAIL BLUES",   G_LOUNGE },
    { mus_funk_2,      "DOUBLE KISS",        G_FUNK },
    { mus_funk_3,      "CROSS CORNER",       G_FUNK },
    { mus_funk_4,      "STRUT THE BAIZE",    G_FUNK },
    { mus_funk_5,      "SCREW BACK",         G_FUNK },
    { mus_dnb_2,       "RED TO BLACK",       G_DNB },
    { mus_dnb_3,       "SAFETY SHOT",        G_DNB },
    { mus_dnb_4,       "CANNON RUN",         G_DNB },
    { mus_dnb_5,       "SNOOKERED",          G_DNB },
    { mus_ambient_2,   "DUST ON THE BAIZE",  G_AMBIENT },
    { mus_ambient_3,   "LAMP LIGHT",         G_AMBIENT },
    { mus_ambient_4,   "THE QUIET FRAME",    G_AMBIENT },
    { mus_ambient_5,   "FELT AND STARS",     G_AMBIENT },
    { mus_pop_6,       "POLAROID POT",       G_POP },
    { mus_lounge_6,    "SIDE SPIN SOIREE",   G_LOUNGE },
    { mus_funk_6,      "JUMP SHOT JIVE",     G_FUNK },
    { mus_dnb_6,       "LIGHTSPEED BREAK",   G_DNB },
    { mus_ambient_6,   "AFTER HOURS",        G_AMBIENT },
    { mus_house_13,    "SUPERNOVA SCREW",    G_HOUSE },
    { mus_trance_13,   "EVENT HORIZON",      G_TRANCE },
    { mus_pop_7,       "SUGAR BREAK",        G_POP },
    { mus_pop_8,       "VHS VELVET",         G_POP },
    { mus_pop_9,       "CHROME CORNER",      G_POP },
    { mus_pop_10,      "GLITTER CUSHION",    G_POP },
    { mus_pop_11,      "MIXTAPE MASSE",      G_POP },
    { mus_pop_12,      "SATIN SPIN",         G_POP },
    { mus_pop_13,      "TURBO TRICKSHOT",    G_POP },
    { mus_lounge_7,    "NIGHTCAP",           G_LOUNGE },
    { mus_lounge_8,    "TWO CUSHION TANGO",  G_LOUNGE },
    { mus_lounge_9,    "GREEN LAMP",         G_LOUNGE },
    { mus_lounge_10,   "CORNER BOOTH",       G_LOUNGE },
    { mus_lounge_11,   "SMOOTH STROKE",      G_LOUNGE },
    { mus_lounge_12,   "LAZY LONG POT",      G_LOUNGE },
    { mus_lounge_13,   "BLUE CHALK",         G_LOUNGE },
    { mus_funk_7,      "BREAK AND RUN",      G_FUNK },
    { mus_funk_8,      "FUNKY FOUR BALL",    G_FUNK },
    { mus_funk_9,      "TOP SPIN",           G_FUNK },
    { mus_funk_10,     "SPIN DOCTOR",        G_FUNK },
    { mus_funk_11,     "KISS AND RUN",       G_FUNK },
    { mus_funk_12,     "HUSTLE ROLL",        G_FUNK },
    { mus_funk_13,     "BOOGIE BREAK",       G_FUNK },
    { mus_dnb_7,       "MAXIMUM BREAK",      G_DNB },
    { mus_dnb_8,       "POWER DRIVE",        G_DNB },
    { mus_dnb_9,       "CLEAR THE TABLE",    G_DNB },
    { mus_dnb_10,      "FULL TILT",          G_DNB },
    { mus_dnb_11,      "RAPID FIRE",         G_DNB },
    { mus_dnb_12,      "DEEP SCREW",         G_DNB },
    { mus_dnb_13,      "BLACK BALL RUSH",    G_DNB },
    { mus_ambient_7,   "SLOW ROLL",          G_AMBIENT },
    { mus_ambient_8,   "CHALK CLOUDS",       G_AMBIENT },
    { mus_ambient_9,   "LAST BALL",          G_AMBIENT },
    { mus_ambient_10,  "NIGHT TABLE",        G_AMBIENT },
    { mus_ambient_11,  "SOFT CUSHION",       G_AMBIENT },
    { mus_ambient_12,  "MOONLIT BAIZE",      G_AMBIENT },
    { mus_ambient_13,  "QUIET POCKET",       G_AMBIENT },
};
#define LIB_N ((u8)(sizeof LIB / sizeof LIB[0]))
_Static_assert(sizeof LIB / sizeof LIB[0] <= MUS_LIB_MAX, "library bigger than the save's on/off bits");

/* ------------------------------------------------------------------ channels */

static u16 now;                       /* frame counter */
static u16 busy_until[3];
static u8 busy_prio[3];
static music_cfg_t mc_default = { MV_HIGH, MV_HIGH, 0, 3, { 0 } };
static music_cfg_t *mc = &mc_default; /* the settings, in the save (audio_bind) */
static u8 music_cur = 0xFF;           /* the song playing, 0xFF when silent, TITLE_SONG for the title music */
#define TITLE_SONG 0xFE               /* GREEN BAIZE DREAMS: plays on the title screen only, until a game starts */
static bool in_title;                 /* on the title screen and its menus: the title music, not the library */
static u8 music_last = 0xFF;          /* the song before (sequential order carries on from it) */
static u32 music_turn;                /* music frames (60 a second) this song's turn lasts (the play timer) */
static bool music_cut;                /* end this turn now (the song was switched off) */
#define TURN_FADE 32                  /* the fade ends exactly on the minute mark, where every song ends a phrase */
static bool music_fading;             /* fading out at the end of its turn, the next one follows */
static u32 el_base, el_last;          /* music_elapsed: the driver's clock, kept counting up across a loop */

/* music frames since the song started. The songs store three minutes and loop into minute 3; should the
 * driver's elapsed count restart at a loop, this carries on counting, so the play timer can't miss a turn. */
static u32 music_elapsed(void)
{
    const u32 e = XGM2_getElapsed();
    if (e < el_last) el_base += el_last - e;
    el_last = e;
    return el_base + e;
}
static u16 duck_timer;
static u16 rng = 0xACE1;

static u16 fm_level(void)  { return mc->volume == MV_HIGH ? 72 : 36; }   /* music sits under the effects */
static u16 psg_level(void) { return mc->volume == MV_HIGH ? 70 : 35; }

/* One PCM start per frame at most: XGM2_playPCMEx takes the Z80 bus and, if the driver hasn't taken
 * the previous command yet, waits for it, which stalled the 68000 during the break. A second sound in
 * the same frame is held over to the next one (the more important of the two wins). */
static const sfx_t *pend_s;
static u8 pend_prio;
static u16 last_start = 0xFFFF;

static void start(const sfx_t *s, u8 prio)
{
    if (mc->sfx == MV_OFF) return;
    const u8 first = (music_cur == 0xFF) ? 0 : 1;
    u8 best = 255;
    for (u8 c = first; c < 3; c++)                          /* a free channel, else the least important */
        if ((s16)(busy_until[c] - now) <= 0) { best = c; break; }
    if (best == 255) {
        u8 lo = 255;
        for (u8 c = first; c < 3; c++) if (busy_prio[c] < lo) { lo = busy_prio[c]; best = c; }
        if (prio < lo) return;                              /* everything playing matters more */
    }
    busy_until[best] = (u16)(now + s->frames);
    busy_prio[best] = prio;
    const u8 q = mc->sfx == MV_LOW ? 1 : 0;
    XGM2_playPCMEx(s->data[q], s->len[q], (SoundPCMChannel)(SOUND_PCM_CH1 + best), 15, FALSE, FALSE);
    last_start = now;
}

static void play(const sfx_t *s, u8 prio)
{
    if (last_start != now) { start(s, prio); return; }
    if (!pend_s || prio >= pend_prio) { pend_s = s; pend_prio = prio; }
}

/* ------------------------------------------------------------------ music */

bool lib_on(u8 id) { return id < LIB_N && LIB[id].genre < G_COUNT && !((mc->off[id >> 3] >> (id & 7)) & 1); }

static u16 rnd(void) { rng ^= (u16)(rng << 7); rng ^= (u16)(rng >> 9); rng ^= (u16)(rng << 8); return rng; }

/* the next song by the play mode: sequential from the last one, or random (not the same one twice
 * running when there is a choice); 0xFF when every song is off */
static u8 pick_next(void)
{
    u8 n = 0;
    for (u8 i = 0; i < LIB_N; i++) n += lib_on(i);
    if (!n) return 0xFF;
    if (mc->shuffle) {
        rng = (u16)(rng + now);
        const bool skip_last = n > 1 && lib_on(music_last);
        u16 k = (u16)(rnd() % (u16)(skip_last ? n - 1 : n));
        for (u8 i = 0; i < LIB_N; i++) {
            if (!lib_on(i) || (skip_last && i == music_last)) continue;
            if (k-- == 0) return i;
        }
    }
    u8 i = music_last == 0xFF ? (u8)(LIB_N - 1) : music_last;
    for (u8 k = 0; k < LIB_N; k++) { i = (u8)((i + 1) % LIB_N); if (lib_on(i)) return i; }
    return 0xFF;
}

static void music_start(u8 id)
{
    music_fading = FALSE;
    if (id == 0xFF) { if (music_cur != 0xFF) XGM2_stop(); music_cur = 0xFF; return; }
    music_cur = id;
    XGM2_setLoopNumber(-1);                   /* loops until the play timer ends its turn */
    /* the volume goes in BEFORE the song starts: XGM2 scales each channel's level as the song writes it, and
       most songs set their instruments' levels once at the very start - set afterwards, those channels kept
       full volume and only the parts that change level later got quieter */
    XGM2_setFMVolume(fm_level());
    XGM2_setPSGVolume(psg_level());
    if (id == TITLE_SONG) XGM2_play(mus_trance);
    else { music_last = id; XGM2_play(LIB[id].data); }
    XGM2_setFMVolume(fm_level());
    XGM2_setPSGVolume(psg_level());
    music_turn = id == TITLE_SONG ? 0 : (u32)mc->timer * 3600u;   /* 60 Hz songs: one minute = 3600 music frames, on any console; the title music has no timer */
    music_cut = FALSE;
    el_base = 0; el_last = 0;
}

static void music_keep(void)
{
    if (mc->volume != MV_OFF && music_cur == 0xFF) music_start(in_title ? TITLE_SONG : pick_next());
}

void audio_init(void)
{
    XGM2_loadDriver(TRUE);
    now = 0;
    for (u8 c = 0; c < 3; c++) { busy_until[c] = 0; busy_prio[c] = 0; }
}

void audio_bind(music_cfg_t *m)
{
    mc = m ? m : &mc_default;
    if (mc->timer < 1 || mc->timer > 4) mc->timer = 3;
    if (mc->volume > MV_HIGH) mc->volume = MV_HIGH;
    if (mc->sfx > MV_HIGH) mc->sfx = MV_HIGH;
}

/* the title screen has its own music; a library song still playing (back from a game) fades out into it,
 * and starting a game fades the title music out into the library */
void music_title(void)
{
    in_title = TRUE;
    if (music_cur != 0xFF && music_cur != TITLE_SONG && !music_fading) music_cut = TRUE;
    music_keep();
}
void music_game(void)
{
    in_title = FALSE;
    if (music_cur == TITLE_SONG && !music_fading) music_cut = TRUE;
    music_keep();
}

void music_apply(void)
{
    if (mc->volume == MV_OFF) { music_start(0xFF); return; }
    if (music_cur == 0xFF) { music_keep(); return; }
    if (!music_fading) { XGM2_setFMVolume(fm_level()); XGM2_setPSGVolume(psg_level()); }
}

void music_play(u8 id) { if (id < LIB_N && mc->volume != MV_OFF) music_start(id); }
u8 music_now(void) { return music_cur; }

u8 lib_count(void) { return LIB_N; }
u8 lib_genres(void) { return G_COUNT; }
const char *lib_genre_name(u8 g) { return g < G_COUNT ? GENRE_NAME[g] : ""; }
const char *lib_name(u8 id) { return id == TITLE_SONG ? "GREEN BAIZE DREAMS" : id < LIB_N ? LIB[id].name : ""; }
u8 lib_genre_of(u8 id) { return id < LIB_N ? LIB[id].genre : 0xFF; }

u8 lib_in_genre(u8 g, u8 *ids)
{
    u8 n = 0;
    for (u8 i = 0; i < LIB_N; i++) if (LIB[i].genre == g) { if (ids) ids[n] = i; n++; }
    return n;
}

void lib_toggle(u8 id)
{
    if (id >= LIB_N) return;
    mc->off[id >> 3] ^= (u8)(1u << (id & 7));
    if (id == music_cur && !lib_on(id) && !music_fading) music_cut = TRUE;   /* switched off: on to the next */
    music_keep();                                                          /* the first song switched on */
}

/* ------------------------------------------------------------------ one-shot effects */

static u16 ret_timer;                 /* ball-return roll, a moment after a pot */

void sfx_ui(u8 kind) { play(&SFX_UI[kind], 10); }
void sfx_cue(fx power)
{
    u8 k = power < FX_ONE * 3 / 8 ? 0 : power < FX_ONE * 3 / 4 ? 1 : 2;
    play(&SFX_CUE[k], 12);
}
void sfx_foul(void) { play(&SFX_FOUL, 13); }
void sfx_win(void)
{
    play(&SFX_WIN, 15);
    if (music_cur != 0xFF && !music_fading) { XGM2_fadeTo(fm_level() / 3, psg_level() / 3, 10); duck_timer = 150; }
}

void audio_frame(void)
{
    now++;
    if (pend_s) { const sfx_t *p = pend_s; pend_s = NULL; start(p, pend_prio); }
    if (ret_timer && --ret_timer == 0) play(&SFX_RET, 2);
    if (duck_timer && --duck_timer == 0 && music_cur != 0xFF && !music_fading) XGM2_fadeTo(fm_level(), psg_level(), 30);
    /* the play timer: when a song's turn is up it fades out (one second) and the next one starts */
    if (music_cur != 0xFF) {
        /* timed by the driver's own clock (XGM2_getElapsed, music frames), so the fade lands on the song's
         * minute mark whatever the console's frame rate */
        if (!music_fading && (music_cut || (music_turn && (now & 1) == 0 && music_elapsed() + TURN_FADE >= music_turn))) {
            XGM2_fadeOutAndStop(TURN_FADE); music_fading = TRUE; duck_timer = 0;
        }
        else if ((music_fading || (now & 15) == 0) && !XGM2_isPlaying()) { music_cur = 0xFF; music_fading = FALSE; music_keep(); }
    }
}

/* ------------------------------------------------------------------ physics contacts */

/* Contacts come from the core's sound hook (phys_sound: the hardest ball-ball and cushion/jaw impacts
 * of the step, approach speeds along the normal), cleared before each step. That costs the physics two
 * compares per contact; reading velocities before and after the step here instead cost ~5,000 cycles a
 * frame, enough to drop frames in the break. At most one click and one cushion sound a frame. */
static u8 ppotted, pocket_alt;

void sfx_physics_before(const table_t *t)
{
    phys_sound.ball_hit = 0; phys_sound.cushion_hit = 0;
    ppotted = t->ev.potted_count;
}

/* impact speed levels, units/frame (shots go up to 12; cloth friction is under 0.07 a frame) */
static const fx CLICK_LV[5] = { FX_ONE / 6, FX_ONE * 4 / 5, FX_ONE * 9 / 5, FX_ONE * 7 / 2, FX_ONE * 6 };
static const fx CUSH_LV[3]  = { FX_ONE / 6, FX_ONE * 2 / 3, FX_ONE * 8 / 5 };

void sfx_physics_after(const table_t *t)
{
    if (t->ev.potted_count != ppotted) {          /* pots: the drop, then (later) the return roll */
        play(&SFX_POCKET[pocket_alt ^= 1], 11);
        ret_timer = 50;
    }
    const fx click = phys_sound.ball_hit, cush = phys_sound.cushion_hit;
    if (click > CLICK_LV[0]) {
        u8 k = 0;
        while (k < 4 && click > CLICK_LV[k + 1]) k++;
        play(&SFX_CLICK[k], (u8)(3 + k));
    }
    if (cush > CUSH_LV[0]) {
        u8 k = 0;
        while (k < 2 && cush > CUSH_LV[k + 1]) k++;
        play(&SFX_CUSHION[k], (u8)(4 + k * 2));
    }
}
