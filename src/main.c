/* Neo-Pool for Sega Mega Drive / Genesis (SGDK)
 *
 * Port of the Neo Geo Neo-Pool. Core physics, rules, aiming and CPU AI are the
 * original plain-C modules. This file is the Mega Drive frontend: VDP low-level
 * sprites, a procedurally generated table image on BG_A (res/table.png, made by
 * tools/gen_gfx.py from the physics geometry), HUD text on BG_B, and the VDP's
 * shadow/highlight mode for translucent ball shadows and the aim guide.
 *
 * Controls:
 *   D-pad        Aim (left/right), power (up/down), move cue ball when placing
 *   A            Aiming: the first press goes into cueing (fine aim) mode, the second plays the shot.
 *                Elsewhere: confirm
 *   B            Hold + D-pad for spin (English); a short tap on its own leaves fine aim
 *   C            Hold + up/down: raise / lower the cue (4 levels, the cue-lift picture on the HUD). With side on, the cue ball
 *                curls towards the side struck (table_shot_curl) and the aim guide bends to show it
 *   Start        A short tap while aiming: the next legal ball (the focused ball is the called ball in
 *                10-ball/14.1); it also leaves fine aim
 *   Start (hold) Pause menu: RESUME / CONTROLS / MUSIC (player 1's pad) / QUIT TO MENU (confirmed). Also a tap of
 *                START while the balls roll, the CPU plays or the cue ball is in hand. The game is frozen.
 *   B + A        Push-out (9/10/7-ball, the shot after the break), as the second A press
 *   B + C        Call another pocket (call-shot games)
 *   After a push-out / an uncalled ball: A play on, C pass the table back
 *   Title screen: header row = game mode; UP/DOWN select, LEFT/RIGHT change, A or START begins, B stats (src/title.c)
 */

/* <stdint.h> goes before genesis.h so SGDK's types.h sees the system's fixed-width typedefs first
 * (otherwise its int8_t/int32_t fallback macros clash with glibc-style stdint.h on some toolchains).
 * <stdbool.h> (from the core headers) must come after genesis.h, which typedefs its own bool. */
#include <stdint.h>
#include <genesis.h>
#include "physics.h"
#include "rules.h"
#include "modes.h"
#include "stats.h"
#include "aim.h"
#include "fineaim.h"
#include "cpu.h"
#include "minifmt.h"
#include "resources.h"
#include "title.h"
#include "audio.h"
#include "splash.h"
#include "items.h"
#include "demo.h"
#include "linkdbg.h"
#include "savetest.h"
#include "link_md.h"
#include "tourney.h"

#define snprintf mini_snprintf

/* ------------------------------------------------------------------ layout */

/* 1 table unit = 1 pixel, exactly as on the Neo Geo; must match OX/OY in tools/gen_gfx.py. */
#define TABLE_LEFT   32
#define TABLE_TOP    48
/* round 16.16 table coordinates to the nearest screen pixel (values are at most a few hundred,
 * so the shift never overflows a 16-bit result) */
#define scr_x(v)     ((s16)(TABLE_LEFT + (s16)(((v) + 0x8000) >> 16)))
#define scr_y(v)     ((s16)(TABLE_TOP  + (s16)(((v) + 0x8000) >> 16)))

#define HUD_TOP      1     /* player row */
#define HUD_MSG      2     /* message row */
#define HUD_BAR      25    /* power / spin row */
#define HUD_HELP     27    /* prompt row (left) and OVL (right) */
#define HUD_SPIN_X   17    /* spin ball, 2x2 tiles on the power / AIM rows */
#define HUD_CUE_X    20    /* cue-lift picture, 4x2 tiles beside it */
#define HUD_PROMPT_W 24    /* the prompt's width while aiming (OVL sits to its right) */

/* pad bits K_*: title.h */

#define POWER_STEPS 64     /* 1/64 of full speed per step: the old 8 steps are every 8th one (same core input) */
_Static_assert((FX_ONE / POWER_STEPS) * 8 == FX_ONE / 8, "power step k of the old 8-step bar must map to step 8k");
#define POWER_START 16     /* 25% at the start of every shot */
#define SPIN_STEPS  10     /* spin cursor radius in steps: centre = dead centre (stun), edge = miscue limit (spin_strike) */

/* aim guide (frontend only; physics is untouched) */
#define GUIDE_SPACING   8            /* pixels between dots */
#define GUIDE_MAX_DOTS  28
#define GUIDE_FLAT_DOTS 10           /* cap for near-horizontal lines (VDP: 20 sprites per scanline) */

typedef enum { APP_SETUP, APP_PLAY, APP_MINI } app_t;   /* APP_MINI: the pause menu's mini games (mini_md.inc) */

static table_t table;
static game_t game;              /* every mode; English 8-ball runs in the original engine inside it */
static save_t save;              /* profiles, statistics and settings (SRAM) */
static stats_ctx_t sctx;
static char seat_name[GM_MAX_PLAYERS][NAME_LEN + 1];
static const char *names[GM_MAX_PLAYERS] = { seat_name[0], seat_name[1], seat_name[2], seat_name[3],
                                             seat_name[4], seat_name[5], seat_name[6], seat_name[7] };
static s8 guide_hit = -1;        /* first ball on the human's aim line (the call when nothing is focused) */
static bool paused;                  /* the pause menu is open: the game is frozen */
static bool pad6(u16 j);               /* a 6-button pad (read_joy, further down) */
static u16 shooter_joy, pause_joy;     /* the pad in play; the pad that opened the pause (set further down) */
enum { PM_NONE, PM_MUSIC, PM_LIBRARY, PM_GENRE, PM_CONTROLS, PM_PLAYERS };
static u8 pm_page;                    /* the pause menu's MUSIC pages (player 1), PM_NONE: the menu itself */
static u8 pause_row, pause_confirm, start_held;
static app_t app;
/* the idle demo (src/demo.h): after 5 minutes untouched on the menu or options the CPU plays random games */
static bool demo;                    /* the demo is playing */
#ifdef NP_LINKDBG
static bool stress;                  /* the link stress test (stress.inc): a demo game underneath */
#endif
static demo_game_t demo_g;           /* its current game: mode, seats, levels (the remembered settings stay as they are) */
static u32 demo_rng;
static s8 demo_last_mode = -1;
static u16 idle_frames;              /* frames on the menu or options with no button held */
static u16 demo_wait;                /* frames the result has been shown */
static u32 demo_frames;              /* frames this demo game has run */
static u16 demo_prev_any;            /* every pad's buttons last frame (any press wakes the title) */
static profile_t demo_snap[GM_MAX_PLAYERS];   /* the CPU saves at the table as the game began */
/* LINK PLAY (src/net.h): a game with the other console over the link cable. Each seat belongs to one
 * console; this one plays only its own and applies the other's actions as they come in. */
static bool netplay;
static bool net_over;                /* the other console quit or the link was lost: frozen, A/C for the menu */
/* TOURNAMENT: a game of tourney's current match is on the table (seat 0 its first entrant, seat 1 the
 * second); tn_match_over once a result has settled the match (then A/C go back to the tournament's table) */
static bool tn_match_over;
static u8 tn_seat[2];                 /* the match's two saves (kept: tn_record moves the tournament on) */
static u16 net_catch_up;             /* frames spent finishing the game after the other console left a finished one */
static u16 net_wait;                 /* frames our player has been held back waiting for the other console */
static fx cur_x, cur_y;
static u16 aim16;          /* aim angle, AIM16_TURN (16384) per turn; normal aiming moves it 64 at a time */
static bool fine_aim;      /* cueing mode (START): 1/16384-turn steps, readouts and the extended guide */
/* calibrated readouts for the human's aim (set by draw_sprites, shown by draw_hud) */
#define NO_CUT 0xFFFF
static u16 read_cut = NO_CUT;  /* cut angle at the first object ball, 1/100 degree */
static u8 read_ovl;            /* ball overlap at contact, percent (100 = full ball, 50 = half ball) */
static char read_side;         /* which way the object ball is cut: 'L', 'R' or ' ' */
static s8 focus_id = -1;
static u8 aim_hold;
static s8 spin_x, spin_y;
/* curl: how far the back of the cue is raised (C + up/down), 0 = level. With side on, the cue ball
 * swerves towards the side struck (table_shot_curl); with no side it does nothing. */
#define CURL_LEVELS 4
static u8 elev;
static bool b_armed;                   /* B went down on its own: a short tap leaves fine aim */
static u8 b_hold;                      /* frames B has been down (a tap is shorter than B_TAP) */
#define B_TAP 20
static u8 held_bc;                     /* bit 0 B, bit 1 C down while aiming (the help line follows them) */
static bool start_tap, start_armed;    /* START: a short tap this frame (next ball); pressed outside the pause */
#define TWO_SEVENTHS_GUIDE ((fx)18725) /* 65536 * 2/7, as physics.c */
static fx elev_fx(u8 e) { return (fx)e * (FX_ONE / CURL_LEVELS); }
static u8 power, pow_hold;
static s8 auto_pocket = -1, pocket_sel = -1, pocket_ball = -1;   /* call shot: obvious pocket, player's choice, for which ball */
static u8 choose_sel;                /* cut-throat: group shown in the choice */
static u16 prev_pad;
static u8 breaker;
static char msg[41];
typedef enum { CPU_BEGIN, CPU_THINK, CPU_WAIT } cpu_state_t;
static cpu_state_t cpu_state;
static u8 cpu_timer;
static cpu_t cpu;
static cpu_shot_t cpu_shot;
static u16 anim_tick;

/* pot animation: the ball slides into the nearest pocket and shrinks */
#define POT_FRAMES 12
static u8 prev_on[NUM_BALLS];
static u8 pot_anim[NUM_BALLS];
static s16 pot_x0[NUM_BALLS], pot_y0[NUM_BALLS], pot_x1[NUM_BALLS], pot_y1[NUM_BALLS];

/* VRAM tile bases */
static u16 tile_table, tile_balls, tile_fx, tile_hud, tile_panel;
/* tiles inside ts_balls (see tools/gen_gfx.py) */
#define BT_BALL(k)      (1 + (k))              /* k: 0 cue, 1 red, 2 yellow, 3 black */
#define BT_SHRINK(k, s) (5 + (k) * 3 + (s))    /* s: 0..2, larger to smaller */
/* ts_balls_us (numbered balls, every other mode): 1 + id, shrink 17 + id * 3 + s, dot 65, big cue 66 */
static bool numbered;                          /* which ball set is loaded (game_numbered) */
static u16 tile_balls_en, tile_balls_us;
#define BT_SPINDOT      (numbered ? 65 : 17)
#define BT_BIGCUE       (numbered ? 66 : 18)   /* 2x2, row-major */
/* tiles inside ts_fx (palette 3: 15 = shadow operator, 14 = highlight operator) */
#define FT_SHADOW 1
#define FT_DOT    2
#define FT_GHOST  3
#define FT_SMALL  4
#define FT_BADRING 5
/* tiles inside ts_hud */
#define HT_EMPTY  1
#define HT_EMPTY_END(k) ((k) == 0 ? 66 : (k) == 7 ? 67 : HT_EMPTY)   /* the bar's capped ends */
#define HT_PART(k, w) (2 + (k) * 8 + (w) - 1)  /* power bar cell k (0..7, green -> red) filled w (1..8) px */
#define HT_CUE(e, k)  (68 + (e) * 8 + (k))     /* cue-lift picture for cue level e (0..4): 4x2 tiles, k row-major */

/* ------------------------------------------------------------------ helpers */

static u16 msg_serial;                 /* bumped on every message change (draw_hud skips unchanged frames) */
static void set_msg(const char *s) { snprintf(msg, sizeof(msg), "%s", s); msg_serial++; }

static void cursor_reset(void)
{
    if (table.balls[BALL_CUE].state == BALL_ON_TABLE) {
        cur_x = table.balls[BALL_CUE].x;
        cur_y = table.balls[BALL_CUE].y;
        game_clamp_place(&game, &cur_x, &cur_y);
        if (!game_place_ok(&game, &table, cur_x, cur_y))
            game_find_free_spot(&game, &table, &cur_x, &cur_y);
    } else {
        game_default_cue_pos(&game, &table, &cur_x, &cur_y);
    }
}

static void spin_reset(void) { spin_x = 0; spin_y = 0; elev = 0; b_armed = FALSE; }

static void focus_on(int id)
{
    const ball_t *cue = &table.balls[BALL_CUE];
    focus_id = (s8)id;
    fx dx = table.balls[id].x - cue->x, dy = table.balls[id].y - cue->y;
    /* normal aiming snaps to the nearest coarse angle, as before; fine aim lines up on the exact centre */
    aim16 = fine_aim ? aim16_from_vector(dx, dy) : (u16)(aim_from_vector(dx, dy) * AIM16_COARSE);
    aim_hold = 0;
}

/* Start of every shot: 25% power, dead-centre strike (spin cursor centred), the called pocket back to
 * the obvious one, aim at the nearest ball the player may legally hit. */
static void auto_aim(void)
{
    power = POWER_START; pow_hold = 0;
    pocket_sel = -1; pocket_ball = -1;
    spin_reset();
    int best = game_next_legal(&game, &table, -1);
    if (best >= 0) focus_on(best);
    else focus_id = -1;
}

static void spin_try(s8 dx, s8 dy)
{
    s8 nx = spin_x + dx, ny = spin_y + dy;
    if (nx * nx + ny * ny <= SPIN_STEPS * SPIN_STEPS) { spin_x = nx; spin_y = ny; }
}

/* the seat whose move it is: the cut-throat chooser, else the player at the table */
static int actor_seat(void) { return game_choosing(&game) ? game_choose_seat(&game) : game_current(&game); }
static bool actor_local(void) { return !netplay || net_seat_local(&md_net, actor_seat()); }
static bool cpu_to_play(void) { return actor_local() && game_seat_cpu(&game, actor_seat()); }

/* every seat is played by a CPU (auto_next racks the next frame by itself) */
static bool all_cpu(void)
{
    for (int p = 0; p < game_seats(&game); p++) if (!game_seat_cpu(&game, p)) return FALSE;
    return TRUE;
}

/* ---- watching the other console's player line up (src/net.h, net_send_aim): what they are doing is
 * shown with the same guide, power bar and spin dot as our own aiming, but it is only a picture ---- */
enum { RW_NONE, RW_AIM, RW_PLACE, RW_CPU_AIM, RW_CPU_PLACE };
static u8 remote_kind;                     /* what the other console last showed for this turn (RW_*) */
static s8 remote_call = -1, remote_pocket = -1;
/* ...and what we last sent of our own player (aim_share) */
#define AIM_SEND_FRAMES    8               /* at most about 7 a second (the link sends them only when idle) */
#define AIM_REFRESH_FRAMES 60              /* unchanged: again once a second (one may have been dropped) */
static u8 aim_sent_frames = 0xFF, aim_last[NET_AIM_MAX], aim_last_n;
static bool watching_turn(void) { return netplay && !actor_local(); }
/* our own player aiming, or the other console's player as last seen */
static bool shown_human_aim(void)
{
    if (game_phase(&game) != PHASE_AIM) return FALSE;
    return watching_turn() ? remote_kind == RW_AIM : !cpu_to_play();
}

/* The spin cursor (spin_x, spin_y, inside a circle of SPIN_STEPS) -> the strike point on the cue ball, as
 * fractions of its radius (side right, top up; what table_shoot_spin takes). The centre is a dead-centre
 * strike (stun: the cue ball stops on a straight shot), the edge is the miscue circle (SPIN_MAX_OFFSET),
 * so full draw and follow are -/+0.5 and full side 0.5. (It used to be centred on the natural-roll point,
 * as the Neo Geo's shots were; Daniel preferred the stop shot as the default.) The CPU keeps its own
 * strike points (natural roll, stun on near-straight pots). */
static void spin_strike(fx *side, fx *top)
{
    *side = fx_mul((fx)spin_x * (FX_ONE / SPIN_STEPS), SPIN_MAX_OFFSET);
    *top  = fx_mul((fx)spin_y * (FX_ONE / SPIN_STEPS), SPIN_MAX_OFFSET);
}

/* call shot: the pocket called for the ball being aimed at - the player's pick (B + C) while it is still
 * the same ball, else the obvious one (best lined up with the object ball's path, from the aim guide) */
static s8 called_pocket(void)
{
    const int call = focus_id > 0 ? focus_id : guide_hit;
    if (pocket_sel >= 0 && call == pocket_ball) return pocket_sel;
    return auto_pocket;
}

/* rules_cue_placement_ok() checks every cushion and ball with square roots; only re-run it when the
 * cursor or the table changed (it was costing the placement screen half its frame rate) */
static fx place_cx = -1, place_cy = -1;
static bool place_ok;
static bool placement_ok(void)
{
    if (cur_x != place_cx || cur_y != place_cy) {
        place_cx = cur_x; place_cy = cur_y;
        place_ok = game_place_ok(&game, &table, cur_x, cur_y);
    }
    return place_ok;
}
static void placement_dirty(void) { place_cx = -1; }

/* ------------------------------------------------------------------ sprites */

/* The sprite list is rebuilt every frame in front-to-back order and terminated after the last
 * used entry, so unused sprites cost nothing (no parked sprites eating the per-line budget). */
static u16 spr_n;

/* the pause menu's panel (cells) and how long START is held to open it */
#define PAUSE_HOLD 30
#define PX 9
#define PY 9
#define PW 22
#define PH 12

/* the pause panels' tiles (made here, loaded by load_graphics; drawn by panel_draw further down) */
enum { PT_FILL, PT_EDGE, PT_SIDE, PT_CORNER, PT_HEAD, PT_SEL, PT_SEP, PT_SPARK0, PT_SPARK1, PT_SPARK2, PT_COUNT };
static const u32 panel_tiles[PT_COUNT * 8] = {
    /* fill: navy with a faint diagonal grain */
    0x1BBBBBBB, 0xBBBBBBBB, 0xBBBBBB1B, 0xBBBBBBBB, 0xBBBB1BBB, 0xBBBBBBBB, 0xBB1BBBBB, 0xBBBBBBBB,
    /* top edge (bottom: flipped): black, cream, gold, orange, black, then the fill */
    0x22222222, 0xDDDDDDDD, 0x77777777, 0x88888888, 0x22222222, 0xBBBBBBBB, 0xBB1BBBBB, 0xBBBBBBBB,
    /* left side (right: flipped): the top edge turned on its side */
    0x2D782BBB, 0x2D782BBB, 0x2D782BB1, 0x2D782BBB, 0x2D782BBB, 0x2D782BBB, 0x2D7821BB, 0x2D782BBB,
    /* top-left corner (others: flipped), with a gold rivet */
    0x22222222, 0x2DDDDDDD, 0x2D777777, 0x2D788888, 0x2D782222, 0x2D782BDB, 0x2D782D78, 0x2D782B8B,
    /* header band */
    0xEEEEEEEE, 0x11111111, 0x11111111, 0x11111111, 0x11111111, 0x11111111, 0x11111111, 0x22222222,
    /* the selected item's bar */
    0xBBBBBBBB, 0xCCCCCCCC, 0x11111111, 0x11111111, 0x11111111, 0x11111111, 0x11111111, 0xBBBBBBBB,
    /* separator: an engraved line */
    0x1BBBBBBB, 0xBBBBBBBB, 0xBBBBBB1B, 0x22222222, 0xCCCCCCCC, 0xBBBBBBBB, 0xBB1BBBBB, 0xBBBBBBBB,
    /* sparkle frames (sprites): a point, a small cross, a four-point star */
    0x00000000, 0x00000000, 0x00000000, 0x000F0000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x00000000, 0x000D0000, 0x00DFD000, 0x000D0000, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x000D0000, 0x0D0F0D00, 0xDFFFFFD0, 0x0D0F0D00, 0x000D0000, 0x00000000, 0x00000000,
};
#define PANEL_ATTR(t, v, h) TILE_ATTR_FULL(PAL2, TRUE, v, h, tile_panel + (t))
static void panel_sparkles(void);

/* Written straight into SGDK's sprite cache (what VDP_setSpriteFull does, without the call): this runs
 * for every ball, shadow and guide dot each frame. Off-screen sprites are dropped, so a sprite never
 * lands on VDP x = 0 (which would act as a sprite mask). */
static inline void spr_add(s16 x, s16 y, u16 attr)
{
    if (spr_n >= 80 || (u16)(x + 7) >= 320 + 7 || (u16)(y + 7) >= 224 + 7) return;
    if (paused && x > (PX - 1) * 8 - 8 && x < (PX + PW + 1) * 8 && y > (PY - 1) * 8 - 8 && y < (PY + PH + 1) * 8) return;   /* under the pause panel and its frame */
    VDPSprite *sp = &vdpSpriteCache[spr_n];
    sp->y = y + 0x80;
    sp->size_link = (u16)((SPRITE_SIZE(1, 1) << 8) | (spr_n + 1));
    sp->attribut = attr;
    sp->x = x + 0x80;
    spr_n++;
}

static void spr_end(void)
{
    if (spr_n == 0) {                   /* keep one harmless, off-screen entry */
        VDP_setSpriteFull(0, -32, -32, SPRITE_SIZE(1, 1), 0, 0);
        spr_n = 1;
    } else {
        VDP_setSpriteLink(spr_n - 1, 0);
    }
    VDP_updateSprites(spr_n, DMA_QUEUE);
}

static u8 ball_kind(u8 id)
{
    if (id == BALL_CUE) return 0;
    if (id <= BALL_LAST_RED) return 1;
    if (id <= BALL_LAST_YELLOW) return 2;
    return 3;
}
/* cut-throat: each group is one colour, red 1-5, yellow 6-10, blue 11-15 (the numbered set's solid 3, 1, 2),
   so the three groups read at a glance */
