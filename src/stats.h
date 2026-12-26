/* stats.h - player profiles, statistics and the battery-backed save (platform independent).
 *
 * The save is kept twice in SRAM (two banks). Each copy carries a magic word, a version, a sequence
 * number and a Fletcher-16 checksum; a write always goes to the bank that does NOT hold the newest good
 * copy and is read back to verify, so a power cut mid-write leaves the previous save intact.
 * The only platform code is np_sram_read / np_sram_write (save_md.c on the Mega Drive, a RAM buffer in
 * the host tests). */
#ifndef STATS_H
#define STATS_H

#include "modes.h"
#include "tourney.h"

#define NUM_PROFILES 10
#define NAME_LEN     8
#define SAVE_MAGIC   0x4E505356u      /* "NPSV" */
#define SAVE_VERSION 5        /* 3: 10 saves, CPU saves, passcodes, the master save; 4: ranking record;
                                 5: a tournament in progress, tournament stats (older saves start fresh) */
#define RANK_MIN     5        /* ranked games a save needs before it gets a place in the rankings */
#define SETTINGS_REV 1   /* in the header's pad: older saves get the current mode defaults once (profiles kept) */
#define SAVE_BANK_SIZE 0x1000         /* bytes per bank (SRAM offsets 0 and 0x1000) */
#define PASS_MIN 4
#define PASS_MAX 6                    /* passcode: 4-6 presses of UP DOWN LEFT RIGHT A B C */
enum { PK_PERSON, PK_CPU };          /* what a save is: a person, or a computer player with its own level */
enum { PB_UP = 1, PB_DOWN, PB_LEFT, PB_RIGHT, PB_A, PB_B, PB_C };   /* passcode symbols */

enum { SF_SCRATCH, SF_NO_CONTACT, SF_WRONG_FIRST, SF_BAD_BREAK, SF_NO_RAIL, SF_THREE, SF_COUNT };

typedef struct { uint16_t played, won, lost, best; } mode_stat_t;

typedef struct {
    char     name[NAME_LEN];          /* A-Z 0-9 space, padded with spaces */
    uint8_t  used, kind;              /* kind: PK_PERSON or PK_CPU */
    mode_stat_t mode[GM_COUNT];       /* best: highest score (rotation, 14.1, one pocket), fewest strokes
                                         (3-ball), fewest shots to clear (practice), else best run */
    uint32_t shots, pots, pot_shots;  /* pot_shots: shots that pocketed at least one ball for you */
    uint32_t time_s;                  /* seconds at the table */
    uint16_t fouls[SF_COUNT];
    uint16_t streak, best_streak;
    uint16_t breaks, break_pots, break_runs, break_dishes;   /* break-and-run; game won on the break */
    uint16_t best_run;                /* most balls in one visit */
    uint16_t longest_pot;             /* 1/16 px, from where the ball lay to the pocket */
    uint16_t safeties, safety_wins;   /* legal shots that potted nothing; ...and the next player failed */
    uint16_t cpu_won[CPU_LEVELS], cpu_lost[CPU_LEVELS]; /* against the computer, per level */
    uint16_t pushouts, games_vs_humans;
    uint16_t abandoned;               /* games quit from the pause menu after the break: not played/won/lost */
    uint8_t  no_demo, tourney_played; /* no_demo: CPU saves kept out of the attract demo's games (0, in them);
                                         tourney_played: tournaments finished as an entrant (up to 255) */
    uint8_t  it_table, it_cue, it_carpet, pad_it;   /* the reward items this save uses (src/items.h; 0 = the game's own) */
    uint16_t rank_played, rank_won;   /* ranked games: finished games with at least one other save at the table
                                         (a person or a CPU save); the rankings are by their win percentage */
    uint16_t link_played, link_won, link_lost, tourney_won;   /* finished link-cable / online games (any mode;
                                         a disconnect is not a game); tournaments won */
    uint8_t  cpu_level;               /* CPU saves: 0 beginner, 1 easy, 2 normal, 3 pro */
    cpu_learn_t learn;                /* CPU saves: what it has learned from its shot tests (cpu.h) */
    uint8_t  pass_len, pass[PASS_MAX];   /* passcode (PB_ symbols): needed to edit or erase the save */
} profile_t;

/* Music settings (Options > Music). Songs are numbered by their place in the library (src/audio.c):
 * new songs go on the end, so every saved on/off bit keeps meaning the same song. A set bit switches a
 * song OFF, so songs added later start ON. */
#define MUS_LIB_MAX 128
enum { MV_OFF, MV_LOW, MV_HIGH };                 /* music and sound effect volume */
typedef struct {
    uint8_t  volume, sfx;             /* MV_OFF / MV_LOW / MV_HIGH */
    uint8_t  shuffle;                 /* 0 sequential, 1 random */
    uint8_t  timer;                   /* minutes each song plays: 1..4 */
    uint8_t  off[MUS_LIB_MAX / 8];    /* bit per song: 1 = switched off */
} music_cfg_t;