static bool group_colours;
static u8 shown_ball(u8 id)
{
    static const u8 group_ball[3] = { 3, 1, 2 };
    return group_colours && id != BALL_CUE ? group_ball[(id - 1) / 5] : id;
}
static u16 ball_tile(u8 id) { return numbered ? (u16)(1 + shown_ball(id)) : BT_BALL(ball_kind(id)); }
static u16 shrink_tile(u8 id, u8 st) { return numbered ? (u16)(17 + shown_ball(id) * 3 + st) : BT_SHRINK(ball_kind(id), st); }

#define ATTR_BALL(t) TILE_ATTR_FULL(PAL1, TRUE, FALSE, FALSE, tile_balls + (t))
#define ATTR_FX(t)   TILE_ATTR_FULL(PAL3, TRUE, FALSE, FALSE, tile_fx + (t))
/* The aim guide's dots and ghost ball brighten the cloth under them (the highlight operator). On a reward
 * table or skin the cloth can already be light or busy, and the guide got lost in it; there it is drawn
 * instead in white with a dark edge (PAL3 colours 13 and 12, unused otherwise) - tile_guide: dot, ghost ring,
 * small dot in that order, FT_DOT..FT_SMALL. */
static u16 tile_guide;
static bool look_cloth;              /* a reward table colour or skin is on the cloth */
#define ATTR_GUIDE(t) (look_cloth ? TILE_ATTR_FULL(PAL3, TRUE, FALSE, FALSE, tile_guide + (t) - FT_DOT) : ATTR_FX(t))
static const u32 guide_tiles[3 * 8] = {
    0x00000000, 0x00000000, 0x00CCCC00, 0x00CDDC00, 0x00CDDC00, 0x00CCCC00, 0x00000000, 0x00000000,   /* dot */
    0x000DD000, 0x0DDCCDD0, 0x0DC00CD0, 0xDC0000CD, 0xDC0000CD, 0x0DC00CD0, 0x0DDCCDD0, 0x000DD000,   /* ghost */
    0x00000000, 0x00000000, 0x00CCCC00, 0x00CDDC00, 0x00CDDC00, 0x00CCCC00, 0x00000000, 0x00000000,   /* small */
};

/* Rolling stripes (numbered set, balls shown as 9-15). Each ball id has its own VRAM tile (tile_roll + id),
 * rewritten from ts_balls_roll (tools/gen_gfx.py gen_balls_roll) when its frame changes: 4 travel axes x 16
 * phases of one turn. The phase follows the ball's roll vector (rx, ry), not its velocity, so it is tied to
 * the distance rolled and a screw shot's back spin turns the stripe backwards while the ball slides.
 * Display only: nothing here feeds back into the physics, rules or link play. */
#define ROLL_AXES    4
#define ROLL_PHASES  16
#define ROLL_MAX_ADV (3 * (65536 / ROLL_PHASES))   /* at most 3 phases a frame: faster just spins at full rate */
static u16 tile_roll;
static u8  roll_axis[NUM_BALLS];                    /* 0 along x, 1 down-right, 2 along y, 3 down-left */
static u16 roll_phase[NUM_BALLS];                   /* 65536 = one turn */
static u16 roll_shown[NUM_BALLS];                   /* ts_balls_roll tile in VRAM, 0xFFFF = none yet */
static u32 roll_frame;                              /* table.frame when last advanced */

static inline s32 roll_abs(s32 v) { return v < 0 ? -v : v; }
static bool rolls(u8 id) { return numbered && shown_ball(id) >= 9; }
static void roll_reset(u8 id) { roll_axis[id] = 2; roll_phase[id] = 0; }   /* axis 2 phase 0 = the racked look */
static u16 ball_attr(u8 id)
{
    return rolls(id) ? TILE_ATTR_FULL(PAL1, TRUE, FALSE, FALSE, tile_roll + id) : ATTR_BALL(ball_tile(id));
}

static void roll_update(void)
{
    u32 steps = table.frame - roll_frame;           /* physics steps since last time: 0 while paused/aiming */
    roll_frame = table.frame;
    if (steps > 4) steps = 1;                       /* a new table (frame reset) or a jump */
    for (u8 id = 1; id < NUM_BALLS; id++) {
        if (!rolls(id) || table.balls[id].state != BALL_ON_TABLE) continue;
        if (steps) {
            s32 rx = table.balls[id].rx >> 8, ry = table.balls[id].ry >> 8;   /* 1/256 px per step */
            if (rx || ry) {
                s32 d[ROLL_AXES];
                d[0] = rx; d[2] = ry;
                d[1] = ((rx + ry) * 181) >> 8;      /* x 0.7071 */
                d[3] = ((ry - rx) * 181) >> 8;
                u8 a = roll_axis[id], best = a;
                for (u8 k = 0; k < ROLL_AXES; k++) if (roll_abs(d[k]) > roll_abs(d[best])) best = k;
                if (best != a && roll_abs(d[best]) * 4 > roll_abs(d[a]) * 5) a = best;   /* hysteresis */
                roll_axis[id] = a;
                /* one turn = 2 pi x BALL_R = 20.62 px = 5279 / 256 px; 65536 / 5279 = 12.41 = 3178 / 256 */
                s32 adv = ((d[a] * 3178) >> 8) * (s32)steps;
                if (adv > ROLL_MAX_ADV) adv = ROLL_MAX_ADV;
                if (adv < -ROLL_MAX_ADV) adv = -ROLL_MAX_ADV;
                roll_phase[id] = (u16)(roll_phase[id] + adv);
            }
        }
        u16 t = (u16)(((shown_ball(id) - 9) * ROLL_AXES + roll_axis[id]) * ROLL_PHASES + (roll_phase[id] >> 12));
        if (t != roll_shown[id]) {
            VDP_loadTileData(ts_balls_roll.tiles + (u32)t * 8, tile_roll + id, 1, DMA_QUEUE);
            roll_shown[id] = t;
        }
    }
}

/* pocket centres in table pixels (must match POCKETS in tools/gen_gfx.py) */
static const s16 pocket_xy[6][2] = { {-1,-1}, {257,-1}, {-1,129}, {257,129}, {128,-5}, {128,133} };

static void start_pot_anim(u8 id, s16 sx, s16 sy)
{
    s16 tx = sx - TABLE_LEFT, ty = sy - TABLE_TOP;
    u16 bd = 0xFFFF; u8 bp = 0;
    for (u8 p = 0; p < 6; p++) {
        s16 dx = tx - pocket_xy[p][0], dy = ty - pocket_xy[p][1];
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        if ((u16)(dx + dy) < bd) { bd = dx + dy; bp = p; }
    }
    pot_x0[id] = sx; pot_y0[id] = sy;
    pot_x1[id] = TABLE_LEFT + pocket_xy[bp][0];
    pot_y1[id] = TABLE_TOP + pocket_xy[bp][1];
    pot_anim[id] = POT_FRAMES;
}

/* ---- aim guide: where the cue ball would first touch a ball or cushion along the aim line ----
 * Everything in 1/64 pixel units and plain 32-bit integers (no 16.16 squares, which overflow). */
#define GUIDE_CURVE_CHORDS 8        /* a curled shot's sliding part, drawn and tested as 8 straight chords */
typedef struct {
    bool show;
    s16 cx, cy;            /* cue ball centre, screen pixels */
    s32 ux, uy;            /* unit direction of the part that ends at the ghost ball / cushion, Q14 */
    s32 len;               /* guide length, 1/64 px (straight guide) */
    s8  hit;               /* first object ball hit, -1 none */
    s32 gx, gy;            /* ghost ball centre, 1/64 px table coords */
    fx  ofx, ofy, fux, fuy;/* start and unit direction (16.16) of that last part, for the cut readout */
    u8  npts;              /* the path as a polyline, 1/64 px table coords: pts[0] the cue ball, the */
    s32 pts[GUIDE_CURVE_CHORDS + 2][2];   /* last the ghost ball / cushion stop */
} guide_t;

static s32 isqrt(u32 v) { return (s32)fx_isqrt32(v); }

/* From (cx, cy) (1/64 px) along (ux, uy) (Q14): the distance to the first cushion stop or ball contact,
 * no further than maxlen; *hit = the ball touched, else -1. */
static s32 guide_ray(s32 cx, s32 cy, s32 ux, s32 uy, s32 maxlen, s8 *hit)
{
    const s32 cr = CUE_R >> 10;
    s32 best = maxlen;

    /* cushions: the cue ball's centre stays at least its radius inside the noses */
    if (ux > 0) best = min(best, (((s32)(TABLE_W >> 10) - cr - cx) << 14) / ux);
    if (ux < 0) best = min(best, ((cr - cx) << 14) / ux);
    if (uy > 0) { s32 t = (((s32)(TABLE_H >> 10) - cr - cy) << 14) / uy; if (t < best) best = t; }
    if (uy < 0) { s32 t = ((cr - cy) << 14) / uy; if (t < best) best = t; }
    if (best < 0) best = 0;

    *hit = -1;
    const s32 rs = (CUE_R + BALL_R) >> 10;
    for (int id = 1; id < NUM_BALLS; id++) {
        const ball_t *b = &table.balls[id];
        if (b->state != BALL_ON_TABLE) continue;
        s32 wx = (b->x >> 10) - cx, wy = (b->y >> 10) - cy;
        s32 t = (wx * ux + wy * uy) >> 14;                   /* along the line */
        if (t <= 0 || t - rs > best) continue;
        s32 p = (wx * uy - wy * ux) >> 14;                   /* across the line */
        if (p < 0) p = -p;
        if (p >= rs) continue;
        s32 th = t - isqrt((u32)(rs * rs - p * p));
        if (th < 0) th = 0;
        if (th < best) { best = th; *hit = (s8)id; }
    }
    return best;
}

static void guide_compute(guide_t *g, fx ux16, fx uy16)
{
    const ball_t *cue = &table.balls[BALL_CUE];
    const s32 cx = cue->x >> 10, cy = cue->y >> 10;          /* 1/64 px */
    const s32 ux = ux16 >> 2, uy = uy16 >> 2;               /* Q14 */
    s32 best = guide_ray(cx, cy, ux, uy, 0x7FFFFFFF, &g->hit);
    g->cx = scr_x(cue->x); g->cy = scr_y(cue->y);
    g->ux = ux; g->uy = uy;
    g->len = best;
    g->gx = cx + ((ux * best) >> 14);
    g->gy = cy + ((uy * best) >> 14);
    g->ofx = cue->x; g->ofy = cue->y; g->fux = ux16; g->fuy = uy16;
    g->pts[0][0] = cx; g->pts[0][1] = cy; g->pts[1][0] = g->gx; g->pts[1][1] = g->gy; g->npts = 2;
    g->show = TRUE;
}

/* A curled shot: the cue ball's path while it slides is a parabola (physics.h, table_shot_curl):
 * p(t) = p0 + v0 t - SLIDE_DECEL t^2 / 2 s^, with s^ the slip's direction, until the slip has closed at
 * T = |s| / (3.5 SLIDE_DECEL); then it runs straight on along v0 - 2/7 s. The strike itself is made by
 * the physics on a scratch ball, so the guide always agrees with the shot. */
static table_t guide_scratch;
static void guide_compute_curl(guide_t *g, fx ux16, fx uy16, fx pwr, fx side, fx top, fx el)
{
    ball_t *c = &guide_scratch.balls[BALL_CUE];
    *c = table.balls[BALL_CUE];
    if (!table_shoot_spin(&guide_scratch, ux16, uy16, pwr, side, top)) { guide_compute(g, ux16, uy16); return; }
    table_shot_curl(&guide_scratch, el);
    const fx sx = c->vx - c->rx, sy = c->vy - c->ry, S = fx_len(sx, sy);
    const fx sxu = fx_div(sx, S), syu = fx_div(sy, S);
    const fx T = fx_div(S, SLIDE_DECEL * 7 / 2);               /* frames */
    if (S == 0 || fx_mul(sxu, -uy16) + fx_mul(syu, ux16) == 0) { guide_compute(g, ux16, uy16); return; }

    g->cx = scr_x(c->x); g->cy = scr_y(c->y);
    s32 px = c->x >> 10, py = c->y >> 10;
    g->pts[0][0] = px; g->pts[0][1] = py; g->npts = 1;
    g->hit = -1;
    for (u8 k = 1; k <= GUIDE_CURVE_CHORDS; k++) {
        const fx t = T / GUIDE_CURVE_CHORDS * k, h = fx_mul(fx_mul(t, t), SLIDE_DECEL / 2);
        const s32 nx = (c->x + fx_mul(c->vx, t) - fx_mul(h, sxu)) >> 10;
        const s32 ny = (c->y + fx_mul(c->vy, t) - fx_mul(h, syu)) >> 10;
        const s32 dx = nx - px, dy = ny - py, L = isqrt((u32)(dx * dx + dy * dy));
        if (L == 0) continue;
        const s32 ux = (dx << 14) / L, uy = (dy << 14) / L;
        const s32 d = guide_ray(px, py, ux, uy, L, &g->hit);
        g->ux = ux; g->uy = uy;
        g->ofx = (fx)px << 10; g->ofy = (fx)py << 10; g->fux = ux << 2; g->fuy = uy << 2;
        if (d < L) {                                           /* a ball, or a cushion, on this chord */
            g->gx = px + ((ux * d) >> 14); g->gy = py + ((uy * d) >> 14);
            g->pts[g->npts][0] = g->gx; g->pts[g->npts][1] = g->gy; g->npts++;
            g->show = TRUE;
            return;
        }
        px = nx; py = ny;
        g->pts[g->npts][0] = px; g->pts[g->npts][1] = py; g->npts++;
    }
    /* gripped: straight on along v(T) = v0 - 2/7 slip */
    fx fx_ = c->vx - fx_mul(sx, TWO_SEVENTHS_GUIDE), fy_ = c->vy - fx_mul(sy, TWO_SEVENTHS_GUIDE);
    fx l = fx_len(fx_, fy_);
    if (l == 0) { g->gx = px; g->gy = py; g->show = TRUE; return; }
    fx_ = fx_div(fx_, l); fy_ = fx_div(fy_, l);
    const s32 ux = fx_ >> 2, uy = fy_ >> 2;
    const s32 d = guide_ray(px, py, ux, uy, 0x7FFFFFFF, &g->hit);
    g->ux = ux; g->uy = uy;
    g->ofx = (fx)px << 10; g->ofy = (fx)py << 10; g->fux = fx_; g->fuy = fy_;
    g->gx = px + ((ux * d) >> 14); g->gy = py + ((uy * d) >> 14);
    g->pts[g->npts][0] = g->gx; g->pts[g->npts][1] = g->gy; g->npts++;
    g->show = TRUE;
}

/* the human's shot as it would be played: curled when the cue is raised and there is side */
static void guide_compute_shot(guide_t *g, fx dx, fx dy)
{
    if (elev == 0 || spin_x == 0) { guide_compute(g, dx, dy); return; }
    /* the curl costs a few chords' worth of the straight guide's work: kept until something changes */
    static guide_t cache;
    static fx k_dx, k_dy, k_x, k_y;
    static u16 k_on;
    static u8 k_pow, k_el;
    static s8 k_sx, k_sy;
    u16 on = 0;
    for (u8 i = 0; i < NUM_BALLS; i++) if (table.balls[i].state == BALL_ON_TABLE) on |= (u16)(1u << i);
    const ball_t *c = &table.balls[BALL_CUE];
    if (!(cache.show && k_dx == dx && k_dy == dy && k_x == c->x && k_y == c->y && k_on == on && k_pow == power &&
          k_el == elev && k_sx == spin_x && k_sy == spin_y)) {
        fx side, top;
        spin_strike(&side, &top);
        guide_compute_curl(&cache, dx, dy, (fx)(FX_ONE / POWER_STEPS) * power, side, top, elev_fx(elev));
        k_dx = dx; k_dy = dy; k_x = c->x; k_y = c->y; k_on = on; k_pow = power; k_el = elev; k_sx = spin_x; k_sy = spin_y;
    }
    *g = cache;
}

static void guide_draw_front(const guide_t *g, bool fine)
{
    if (!g->show) return;
    s16 gx = TABLE_LEFT + (s16)((g->gx + 32) >> 6), gy = TABLE_TOP + (s16)((g->gy + 32) >> 6);
    if (g->hit >= 0) {
        spr_add(gx - 4, gy - 4, ATTR_GUIDE(FT_GHOST));
        /* object ball's line of travel: from the ghost ball centre through the object ball */
        const ball_t *b = &table.balls[(u8)g->hit];
        s32 bx = b->x >> 10, by = b->y >> 10;
        s32 nx = bx - g->gx, ny = by - g->gy;                 /* length ~ rs (6.4 px = 410) */
        /* fine aim: a longer object-ball line (fewer dots when it is near horizontal: 20 sprites a line) */
        s16 n = 3;
        if (fine && (ny < 0 ? -ny : ny) * 4 >= (nx < 0 ? -nx : nx)) n = 10;   /* flat: shares lines with the aim line */
        for (s16 k = 1; k <= n; k++) {
            s32 px = bx + nx * (k * 5) / 6, py = by + ny * (k * 5) / 6;
            if (px < 0 || py < 0 || px > (TABLE_W >> 10) || py > (TABLE_H >> 10)) break;
            spr_add(TABLE_LEFT + (s16)((px + 32) >> 6) - 4, TABLE_TOP + (s16)((py + 32) >> 6) - 4, ATTR_GUIDE(FT_SMALL));
        }
        /* fine aim: the cue ball's stun line after contact (the tangent line, 90 degrees to the object
         * ball's line, on the aim's side); not drawn for a near full-ball hit, where the cue ball stops */
        if (fine && read_cut != NO_CUT && read_cut >= 200) {
            s32 tx = -ny, ty = nx;
            if (tx * g->ux + ty * g->uy < 0) { tx = -tx; ty = -ty; }
            for (s16 k = 1; k <= 3; k++) {
                s32 px = g->gx + tx * (k * 6) / 5, py = g->gy + ty * (k * 6) / 5;
                if (px < 0 || py < 0 || px > (TABLE_W >> 10) || py > (TABLE_H >> 10)) break;
                spr_add(TABLE_LEFT + (s16)((px + 32) >> 6) - 4, TABLE_TOP + (s16)((py + 32) >> 6) - 4, ATTR_GUIDE(FT_SMALL));
            }
        }
    }
}

/* Cut angle and ball overlap for the human's aim, from the exact 16.16 geometry (the guide works in
 * 1/64 px, too coarse for a 0.01 degree readout): s = offset of the object ball's centre from the aim line
 * / (sum of the radii); cut = asin(s); overlap = 1 - s. */
static void aim_readout(const guide_t *g)
{
    read_cut = NO_CUT; read_ovl = 0; read_side = ' ';
    if (!g->show || g->hit < 0) return;
    const ball_t *b = &table.balls[(u8)g->hit];
    const fx ux = g->fux, uy = g->fuy;                       /* the approach: the curve's last chord */
    fx wx = b->x - g->ofx, wy = b->y - g->ofy;
    fx p = fx_mul(ux, wy) - fx_mul(uy, wx);                  /* > 0: object ball right of the line */
    fx ap = p < 0 ? -p : p;
    fx sn = fx_div(ap, CUE_R + BALL_R);
    if (sn > FX_ONE) sn = FX_ONE;
    read_cut = fx_asin_centideg(sn);
    read_ovl = (u8)(((FX_ONE - sn) * 100 + 0x8000) >> 16);
    read_side = (read_cut < 1) ? ' ' : (p > 0 ? 'R' : 'L');    /* the way the object ball goes off the line */
}

static void guide_draw_dots(const guide_t *g)
{
    if (!g->show || g->npts < 2) return;
    /* total length, and the dot spacing that keeps within the sprite budget */
    s32 seg_len[GUIDE_CURVE_CHORDS + 1], total = 0;
    for (u8 i = 0; i + 1 < g->npts; i++) {
        s32 dx = g->pts[i + 1][0] - g->pts[i][0], dy = g->pts[i + 1][1] - g->pts[i][1];
        seg_len[i] = (g->npts == 2) ? g->len : isqrt((u32)(dx * dx + dy * dy));   /* straight: exact */
        total += seg_len[i];
    }
    s32 ay = g->uy < 0 ? -g->uy : g->uy;
    s32 cap = (ay < 4096) ? GUIDE_FLAT_DOTS : GUIDE_MAX_DOTS;    /* |sin| < 0.25 */
    s32 sp = GUIDE_SPACING << 6;                                 /* 1/64 px */
    if ((total >> 6) / GUIDE_SPACING > cap) sp = total / cap;
    s32 d = sp;                                                  /* along the whole path */
    s32 start = 0;
    for (u8 i = 0; i + 1 < g->npts; i++) {
        const s32 L = seg_len[i];
        const s32 stop = (i + 2 == g->npts) ? L - (3 << 6) : L;  /* not on top of the ghost ball */
        if (L > 0) {
            s32 ux = g->ux, uy = g->uy;                           /* the straight guide's own direction */
            if (g->npts > 2) {
                ux = ((g->pts[i + 1][0] - g->pts[i][0]) << 14) / L;
                uy = ((g->pts[i + 1][1] - g->pts[i][1]) << 14) / L;
            }
            for (; d - start < stop; d += sp) {
                s32 f = (d - start) >> 6;                         /* px along this part */
                s32 x = g->pts[i][0] + ((ux * f) >> 8), y = g->pts[i][1] + ((uy * f) >> 8);
                spr_add(TABLE_LEFT + (s16)((x + 32) >> 6) - 4, TABLE_TOP + (s16)((y + 32) >> 6) - 4, ATTR_GUIDE(FT_DOT));
            }
        }
        start += L;
    }
}

/* the pocket best lined up with where the object ball will go: from the ghost ball through the ball's
 * centre when the aim line hits it, else from the cue ball through it */
static s8 suggest_pocket(int id, const guide_t *g)
{
    const ball_t *b = &table.balls[id];
    if (b->state != BALL_ON_TABLE) return -1;
    fx dx, dy;
    if (g->show && g->hit == id) { dx = b->x - ((fx)g->gx << 10); dy = b->y - ((fx)g->gy << 10); }
    else { dx = b->x - table.balls[BALL_CUE].x; dy = b->y - table.balls[BALL_CUE].y; }
    fx l = fx_len(dx, dy);
    if (l == 0) return -1;
    dx = fx_div(dx, l); dy = fx_div(dy, l);
    s8 best = -1; fx bs = -FX_ONE * 2;
    for (s8 p = 0; p < 6; p++) {
        fx vx = FX_FROM_INT(pocket_xy[(u8)p][0]) - b->x, vy = FX_FROM_INT(pocket_xy[(u8)p][1]) - b->y;
        fx lv = fx_len(vx, vy);
        if (lv == 0) return p;
        fx sc = fx_div(fx_mul(dx, vx) + fx_mul(dy, vy), lv);
        if (sc > bs) { bs = sc; best = p; }
    }
    return best;
}

static int8_t seat_save(int p);                    /* (further down) */

/* ------------------------------------------------------------------ reward items on the table screen
 * (src/items.h): a table colour or skin and a carpet recolour PAL0 and put their own tiles on some of the
 * table picture's cells. The cells are remembered so that redrawing part of the picture (the pause panel
 * closing, the mini games) puts them back: table_bg() instead of drawing img_table straight. */
#define LOOK_TILES 112                       /* VRAM for a skin's and a carpet's tiles together */
#define LOOK_CELLS 192
static u16 tile_look, look_used;
static u16 lk_cell[LOOK_CELLS], lk_attr[LOOK_CELLS], lk_n;
static u8 look_buf[ITEM_DATA_MAX];
static u32 look_tile[8];                     /* one tile, word-aligned for the VDP copy */
static u8 cue_item;                          /* the item in tile_cue now (0 = the game's own) */
static u16 tile_cue;                         /* the fine-aim cue's tiles (below) */

static void table_bg(u16 x, u16 y, u16 w, u16 h)
{
    VDP_setTileMapEx(BG_A, img_table.tilemap, TILE_ATTR_FULL(PAL0, TRUE, FALSE, FALSE, tile_table), x, y, x, y, w, h, CPU);
    for (u16 k = 0; k < lk_n; k++) {
        const u16 cx = lk_cell[k] % 40, cy = lk_cell[k] / 40;
        if (cx >= x && cx < x + w && cy >= y && cy < y + h) VDP_setTileMapXY(BG_A, lk_attr[k], cx, cy);
    }
}

static void load_tile_bytes(const u8 *p, u16 vram)      /* 32 bytes from anywhere (odd addresses too) */
{
    u8 *d = (u8 *)look_tile;
    for (u8 i = 0; i < 32; i++) d[i] = p[i];
    VDP_loadTileData(look_tile, vram, 1, CPU);
}

/* a TABLE / SKIN / CARPET patch (items.h): colours, tiles, cells */
static void look_apply(u8 id)
{
    if (!id || !items_read(id, look_buf, sizeof look_buf)) return;
    const item_t *it = items_get(id);
    const u8 *p = look_buf, *e = look_buf + it->len;
    if (it->type == IT_CUE || p[0] != ITEM_ART_VERSION) return;   /* made for other table art: left out */
    if (it->type == IT_TABLE || it->type == IT_SKIN) look_cloth = TRUE;   /* the guide drawn solid on it */
    const u8 ncol = p[1]; p += 2;
    if (p + ncol * 3 > e) return;
    for (u8 k = 0; k < ncol; k++, p += 3) if (p[0] < 16) PAL_setColor(p[0], (u16)(p[1] << 8 | p[2]));
    const u8 nt = *p++;
    if (p + nt * 32 + 2 > e || look_used + nt > LOOK_TILES) return;
    const u16 base = tile_look + look_used;
    for (u8 t = 0; t < nt; t++, p += 32) load_tile_bytes(p, base + t);
    look_used += nt;
    const u16 nc = (u16)(p[0] << 8 | p[1]); p += 2;
    for (u16 k = 0; k < nc && p + 3 <= e; k++, p += 3) {
        const u16 cell = (u16)(p[0] << 8 | p[1]);
        if (cell >= 40 * 28 || p[2] >= nt || lk_n >= LOOK_CELLS) continue;
        lk_cell[lk_n] = cell; lk_attr[lk_n] = TILE_ATTR_FULL(PAL0, TRUE, FALSE, FALSE, base + p[2]);
        VDP_setTileMapXY(BG_A, lk_attr[lk_n], cell % 40, cell / 40);
        lk_n++;
    }
}

static u8 random_owned(u8 type, u8 slot)          /* the demo: any of the master's items of a kind, or none */
{
    u8 ids[ITEM_MAX + 1], n = 0;
    ids[n++] = 0;
    for (int k = 0; k < items_count(); k++) {
        const item_t *it = items_at(k);
        const bool kind = type == IT_TABLE ? (it->type == IT_TABLE || it->type == IT_SKIN) : it->type == type;
        if (kind && slot < 16 && ((it->owners >> slot) & 1)) ids[n++] = it->id;
    }
    demo_rng = demo_rng * 1103515245u + 12345u;
    return ids[(demo_rng >> 16) % n];
}

/* the table and the carpet: the first seat with a save of ours chooses (the demo: the master's, at random) */
static void looks_apply(void)
{
    lk_n = 0; look_used = 0; look_cloth = FALSE;
    if (!items_ok()) return;
    u8 tab = 0, car = 0;
    if (demo) {
        if (save.master < NUM_PROFILES && save.prof[save.master].used) {
            tab = random_owned(IT_TABLE, save.master); car = random_owned(IT_CARPET, save.master);
        }
    } else {
        for (int p = 0; p < game_seats(&game); p++) {
            const int8_t sv = seat_save(p);
            if (sv >= 0) { tab = save.prof[sv].it_table; car = save.prof[sv].it_carpet; break; }
        }
    }
    look_apply(tab);
    look_apply(car);
}

/* the cue of the player about to shoot: theirs, or the game's own */
static void cue_use(u8 id)
{
    if (id == cue_item) return;
    const item_t *it = id ? items_get(id) : 0;
    if (it && it->type == IT_CUE && it->len == 27 * 32 && items_read(id, look_buf, sizeof look_buf)) {
        for (u8 t = 0; t < 27; t++) load_tile_bytes(look_buf + t * 32, tile_cue + t);
    } else { VDP_loadTileSet(&ts_cue, tile_cue, CPU); id = 0; }
    cue_item = id;
}

/* ------------------------------------------------------------------ the cue stick (fine aim)
 * res/cue.png (tools/gen_cue.py): 3 pieces (tip, shaft, butt) x 9 angles over a quarter turn, in the HUD
 * palette; flips give the other quarters. 8 pieces laid along the aim line behind the cue ball make the
 * stick. It slides in from off screen when fine aim starts, draws back with the power, slides away again
 * when B leaves fine aim, and on a shot jabs into the ball and then slides away. Not in the mini games. */
#define CUE_GONE   200             /* px back from its resting place: off screen, not drawn */
#define CUE_SLIDE  18              /* px a frame, sliding in or out */
#define CUE_PIECES 8
#define CUE_JAB    3               /* frames of the strike */
static s16 cue_out = CUE_GONE;     /* how far back from its resting place the cue is drawn */
static fx cue_ux = -FX_ONE, cue_uy; /* from the cue ball towards the butt */
static fx cue_bx, cue_by;          /* the cue ball when it was last aimed at */
static s16 cue_pull;               /* the draw-back for the power, px */
static u8 cue_strike;              /* frames left of the strike after a shot */

/* want: the cue on show, aimed along (dx, dy) (a unit vector, towards the ball) and drawn back pull px */
static void draw_cue(bool want, fx dx, fx dy, s16 pull)
{
    if (want && cue_out >= CUE_GONE && !cue_strike) {          /* about to slide in: the shooter's own cue */
        const int cur = game_current(&game);
        const int8_t sv = seat_save(cur);
        u8 cue = sv >= 0 ? save.prof[sv].it_cue : 0;
        if (netplay && cur >= 0 && cur < GM_MAX_PLAYERS && !net_seat_local(&md_net, cur))
            cue = md_net.seat[cur].cue;                  /* the other console's player: theirs, if we have it too */
        cue_use(cue);
    }
    if (want) {
        cue_ux = -dx; cue_uy = -dy;
        cue_bx = table.balls[BALL_CUE].x; cue_by = table.balls[BALL_CUE].y;
        cue_pull = pull;
    }
    s16 gap;                                             /* px from the ball's centre to the tip */
    if (cue_strike) {                                    /* the jab: the tip goes into the ball */
        cue_strike--;
        gap = (s16)(4 + (cue_pull * cue_strike) / CUE_JAB);
        if (!cue_strike) cue_out = 0;                    /* ...then it slides away */
    } else {
        if (want) { if (cue_out > 0) cue_out = (s16)(cue_out > CUE_SLIDE ? cue_out - CUE_SLIDE : 0); }
        else if (cue_out < CUE_GONE) cue_out = (s16)(cue_out + CUE_SLIDE > CUE_GONE ? CUE_GONE : cue_out + CUE_SLIDE);
        if (cue_out >= CUE_GONE) return;
        gap = (s16)(4 + cue_pull + cue_out);
    }
    const fx ax = fx_abs(cue_ux), ay = fx_abs(cue_uy);
    const u16 q = aim16_from_vector(ax, ay);             /* 0..AIM16_TURN/4 */
    u16 k = (u16)(((u32)q * 8 + AIM16_TURN / 8) / (AIM16_TURN / 4));
    if (k > 8) k = 8;
    const bool hf = cue_ux < 0, vf = cue_uy < 0;
    const fx major = ax > ay ? ax : ay;
    const fx step = major > FX_ONE / 4 ? fx_div(FX_FROM_INT(8), major) : FX_FROM_INT(8);   /* px along the line a piece */
    for (u8 i = 0; i < CUE_PIECES; i++) {
        const fx t = FX_FROM_INT(gap) + step * i + step / 2;
        const s16 x = scr_x(cue_bx + fx_mul(cue_ux, t)), y = scr_y(cue_by + fx_mul(cue_uy, t));
        if (x < -8 || x > 328 || y < -8 || y > 232) continue;
        const u8 piece = i == 0 ? 0 : i < 5 ? 1 : 2;
        spr_add(x - 4, y - 4, TILE_ATTR_FULL(PAL2, TRUE, vf, hf, tile_cue + piece * 9 + k));
    }
}

static void draw_sprites(void)
{
    const bool playing = (app == APP_PLAY);
    const phase_t phase = game_phase(&game);
    const bool placing = playing && phase == PHASE_PLACE_CUE;
    s16 sx[NUM_BALLS], sy[NUM_BALLS];
    bool on[NUM_BALLS];
    guide_t guide;
    guide.show = FALSE;
    read_cut = NO_CUT;

    spr_n = 0;
    if (paused) panel_sparkles();                     /* round the pause panel's frame, in front of everything */
    if (pm_page != PM_NONE) { spr_end(); return; }   /* the music pages' big panel: no balls drawn over it */

    /* HUD: strike point on the spin indicator (front-most) */
    if (playing && shown_human_aim()) {
        s16 bx = HUD_SPIN_X * 8 + 8, by = HUD_BAR * 8 + 8;    /* centre of the 16x16 indicator */
        fx side, top;                                         /* the dot sits where the cue strikes: the */
        spin_strike(&side, &top);                             /* miscue circle (0.5 R) is 6 px out        */
        spr_add(bx - 4 + (s16)((side * 12 + 0x8000) >> 16), by - 4 - (s16)((top * 12 + 0x8000) >> 16), ATTR_BALL(BT_SPINDOT));
    }
    /* the cue stick: over the balls, in a person's fine aim and whenever a CPU has its shot lined up (ours, or
       the other console's), then its strike and slide away after the shot */
    {
        const bool ball = playing && phase == PHASE_AIM && table.balls[BALL_CUE].state == BALL_ON_TABLE;
        fx cdx = 0, cdy = 0;
        s16 pull = 2;
        bool want = FALSE;
        if (ball && fine_aim && shown_human_aim()) {
            aim16_dir(aim16, &cdx, &cdy); pull = (s16)(2 + power * 16 / POWER_STEPS); want = TRUE;
        } else if (ball && cpu_to_play() && cpu_state == CPU_WAIT) {      /* our CPU: draws back as it gets ready */
            const fx l = fx_len(cpu_shot.dx, cpu_shot.dy);
            if (l > 0) {
                cdx = fx_div(cpu_shot.dx, l); cdy = fx_div(cpu_shot.dy, l);
                const s16 full = (s16)(2 + fx_mul(cpu_shot.power, FX_FROM_INT(16)) / FX_ONE);
                const u16 t = cpu_timer > 24 ? 24 : cpu_timer;
                pull = (s16)(2 + (full - 2) * (s16)t / 24);
                want = TRUE;
            }
        } else if (ball && watching_turn() && remote_kind == RW_CPU_AIM) {   /* the other console's CPU */
            aim16_dir(aim16, &cdx, &cdy); pull = (s16)(2 + power * 16 / POWER_STEPS); want = TRUE;
        }
        draw_cue(want, cdx, cdy, pull);
    }

    /* aim guide geometry (human aiming, or the CPU showing its chosen shot) */
    guide_hit = -1;
    if (playing && phase == PHASE_AIM && table.balls[BALL_CUE].state == BALL_ON_TABLE) {
        if (shown_human_aim()) {
            fx dx, dy;
            aim16_dir(aim16, &dx, &dy);
            guide_compute_shot(&guide, dx, dy);
            aim_readout(&guide);
            guide_hit = guide.hit;
        } else if (watching_turn() && remote_kind == RW_CPU_AIM) {   /* the other console's CPU, its shot chosen */
            fx dx, dy;
            aim16_dir(aim16, &dx, &dy);
            guide_compute(&guide, dx, dy);
        } else if (cpu_to_play() && cpu_state == CPU_WAIT) {
            fx l = fx_len(cpu_shot.dx, cpu_shot.dy);
            if (l > 0) guide_compute(&guide, fx_div(cpu_shot.dx, l), fx_div(cpu_shot.dy, l));
        }
    }

    /* balls */
    for (u8 id = 0; id < NUM_BALLS; id++)
        if (!prev_on[id] && table.balls[id].state == BALL_ON_TABLE) roll_reset(id);   /* racked or respotted */
    roll_update();
    for (u8 id = 0; id < NUM_BALLS; id++) {
        const ball_t *b = &table.balls[id];
        on[id] = (b->state == BALL_ON_TABLE);
        if (on[id]) {
            sx[id] = scr_x(b->x); sy[id] = scr_y(b->y);
            if (!prev_on[id] || pot_anim[id]) pot_anim[id] = 0;
            prev_on[id] = 1;
            pot_x0[id] = sx[id]; pot_y0[id] = sy[id];
            if (id == BALL_CUE && placing) on[id] = FALSE;     /* drawn at the cursor below instead */
            else spr_add(sx[id] - 4, sy[id] - 4, ball_attr(id));
        } else {
            if (prev_on[id]) { prev_on[id] = 0; if (playing) start_pot_anim(id, pot_x0[id], pot_y0[id]); }
            if (pot_anim[id]) {
                u8 f = POT_FRAMES - pot_anim[id];            /* 0..POT_FRAMES-1 */
                s16 x0 = pot_x0[id], y0 = pot_y0[id];
                s16 px = x0 + (pot_x1[id] - x0) * f / POT_FRAMES;
                s16 py = y0 + (pot_y1[id] - y0) * f / POT_FRAMES;
                u8 st = f < 3 ? 0xFF : (f < 6 ? 0 : (f < 9 ? 1 : 2));
                spr_add(px - 4, py - 4, st == 0xFF ? ball_attr(id) : ATTR_BALL(shrink_tile(id, st)));
                pot_anim[id]--;
            }
        }
    }
    /* ball in hand: the cue ball follows the placement cursor (blinking where it can't go) */
    if (placing) {
        sx[BALL_CUE] = scr_x(cur_x); sy[BALL_CUE] = scr_y(cur_y);
        on[BALL_CUE] = TRUE;
        bool blink = !cpu_to_play() && !watching_turn() && !placement_ok() && (anim_tick & 8);
        if (!blink) spr_add(sx[BALL_CUE] - 4, sy[BALL_CUE] - 4, ATTR_BALL(ball_tile(0)));
    }
    if (placing && !cpu_to_play() && !watching_turn() && !placement_ok())
        spr_add(sx[BALL_CUE] - 4, sy[BALL_CUE] - 4, ATTR_FX(FT_BADRING));

    /* call shot: the obvious pocket for the called ball, and the call shown as the ball blinking there */
    if (playing && phase == PHASE_AIM && game_needs_call(&game) && !game_deciding(&game)) {
        int call = cpu_to_play() ? (cpu_state == CPU_WAIT ? cpu_target(&cpu) : -1) :
                   watching_turn() ? remote_call : (focus_id > 0 ? focus_id : guide_hit);
        auto_pocket = call > 0 ? suggest_pocket(call, &guide) : -1;
        s8 cp = cpu_to_play() ? (cpu_target_pocket(&cpu) >= 0 ? (s8)cpu_target_pocket(&cpu) : auto_pocket) :
                watching_turn() ? remote_pocket : called_pocket();
        if (call > 0 && cp >= 0 && (anim_tick & 16))
            spr_add(TABLE_LEFT + pocket_xy[(u8)cp][0] - 4, TABLE_TOP + pocket_xy[(u8)cp][1] - 4, ATTR_BALL(ball_tile((u8)call)));
    }

    guide_draw_front(&guide, fine_aim && shown_human_aim());
    guide_draw_dots(&guide);

    /* shadows last: operator pixels must sit behind every ball */
    for (u8 id = 0; id < NUM_BALLS; id++)
        if (on[id]) spr_add(sx[id] - 3, sy[id] - 3, ATTR_FX(FT_SHADOW));

    spr_end();
}

/* ------------------------------------------------------------------ HUD (BG_B) */

static char hud_cache[28][41];

/* Draw a padded field only when it changed, so nothing is left over from longer old text and the
 * plane isn't rewritten every frame. */
/* The HUD's text and its tiles (ball icons, power bar...) share BG_B's cells. Each cache marks the other's
 * cell stale when it draws, so neither skips a cell the other has overwritten (stale or missing icons). */
static u16 icon_cache[28][40];

static void hud_text(u16 x, u16 y, u16 w, const char *s, u16 pal)
{
    char buf[41];
    u16 i = 0;
    for (; i < w && s[i]; i++) buf[i] = s[i];
    for (; i < w; i++) buf[i] = ' ';
    buf[w] = 0;
    char *c = &hud_cache[y][x];
    bool same = TRUE;
    for (i = 0; i < w; i++) if (c[i] != buf[i]) { same = FALSE; break; }
    if (same) return;                 /* hud_invalidate() fills the cache with 1s, which never match */
    for (i = 0; i < w; i++) { c[i] = buf[i]; if (x + i < 40) icon_cache[y][x + i] = 0xFFFF; }
    VDP_setTextPalette(pal);
    VDP_drawText(buf, x, y);
    VDP_setTextPalette(PAL2);
}

static u16 hud_serial;                 /* bumped when the plane is cleared, so draw_hud redraws */
static void hud_invalidate(void)
{
    hud_serial++;
    for (u16 y = 0; y < 28; y++) for (u16 x = 0; x < 41; x++) hud_cache[y][x] = 1;
}

static void hud_clear(void)
{
    VDP_clearPlane(BG_B, TRUE);
    /* blank, high-priority tiles everywhere so nothing on BG_B is darkened by shadow mode */
    VDP_fillTileMapRect(BG_B, TILE_ATTR_FULL(PAL2, TRUE, FALSE, FALSE, tile_hud), 0, 0, 40, 28);
    hud_invalidate();
    for (u16 y = 0; y < 28; y++) for (u16 x = 0; x < 40; x++) icon_cache[y][x] = TILE_ATTR_FULL(PAL2, TRUE, FALSE, FALSE, tile_hud);
}

static void hud_tile(u16 x, u16 y, u16 attr)
{
    if (icon_cache[y][x] == attr) return;
    icon_cache[y][x] = attr;
    hud_cache[y][x] = 1;              /* the text drawn in this cell is gone */
    VDP_setTileMapXY(BG_B, attr, x, y);
}

#define BLANK_ATTR TILE_ATTR_FULL(PAL2, TRUE, FALSE, FALSE, tile_hud)

/* the players along the top row: marker, name, and the mode's status text or remaining-ball icons
 * (2 seats: 20 columns each, as before; 3: 13; 4: 10; 5-8, a linked killer game: 5 - marker, two letters
 * of the name and the lives) */