typedef struct {
    uint32_t magic;
    uint16_t version, seq, size, pad;
    /* settings remembered between sessions */
    uint8_t  mode, master, seat_profile[GM_LOCAL_PLAYERS], intro_seen, pad2;  /* master: slot of the first save made
                                         (0xFF none): its passcode deletes other saves and wipes them all.
                                         intro_seen: the how-saves-work screen has been read (shown once) */
    game_config_t cfg[GM_COUNT];
    profile_t prof[NUM_PROFILES];
    music_cfg_t mus;
    tourney_t tn;                     /* a tournament in progress (on = 0: none), kept between sittings */
    uint16_t checksum, pad3;
} save_t;

void music_cfg_default(music_cfg_t *m);

/* platform */
void np_sram_read(uint16_t off, uint8_t *dst, uint16_t n);
void np_sram_write(uint16_t off, const uint8_t *src, uint16_t n);

void save_defaults(save_t *s);
bool save_load(save_t *s);            /* false: no good copy (defaults loaded) */
bool save_write(save_t *s);           /* bumps seq, writes the older bank, verifies; nothing changed: no write
                                         (true); refused (false) while save_locked() */
/* what save_load found: SL_OK a good copy, SL_NEW nothing at all (a new cartridge), SL_DAMAGED something
   that couldn't be read (left alone: save_write refuses until save_unlock or a recovery) */
enum { SL_OK, SL_NEW, SL_DAMAGED };
uint8_t save_status(void);
int  save_newest_bank(void);          /* the bank holding the newest good copy, -1 none written yet */
bool save_locked(void);
void save_unlock(void);               /* start fresh over saves that couldn't be read */
/* each bank (0, 1) as it is in SRAM, for Options > Memory > RECOVER SAVES */
enum { BK_EMPTY, BK_GOOD, BK_DAMAGED, BK_OLD, BK_JUNK };   /* BK_OLD: another version of the game's */
typedef struct {
    uint8_t  state, saves, newest;    /* newest: the copy the game is using */
    uint16_t seq;
    uint8_t  slot[NUM_PROFILES];
    char     names[NUM_PROFILES][NAME_LEN + 1];   /* the saves that can be taken back */
} bank_info_t;
void save_bank_info(int bank, bank_info_t *out);
bool save_take_bank(save_t *s, int bank);   /* that copy (damaged: the saves still readable); then save_write */
/* a whole-save backup from neo-pool-md-link coming back (items.c): fill the buffer, check, show, take */
uint8_t *save_restore_buffer(void);   /* sizeof(save_t) bytes */
bool save_restore_check(void);        /* a whole, good save of this version */
const save_t *save_restore_image(void);   /* the checked image, or 0 */
bool save_restore_take(save_t *s);    /* into the game's save; then save_write */
extern void (*save_before_write)(save_t *s);   /* the front end's last word before a write (the tournament) */
extern uint16_t save_flash;           /* frames left to show SAVING... (every write sets it; the main loop counts down) */
#define SAVE_FLASH_FRAMES 60
uint16_t save_checksum(const save_t *s);

/* ---- statistics, fed by the front end ---- */
typedef struct {
    int8_t   profile[GM_MAX_PLAYERS]; /* save per seat (a person, or a CPU save in a CPU seat), -1 = none */
    int8_t   breaker;
    bool     others_shot;             /* someone other than the breaker has been to the table */
    int8_t   safety_seat;             /* seat whose last shot was a safety/miss, waiting to see the reply */
    bool     started;                 /* a shot has been played this game */
    bool     link;                    /* a link-cable / online game (set by the front end after stats_game_begin) */
    uint32_t frames;                  /* 60 Hz frames played this game */
} stats_ctx_t;

void stats_game_begin(stats_ctx_t *x, const game_t *g, const int8_t *seat_profile);
void stats_shot(save_t *s, stats_ctx_t *x, const game_t *g);
void stats_game_end(save_t *s, stats_ctx_t *x, const game_t *g);
void stats_add_time(save_t *s, stats_ctx_t *x, const game_t *g);
/* leaving a game unfinished (pause menu): time and shots stay, every profile at the table gets an
 * abandoned game if the break had been played; played/won/lost, streaks and the CPU records are untouched */
void stats_game_abandon(save_t *s, stats_ctx_t *x, const game_t *g);

void profile_init(profile_t *p, const char *name);
/* a new save in slot `slot`: the first save made becomes the master */
void profile_create(save_t *s, uint8_t slot, const char *name, uint8_t kind, uint8_t cpu_level,
                    const uint8_t *pass, uint8_t pass_len);
void profile_erase(save_t *s, uint8_t slot);
void saves_wipe(save_t *s);             /* every save and its stats; music and game rules stay */
bool pass_match(const profile_t *p, const uint8_t *pass, uint8_t n);
int  save_count(const save_t *s);
int  profile_pot_pct(const profile_t *p);                          /* 0..100 */

#endif