static void hud_seats(void)
{
    const int n = game_seats(&game);
    const bool eight = n > 4;
    const u16 w = n <= 2 ? 20 : n == 3 ? 13 : n == 4 ? 10 : 5;
    u16 nw = 4;                                       /* name field: '>' + the longest name */
    for (int p = 0; p < n; p++) { u16 l = 1; while (names[p][l - 1]) l++; if (l > nw) nw = l; }
    if (nw > (n <= 2 ? 9 : 5)) nw = n <= 2 ? 9 : 5;
    if (eight) nw = 3;
    const phase_t ph = game_phase(&game);
    for (int p = 0; p < (eight ? GM_MAX_PLAYERS : 4); p++) {
        u16 x = (u16)(eight ? p * w : 1 + p * w);
        if (p >= n) { if (n <= 2 && p >= 2) break; if (x < 40) hud_text(x, HUD_TOP, (u16)(x + w <= 40 ? w : 40 - x), "", PAL2); continue; }
        char buf[12], info[12];
        const bool cur = (game_current(&game) == p) && ph != PHASE_FRAME_OVER;
        /* '>' the player at the table; '*' a player on the other console (a link game) */
        snprintf(buf, sizeof(buf), "%c%s", cur ? '>' : (netplay && !net_seat_local(&md_net, p)) ? '*' : ' ', names[p]);
        hud_text(x, HUD_TOP, nw, buf, cur ? PAL3 : PAL2);
        uint16_t icons;
        game_seat_info(&game, &table, p, info, sizeof(info), &icons);
        if (eight && info[0] == 'O') { info[0] = '-'; info[1] = '-'; info[2] = 0; }   /* OUT, in two columns */
        u16 ix = x + nw + (eight ? 0 : 1), iw = (u16)(w - nw - (eight ? 0 : 1));
        if (ix + iw > 40) iw = (u16)(40 - ix);
        if (!icons) { hud_text(ix, HUD_TOP, iw, info, PAL2); continue; }   /* pads the area with spaces */
        u16 k = 0;
        for (u8 id = 1; id < NUM_BALLS && k < iw; id++)
            if (icons & (1u << id)) hud_tile(ix + k++, HUD_TOP, TILE_ATTR_FULL(PAL1, TRUE, FALSE, FALSE, tile_balls + ball_tile(id)));
        for (; k < iw; k++) hud_tile(ix + k, HUD_TOP, BLANK_ATTR);
    }
}

/* Everything draw_hud's output depends on. While none of it changes the HUD is left alone, which saves
 * re-formatting and comparing every field (and the legal-ball ranking) each frame. Ball positions only
 * matter for the "BALL n/m" ranking, which is only shown while aiming, when nothing moves but the cue ball
 * after a placement. */
/* LINK PLAY: both consoles have finished the last shot and agree on the result (always true off the link,
 * and once the link game is over - the other console left - its own message takes over) */
static bool over_agreed(void) { return !netplay || net_over || net_agreed(&md_net); }

typedef struct {
    fx cue_x, cue_y;                             /* only while aiming (0 otherwise) */
    u16 onmask, msg_serial, hud_serial;
    u8 app, quit, power;
    s8 focus_id;
    u8 fine;                                     /* the help line depends on it */
    u8 elev, held;                               /* cue angle; B / C held (help line) */
    u8 moving;
    s8 callp;
    u8 choose;
} hud_key_t;
static hud_key_t hud_key_prev;
static game_t hud_game_prev;

static bool same_words(const void *x, const void *y, u16 bytes)
{
    const u16 *a = (const u16 *)x, *b = (const u16 *)y;
    for (u16 i = 0; i < bytes / 2; i++) if (a[i] != b[i]) return FALSE;
    return TRUE;
}

static bool hud_unchanged(void)
{
    hud_key_t k;
    memset(&k, 0, sizeof k);                     /* padding too, so the word compare below is exact */
    if (game_phase(&game) == PHASE_AIM) { k.cue_x = table.balls[BALL_CUE].x; k.cue_y = table.balls[BALL_CUE].y; }
    for (u16 i = 0; i < NUM_BALLS; i++) if (table.balls[i].state == BALL_ON_TABLE) k.onmask |= (u16)(1u << i);
    k.msg_serial = msg_serial; k.hud_serial = hud_serial;
    k.app = (u8)app; k.quit = (u8)(paused | (pause_confirm << 1) | (pause_row << 2) | (pm_page << 4)); k.power = power; k.focus_id = focus_id;
    k.fine = fine_aim;
    k.elev = shown_human_aim() ? elev : 0; k.held = held_bc;
    k.moving = (u8)((game_phase(&game) == PHASE_MOVING) | (over_agreed() << 1));
    k.callp = called_pocket();
    k.choose = (u8)((game_choosing(&game) ? 0x80 | choose_sel : 0) | (save_flash ? 0x40 : 0));
    bool same = same_words(&k, &hud_key_prev, sizeof k);
    /* The game state only changes what the HUD shows when a shot is played or judged: while the balls
     * roll (the same phase as last frame) its large struct is not copied and compared every frame - that
     * cost about 4% of a frame on a break, when the physics needs all of it. */
    if (!(k.moving && hud_key_prev.moving)) {
        if (same && !same_words(&game, &hud_game_prev, sizeof game)) same = FALSE;
        if (!same) memcpy(&hud_game_prev, &game, sizeof game);
    }
    if (!same) memcpy(&hud_key_prev, &k, sizeof k);
    return same;
}

/* The aim readouts change on every nudge, so they have their own check and redraw only their row
 * (a full HUD pass every frame cost the fine-aim mode half its frame rate). */
static bool prompt_narrow;            /* draw_hud: the prompt row's right part is OVL's (aiming) */
static void draw_readouts(void)
{
    static u16 last_aim = 0xFFFF, last_cut, last_serial;
    static u8 last_ovl, last_flags;
    const bool aiming = app == APP_PLAY && shown_human_aim();
    const u8 flags = (u8)(aiming | (fine_aim << 1) | (read_side == 'L' ? 4 : read_side == 'R' ? 8 : 0) | (prompt_narrow << 4));
    if (aim16 == last_aim && read_cut == last_cut && read_ovl == last_ovl && flags == last_flags && hud_serial == last_serial) return;
#ifdef NP_LINKDBG
    if (!aiming && link_md_active()) { last_aim = aim16; last_cut = read_cut; last_ovl = read_ovl; last_flags = flags; last_serial = hud_serial; return; }   /* the recorder's row */
#endif
    last_aim = aim16; last_cut = read_cut; last_ovl = read_ovl; last_flags = flags; last_serial = hud_serial;
    char buf[41];
    /* second HUD row: the calibrated aim index. AIM: the aim direction in degrees (0 = towards the rack,
     * clockwise on screen) to 0.01; CUT: the cut angle on the first object ball and which way it goes;
     * OVL: how much of the object ball the cue ball covers at contact (100% full ball, 50% half ball). */
    /* labels in PAL0 (colour 15: the panels' trim colour), values in white. AIM bottom left; CUT and
     * OVL on the right of the AIM and prompt rows. OVL shares the prompt row: it is only written while
     * aiming, when draw_hud keeps the prompt to the left of it (otherwise the prompt owns the whole row). */
    const bool cut = aiming && read_cut != NO_CUT;
    buf[0] = 0;
    if (aiming) { u16 cd = aim16_centideg(aim16); snprintf(buf, sizeof(buf), "%u.%c%c", cd / 100, '0' + (cd / 10) % 10, '0' + cd % 10); }
    hud_text(1, HUD_BAR + 1, 4, aiming ? "AIM" : "", PAL0);
    hud_text(5, HUD_BAR + 1, 6, buf, PAL2);
    buf[0] = 0;
    if (cut) snprintf(buf, sizeof(buf), "%u.%c%c%c", read_cut / 100, '0' + (read_cut / 10) % 10, '0' + read_cut % 10, read_side);
    hud_text(26, HUD_BAR + 1, 4, cut ? "CUT" : "", PAL0);
    hud_text(30, HUD_BAR + 1, 7, buf, PAL2);
    if (prompt_narrow) {
        buf[0] = 0;
        if (cut) snprintf(buf, sizeof(buf), "%u%%", read_ovl);
        hud_text(26, HUD_HELP, 4, cut ? "OVL" : "", PAL0);
        hud_text(30, HUD_HELP, 5, buf, PAL2);
    }
}

/* Once a frame in play: PAL3's colour 15 - the HUD's highlight text (the player at the table, FINE, the cue
 * angle, the pause menu's selection) - glows amber -> gold -> white-hot and back, as the title's important
 * lines do. Sprites only use PAL3 colour 15 as the shadow operator, whose colour value is never shown. */
static void hud_glow(void)
{
    if (anim_tick & 1) return;
    static const u16 glow[8] = { 0x004E, 0x006E, 0x028E, 0x02AE, 0x04CE, 0x08EE, 0x04CE, 0x02AE };
    PAL_setColors(3 * 16 + 15, &glow[(anim_tick >> 3) & 7], 1, DMA_QUEUE);
}

static void draw_hud(void)
{
    char buf[41];

    /* the readout row waits a frame when the rest of the HUD redraws, so the two never share a frame */
    if (hud_unchanged()) { if (app == APP_PLAY) draw_readouts(); return; }

    /* top: players */
    hud_seats();
    if (save_flash) {                                  /* SAVING... at the message row's right end */
        char m2[41];
        u16 n = 0;
        while (msg[n] && n < 40) { m2[n] = msg[n]; n++; }
        while (n < 40) m2[n++] = ' ';
        m2[40] = 0;
        static const char sv[] = "SAVING...";
        for (u16 k = 0; k < 9; k++) m2[30 + k] = sv[k];
        hud_text(0, HUD_MSG, 40, m2, PAL2);
    } else hud_text(0, HUD_MSG, 40, msg, PAL2);

    /* bottom: power bar, spin indicator, target */
    const phase_t ph = game_phase(&game);
    const bool aiming = shown_human_aim();
    hud_text(1, HUD_BAR, 6, aiming ? "POWER" : "", PAL0);
    for (u16 k = 0; k < 8; k++) {                         /* 64 px, one per power step */
        u16 attr = BLANK_ATTR;
        s16 w = (s16)power - (s16)(k * 8);
        if (w > 8) w = 8;
        if (aiming) attr = TILE_ATTR_FULL(PAL2, TRUE, FALSE, FALSE, tile_hud + (w > 0 ? HT_PART(k, w) : HT_EMPTY_END(k)));
        hud_tile(7 + k, HUD_BAR, attr);
    }
    /* the spin ball (the strike-point dot is a sprite), then the cue-lift picture: the cue drawn at the
     * current cue angle (curl), level when it is down */
    for (u16 k = 0; k < 4; k++) {
        u16 attr = aiming ? TILE_ATTR_FULL(PAL1, TRUE, FALSE, FALSE, tile_balls + BT_BIGCUE + k) : BLANK_ATTR;
        hud_tile(HUD_SPIN_X + (k & 1), HUD_BAR + (k >> 1), attr);
    }
    for (u16 k = 0; k < 8; k++) {
        u16 attr = aiming ? TILE_ATTR_FULL(PAL2, TRUE, FALSE, FALSE, tile_hud + HT_CUE(elev > CURL_LEVELS ? CURL_LEVELS : elev, k)) : BLANK_ATTR;
        hud_tile(HUD_CUE_X + (k & 3), HUD_BAR + (k >> 2), attr);
    }
    /* bottom right: the called ball (10-ball, 14.1), the ball on (rotation games), or BALL n/m */
    buf[0] = 0;
    int icon = -1;
    if (aiming && game_needs_call(&game)) {
        static const char *const pk[6] = { "TL", "TR", "BL", "BR", "TM", "BM" };
        int call = watching_turn() ? remote_call : focus_id > 0 ? focus_id : guide_hit;
        int cp = watching_turn() ? remote_pocket : called_pocket();
        if (call > 0 && cp >= 0) { snprintf(buf, sizeof(buf), "CALL %d > %s", call, pk[cp]); icon = call; }
        else if (call > 0) { snprintf(buf, sizeof(buf), "CALL %d", call); icon = call; }
        else snprintf(buf, sizeof(buf), "NO BALL CALLED");
    } else if (game_ball_on(&game, &table) > 0 && ph != PHASE_FRAME_OVER) {
        icon = game_ball_on(&game, &table);
        snprintf(buf, sizeof(buf), "ON THE %d", icon);
    } else if (aiming && focus_id > 0) {
        int count = 0, rank = game_legal_rank(&game, &table, focus_id, &count);
        if (rank) snprintf(buf, sizeof(buf), "BALL %d/%d", rank, count);
    }
    hud_text(26, HUD_BAR, 12, buf, PAL2);
    hud_tile(38, HUD_BAR, icon > 0 ? TILE_ATTR_FULL(PAL1, TRUE, FALSE, FALSE, tile_balls + ball_tile((u8)icon)) : BLANK_ATTR);


    const char *help = "";
    static char demo_help[40];
#ifdef NP_LINKDBG
    if (demo && stress) help = " LINK STRESS TEST        B: STOP"; else
#endif
    if (demo) { snprintf(demo_help, sizeof demo_help, " DEMO: %s - ANY BUTTON", game_mode_name(game.cfg.mode)); help = demo_help; }
    else if (paused) help = pm_page != PM_NONE ? "" : pause_confirm ? "U/D SELECT  A: OK  B: BACK" : "U/D SELECT  A: OK  START/B: RESUME";
    else if (ph == PHASE_FRAME_OVER && !over_agreed()) help = "WAITING FOR THE OTHER CONSOLE...";  /* LINK PLAY */
    else if (ph == PHASE_FRAME_OVER && tourney.playing)                       /* TOURNAMENT */
        help = tn_match_over ? (all_cpu() ? "MATCH OVER - THE TABLE IN A MOMENT" : "MATCH OVER   A: TOURNAMENT TABLE")
                             : (all_cpu() ? "NEXT GAME IN A MOMENT  C: TABLE" : "A: NEXT GAME   C: TOURNAMENT");
    else if (ph == PHASE_FRAME_OVER) help = all_cpu() ? "NEXT GAME IN A MOMENT  A: NOW  C: TITLE" : "A: NEXT GAME   C: TITLE";
    else if (watching_turn()) {                        /* the other console's player */
        static char wbuf[40];
        const int who = actor_seat();
        if (ph == PHASE_MOVING) help = "";
        else if (remote_kind == RW_CPU_AIM || remote_kind == RW_CPU_PLACE || (who >= 0 && game_seat_cpu(&game, who)))
            help = game_free_shot(&game) ? "CPU TO PLAY - FREE SHOT" : "CPU TO PLAY";
        else {
            snprintf(wbuf, sizeof(wbuf), remote_kind == RW_PLACE ? "%s: BALL IN HAND" : remote_kind == RW_AIM ? "%s IS LINING UP%s" :
                     "%s TO PLAY%s", who >= 0 ? names[who] : "", game_free_shot(&game) ? " - FREE SHOT" : "");
            help = wbuf;
        }
    }
    else if (cpu_to_play()) help = (ph == PHASE_MOVING) ? "" : game_free_shot(&game) ? "CPU TO PLAY - FREE SHOT" : "CPU TO PLAY";
    else if (ph == PHASE_PLACE_CUE) help = game_place_anywhere(&game) ? "BALL IN HAND ANYWHERE  PAD: MOVE  A: PLACE" : "BALL IN HAND  PAD: MOVE  A: PLACE";
    else if (game_choosing(&game)) help = "L/R: CHOOSE YOUR GROUP   A: OK";
    else if (game_deciding(&game)) help = "A: PLAY THE TABLE   C: PASS IT BACK";
    /* Aiming: the full controls live on the pause menu's CONTROLS page. The prompt row's left part shows
     * FINE AIM (glowing) in fine aim, B+A: PUSH-OUT on a shot where one is allowed, otherwise the way to
     * that page; OVL (draw_readouts) has the right part. */
    prompt_narrow = aiming && !paused && !help[0];
    if (prompt_narrow) {
        const bool push = game_push_available(&game), six = pad6(shooter_joy);
        const char *push_t = six ? "Z+A: PUSH-OUT" : "B+A: PUSH-OUT";
        const bool free = game_free_shot(&game);      /* the first of two shots after a foul: shown, glowing */
        if (fine_aim) {
            hud_text(1, HUD_HELP, 9, "FINE AIM", PAL3);
            hud_text(10, HUD_HELP, HUD_PROMPT_W - 9, push ? push_t : free ? "FREE SHOT" : "", free && !push ? PAL3 : PAL2);
        } else if (free && !push) hud_text(1, HUD_HELP, HUD_PROMPT_W, "FREE SHOT", PAL3);
        else hud_text(1, HUD_HELP, HUD_PROMPT_W, push ? push_t : six ? "MODE: PAUSE + CONTROLS" : "HOLD START: CONTROLS", push ? PAL2 : PAL0);
        hud_text(HUD_PROMPT_W + 1, HUD_HELP, 1, "", PAL2);
        hud_text(35, HUD_HELP, 5, "", PAL2);
    } else hud_text(1, HUD_HELP, 39, help, PAL2);
}

/* message describing the shot that just finished (from the rules engine's results), and the stats */
/* LINK PLAY: the end-of-game message (the winner) waits until both consoles agree on the result, like the
 * A/C prompt; net_play_frame shows it (and plays the win sound) then */
static char held_msg[41];
static bool msg_held;

static void shot_message(void)
{
    char buf[41];
    game_shot_message(&game, names, buf, sizeof(buf));
    if (netplay && game_phase(&game) == PHASE_FRAME_OVER && !over_agreed()) {
        memcpy(held_msg, buf, sizeof held_msg);
        msg_held = TRUE;
        set_msg("");
        return;
    }
    if (game_phase(&game) == PHASE_FRAME_OVER) sfx_win();
    else if (game.last_foul || (game.last_flags & GL_LIFE)) sfx_foul();
    set_msg(buf);
}

/* The statistics are kept in memory during a game and written once, at its end: when the next game starts
 * (act_next: A, the all-CPU auto-next, or the host's NEXT on the link), when the game is left for the title
 * (back_to_title: C, a pause-menu quit, A after the link closed) and between demo games. Every profile in the
 * game is in the one save record, so that is one write however many there are. A console switched off
 * mid-game loses that game (as the settings changed in its pause menu, which go with the same write). */

/* every save carries the tournament as it stands (save_t.tn), so it can be finished another day */
static void tourney_to_save(save_t *s) { s->tn = tourney; s->tn.playing = FALSE; }

static void stats_after_shot(void)
{
    stats_shot(&save, &sctx, &game);
    if (game_phase(&game) == PHASE_FRAME_OVER) {
        stats_game_end(&save, &sctx, &game);
        if (tourney.playing) {
            tn_match_over = tn_record(&tourney, game_winner(&game) == 0);
            if (tn_over(&tourney)) {                   /* it's won: every entrant's TOURNAMENTS line */
                for (u8 i = 0; i < tourney.n; i++) {
                    profile_t *pr = &save.prof[tourney.ent[i]];
                    if (pr->used && pr->tourney_played < 255) pr->tourney_played++;
                }
                profile_t *ch = &save.prof[tourney.ent[tourney.champion]];
                if (ch->used && ch->tourney_won < 0xFFFF) ch->tourney_won++;
            }
        }
    }
}

/* ------------------------------------------------------------------ graphics init */

static void load_graphics(void)
{
    VDP_setScreenWidth320();
    VDP_setVerticalScroll(BG_A, 0);                    /* the title scrolls its text down (title.c BODY_DROP) */
    VDP_setScrollingMode(HSCROLL_PLANE, VSCROLL_PLANE); /* ...and scrolls one band sideways (title.c row23_nudge) */
    VDP_setHorizontalScroll(BG_A, 0);
    VDP_setHorizontalScroll(BG_B, 0);
    VDP_setPlaneSize(64, 32, TRUE);
    PAL_setColors(0, palette_black, 64, DMA);

    u16 idx = TILE_USER_INDEX;
    tile_table = idx; idx += img_table.tileset->numTile;
    tile_balls_en = idx; VDP_loadTileSet(&ts_balls, idx, DMA); idx += ts_balls.numTile;
    tile_balls_us = idx; VDP_loadTileSet(&ts_balls_us, idx, DMA); idx += ts_balls_us.numTile;
    numbered = game_numbered(&game);
    group_colours = game.cfg.mode == GM_CUTTHROAT;
    tile_balls = numbered ? tile_balls_us : tile_balls_en;
    tile_fx = idx;    VDP_loadTileSet(&ts_fx, tile_fx, DMA);   idx += ts_fx.numTile;
    tile_guide = idx; VDP_loadTileData(guide_tiles, tile_guide, 3, DMA); idx += 3;   /* the guide on reward cloth */
    tile_hud = idx;   VDP_loadTileSet(&ts_hud, tile_hud, DMA); idx += ts_hud.numTile;
    tile_roll = idx;  idx += NUM_BALLS;                        /* filled by roll_update */
    for (u8 id = 0; id < NUM_BALLS; id++) roll_shown[id] = 0xFFFF;
    tile_cue = idx;   VDP_loadTileSet(&ts_cue, tile_cue, DMA); idx += ts_cue.numTile;   /* the fine-aim cue */
    cue_out = CUE_GONE; cue_strike = 0; cue_item = 0;
    tile_look = idx;  idx += LOOK_TILES;                       /* reward items: a skin's and a carpet's tiles */
    tile_panel = idx; VDP_loadTileData(panel_tiles, tile_panel, PT_COUNT, DMA); idx += PT_COUNT;   /* the pause panel */
    lk_n = 0; look_used = 0;
    if (idx > TILE_USER_MAX_INDEX) SYS_die("VRAM: too many tiles");

    /* shadow/highlight mode: every plane tile is drawn high priority (normal brightness); sprites in
     * palette 3 colour 15 darken what is under them (ball shadows), colour 14 brightens (aim guide) */
    VDP_setHilightShadow(TRUE);
    VDP_setBackgroundColor(0);
    VDP_setTextPlane(BG_B);
    VDP_setTextPalette(PAL2);
    VDP_setTextPriority(TRUE);

    VDP_drawImageEx(BG_A, &img_table, TILE_ATTR_FULL(PAL0, TRUE, FALSE, FALSE, tile_table), 0, 0, FALSE, DMA);
    hud_clear();
    for (u16 y = 0; y < 28; y++) for (u16 x = 0; x < 40; x++) icon_cache[y][x] = BLANK_ATTR;

    PAL_setPalette(PAL0, img_table.palette->data, DMA);
    PAL_setPalette(PAL1, numbered ? pal_balls_us.data : pal_balls.data, DMA);
    PAL_setPalette(PAL2, pal_hud.data, DMA);
    PAL_setPalette(PAL3, pal_fx.data, DMA);
    PAL_setColor(3 * 16 + 12, RGB24_TO_VDPCOLOR(0x202020));   /* the guide on reward cloth: dark edge */
    PAL_setColor(3 * 16 + 13, RGB24_TO_VDPCOLOR(0xEEEEEE));   /* ... and white */

    VDP_resetSprites();
    spr_n = 0;
    spr_end();
}

/* ------------------------------------------------------------------ input */

/* Pads. The menus are pad 1's. In a game each person's shots come from their own pad, found when the
 * game starts (hot-plugging at the menu is fine):
 *   one pad:                  everyone on pad 1
 *   pad 2, no multitap:       2 people: P1 pad 1, P2 pad 2; 3: P1+P2 pad 1, P3 pad 2;
 *                             4: P1+P2 pad 1, P3+P4 pad 2
 *   Team Player / EA 4-Way:   person N on the multitap's pad N
 * "Person N" counts the human seats in order (CPU seats take no input). The pause menu opens and is
 * driven from the shooter's pad or pad 1. */
static u16 seat_joy[GM_MAX_PLAYERS];
static u8 pad_setup;                   /* 0 one pad, 1 two pads, 2 multitap (for the README/debug) */
enum { TAP_NONE, TAP_EA4, TAP_TP1, TAP_TP2 };
static u8 tap_kind;                    /* which multitap, for the pause menu's PLAYERS page */

static void detect_pads(void)
{
    static const u16 tap1[4] = { JOY_1, JOY_3, JOY_4, JOY_5 };   /* Team Player on port 1 / EA 4-Way */
    static const u16 tap2[4] = { JOY_1, JOY_2, JOY_6, JOY_7 };   /* pad on port 1, Team Player on port 2 */
    /* re-detects what is plugged in; not in a link game: port 2 holds the cable, and the detection drives
       every line of it for a moment (the pads on port 1 are as they were found at power-on) */
    const bool cable = netplay || link_md_active();
    if (!cable) JOY_init();
    const u8 t1 = JOY_getPortType(PORT_1), t2 = cable ? 0xFF : JOY_getPortType(PORT_2);   /* 0xFF: neither a pad nor a multitap */
    const u16 *tap = NULL;
    tap_kind = TAP_NONE;
    if (t1 == PORT_TYPE_EA4WAYPLAY) { JOY_setSupport(PORT_1, JOY_SUPPORT_EA4WAYPLAY); tap = tap1; tap_kind = TAP_EA4; }
    else if (t1 == PORT_TYPE_TEAMPLAYER) { JOY_setSupport(PORT_1, JOY_SUPPORT_TEAMPLAYER); tap = tap1; tap_kind = TAP_TP1; }
    else if (t2 == PORT_TYPE_TEAMPLAYER) { JOY_setSupport(PORT_2, JOY_SUPPORT_TEAMPLAYER); tap = tap2; tap_kind = TAP_TP2; }
    const bool pad2 = (t2 == PORT_TYPE_PAD);
    pad_setup = tap ? 2 : pad2 ? 1 : 0;
    const int n = game_seats(&game);
    int humans = 0;
    for (int i = 0; i < n; i++) if (!game_seat_cpu(&game, i) && (!netplay || net_seat_local(&md_net, i))) humans++;
    int h = 0;
    for (int i = 0; i < GM_MAX_PLAYERS; i++) {
        seat_joy[i] = JOY_1;
        if (i >= n || game_seat_cpu(&game, i) || (netplay && !net_seat_local(&md_net, i))) continue;
        if (tap) seat_joy[i] = tap[h & 3];
        else if (pad2) seat_joy[i] = (humans == 2 ? h == 1 : h >= 2) ? JOY_2 : JOY_1;
        h++;
    }
}

static u16 read_joy(u16 j);
static void pause_draw(void);                      /* the pause menu (further down) */
static u16 pause_serial;                           /* bumped every time the pause menu opens */
static u8 pause_items(u8 *it);
static u16 shooter_joy = JOY_1, pause_joy = JOY_1;  /* the pad in play; the pad that opened the pause */
static u8 other_held;                              /* Start held on any other player's pad (frames) */
static bool other_tap;                             /* ... and pressed this frame */
static u16 other_who;
static u16 read_pad(void)
{
    if (app == APP_SETUP) return read_joy(JOY_1);
    if (paused) {                                  /* whoever paused, or pad 1 - or anyone else at the table, who takes it */
        static u16 tk_prev[8];                     /* over with a press (that press only takes over: game_frame */
        static u16 tk_pause;                       /* swallows it when the pad changes) */
        if (tk_pause != pause_serial) {            /* a new pause: buttons already held don't count */
            tk_pause = pause_serial;
            for (u16 x = 0; x < 8; x++) tk_prev[x] = read_joy(x);
        }
        if (pm_page == PM_NONE && !pause_confirm) {
            for (int i = -1; i < GM_MAX_PLAYERS; i++) {
                const u16 x = i < 0 ? JOY_1 : seat_joy[i];
                if (i >= 0 && (i >= game_seats(&game) || game_seat_cpu(&game, i) || (netplay && !net_seat_local(&md_net, i)))) continue;
                if (x >= 8) continue;
                const u16 b = read_joy(x), pr = b & ~tk_prev[x];
                tk_prev[x] = b;
                if (pr && x != pause_joy && x != JOY_1) {
                    pause_joy = x;
                    u8 it[8];                       /* (PI_MAX items, defined further down) */
                    const u8 n = pause_items(it);
                    if (pause_row >= n) pause_row = (u8)(n - 1);
                    pause_draw();
                }
            }
        }
        return read_joy(pause_joy) | read_joy(JOY_1);
    }
    const int cur = game_current(&game);
    const u16 j = (cur >= 0 && cur < GM_MAX_PLAYERS && !game_seat_cpu(&game, cur)) ? seat_joy[cur] : JOY_1;
    shooter_joy = j;
    u16 p = read_joy(j);
    if (j != JOY_1 && game_phase(&game) == PHASE_FRAME_OVER) p |= read_joy(JOY_1);
    /* every other pad at the table (pad 1 too) can pause: a hold, or a tap when Start has no other use */
    static bool other_prev;
    bool os = FALSE;
    u16 seen = (u16)(1u << j);
    for (int i = -1; i < GM_MAX_PLAYERS; i++) {
        const u16 x = i < 0 ? JOY_1 : seat_joy[i];
        if (i >= 0 && (i >= game_seats(&game) || game_seat_cpu(&game, i))) continue;
        if (seen & (1u << x)) continue;
        seen |= (u16)(1u << x);
        if (read_joy(x) & K_START) { os = TRUE; other_who = x; }
    }
    other_tap = os && !other_prev; other_prev = os;
    other_held = os ? (other_held < 255 ? other_held + 1 : 255) : 0;
    return p;
}

static u16 read_joy(u16 j)
{
    u16 joy = JOY_readJoypad(j);
    u16 p = 0;
    if (joy & BUTTON_UP)    p |= K_UP;
    if (joy & BUTTON_DOWN)  p |= K_DOWN;
    if (joy & BUTTON_LEFT)  p |= K_LEFT;
    if (joy & BUTTON_RIGHT) p |= K_RIGHT;
    if (joy & BUTTON_A)     p |= K_A;
    if (joy & BUTTON_B)     p |= K_B;
    if (joy & BUTTON_C)     p |= K_C;
    if (joy & BUTTON_START) p |= K_START;
    if (joy & BUTTON_X)     p |= K_X;                 /* only a 6-button pad ever sets these */
    if (joy & BUTTON_Y)     p |= K_Y;
    if (joy & BUTTON_Z)     p |= K_Z;
    if (joy & BUTTON_MODE)  p |= K_MODE;
    return p;
}

/* a 6-button pad (SGDK detects it on its own): X / Y / Z / MODE get jobs and C becomes "next ball" */
static bool pad6(u16 j) { return JOY_getJoypadType(j) == JOY_TYPE_PAD6; }

static void begin_visit(void)
{
    fine_aim = FALSE;
    remote_kind = RW_NONE; remote_call = remote_pocket = -1;
    aim_sent_frames = 0xFF; aim_last_n = 0;
    placement_dirty();
    if (game_phase(&game) == PHASE_PLACE_CUE) cursor_reset();
    auto_aim();
    cpu_state = CPU_BEGIN;
    cpu_timer = 0;
}

/* the save in a seat, or -1: a person's save in a person's seat, a CPU save in a CPU seat */
static int8_t seat_save(int p)
{
    if (p < 0 || p >= GM_MAX_PLAYERS || p >= game_seats(&game)) return -1;
    if (netplay && !net_seat_local(&md_net, p)) return -1;        /* the other console's: its own stats */
    u8 s = netplay ? md_net.seat[p].save : demo ? demo_g.seat[p] :
           tourney.playing ? (p < 2 ? tn_seat[p] : 0xFF) :
           p < GM_LOCAL_PLAYERS ? save.seat_profile[p] : 0xFF;
    if (s >= NUM_PROFILES || !save.prof[s].used) return -1;
    return (save.prof[s].kind == PK_CPU) == (bool)game_seat_cpu(&game, p) ? (int8_t)s : -1;
}

/* seat labels: save names (short ones when there are more than two seats), P1.., CPU */
static void set_names(void)
{
    const int n = game_seats(&game);
    int cpus = 0;
    for (int p = 0; p < n; p++) cpus += game_seat_cpu(&game, p);
    for (int p = 0; p < GM_MAX_PLAYERS; p++) {
        char *o = seat_name[p];
        const int8_t sv = seat_save(p);
        const u8 prof = sv < 0 ? 0xFF : (u8)sv;
        if (netplay && p < n && md_net.seat[p].name[0] != ' ' && md_net.seat[p].name[0]) {   /* a save's name from the lobby */
            u8 len = n <= 2 ? NAME_LEN : 4;
            while (len && (md_net.seat[p].name[len - 1] == ' ' || !md_net.seat[p].name[len - 1])) len--;
            for (u8 i = 0; i < len; i++) o[i] = md_net.seat[p].name[i];
            o[len] = 0;
        } else if (sv < 0 && p < n && game_seat_cpu(&game, p)) snprintf(o, NAME_LEN + 1, cpus > 1 ? "CPU%d" : "CPU", p + 1);
        else if (sv >= 0) {
            u8 len = n <= 2 ? NAME_LEN : 4;
            while (len && save.prof[prof].name[len - 1] == ' ') len--;
            for (u8 i = 0; i < len; i++) o[i] = save.prof[prof].name[i];
            o[len] = 0;
        } else snprintf(o, NAME_LEN + 1, "P%d", p + 1);
    }
}

static void new_frame(void)
{
    msg_held = FALSE;
    game_new_frame(&game, &table, breaker);
    int8_t sp[GM_MAX_PLAYERS];
    for (int i = 0; i < GM_MAX_PLAYERS; i++) sp[i] = seat_save(i);
    stats_game_begin(&sctx, &game, sp);
    sctx.link = netplay;                               /* counted on the stats pages' LINK row */
    if (demo)                                          /* kept so an unfinished demo game can be forgotten */
        for (int i = 0; i < GM_MAX_PLAYERS; i++) if (sp[i] >= 0) memcpy(&demo_snap[i], &save.prof[sp[i]], sizeof(profile_t));
    begin_visit();
    char b[41];
    snprintf(b, sizeof(b), " %s - %s TO BREAK", game_mode_name(game.cfg.mode), names[breaker]);
    set_msg(b);
}

/* the mode and its options come from the title screen's menu (save.cfg[save.mode]), or from the demo */
static void start_match(void)
{
    app = APP_PLAY;
    paused = FALSE; start_held = 0;
    idle_frames = 0;
    game_config_t net_cfg;
    if (netplay) net_game_config(&md_net, &net_cfg);  /* the host's mode and rules, CPU seats marked */
    else if (tourney.playing && tn_current_match(&tourney)) {   /* a tournament match: its mode's rules, 2 seats */
        const tn_match_t *m = tn_current_match(&tourney);
        net_cfg = save.cfg[tourney.mode];
        net_cfg.mode = tourney.mode;
        net_cfg.players = 2;
        tn_seat[0] = tourney.ent[m->a]; tn_seat[1] = tourney.ent[m->b];
        net_cfg.cpu_mask = (u8)((save.prof[tn_seat[0]].kind == PK_CPU ? 1 : 0) | (save.prof[tn_seat[1]].kind == PK_CPU ? 2 : 0));
        tn_match_over = FALSE;
    } else tourney.playing = FALSE;
    game_init(&game, netplay || tourney.playing ? &net_cfg : demo ? &demo_g.cfg : &save.cfg[save.mode]);
    for (int p = 0; p < GM_MAX_PLAYERS; p++) {         /* a CPU save plays at its own level */
        const int8_t s = seat_save(p);
        if (s >= 0 && save.prof[s].kind == PK_CPU) game.cpu_seat_level[p] = (int8_t)save.prof[s].cpu_level;
        if (demo && demo_g.level[p] >= 0) game.cpu_seat_level[p] = demo_g.level[p];   /* made-up CPUs too */
        if (netplay && p < md_net.n && md_net.seat[p].cpu) game.cpu_seat_level[p] = (int8_t)md_net.seat[p].level;   /* the same on both */
    }
    load_graphics();                                   /* back from the title's VDP setup */
    looks_apply();                                     /* the reward items' table and carpet (if any) */
    music_game();
    detect_pads();
    memset(&hud_key_prev, 0xFF, sizeof hud_key_prev);
    table_clear(&table);
    breaker = 0;
    set_names();
    for (u8 i = 0; i < NUM_BALLS; i++) { prev_on[i] = 0; pot_anim[i] = 0; }
    hud_clear();
    for (u16 y = 0; y < 28; y++) for (u16 x = 0; x < 40; x++) icon_cache[y][x] = BLANK_ATTR;
    net_over = FALSE; net_wait = 0; net_catch_up = 0;
    new_frame();
#ifdef NP_LINKDBG
    if (netplay) ld_clear();
#endif
    if (netplay) net_settle(&md_net, net_hash(&game, &table, breaker));   /* action 0: the first rack */
}

/* a link game that is over because the other console went: with nobody at this one either, its message used to
 * stay until a button was pressed, so the menu and the idle demo never came back. TRUE after a minute untouched. */
#define ALONE_SECONDS 60
static u32 alone_frames;
static u32 demo_secs(u16 s);
static bool left_alone(void)
{
    if (read_joy(JOY_ALL)) { alone_frames = 0; return FALSE; }
    return ++alone_frames >= demo_secs(ALONE_SECONDS);
}

#ifdef NP_LINKDBG
static void dbg_report(bool st);
#endif
static void back_to_title(void)
{
#ifdef NP_LINKDBG
    if (netplay && net_over && alone_frames < demo_secs(ALONE_SECONDS)) { net_close(&md_net); dbg_report(FALSE); }   /* (left alone: later, from LINK TEST) */
#endif
    /* unfinished: an abandoned game - unless the other console quit or the link was lost (not counted) */
    if (game_phase(&game) != PHASE_FRAME_OVER && !net_over) stats_game_abandon(&save, &sctx, &game);
    save_write(&save);
    if (netplay) {                                     /* tell the other console, then let the link go */
        if (!net_over) {
            if (game_phase(&game) == PHASE_FRAME_OVER) net_send_quit_done(&md_net);   /* the game counts */
            else net_send_quit(&md_net);
            for (u16 k = 0; k < 120 && link_connected(&md_link) && (md_net.qn || !link_can_send(&md_link)); k++) {
                net_frame(&md_net); link_md_vblank();   /* at most 2 seconds */
            }
            /* acked = in the other console's link buffer; keep the link up a few frames more so its game reads
               the QUIT (and says the right thing) before the link goes */
            for (u16 k = 0; k < 10 && link_connected(&md_link); k++) { net_frame(&md_net); link_md_vblank(); }
        }
        net_close(&md_net); link_md_close();
        netplay = FALSE; net_over = FALSE;
    }
    app = APP_SETUP;                                  /* a tournament game: title_enter shows its table (a game */
    idle_frames = 0;                                  /* left unfinished is not a result: the match carries on) */
    title_enter();
    tourney.playing = FALSE;
    music_title();
    set_msg("");
}

/* ---- the idle demo ---- */
#ifdef NP_LINKDBG
static void st_pick(void);
#endif
static u32 demo_secs(u16 s) { return (u32)s * (SYS_isPAL() ? 50 : 60); }

/* an unfinished demo game leaves no trace: the CPU saves at the table go back to how they were when
 * it began (nothing of it has been written: the demo only writes the save when a game is finished) */
static void demo_forget(void)
{
    if (game_phase(&game) == PHASE_FRAME_OVER) return;   /* finished: its statistics are kept (and saved) */
    for (int i = 0; i < GM_MAX_PLAYERS; i++)
        if (sctx.profile[i] >= 0) memcpy(&save.prof[sctx.profile[i]], &demo_snap[i], sizeof(profile_t));
}

/* a finished demo game is saved only when a real (CPU) save played in it: made-up CPUs leave nothing */
static void demo_save(void)
{
    for (int i = 0; i < GM_MAX_PLAYERS; i++) if (sctx.profile[i] >= 0) { save_write(&save); return; }
}

static void demo_next(void)                            /* a new random game */
{
#ifdef NP_LINKDBG
    if (stress) st_pick(); else
#endif
    demo_pick(&save, &demo_rng, demo_last_mode, &demo_g);
    demo_last_mode = (s8)demo_g.cfg.mode;
    demo_frames = 0; demo_wait = 0;
    start_match();
}

static void demo_begin(void)
{
    demo = TRUE;
    demo_rng ^= (u32)vtimer * 2654435761u + anim_tick;
    demo_prev_any = read_joy(JOY_ALL);
    demo_last_mode = -1;
    demo_next();
}

/* any button on any pad: back to the title screen (not an abandoned game) */
static void demo_end(void)
{
    demo_forget();
    if (game_phase(&game) == PHASE_FRAME_OVER) demo_save();   /* a finished demo game's statistics */
    demo = FALSE;
    paused = FALSE; start_held = 0;
    app = APP_SETUP;
    idle_frames = 0;
    title_enter();
    music_title();
    set_msg("");
}

/* after the CPU's turn each frame: the next game once the result has been shown, and a cut-off for a
 * game that goes on and on (dropped without statistics) */
static void demo_tick(void)
{
    if (game_phase(&game) == PHASE_FRAME_OVER) {
        if (++demo_wait >= demo_secs(DEMO_RESULT_SECONDS)) { demo_save(); demo_next(); }   /* its stats */
    } else if (++demo_frames >= demo_secs(DEMO_GAME_MAX_SECONDS)) {
        demo_forget();
        demo_next();
    }
}

/* ---- cut-throat group choice: the options on the message row ---- */
static void show_choice(void)
{
    static const char *const gn[4] = { "", "REDS", "YELLOWS", "BLUES" };
    const u8 m = game_choice_mask(&game, &table);
    char b[41], part[16];
    snprintf(b, sizeof(b), " CHOOSE:");
    for (u8 grp = 1; grp <= 3; grp++) {
        if (!(m & (1u << grp))) continue;
        u8 left = 0;
        for (u8 id = 1; id < NUM_BALLS; id++) if ((game_group_balls(grp) & (1u << id)) && table.balls[id].state == BALL_ON_TABLE) left++;
        snprintf(part, sizeof(part), grp == choose_sel ? " <%s:%d>" : "  %s:%d ", gn[grp], left);
        u16 l = 0; while (b[l]) l++;
        for (u16 i = 0; part[i] && l < sizeof(b) - 1; i++) b[l++] = part[i];
        b[l] = 0;
    }
    set_msg(b);
}

static u8 msg_hold;                                        /* frames a choice message stays before CPU THINKING */

static void chose_group(u8 grp)
{
    static const char *const gn[4] = { "", "REDS", "YELLOWS", "BLUES" };
    const int seat = game_choose_seat(&game);
    game_choose(&game, &table, grp);
    char b[41];
    if (game_phase(&game) == PHASE_FRAME_OVER) { shot_message(); return; }
    snprintf(b, sizeof(b), " %s TAKES %s - %s TO PLAY", names[seat], gn[grp], names[game_current(&game)]);
    set_msg(b);
    msg_hold = 60;
    begin_visit();
}

/* ---- the moves that change the game: made here (a pad or the CPU), sent to the other console in a
 * link game, and applied the same way when they come from it (net_apply). After each one has settled
 * (a shot: when the balls stop) both consoles send a checksum (src/net.h). ---- */
static void net_settle_now(void) { if (netplay) net_settle(&md_net, net_hash(&game, &table, breaker)); }

static void net_send(u8 kind, s8 called, s8 callp, u8 flag, fx a, fx b, fx c, fx d, fx e)
{
    if (!netplay) return;
    net_act_t m;
    m.kind = kind; m.called = called; m.call_pocket = callp; m.flag = flag;
    m.a = a; m.b = b; m.c = c; m.d = d; m.e = e;
    net_act(&md_net, &m);
}

static bool act_place(fx x, fx y)
{
    if (!game_place_cue(&game, &table, x, y)) return FALSE;
    net_send(NA_PLACE, -1, -1, 0, x, y, 0, 0, 0);
    net_settle_now();
    return TRUE;
}

static bool act_shot(fx dx, fx dy, fx pwr, fx side, fx top, int call, bool push, int callp, u8 el)
{
    if (el > CURL_LEVELS) el = CURL_LEVELS;
    if (game_needs_call(&game)) game_set_call_pocket(&game, callp);
    if (!game_take_shot(&game, &table, dx, dy, pwr, side, top, call, push)) return FALSE;
    table_shot_curl(&table, elev_fx(el));                       /* level cue (0): nothing changes */
    net_send(NA_SHOT, (s8)call, (s8)callp, (u8)((push ? 1 : 0) | (el << 1)), dx, dy, pwr, side, top);   /* settles when the balls stop */
    return TRUE;
}

static void act_decide(bool play_on)
{
    game_decide(&game, play_on);
    net_send(NA_DECIDE, -1, -1, play_on, 0, 0, 0, 0, 0);
    net_settle_now();
}

static void act_choose(u8 grp)
{
    chose_group(grp);
    net_send(NA_CHOOSE, -1, -1, grp, 0, 0, 0, 0, 0);
    net_settle_now();
}

static void act_next(void)
{
    save_write(&save);                                 /* the game just finished (see stats_after_shot) */
    breaker = (u8)((breaker + 1) % game_seats(&game));   /* players take turns to break */
    new_frame();
    net_send(NA_NEXT, -1, -1, 0, 0, 0, 0, 0, 0);
    net_settle_now();
}

/* the other console's move: the same calls, nothing sent back */
static void net_apply(const net_act_t *a)
{
    const bool keep = netplay;
    netplay = FALSE;                                   /* so the act_* calls don't send it again */
    switch (a->kind) {
    case NA_PLACE:  if (act_place(a->a, a->b)) auto_aim(); break;
    case NA_SHOT:
        if (act_shot(a->a, a->b, a->c, a->d, a->e, a->called, a->flag & 1, a->call_pocket, (u8)(a->flag >> 1))) {
            set_msg((a->flag & 1) ? " PUSH-OUT" : ""); sfx_cue(a->c);
            if (cue_out < CUE_GONE) cue_strike = CUE_JAB;      /* the other console's CPU: its cue was on show */
        }
        break;
    case NA_DECIDE:
        act_decide(a->flag);
        if (a->flag) { set_msg(""); begin_visit(); }
        else { char b[41]; snprintf(b, sizeof(b), " PASSED BACK - %s TO PLAY", names[game_current(&game)]); set_msg(b); begin_visit(); }
        break;
    case NA_CHOOSE: act_choose(a->flag); break;
    case NA_NEXT:   act_next(); break;
    default: break;
    }
    netplay = keep;
    if (a->kind != NA_SHOT || game_phase(&game) != PHASE_MOVING) net_settle_now();   /* a shot settles when it stops */
}

/* ---- pause menu: RESUME / QUIT TO MENU (with a confirm), drawn over the table on BG_A in the HUD's
 * colours and restored from the table image when it closes. Opened by holding START (half a second) at
 * any time, or by a tap of START when it has no other use (balls rolling, CPU's turn, ball in hand, a
 * decision). The game, the CPU and the physics are frozen while it is open. */

static void pause_text(u16 x, u16 y, const char *t, bool hi)
{
    VDP_drawTextEx(BG_A, t, TILE_ATTR_FULL(hi ? PAL3 : PAL2, TRUE, FALSE, FALSE, 0), x, y, CPU);
}

/* ---- the pause panels' finish: a framed, textured panel on BG_B (the table on BG_A is opened up over
 * it, so the text sits on the panel), a header band, a highlight bar under the selected item with a
 * glint sweeping along it, and sparkles twinkling around the gold frame. The frame is one cell outside
 * the panel's text area. All in the HUD's palette (PAL2): 1 slate, 2 black, 7 gold, 8 orange,
 * 11 navy, 12 lavender, 13 cream, 14 pale lavender, 15 white. ---- */

static u16 panel_x, panel_y, panel_w, panel_h;      /* the open panel's text area (the frame is outside it) */

/* a panel: the frame and textured fill on BG_B, BG_A opened up (transparent) over the whole of it */
static void panel_draw(u16 x, u16 y, u16 w, u16 h)
{
    static u16 row[40];
    panel_x = x; panel_y = y; panel_w = w; panel_h = h;
    const u16 x0 = x - 1, y0 = y - 1, x1 = x + w, y1 = y + h;
    for (u16 yy = y0; yy <= y1; yy++) {
        for (u16 xx = x0; xx <= x1; xx++) {
            const bool l = xx == x0, r = xx == x1, t = yy == y0, b = yy == y1;
            u16 a;
            if ((l || r) && (t || b)) a = PANEL_ATTR(PT_CORNER, b, r);
            else if (t || b) a = PANEL_ATTR(PT_EDGE, b, FALSE);
            else if (l || r) a = PANEL_ATTR(PT_SIDE, FALSE, r);
            else a = PANEL_ATTR(PT_FILL, FALSE, FALSE);
            row[xx - x0] = a;
        }
        VDP_setTileMapDataRow(BG_B, row, yy, x0, (u16)(x1 - x0 + 1), CPU);
    }
    VDP_fillTileMapRect(BG_A, TILE_ATTR_FULL(PAL2, TRUE, FALSE, FALSE, 0), x0, y0, (u16)(w + 2), (u16)(h + 2));
}

/* a band across the panel's text area on BG_B (the header, the selected item's bar, a separator) */
static void panel_band(u16 y, u16 t)
{
    VDP_fillTileMapRect(BG_B, PANEL_ATTR(t, FALSE, FALSE), panel_x, y, panel_w, 1);
}

/* the panel goes: the table back on BG_A, BG_B blank again */
static void panel_clear(u16 x, u16 y, u16 w, u16 h)
{
    table_bg(x - 1, y - 1, (u16)(w + 2), (u16)(h + 2));
    VDP_fillTileMapRect(BG_B, BLANK_ATTR, x - 1, y - 1, (u16)(w + 2), (u16)(h + 2));
}

/* sparkles round the frame (sprites, in front of everything): each lives 24 frames - a point, a cross,
 * a star, a cross, a point - then waits and comes back somewhere else on the frame */
#define SPARKS 3
static u16 spark_pos[SPARKS];
static u16 spark_seed = 0x2F1D;
static void panel_sparkles(void)
{
    static const u8 shape[8] = { 0, 1, 2, 2, 1, 0, 0xFF, 0xFF };   /* 3 frames each */
    const u16 pw = (u16)((panel_w + 2) * 8), ph = (u16)((panel_h + 2) * 8), per = (u16)(2 * (pw + ph));
    for (u8 k = 0; k < SPARKS; k++) {
        const u16 age = (u16)((anim_tick + k * 8) % 24);
        if (age == 0) { spark_seed = (u16)(spark_seed * 25173u + 13849u); spark_pos[k] = (u16)(spark_seed % per); }
        const u8 f = shape[age / 3];
        if (f == 0xFF || spr_n >= 80) continue;
        u16 p = spark_pos[k];
        s16 sx, sy;                                    /* a point on the frame's gold line (3 px in) */
        if (p < pw) { sx = (s16)p; sy = 2; }
        else if ((p -= pw) < ph) { sx = (s16)(pw - 3); sy = (s16)p; }
        else if ((p -= ph) < pw) { sx = (s16)(pw - p); sy = (s16)(ph - 3); }
        else { p -= pw; sx = 2; sy = (s16)(ph - p); }
        sx += (s16)((panel_x - 1) * 8 - 3); sy += (s16)((panel_y - 1) * 8 - 3);   /* the star's centre on it */
        VDPSprite *sp = &vdpSpriteCache[spr_n];
        sp->y = (u16)(sy + 0x80);
        sp->size_link = (u16)((SPRITE_SIZE(1, 1) << 8) | (spr_n + 1));
        sp->attribut = TILE_ATTR_FULL(PAL2, TRUE, FALSE, FALSE, tile_panel + PT_SPARK0 + f);
        sp->x = (u16)(sx + 0x80);
        spr_n++;
    }
}

/* the selected item's glint: its letters in the glowing colour (PAL3 15), a 3-letter band of white
 * sweeping along them (as the title's important lines do); redrawn every other frame */
static char glint_text[24];
static u16 glint_x, glint_y;
static void glint_set(u16 x, u16 y, const char *t)
{
    glint_x = x; glint_y = y;
    u8 i = 0; while (t[i] && i < sizeof glint_text - 1) { glint_text[i] = t[i]; i++; }
    glint_text[i] = 0;
}
static void glint_tick(void)
{
    if (!glint_text[0] || (anim_tick & 1)) return;
    s16 n = 0; while (glint_text[n]) n++;
    const s16 at = (s16)(((anim_tick >> 1) % (n + 40)) - 3);   /* across, then a rest */
    pause_text(glint_x, glint_y, glint_text, TRUE);              /* the whole item glowing ... */
    s16 a = at < 0 ? 0 : at, b = at + 3 > n ? n : at + 3;
    if (a >= b) return;
    char band[4]; u8 k = 0;
    for (s16 i = a; i < b; i++) band[k++] = glint_text[i];
    band[k] = 0;
    pause_text((u16)(glint_x + a), glint_y, band, FALSE);        /* ... and the band in white */
}

/* the pause menu's items: MUSIC only when player 1's pad opened it */
enum { PI_RESUME, PI_CONTROLS, PI_PLAYERS, PI_MUSIC, PI_QUIT, PI_MINI };
#define PI_MAX 6
static u8 pause_items(u8 *it)
{
    u8 n = 0;
    it[n++] = PI_RESUME;
    it[n++] = PI_CONTROLS;
    it[n++] = PI_PLAYERS;
    if (pause_joy == JOY_1) it[n++] = PI_MUSIC;
    it[n++] = PI_MINI;
    it[n++] = PI_QUIT;
    return n;
}

static const char *pause_note;          /* a line for the pause panel's foot (cleared when it opens) */
static void pause_draw(void)
{
    char l[PW + 1];
    panel_draw(PX, PY, PW, PH);
    panel_band(PY, PT_HEAD);                          /* PAUSED / QUIT THIS GAME? */
    panel_band(PY + 2, PT_SEP);
    char h[PW + 1];
    snprintf(h, sizeof h, "%s", pause_confirm ? "QUIT THIS GAME?" : "PAUSED");
    u16 hl = 0; while (h[hl]) hl++;
    pause_text((u16)(PX + (PW - hl) / 2), PY, h, TRUE);
    snprintf(h, sizeof h, "%s", game_mode_name(game.cfg.mode));
    hl = 0; while (h[hl]) hl++;
    pause_text((u16)(PX + (PW - hl) / 2), PY + 1, h, FALSE);
    static const char *const names_main[PI_MAX] = { "RESUME", "CONTROLS", "PLAYERS", "MUSIC", "QUIT TO MENU", "MINI GAMES" };
    static const char *const names_conf[2] = { "NO, KEEP PLAYING", "YES, QUIT" };
    u8 it[PI_MAX];
    const u8 n = pause_confirm ? 2 : pause_items(it);
    for (u8 r = 0; r < n; r++) {
        const u16 y = (u16)(PY + 4 + r);
        snprintf(l, sizeof l, "%c%s", pause_row == r ? '>' : ' ', pause_confirm ? names_conf[r] : names_main[it[r]]);
        if (pause_row == r) { panel_band(y, PT_SEL); glint_set(PX + 2, y, l); }
        pause_text(PX + 2, y, l, pause_row == r);
    }
    pause_text(PX + 1, PY + 10, pause_confirm ? "STATS: ABANDONED" : pause_note ? pause_note : netplay ? "BOTH CONSOLES WAIT" : "", FALSE);
}

/* ---- the pause menu's MUSIC pages (player 1): the title's OPTIONS > MUSIC, in a bigger panel ---- */
#define MX 5
#define MY 6
#define MW 30
#define MH 15
#define M_LIST 9                                   /* song rows on the genre page */
static u8 pm_row, pm_genre, pm_top, pm_now;
static bool pm_dirty;                              /* a setting changed: written to the save on the way out */

static void pm_restore(void)
{
    panel_clear(MX, MY, MW, MH);
}

static u8 pm_songs_on(u8 g, u8 *total)             /* g = 0xFF: the whole library */
{
    static u8 ids[MUS_LIB_MAX];
    if (g == 0xFF) {
        u8 on = 0, n = 0, t;
        for (u8 k = 0; k < lib_genres(); k++) { on += pm_songs_on(k, &t); n += t; }
        if (total) *total = n;
        return on;
    }
    const u8 n = lib_in_genre(g, ids);
    u8 on = 0;
    for (u8 i = 0; i < n; i++) on += lib_on(ids[i]);
    if (total) *total = n;
    return on;
}

static void pm_centre(u16 y, const char *t, bool hi)
{
    u16 n = 0; while (t[n]) n++;
    pause_text((u16)(MX + (MW - n) / 2), y, t, hi);
}

/* a pad's name as the PLAYERS page shows it: PAD 1/2, or the multitap's pad, and 6-BUTTON if it is one */
static void joy_name(u16 j, char *o, u16 n)
{
    static const u16 tap1[4] = { JOY_1, JOY_3, JOY_4, JOY_5 }, tap2[4] = { JOY_1, JOY_2, JOY_6, JOY_7 };
    const char *six = pad6(j) ? ", 6-BUTTON" : "";
    int k = -1;
    const u16 *tap = tap_kind == TAP_TP2 ? tap2 : tap1;
    if (tap_kind != TAP_NONE) for (int i = 0; i < 4; i++) if (tap[i] == j) k = i;
    if (tap_kind == TAP_NONE || k < 0 || (tap_kind == TAP_TP2 && k == 0)) snprintf(o, n, "PAD %d%s", j == JOY_2 ? 2 : 1, six);
    else if (tap_kind == TAP_EA4) snprintf(o, n, "4-WAY PAD %d%s", k + 1, six);
    else snprintf(o, n, "TEAM PLAYER %c%s", 'A' + (tap_kind == TAP_TP2 ? k - 1 : k), six);
}

static void pad_name(int p, char *o, u16 n)
{
    if (netplay && !net_seat_local(&md_net, p)) snprintf(o, n, "OTHER CONSOLE");
    else if (game_seat_cpu(&game, p)) snprintf(o, n, "COMPUTER");
    else joy_name(seat_joy[p], o, n);
}

static void pm_draw(void)
{
    char l[MW + 1], v[16];
    const music_cfg_t *m = &save.mus;
    glint_text[0] = 0;                                 /* (the music pages draw their own selection) */
    panel_draw(MX, MY, MW, MH);
    panel_band(MY, PT_HEAD);
    panel_band(MY + 1, PT_SEP);
    panel_band(MY + MH - 3, PT_SEP);
    (void)l;
    pm_now = music_now();
    if (pm_page == PM_CONTROLS) {
        /* every control, which the HUD no longer lists: buttons in PAL0 (the panels' trim colour) */
        static const char *const ctl[2][10][2] = { {
            { "L/R", "AIM" }, { "U/D", "POWER" }, { "A", "FINE AIM, THEN SHOOT" }, { "TAP B", "BACK FROM FINE AIM" },
            { "B+PAD", "SPIN" }, { "C+U/D", "RAISE CUE TO CURL" }, { "TAP ST", "NEXT BALL" }, { "HOLD ST", "PAUSE" },
            { "B+A", "PUSH-OUT" }, { "B+C", "CALL A POCKET" } }, {
            { "L/R", "AIM" }, { "U/D", "POWER" }, { "A", "FINE AIM, THEN SHOOT" }, { "B", "BACK FROM FINE AIM" },
            { "X+PAD", "SPIN" }, { "Y+U/D", "RAISE CUE TO CURL" }, { "C", "NEXT BALL" }, { "MODE", "PAUSE (OR HOLD START)" },
            { "Z+A", "PUSH-OUT" }, { "Z", "CALL A POCKET" } } };
        const u8 six = pad6(pause_joy) ? 1 : 0;      /* the layout of the pad that opened the menu */
        pm_centre(MY, six ? "CONTROLS - 6 BUTTON PAD" : "CONTROLS", TRUE);
        for (u8 r = 0; r < 10; r++) {
            VDP_drawTextEx(BG_A, ctl[six][r][0], TILE_ATTR_FULL(PAL0, TRUE, FALSE, FALSE, 0), MX + 1, MY + 2 + r, CPU);
            pause_text(MX + 9, (u16)(MY + 2 + r), ctl[six][r][1], FALSE);
        }
        pm_centre(MY + MH - 2, "B: BACK", FALSE);
        return;
    }
    if (pm_page == PM_PLAYERS) {
        /* who is on which pad: a seat's name, then its pad (or the computer / the other console) */
        pm_centre(MY, "PLAYERS", TRUE);
        const int n = game_seats(&game);
        for (int p = 0; p < n && p < GM_MAX_PLAYERS; p++) {
            char t[MW + 1], dev[24];
            if (n > 4) {                               /* 5-8 seats: one line each, name and pad */
                char nm[6];
                u16 k = 0;
                for (; k < 5 && names[p][k]; k++) nm[k] = names[p][k];
                for (; k < 5; k++) nm[k] = ' ';
                nm[5] = 0;
                pad_name(p, dev, sizeof dev);
                snprintf(t, sizeof t, "%c%s %s", game_current(&game) == p ? '>' : ' ', nm, dev);
                pause_text(MX + 1, (u16)(MY + 2 + p), t, game_current(&game) == p);
                continue;
            }
            snprintf(t, sizeof t, "%c%s", game_current(&game) == p ? '>' : ' ', names[p]);
            pause_text(MX + 2, (u16)(MY + 2 + p * 2), t, game_current(&game) == p);
            pad_name(p, dev, sizeof dev);
            VDP_drawTextEx(BG_A, dev, TILE_ATTR_FULL(PAL0, TRUE, FALSE, FALSE, 0), MX + 4, MY + 3 + p * 2, CPU);
        }
        char t[MW + 1], dev[24];
        joy_name(pause_joy, dev, sizeof dev);
        snprintf(t, sizeof t, "PAUSED FROM %s", dev);
        pm_centre(MY + 11, t, FALSE);
        pm_centre(MY + MH - 2, "B: BACK", FALSE);
        return;
    }
    if (pm_page == PM_MUSIC) {
        pm_centre(MY, "MUSIC", TRUE);
        for (u8 r = 0; r < 5; r++) {
            const char *label;
            switch (r) {
            case 0: label = "MUSIC";         snprintf(v, sizeof v, "%s", m->volume == MV_OFF ? "OFF" : "ON"); break;
            case 1: label = "SOUND EFFECTS"; snprintf(v, sizeof v, "%s", m->sfx == MV_OFF ? "OFF" : "ON"); break;
            case 2: label = "PLAY MODE";     snprintf(v, sizeof v, "%s", m->shuffle ? "RANDOM" : "SEQUENTIAL"); break;
            case 3: label = "PLAY TIMER";    snprintf(v, sizeof v, "%d MINUTE%s", m->timer, m->timer == 1 ? "" : "S"); break;
            default: { u8 t, on = pm_songs_on(0xFF, &t); label = "LIBRARY"; snprintf(v, sizeof v, "%d/%d ON", on, t); break; }
            }
            snprintf(l, sizeof l, " %c%-14s %-12s", pm_row == r ? '>' : ' ', label, v);
            pause_text(MX, (u16)(MY + 2 + r), l, pm_row == r);
        }
        pm_centre(MY + 8, "NOW PLAYING", FALSE);
        pm_centre(MY + 9, m->volume == MV_OFF ? "MUSIC OFF" : pm_now != 0xFF ? lib_name(pm_now) :
                          pm_songs_on(0xFF, 0) ? "" : "NO SONGS SWITCHED ON", TRUE);
        pm_centre(MY + MH - 2, pm_row == 4 ? "U/D SELECT  A OPEN LIBRARY" : "U/D SELECT  L/R CHANGE", FALSE);
    } else if (pm_page == PM_LIBRARY) {
        pm_centre(MY, "LIBRARY", TRUE);
        const u8 n = lib_genres();
        for (u8 g = 0; g < n && g < M_LIST; g++) {
            u8 t, on = pm_songs_on(g, &t);
            snprintf(v, sizeof v, "%d/%d ON", on, t);
            snprintf(l, sizeof l, " %c%c%-15s %-10s", pm_row == g ? '>' : ' ',   /* '*': the playing song's genre */
                     pm_now != 0xFF && lib_genre_of(pm_now) == g ? '*' : ' ', lib_genre_name(g), v);
            pause_text(MX, (u16)(MY + 2 + g), l, pm_row == g);
        }
        pm_centre(MY + MH - 2, pm_now != 0xFF ? "A OPEN GENRE  * NOW PLAYING" : "U/D SELECT  A OPEN GENRE", FALSE);
    } else {
        u8 ids[MUS_LIB_MAX];
        const u8 n = lib_in_genre(pm_genre, ids);
        if (pm_row < pm_top) pm_top = pm_row;
        if (pm_row >= pm_top + M_LIST) pm_top = (u8)(pm_row - M_LIST + 1);
        pm_centre(MY, lib_genre_name(pm_genre), TRUE);
        for (u8 r = 0; r < M_LIST; r++) {
            const u8 k = (u8)(pm_top + r);
            if (k >= n) break;
            snprintf(l, sizeof l, " %c%c%-20s %s", pm_row == k ? '>' : ' ', ids[k] == pm_now ? '*' : ' ',
                     lib_name(ids[k]), lib_on(ids[k]) ? "ON" : "OFF");
            pause_text(MX, (u16)(MY + 2 + r), l, pm_row == k);
        }
        pm_centre(MY + MH - 2, "A ON/OFF  C PLAY  * NOW PLAYING", FALSE);
    }
    pm_centre(MY + MH - 1, "B BACK  START RESUME", FALSE);
}

static void pm_open(void) { pm_page = PM_MUSIC; pm_row = 0; pm_dirty = FALSE; pm_draw(); }

static void pm_leave(void)                         /* back to the pause menu */
{
    pm_dirty = FALSE;                                  /* saved with the game, at its end (stats_after_shot) */
    pm_page = PM_NONE;
    pm_restore();
}

/* the music pages' pad: TRUE when START closed the whole pause menu (the caller resumes) */
static bool pm_input(u16 pressed)
{
    music_cfg_t *m = &save.mus;
    const s8 d = (pressed & K_RIGHT) ? 1 : (pressed & K_LEFT) ? -1 : 0;
    bool redraw = music_now() != pm_now;           /* a new song started: the name / '*' follow it */
    if (pressed & K_START) { pm_leave(); return TRUE; }
    if (pm_page == PM_MUSIC) {
        if (pressed & K_UP)   { pm_row = (u8)((pm_row + 4) % 5); sfx_ui(UI_MOVE); redraw = TRUE; }
        if (pressed & K_DOWN) { pm_row = (u8)((pm_row + 1) % 5); sfx_ui(UI_MOVE); redraw = TRUE; }
        if (d && pm_row < 4) {
            switch (pm_row) {
            case 0: m->volume = m->volume == MV_OFF ? MV_HIGH : MV_OFF; music_apply(); break;
            case 1: m->sfx = m->sfx == MV_OFF ? MV_HIGH : MV_OFF; break;
            case 2: m->shuffle = !m->shuffle; break;
            default: m->timer = (u8)(1 + (m->timer - 1 + 4 + d) % 4); break;
            }
            sfx_ui(UI_CHANGE); pm_dirty = TRUE; redraw = TRUE;
        }
        if (pm_row == 4 && (pressed & K_A)) { pm_page = PM_LIBRARY; pm_row = 0; sfx_ui(UI_SELECT); redraw = TRUE; }
        if (pressed & K_B) { sfx_ui(UI_MOVE); pm_leave(); pause_row = 3; pause_draw(); return FALSE; }
    } else if (pm_page == PM_LIBRARY) {
        const u8 n = lib_genres() < M_LIST ? lib_genres() : M_LIST;
        if (pressed & K_UP)   { pm_row = (u8)((pm_row + n - 1) % n); sfx_ui(UI_MOVE); redraw = TRUE; }
        if (pressed & K_DOWN) { pm_row = (u8)((pm_row + 1) % n); sfx_ui(UI_MOVE); redraw = TRUE; }
        if (pressed & K_A) { pm_genre = pm_row; pm_page = PM_GENRE; pm_row = 0; pm_top = 0; sfx_ui(UI_SELECT); redraw = TRUE; }
        if (pressed & K_B) { pm_page = PM_MUSIC; pm_row = 4; sfx_ui(UI_MOVE); redraw = TRUE; }
    } else {
        u8 ids[MUS_LIB_MAX];
        const u8 n = lib_in_genre(pm_genre, ids);
        if (n) {
            if (pressed & K_UP)   { pm_row = (u8)((pm_row + n - 1) % n); sfx_ui(UI_MOVE); redraw = TRUE; }
            if (pressed & K_DOWN) { pm_row = (u8)((pm_row + 1) % n); sfx_ui(UI_MOVE); redraw = TRUE; }
            if (d || (pressed & K_A)) { lib_toggle(ids[pm_row]); sfx_ui(UI_CHANGE); pm_dirty = TRUE; redraw = TRUE; }
            if (pressed & K_C) { music_play(ids[pm_row]); sfx_ui(UI_SELECT); redraw = TRUE; }
        }
        if (pressed & K_B) { pm_page = PM_LIBRARY; pm_row = pm_genre; sfx_ui(UI_MOVE); redraw = TRUE; }
    }
    if (redraw) pm_draw();
    return FALSE;
}

static void pause_close(void)
{
    if (pm_page != PM_NONE) pm_leave();            /* the music pages' bigger panel, and their settings saved */
    paused = FALSE; start_held = 0;
    if (netplay) net_send_pause(&md_net, FALSE);
    glint_text[0] = 0;
    panel_clear(PX, PY, PW, PH);
}

static bool mini_open(u16 joy);                    /* the pause menu's MINI GAMES (mini_md.inc) */

/* TRUE while the pause menu has the pad (the game is frozen this frame) */
static bool pause_input(u16 pad, u16 pressed)
{
    start_tap = FALSE;
    if (demo) return FALSE;                            /* the demo: any button goes back to the title */
    if (!paused) {
        const phase_t ph = game_phase(&game);
        if (ph == PHASE_FRAME_OVER) { start_held = 0; return FALSE; }
        const bool human_aim = ph == PHASE_AIM && !cpu_to_play() && !game_deciding(&game);
        if (pressed & K_START) start_armed = TRUE;
        start_tap = start_armed && !(pad & K_START) && start_held > 0 && start_held < PAUSE_HOLD && human_aim;
        if (!(pad & K_START)) start_armed = FALSE;
        if (pad & K_START) { if (start_held < 255) start_held++; } else start_held = 0;
        const bool by_other = other_held == PAUSE_HOLD || (!human_aim && other_tap);
        if (!by_other && !(start_held == PAUSE_HOLD || (!human_aim && (pressed & K_START)) || (pressed & K_MODE))) return FALSE;
        start_armed = FALSE; start_tap = FALSE;
        pause_joy = by_other ? other_who : shooter_joy;
        paused = TRUE; pause_confirm = 0; pause_row = 0; pause_note = 0; pause_serial++;
        if (netplay) net_send_pause(&md_net, TRUE);    /* the other console waits too */
        sfx_ui(UI_SELECT); pause_draw();
        return TRUE;
    }
    if (pressed & K_MODE) pressed |= K_START;          /* 6-button pads: MODE closes it, as START does */
    if (pm_page == PM_CONTROLS || pm_page == PM_PLAYERS) {   /* A / B back to the menu, START resumes */
        if (pressed & K_START) { sfx_ui(UI_MOVE); pause_close(); }
        else if (pressed & (K_A | K_B)) { sfx_ui(UI_MOVE); pause_row = pm_page == PM_CONTROLS ? 1 : 2; pm_leave(); pause_draw(); }
        return TRUE;
    }
    if (pm_page != PM_NONE) {                          /* player 1's music pages */
        if (pm_input(pressed)) { sfx_ui(UI_MOVE); pause_close(); }   /* START: straight back to the game */
        return TRUE;
    }
    bool redraw = FALSE;
    u8 it[PI_MAX];
    const u8 n = pause_confirm ? 2 : pause_items(it);
    if (pressed & K_UP)   { pause_row = (u8)((pause_row + n - 1) % n); sfx_ui(UI_MOVE); redraw = TRUE; }
    if (pressed & K_DOWN) { pause_row = (u8)((pause_row + 1) % n); sfx_ui(UI_MOVE); redraw = TRUE; }
    if (pressed & K_A) {
        if (!pause_confirm) {
            if (it[pause_row] == PI_RESUME) { sfx_ui(UI_SELECT); pause_close(); return TRUE; }
            if (it[pause_row] == PI_MUSIC)  { sfx_ui(UI_SELECT); pm_open(); return TRUE; }
            if (it[pause_row] == PI_CONTROLS) { sfx_ui(UI_SELECT); pm_page = PM_CONTROLS; pm_dirty = FALSE; pm_draw(); return TRUE; }
            if (it[pause_row] == PI_PLAYERS)  { sfx_ui(UI_SELECT); pm_page = PM_PLAYERS; pm_dirty = FALSE; pm_draw(); return TRUE; }
            if (it[pause_row] == PI_MINI) {
                if (mini_open(pause_joy)) { sfx_ui(UI_SELECT); return TRUE; }
                sfx_foul(); pause_note = "FINISH THE SHOT FIRST"; pause_draw(); return TRUE;
            }
            pause_confirm = 1; pause_row = 0; sfx_ui(UI_CHANGE); redraw = TRUE;
        } else if (pause_row == 1) {
            sfx_ui(UI_SELECT); paused = FALSE; start_held = 0; back_to_title(); return TRUE;
        } else { sfx_ui(UI_SELECT); pause_close(); return TRUE; }
    } else if (pressed & (K_B | K_START)) {
        sfx_ui(UI_MOVE);
        if (pause_confirm && (pressed & K_B)) { pause_confirm = 0; pause_row = (u8)(pause_items(it) - 1); redraw = TRUE; }
        else { pause_close(); return TRUE; }
    }
    if (redraw) pause_draw();
    return TRUE;
}

#include "mini_md.inc"                             /* the pause menu's MINI GAMES */

static void play_input(u16 pad, u16 pressed)
{
    held_bc = 0;
    if (demo) return;                                  /* the CPU plays every seat; demo_tick starts the next game */
    const phase_t ph = game_phase(&game);
    if (net_over) {                                    /* the other console quit / the link was lost */
        if (pressed & (K_A | K_C | K_START)) { sfx_ui(UI_SELECT); back_to_title(); }
        else if (left_alone()) back_to_title();       /* nobody there: the menu, and in time the demo */
        return;
    }
    if (ph == PHASE_FRAME_OVER) {
        if (tourney.playing && tn_match_over) {       /* TOURNAMENT: the match is decided - its table */
            if (pressed & (K_A | K_C | K_START)) { sfx_ui(UI_SELECT); back_to_title(); }
            return;
        }
        if (!over_agreed()) return;                   /* LINK PLAY: not until both consoles agree on the result */
        if (pressed & (K_A | K_START)) {
            if (netplay && !md_net.host) { set_msg(" THE HOST STARTS THE NEXT FRAME"); return; }
            if (netplay && !net_can_act(&md_net)) return;
            sfx_ui(UI_SELECT);
            act_next();
        } else if (pressed & K_C) { sfx_ui(UI_SELECT); back_to_title(); }
        return;
    }
    if (!actor_local() || cpu_to_play()) return;      /* the other console's seat, or our CPU's */
    if (netplay && !net_can_act(&md_net)) {           /* the other console hasn't caught up yet */
        if (++net_wait == 30) set_msg(" WAITING FOR THE OTHER CONSOLE...");
        return;
    }
    if (net_wait) { if (net_wait >= 30) set_msg(""); net_wait = 0; }
    if (game_choosing(&game)) {                           /* cut-throat: pick a group */
        const u8 m = game_choice_mask(&game, &table);
        if (!(m & (1u << choose_sel))) { choose_sel = 1; while (choose_sel < 3 && !(m & (1u << choose_sel))) choose_sel++; show_choice(); }
        if (pressed & (K_LEFT | K_RIGHT)) {
            for (u8 k = 0; k < 3; k++) {
                choose_sel = (u8)((pressed & K_RIGHT) ? choose_sel % 3 + 1 : (choose_sel + 1) % 3 + 1);
                if (m & (1u << choose_sel)) break;
            }
            sfx_ui(UI_MOVE); show_choice();
        }
        if (pressed & K_A) { sfx_ui(UI_SELECT); act_choose(choose_sel); }
        return;
    }
    if (game_deciding(&game)) {                            /* after a push-out or an uncalled ball */
        if (pressed & K_A) { act_decide(TRUE); sfx_ui(UI_SELECT); set_msg(""); begin_visit(); }
        else if (pressed & K_C) {
            act_decide(FALSE); sfx_ui(UI_CHANGE);
            char b[41]; snprintf(b, sizeof(b), " PASSED BACK - %s TO PLAY", names[game_current(&game)]); set_msg(b);
            begin_visit();
        }
        return;
    }

    if (ph == PHASE_PLACE_CUE) {
        fx step = FX_FROM_INT(1);
        if (pad & K_B) step = FX_ONE / 4;                  /* hold B for fine placement */
        else if (aim_hold > 15) step = FX_FROM_INT(2);
        if (pad & (K_UP | K_DOWN | K_LEFT | K_RIGHT)) { if (aim_hold < 255) aim_hold++; } else aim_hold = 0;
        if (pad & K_UP)    cur_y -= step;
        if (pad & K_DOWN)  cur_y += step;
        if (pad & K_LEFT)  cur_x -= step;
        if (pad & K_RIGHT) cur_x += step;
        game_clamp_place(&game, &cur_x, &cur_y);
        if (pressed & K_A) {
            if (act_place(cur_x, cur_y)) auto_aim();
            else set_msg(" CAN'T PLACE THE CUE BALL THERE");
        }
    } else if (ph == PHASE_AIM) {
        /* A: into fine aim, then the shot.  B held + d-pad: spin; a short tap of B on its own leaves fine aim.
         * C held + up/down: raise / lower the cue (curl).  START: a short tap picks the next ball (a long
         * hold pauses, see pause_input).  B + A: push-out, B + C: call another pocket. */
        /* 6-button pads: X held + d-pad = spin (as B), Y held + up/down = cue angle (C becomes "next ball"),
         * Z = call another pocket, or Z + A = push-out on the shot after the break, MODE = pause. B, B+A and
         * B+C still work as on a 3-button pad. */
        const bool six = pad6(shooter_joy);
        const u16 k_spin = K_B | K_X, k_lift = six ? K_Y : K_C;
        held_bc = (u8)(((pad & k_spin) ? 1 : 0) | ((pad & k_lift) ? 2 : 0));
        if (pressed & K_B) { b_armed = TRUE; b_hold = 0; }
        if (pad & K_B) { if (b_hold < 255) b_hold++; }
        if ((pad & k_spin) && !(pressed & K_A)) {                                /* spin: B + d-pad, aim stays put */
            if (pressed & K_UP)    spin_try(0, 1);
            if (pressed & K_DOWN)  spin_try(0, -1);
            if (pressed & K_LEFT)  spin_try(-1, 0);
            if (pressed & K_RIGHT) spin_try(1, 0);
            if (pressed & (K_UP | K_DOWN | K_LEFT | K_RIGHT)) b_armed = FALSE;
            aim_hold = 0;
        } else if (pad & k_lift) {                                               /* cue angle: C + up/down */
            if ((pressed & K_UP) && elev < CURL_LEVELS) { elev++; sfx_ui(UI_CHANGE); hud_serial++; }
            if ((pressed & K_DOWN) && elev > 0)         { elev--; sfx_ui(UI_CHANGE); hud_serial++; }
            aim_hold = 0; pow_hold = 0;
        } else {
            u8 turn = 0;
            if (pad & K_LEFT)  turn = 1;
            if (pad & K_RIGHT) turn = 2;
            if (turn) {
                if (aim_hold < 255) aim_hold++;
                u16 spd = 0;
                if (!fine_aim) {
                    /* first press moves one coarse step; holding repeats, then speeds up */
                    bool step = (aim_hold == 1) || (aim_hold > 12 && (aim_hold > 40 || (aim_hold & 3) == 0));
                    if (step) spd = (aim_hold > 40) ? 2 * AIM16_COARSE : AIM16_COARSE;
                } else {
                    /* fine: a tap is 1/16384 turn (0.022 deg); held, it repeats and accelerates:
                     * every 4th frame, then every frame, then 4 and 16 steps a frame (16 = 0.35 deg) */
                    if (aim_hold == 1 || (aim_hold > 12 && aim_hold <= 40 && (aim_hold & 3) == 0)) spd = 1;
                    else if (aim_hold > 40) spd = (aim_hold > 150) ? 16 : (aim_hold > 90) ? 4 : 1;
                }
                if (spd) {
                    if (turn == 1) aim16 = (u16)((aim16 - spd) & (AIM16_TURN - 1));
                    else           aim16 = (u16)((aim16 + spd) & (AIM16_TURN - 1));
                    focus_id = -1;
                }
            } else aim_hold = 0;
            /* power: a tap is one step (1/64); held, it repeats every other frame, then 2 steps a frame */
            if (pad & (K_UP | K_DOWN)) { if (pow_hold < 255) pow_hold++; } else pow_hold = 0;
            u8 st = pow_hold == 1 ? 1 : (pow_hold > 10 && pow_hold <= 30) ? (pow_hold & 1) : pow_hold > 30 ? 2 : 0;
            if (st && (pad & K_UP))   power = (u8)(power + st > POWER_STEPS ? POWER_STEPS : power + st);
            if (st && (pad & K_DOWN)) power = (u8)(power <= st ? 1 : power - st);
        }

        if (start_tap || (six && (pressed & K_C) && !(pad & K_B))) {             /* next playable ball */
            int id = game_next_legal(&game, &table, focus_id);
            if (id > 0) { focus_on(id); sfx_ui(UI_MOVE); }
            fine_aim = FALSE; aim_hold = 0;
        }
        if (pressed & K_A) {
            b_armed = FALSE;
            if (!fine_aim) { fine_aim = TRUE; aim_hold = 0; sfx_ui(UI_CHANGE); }  /* first press: fine aim */
            else {
                fx dx, dy;
                aim16_dir(aim16, &dx, &dy);                                  /* = aim_dir(aim16 / 64) on a coarse step */
                fx pwr = (fx)(FX_ONE / POWER_STEPS) * power;                /* 0..FX_ONE */
                fx side, top;
                spin_strike(&side, &top);                                    /* centred cursor = dead centre */
                bool push = (pad & (K_B | K_Z)) && game_push_available(&game);   /* B + A (Z + A): push-out */
                int call = focus_id > 0 ? focus_id : guide_hit;
                if (act_shot(dx, dy, pwr, side, top, call, push, game_needs_call(&game) ? called_pocket() : -1, elev)) {
                    set_msg(push ? " PUSH-OUT" : ""); fine_aim = FALSE; sfx_cue(pwr);
                    cue_strike = CUE_JAB;                    /* the cue jabs, then slides away */
                }
            }
        }
        if (((pressed & K_C) && (pad & K_B)) ||                         /* B + C: call another pocket */
            (six && (pressed & K_Z) && !game_push_available(&game))) {    /* (Z; on a push-out shot Z is for Z + A) */
            b_armed = FALSE;
            if (game_needs_call(&game)) {
                int cp = called_pocket();
                pocket_sel = (s8)((cp + 1) % 6);
                pocket_ball = (s8)(focus_id > 0 ? focus_id : guide_hit);
                sfx_ui(UI_CHANGE);
            }
        }
        if (b_armed && !(pad & K_B)) {                                  /* B released: a tap leaves fine aim */
            b_armed = FALSE;
            if (b_hold < B_TAP && fine_aim) { fine_aim = FALSE; aim_hold = 0; sfx_ui(UI_MOVE); }
        }
    }
}

/* what the CPU is going for, on the message row while it lines up (so you can see its plan) */
static void cpu_say_plan(void)
{
    static const char *const pk[6] = { "TOP LEFT", "TOP RIGHT", "BOTTOM LEFT", "BOTTOM RIGHT", "TOP MIDDLE", "BOTTOM MIDDLE" };
    char b[41];
    if (cpu_shot.push) snprintf(b, sizeof b, " CPU: PUSH-OUT");
    else if (cpu.have_pot && cpu.pot_pocket >= 0 && cpu.pot_pocket < 6) {
        const char *how = cpu_shot.elev ? "CURLS " : cpu.kind == 2 /* a bank (cpu.c) */ ? "BANKS " : "";
        const char *spin = cpu_shot.elev || cpu.kind == 2 ? "" : cpu_shot.top < 0 ? " DRAW" : cpu.pro && cpu_shot.top == 0 ? " STUN" : "";
        if (game_numbered(&game)) snprintf(b, sizeof b, " CPU %s%d INTO %s%s", how, cpu.pot_id, pk[(u8)cpu.pot_pocket], spin);
        else snprintf(b, sizeof b, " CPU %sINTO %s%s", how, pk[(u8)cpu.pot_pocket], spin);
    } else if (cpu.have_pot) snprintf(b, sizeof b, " CPU BREAKS");
    else if (cpu.pro && cpu_shot.elev) {
        if (game_numbered(&game)) snprintf(b, sizeof b, " CPU CURLS ROUND TO HIT THE %d", cpu.fb_id);
        else snprintf(b, sizeof b, " CPU CURLS ROUND");
    }
    else if (cpu.pro && cpu.kick) {
        if (game_numbered(&game)) snprintf(b, sizeof b, " CPU KICKS AT %d OFF THE CUSHION", cpu.fb_id);
        else snprintf(b, sizeof b, " CPU KICKS OFF THE CUSHION");
    }
    else if (cpu.have_fb && cpu.fb_id > 0 && game_numbered(&game)) snprintf(b, sizeof b, " CPU PLAYS SAFE OFF %d", cpu.fb_id);
    else snprintf(b, sizeof b, " CPU PLAYS SAFE");
    set_msg(b);
}

static void cpu_turn(void)
{
    if (msg_hold && !--msg_hold && cpu_to_play() && cpu_state == CPU_THINK) set_msg(" CPU THINKING...");
    if (!cpu_to_play()) return;
    if (net_over || (netplay && !net_can_act(&md_net))) return;   /* the other console hasn't caught up yet */
    if (game_choosing(&game)) {                            /* cut-throat: take the group with most balls left */
        if (cpu_timer == 0) { choose_sel = (u8)game_cpu_choice(&game, &table); show_choice(); }
        if (++cpu_timer >= 45) { cpu_timer = 0; act_choose(choose_sel); }
        return;
    }
    const phase_t ph = game_phase(&game);
    if (ph == PHASE_PLACE_CUE) {
        if (cpu_timer == 0) game_cpu_place(&game, &table, &cur_x, &cur_y);
        if (++cpu_timer >= 30) {
            act_place(cur_x, cur_y);                         /* if refused, the CPU places again */
            cpu_timer = 0;
            cpu_state = CPU_BEGIN;
        }
        return;
    }
    if (ph != PHASE_AIM) return;
    if (game_deciding(&game)) {                            /* below PRO the CPU always plays on */
        const bool on = game_cpu_play_on(&game, &table);
        act_decide(on); set_msg(on ? " CPU PLAYS THE TABLE" : " CPU PASSES IT BACK");
        return;
    }
    switch (cpu_state) {
    case CPU_BEGIN:
        game_cpu_begin(&game, &cpu, &table, (uint32_t)anim_tick + table.frame);
        {   /* what it learns from its shot tests: a CPU save keeps its own, other CPUs learn per level this session */
            static cpu_learn_t session_learn[CPU_LEVELS];
            const int8_t sv = seat_save(game_current(&game));
            const int lv = game_seat_level(&game, game_current(&game));
            cpu_set_learn(&cpu, sv >= 0 ? &save.prof[sv].learn : &session_learn[lv < 0 ? 0 : lv >= CPU_LEVELS ? CPU_LEVELS - 1 : lv]);
        }
        cpu_state = CPU_THINK;
        if (!msg_hold) set_msg(" CPU THINKING...");
        break;
    case CPU_THINK:
        if (cpu_think(&cpu, &game.eng, &table)) {
            cpu_get_shot(&cpu, &cpu_shot);
            cpu_say_plan();
            cpu_timer = 0;
            cpu_state = CPU_WAIT;
        }
        break;
    default:
        if (++cpu_timer >= (cpu.pro && !cpu.is_break ? 70 : 40)) {      /* PRO stands over it a little longer */
            int cp = -1;
            if (game_needs_call(&game)) { cp = cpu_target_pocket(&cpu); if (cp < 0) cp = auto_pocket; }
            const bool push = cpu_shot.push && game_push_available(&game);   /* PRO only (cpu.c) */
            const bool shot = act_shot(cpu_shot.dx, cpu_shot.dy, cpu_shot.power, cpu_shot.side, cpu_shot.top,
                                       cpu_target(&cpu), push, cp, cpu_shot.elev);   /* elev: PRO's curl */
            if (shot) { sfx_cue(cpu_shot.power); cue_strike = CUE_JAB; }   /* its cue jabs, then slides away */
            cpu_timer = 0;
            cpu_state = CPU_BEGIN;
            set_msg(shot && push ? " PUSH-OUT" : "");
        }
        break;
    }
}

/* Every seat a CPU: when the frame is over, the CPU "presses A" after a few seconds and racks the next
 * one, game after game, until a person presses C for the title (or A sooner). In a link game the host's
 * console does it, once both consoles have settled. */
#define AUTO_NEXT_SECONDS 5
static u16 over_frames;
static void auto_next(void)
{
    if (demo || net_over || paused || app != APP_PLAY || game_phase(&game) != PHASE_FRAME_OVER || !all_cpu()) { over_frames = 0; return; }
    if (netplay && (!md_net.host || !net_can_act(&md_net))) return;
    if (++over_frames < demo_secs(AUTO_NEXT_SECONDS)) return;
    over_frames = 0;
    sfx_ui(UI_SELECT);
    if (tourney.playing && tn_match_over) { back_to_title(); return; }   /* a CPU v CPU match: on to the table */
    act_next();
}

/* a link game: show the other console what our player (person or CPU) is doing at the table */
static void aim_share(void)
{
    if (!netplay || net_over || !actor_local() || app != APP_PLAY) return;
    const phase_t ph = game_phase(&game);
    if (game_choosing(&game) || game_deciding(&game) || (ph != PHASE_AIM && ph != PHASE_PLACE_CUE)) return;
    const bool by_cpu = cpu_to_play();
    uint8_t b[NET_AIM_MAX];
    u8 n;
    if (ph == PHASE_PLACE_CUE) {
        if (by_cpu && cpu_timer == 0) return;                 /* the CPU hasn't picked its spot yet */
        const u16 x = (u16)(cur_x >> 12), y = (u16)(cur_y >> 12);   /* 1/16 of a pixel */
        b[0] = by_cpu ? RW_CPU_PLACE : RW_PLACE;
        b[1] = (uint8_t)(x >> 8); b[2] = (uint8_t)x; b[3] = (uint8_t)(y >> 8); b[4] = (uint8_t)y;
        n = 5;
    } else {
        u16 a; u8 pw; s8 call, cp;
        if (by_cpu) {
            if (cpu_state != CPU_WAIT) return;             /* still thinking */
            a = aim16_from_vector(cpu_shot.dx, cpu_shot.dy);
            pw = (u8)((cpu_shot.power * 64) >> 16);
            call = (s8)cpu_target(&cpu);
            cp = cpu_target_pocket(&cpu) >= 0 ? (s8)cpu_target_pocket(&cpu) : auto_pocket;
            b[0] = RW_CPU_AIM; b[4] = 0; b[5] = 0; b[6] = 0;
        } else {
            a = aim16; pw = power;
            call = (s8)(focus_id > 0 ? focus_id : guide_hit);
            cp = called_pocket();
            b[0] = RW_AIM; b[4] = (uint8_t)spin_x; b[5] = (uint8_t)spin_y; b[6] = (uint8_t)(fine_aim | (elev << 1));
        }
        b[1] = (uint8_t)(a >> 8); b[2] = (uint8_t)a; b[3] = pw;
        b[7] = (uint8_t)(game_needs_call(&game) ? call : -1); b[8] = (uint8_t)(game_needs_call(&game) ? cp : -1);
        n = 9;
    }
    if (aim_sent_frames < 255) aim_sent_frames++;
    bool same = n == aim_last_n;                           /* SGDK has no memcmp */
    for (u8 i = 0; same && i < n; i++) if (b[i] != aim_last[i]) same = FALSE;
    if (aim_sent_frames < AIM_SEND_FRAMES || (same && aim_sent_frames < AIM_REFRESH_FRAMES)) return;
    net_send_aim(&md_net, b, n);
    memcpy(aim_last, b, n); aim_last_n = n; aim_sent_frames = 0;
}

/* ...and show what the other console's player is doing */
static void aim_watch(void)
{
    uint8_t b[NET_AIM_MAX];
    const u8 n = net_aim(&md_net, b);
    if (!n || !watching_turn() || app != APP_PLAY) return;
    const phase_t ph = game_phase(&game);
    if ((b[0] == RW_AIM || b[0] == RW_CPU_AIM) && n >= 9 && ph == PHASE_AIM) {
        aim16 = (u16)(b[1] << 8 | b[2]);
        power = b[3] > 64 ? 64 : b[3];
        spin_x = (s8)b[4]; spin_y = (s8)b[5];
        if (spin_x * spin_x + spin_y * spin_y > SPIN_STEPS * SPIN_STEPS) spin_x = spin_y = 0;
        fine_aim = (b[6] & 1) != 0;
        elev = (u8)((b[6] >> 1) & 7); if (elev > CURL_LEVELS) elev = 0;
        remote_call = (s8)b[7]; remote_pocket = (s8)b[8];
        if (remote_pocket > 5) remote_pocket = -1;
    } else if ((b[0] == RW_PLACE || b[0] == RW_CPU_PLACE) && n >= 5 && ph == PHASE_PLACE_CUE) {
        cur_x = (fx)(u16)(b[1] << 8 | b[2]) << 12;
        cur_y = (fx)(u16)(b[3] << 8 | b[4]) << 12;
    } else return;
    remote_kind = b[0];
    hud_serial++;                                          /* the power bar, help line and call follow it */
}

#ifdef NP_LINKDBG
#include "stress.inc"
#endif

/* ------------------------------------------------------------------ main */

static void app_init(void)
{
    save_load(&save);                                  /* profiles, stats, last settings (blank SRAM: defaults) */
#ifdef NP_LINKDBG
    savetest_boot(&svt);                               /* SAVE TEST: the save memory as the cartridge gave it back */
#endif
    tourney = save.tn;                                 /* a tournament left part-way: carried on from its table */
    tourney.playing = FALSE;
    if (tourney.on && (tourney.n < 2 || tourney.n > TN_MAX || tourney.nm > TN_MATCHES || tourney.cur > tourney.nm)) tourney.on = FALSE;
    save_before_write = tourney_to_save;
    items_open();                                      /* reward items, after the saves (src/items.h) */
    game_init(&game, &save.cfg[GM_ENGLISH]);
    app = APP_SETUP;
    audio_init();
    audio_bind(&save.mus);                             /* Options > Music settings */
    link_md_build();                                   /* the build id for LINK PLAY, once (half a second) */
#ifdef NP_LINKDBG
    debug_mode = TRUE;
    if (0)
#endif
    splash_run();                                      /* TSS Studios splash (src/splash.c) */
    title_enter();
    music_title();
    set_msg("");
    prev_pad = read_pad();                             /* a button still held from skipping the splash isn't a press */
    anim_tick = 0;
    cpu_state = CPU_BEGIN;
    /* the title screen shows the racked table */
    table_clear(&table);
    table_rack(&table);
    for (u8 i = 0; i < NUM_BALLS; i++) prev_on[i] = 0;
}

/* a link game, each frame: the link, the end of the game from the other side, and a resync (the host
 * sends its game, table and breaker; the joiner takes them) */
static void net_play_frame(void)
{
    net_frame(&md_net);
    {   /* the link is down but not given up yet: say so, and when it's back */
        static bool shown;
        if (net_over) shown = FALSE;
        else if (md_net.down >= NET_DOWN_FRAMES && !md_net.peer_quit) {
            if (!shown) { shown = TRUE; set_msg(" LINK DOWN - GETTING IT BACK..."); }
        } else if (shown) { shown = FALSE; set_msg(" LINK BACK - CARRY ON"); }
    }
    if (msg_held && over_agreed()) { msg_held = FALSE; set_msg(held_msg); sfx_win(); }   /* both agree: the result */
    /* The other console left after the game had finished there (its player went to the title from the end of
       the game), while this one is still playing out the last shot or about to apply it: carry on here until
       the game ends too, so the result counts on both, then say they left. The link may drop in the meantime
       (the other has closed it); everything needed has already arrived. At most 15 seconds, in case it never
       ends here (a desync): then it is the not-counted quit as before. */
    if (!net_over && md_net.peer_quit && md_net.peer_quit_done && game_phase(&game) != PHASE_FRAME_OVER &&
        net_catch_up < 15 * (SYS_isPAL() ? 50 : 60)) {
        if (net_catch_up++ == 0) set_msg(" OTHER SIDE LEFT - FINISHING THE GAME");
        return;
    }
    if (!net_over && (md_net.lost || md_net.peer_quit)) {
        net_over = TRUE;
        alone_frames = 0;
#ifdef NP_LINKDBG
        ld_keep(md_net.desyncs, &md_link);
#endif
        if (paused) pause_close();
        /* a finished game was counted when it ended (stats_after_shot), whatever happens to the link after */
        set_msg(game_phase(&game) == PHASE_FRAME_OVER ? (md_net.peer_quit ? " THE OTHER CONSOLE LEFT. A: MENU"
                                                                           : " LINK CLOSED - GAME COUNTED. A: MENU") :
                md_net.lost ? " LINK LOST - NOT COUNTED. A: MENU" : " OTHER SIDE QUIT - NOT COUNTED. A: MENU");
        return;
    }
    if (net_need_state(&md_net)) {
        memcpy(md_net_stage, &game, sizeof game);
        memcpy(md_net_stage + sizeof game, &table, sizeof table);
        md_net_stage[sizeof game + sizeof table] = breaker;
        net_send_state(&md_net);
    }
    if (net_state_ready(&md_net)) {
        memcpy(&game, md_net_stage, sizeof game);
        memcpy(&table, md_net_stage + sizeof game, sizeof table);
        breaker = md_net_stage[sizeof game + sizeof table];
        for (u8 i = 0; i < NUM_BALLS; i++) { prev_on[i] = table.balls[i].state == BALL_ON_TABLE; pot_anim[i] = 0; }
        net_state_taken(&md_net, net_hash(&game, &table, breaker));
        begin_visit();
        set_msg(" BACK IN STEP WITH THE HOST");
    }
}

#ifdef NP_PERF
static u32 perf_t0, perf_phys, perf_rest, perf_wait;   /* sub-ticks in the last frame */
#endif
static void game_frame(void)
{
#ifdef NP_PERF
    u32 pt0 = getSubTick(), pt1 = pt0;
#endif
    static u16 last_joy;                           /* the shooter's pad changed: no stale presses */
#ifdef NP_LINKDBG
    ld.tag = (u8)dbg_tag();
#endif
    if (app == APP_MINI) { audio_frame(); mini_frame(); return; }
    u16 pad = read_pad();
    const int cs = game_current(&game);
    const u16 jnow = paused ? (u16)(0x100 | pause_joy) : (app == APP_SETUP || cs < 0 || cs >= GM_MAX_PLAYERS) ? JOY_1 : seat_joy[cs];
    if (jnow != last_joy) { prev_pad = pad; last_joy = jnow; }
    u16 pressed = pad & ~prev_pad;
    prev_pad = pad;

    audio_frame();
    if (app == APP_SETUP) {
        if (title_frame(pressed, &save)) {
            netplay = link_md_active() && md_net.st == NS_PLAY;   /* LINK PLAY's lobby started a game */
            start_match();
        } else {
            /* 5 minutes on the menu or options with no button held on any pad: the demo */
            if (read_joy(JOY_ALL) || !title_idle_screen()) idle_frames = 0;
            else if (++idle_frames >= demo_secs(DEMO_IDLE_SECONDS)) demo_begin();
            title_idle((u16)idle_frames, (u16)demo_secs(DEMO_IDLE_SECONDS));   /* the ring thins out: the hidden timer */
#ifdef NP_LINKDBG
            if (stress_req) stress_begin();
            if (report_req) { report_again(); anim_tick++; return; }
#endif
            if (app == APP_SETUP) { anim_tick++; return; }   /* the title draws itself */
        }
    } else {
        if (demo) {                                    /* any new press on any pad wakes the title */
            const u16 any = read_joy(JOY_ALL);
            bool wake = (any & ~demo_prev_any) != 0;
#ifdef NP_LINKDBG
            if (stress) {
                if ((any & ~demo_prev_any) & (K_B | K_START)) { demo_prev_any = any; stress_end(); anim_tick++; return; }
                wake = FALSE;
                if (!stress_frame()) { stress_end(); anim_tick++; return; }
                dbg_row();
                if (!srunning || !ST[sstage].game) { anim_tick++; return; }
            }
#endif
            demo_prev_any = any;
            if (wake) { demo_end(); anim_tick++; return; }
        }
#ifdef NP_PERF
        pt1 = getSubTick();
#endif
        bool done = FALSE;
        if (netplay) net_play_frame();
        bool frozen = pause_input(pad, pressed);
        if (app == APP_MINI) { anim_tick++; return; }  /* MINI GAMES just opened */
        if (netplay && !net_over && md_net.pend_has && md_net.pend.kind == NA_MINI) {   /* the other console's MINI GAMES */
            net_act_t a;
            if (net_remote(&md_net, &a)) { ms_remote_from_pool(&a); anim_tick++; return; }
        }
        if (netplay && !frozen && !net_over) {         /* paused on the other console: both wait */
            static bool shown;
            if (md_net.peer_paused) { frozen = TRUE; if (!shown) { set_msg(" PAUSED ON THE OTHER CONSOLE"); shown = TRUE; } }
            else if (shown) { shown = FALSE; set_msg(""); }
        }
        if (!frozen) sctx.frames++;
        if (!frozen && !net_over && game_phase(&game) == PHASE_MOVING) {
            sfx_physics_before(&table);                /* contacts for the sound effects (core's sound hook) */
            done = game_update(&game, &table);
            sfx_physics_after(&table);
        }
#ifdef NP_PERF
        pt1 = getSubTick() - pt1;
#endif
        if (done) {
            shot_message();
            stats_after_shot();
            if (game_phase(&game) != PHASE_FRAME_OVER) begin_visit();
            net_settle_now();                          /* a link game: the shot has settled */
        }
        if (netplay && !frozen && !net_over && game_phase(&game) != PHASE_MOVING) {
            net_act_t a;                               /* the other console's move */
            if (net_remote(&md_net, &a)) { if (a.kind == NA_MINI) { ms_remote_from_pool(&a); anim_tick++; return; } net_apply(&a); }
        }
        if (!frozen) {
            play_input(pad, pressed);
            if (app == APP_PLAY) cpu_turn();
            auto_next();
            aim_share();
            if (demo && app == APP_PLAY) demo_tick();
#ifdef NP_LINKDBG
            if (netplay && app == APP_PLAY) dbg_row();
#endif
        }
        if (app != APP_PLAY) { anim_tick++; return; }  /* just left for the title: it has drawn itself, so
                                                         * no game sprites or HUD text on top of it */
    }

    if (netplay) aim_watch();
#ifdef NP_PERF
    u32 ps0 = getSubTick();
#endif
    draw_sprites();
#ifdef NP_PERF
    u32 ps1 = getSubTick();
#endif
    draw_hud();
    hud_glow();
    if (paused && pm_page == PM_NONE) glint_tick();   /* the pause menu's selected item */
#ifdef NP_PERF
    u32 ps2 = getSubTick();
#endif
    anim_tick++;
#ifdef NP_PERF
    {   /* debug: game frames vs. vblanks since power-on (equal numbers mean no slowdown), and the
         * previous frame's sub-ticks (1280 = one frame) in physics, the rest of the frame, and the wait
         * for the vblank (SYS_doVBlankProcess) */
        char b[28];
        if (pt1 == pt0) pt1 = 0;
        perf_phys = pt1; perf_rest = getSubTick() - pt0 - pt1;
        snprintf(b, sizeof(b), "%u/%u", (unsigned)anim_tick, (unsigned)vtimer);
        hud_text(26, 0, 13, b, PAL2);
        snprintf(b, sizeof(b), "P%u S%u H%u R%u W%u   ", (unsigned)perf_phys, (unsigned)(ps1 - ps0), (unsigned)(ps2 - ps1),
                 (unsigned)perf_rest, (unsigned)perf_wait);
        hud_text(0, 0, 26, b, PAL2);
        perf_t0 = getSubTick();
    }
#endif
}

#ifdef NP_BENCH
/* Benchmark build (tools/build.sh EXTRA_FLAGS=-DNP_BENCH): runs the fixed break scenarios from
 * tests/bench_scen.h back to back with no rendering, timing every physics step with the 1/76800 s
 * sub-tick counter (1280 sub-ticks = one 60 Hz frame), and shows the state hash of each scenario so it
 * can be compared with the host harness (tests/sim.c "D" lines, run against the original core). */
#include "../tests/bench_scen.h"
static void bench_main(void)
{
    static table_t bt;
    char b[41];
    VDP_setTextPlane(BG_A);
    VDP_drawText("NEO-POOL PHYSICS BENCH (1 frame=1280)", 1, 1);
    VDP_drawText("SC STEPS HASH      AVG  MAX F120 SLW", 1, 3);
    u32 all_t = 0, all_n = 0, all_slow = 0;
    for (int n = 0; n < BENCH_SCENARIOS; n++) {
        bench_setup(&bt, n);
        u32 tot = 0, mx = 0, first = 0, slow = 0, steps = 0;
        while (table_is_moving(&bt) && steps < 20000) {
            u32 t0 = getSubTick();   /* needs the vblank interrupt running (vtimer), so ints stay on */
#ifdef NP_BENCH_AUDIO
            sfx_physics_before(&bt);                          /* + the sound effects' contact detection */
            table_step(&bt);
            sfx_physics_after(&bt);
#else
            table_step(&bt);
#endif
            u32 dt = getSubTick() - t0;
            bench_hash_table(&bt);
            tot += dt; if (dt > mx) mx = dt;
            if (dt > 1280) slow++;
            steps++;
            if (steps == 120) first = tot;
        }
        snprintf(b, sizeof(b), "%d%6u %8s%5u%5u%5u%4u", n, (unsigned)steps, "", (unsigned)(tot / steps), (unsigned)mx,
                 (unsigned)(first / 120), (unsigned)slow);
        VDP_drawText(b, 1, 5 + n);
        /* the hash, drawn separately in hex (minifmt has no %X) */
        static const char hx[] = "0123456789ABCDEF";
        for (int k = 0; k < 8; k++) b[k] = hx[(bench_hash >> (28 - 4 * k)) & 15];
        b[8] = 0;
        VDP_drawText(b, 10, 5 + n);
        all_t += tot; all_n += steps; all_slow += slow;
    }
    snprintf(b, sizeof(b), "ALL steps %u avg %u slow %u", (unsigned)all_n, (unsigned)(all_t / all_n), (unsigned)all_slow);
    VDP_drawText(b, 1, 10);
    VDP_drawText("AVG/MAX/F120: sub-ticks per step", 1, 12);
    VDP_drawText("F120: mean of first 120 steps", 1, 13);
    VDP_drawText("SLOW: steps longer than a frame", 1, 14);
    while (TRUE) SYS_doVBlankProcess();
}
#endif

int main(bool hard)
{
#ifdef NP_BENCH
#ifdef NP_BENCH_AUDIO
    audio_init();                                       /* measure the cost of the running sound driver */
    music_title();
#endif
    bench_main();
#endif
    app_init();
    while (TRUE) {
        game_frame();
        if (save_flash) save_flash--;                 /* SAVING... on screen for a moment after each write */
        link_md_vblank();                              /* the link cable, if open, gets the rest of the frame */
#ifdef NP_PERF
        perf_wait = getSubTick() - perf_t0;
#endif
    }
    return 0;
}
