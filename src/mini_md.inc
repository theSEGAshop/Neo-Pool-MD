/* mini_md.inc - the pause menu's MINI GAMES on the Mega Drive (the rules are src/mini.c).
 *
 * Included by main.c (it uses main.c's sprites, HUD text, pads, sounds and the link), not compiled on its
 * own. While the mini games run, the pool game waits exactly as it was: its table (and what the sprites
 * were showing) is put aside and the mini games use the global `table`, so the ball sprites, the rolling
 * stripes and the pot animation all work as in the pool game. Back to pool puts everything back.
 *
 * Screens: SETUP (who plays: the seats of the pool game, CPUs for the empty ones), PICK (the list), INTRO
 * (the rules), PLAY, OVER (the result and the session's wins). The pad that opened the pause menu drives the
 * menus.
 *
 * LINK PLAY: the console that opens MINI GAMES leads: it sets the seats and picks the games, and sends
 * them as link actions (NA_MINI). Every seat keeps belonging to the console that plays it in the pool game
 * (extra CPU seats belong to the joining console), every commit is a link action made in seat order, and
 * both consoles settle (net_settle) after every action, as the pool game does: when the table has stopped
 * and the next commit is wanted, or the game is over. Nothing is saved: the mini games keep no statistics. */

#include "mini.h"

_Static_assert(sizeof(mg_t) + sizeof(table_t) <= NET_STATE_BYTES, "a mini game's resync must fit the link's state buffer");

enum { MS_SETUP, MS_PICK, MS_INTRO, MS_PLAY, MS_OVER };
enum { MA_SESSION = 1, MA_START, MA_COMMIT, MA_ABORT, MA_EXIT };   /* NA_MINI actions (net_act_t.called) */
enum { SK_HUMAN, SK_CPU, SK_OFF };

#define MS_PICK_ITEMS (MG_COUNT + 2)        /* the games, RANDOM, BACK TO POOL */
#define MS_RANDOM     MG_COUNT
#define MS_BACK       (MG_COUNT + 1)
#define MS_RESULT_FRAMES 100                /* a shot's result stays up this long */
#define MS_CLOCK_SIM  (25 * 60)             /* aiming time, everyone at once */
#define MS_CLOCK_TURN (40 * 60)             /* aiming time, one at a time */
#define MS_PAUSE_HOLD 30

/* panel on BG_A (cells) */
#define QX 2
#define QY 3
#define QW 36
#define QH 22

static mg_t mg;
static u8 ms;                                /* the screen */
static bool ms_lead;                         /* this console leads (always, off the link) */
static u16 ms_joy;                           /* the pad that drives the menus */
static u8 ms_kind[MG_SEATS], ms_level[MG_SEATS], ms_in;
static u8 ms_row, ms_sel;
static s16 ms_wins[MG_SEATS];
static u16 ms_timer;
static u32 ms_rng;
static char ms_name[MG_SEATS][NAME_LEN + 1];
static const char *ms_nm[MG_SEATS] = { ms_name[0], ms_name[1], ms_name[2], ms_name[3] };
static bool ms_drawn;                        /* the panel for this screen is up */
static bool ms_paused;                       /* the mini games' own pause panel */
static u8 ms_prow, ms_start_held;
static bool ms_waiting;                      /* an action of ours is waiting for the link */
static u16 ms_settled_serial;
/* aiming, per seat (this console's people) */
static mg_commit_t ms_aim[MG_SEATS];
static bool ms_locked[MG_SEATS], ms_ready[MG_SEATS];   /* locked in (a person) / decided (a CPU) */
static u8 ms_hold_lr[MG_SEATS], ms_hold_ud[MG_SEATS];
static u8 ms_cpu_wait[MG_SEATS];
static u16 ms_clock;
static u8 ms_round_key;                      /* need/round when aiming last began (resets the aims) */
static u16 ms_joy_prev[8], ms_joy_now[8], ms_joy_pressed[8];
/* the pool game put aside */
static table_t ms_pool_table;
static u8 ms_pool_prev_on[NUM_BALLS], ms_pool_pot[NUM_BALLS];
static bool ms_pool_numbered, ms_pool_groups;

/* ------------------------------------------------------------------ seats and pads */

static bool ms_local(int s) { return !netplay || net_seat_local(&md_net, s); }
static bool ms_human(int s) { return ((ms_in >> s) & 1) && ms_kind[s] == SK_HUMAN; }
static bool ms_cpu(int s) { return ((ms_in >> s) & 1) && ms_kind[s] == SK_CPU; }
static u16 ms_seat_joy(int s) { return s < game_seats(&game) ? seat_joy[s] : JOY_1; }

static void ms_read_pads(void)
{
    for (u16 j = 0; j < 8; j++) {
        ms_joy_now[j] = read_joy(j);
        ms_joy_pressed[j] = ms_joy_now[j] & ~ms_joy_prev[j];
        ms_joy_prev[j] = ms_joy_now[j];
    }
}

static void ms_names_set(void)
{
    for (int s = 0; s < MG_SEATS; s++) {
        if (s < game_seats(&game)) snprintf(ms_name[s], NAME_LEN + 1, "%s", names[s]);
        else snprintf(ms_name[s], NAME_LEN + 1, "CPU%d", s + 1);
    }
    mini_set_names(ms_nm);
}

/* ------------------------------------------------------------------ in and out of the pool game */

static void ms_gfx_mini(void)
{
    numbered = TRUE; group_colours = FALSE;
    tile_balls = tile_balls_us;
    PAL_setPalette(PAL1, pal_balls_us.data, DMA);
    for (u8 id = 0; id < NUM_BALLS; id++) { roll_shown[id] = 0xFFFF; prev_on[id] = 0; pot_anim[id] = 0; }
    roll_frame = table.frame;
}

static void ms_table_bg(void)
{
    table_bg(0, 0, 40, 28);                            /* the table picture (with any reward items on it) */
    hud_clear();                                       /* and any panel off BG_B (the HUD redraws itself) */
}

static void ms_enter(bool lead, u16 joy)
{
    memcpy(&ms_pool_table, &table, sizeof table);
    memcpy(ms_pool_prev_on, prev_on, sizeof prev_on);
    memcpy(ms_pool_pot, pot_anim, sizeof pot_anim);
    ms_pool_numbered = numbered; ms_pool_groups = group_colours;
    if (paused) { paused = FALSE; pm_page = PM_NONE; start_held = 0; }   /* the pause panel goes; the pool game waits
                                                       (on the link the other console stays paused until the session starts) */
    app = APP_MINI;
    ms_lead = lead; ms_joy = joy;
    ms_paused = FALSE; ms_waiting = FALSE; ms_drawn = FALSE;
    for (int s = 0; s < MG_SEATS; s++) ms_wins[s] = 0;
    memset(&mg, 0, sizeof mg);
    mg.phase = MP_IDLE;
    ms_rng = vtimer * 2654435761u + 77;
    ms_table_bg();
    hud_clear();
    ms_gfx_mini();
    memset(ms_joy_prev, 0xFF, sizeof ms_joy_prev);       /* nothing held now counts as a press */
}

static void ms_leave(void)                              /* back to the pool game, exactly as it was */
{
    memcpy(&table, &ms_pool_table, sizeof table);
    memcpy(prev_on, ms_pool_prev_on, sizeof prev_on);
    memcpy(pot_anim, ms_pool_pot, sizeof pot_anim);
    numbered = ms_pool_numbered; group_colours = ms_pool_groups;
    tile_balls = numbered ? tile_balls_us : tile_balls_en;
    PAL_setPalette(PAL1, numbered ? pal_balls_us.data : pal_balls.data, DMA);
    for (u8 id = 0; id < NUM_BALLS; id++) roll_shown[id] = 0xFFFF;
    roll_frame = table.frame;
    app = APP_PLAY;
    paused = FALSE; start_held = 0; pm_page = PM_NONE;
    ms_table_bg();
    hud_clear();
    memset(&hud_key_prev, 0xFF, sizeof hud_key_prev);
    msg_serial++;
    prev_pad = 0xFFFF;                                  /* buttons still held don't press anything */
    if (game_phase(&game) == PHASE_AIM || game_phase(&game) == PHASE_PLACE_CUE) placement_dirty();
}

/* ------------------------------------------------------------------ the link */

static void ms_send(u8 what, s8 seat, u8 flag, fx a, fx b, fx c)
{
    if (!netplay) return;
    net_act_t m;
    m.kind = NA_MINI; m.called = (s8)what; m.call_pocket = seat; m.flag = flag;
    m.a = a; m.b = b; m.c = c; m.d = 0; m.e = 0;
    net_act(&md_net, &m);
}
static void ms_settle(void) { if (netplay) net_settle(&md_net, mini_hash(&mg, &table)); }
static bool ms_can_act(void) { return !netplay || net_can_act(&md_net); }

static void ms_aim_reset(void)
{
    for (int s = 0; s < MG_SEATS; s++) {
        mini_default_commit(&mg, &table, s, &ms_aim[s]);
        ms_locked[s] = ms_ready[s] = FALSE;
        ms_hold_lr[s] = ms_hold_ud[s] = 0;
        ms_cpu_wait[s] = (u8)(35 + (ms_rng >> 16) % 50);
        ms_rng = ms_rng * 1103515245u + 12345u;
    }
    ms_clock = mini_turn_based(mg.game) ? MS_CLOCK_TURN : MS_CLOCK_SIM;
}

/* the session: who plays (sent by the leader; both consoles call it) */
static void ms_session(u8 in, u8 cpu_mask, u8 levels)
{
    ms_in = in;
    for (int s = 0; s < MG_SEATS; s++) {
        ms_kind[s] = !((in >> s) & 1) ? SK_OFF : ((cpu_mask >> s) & 1) ? SK_CPU : SK_HUMAN;
        ms_level[s] = (u8)((levels >> (2 * s)) & 3);
    }
    ms_names_set();
    ms = MS_PICK; ms_drawn = FALSE; ms_sel = 0;
    table_clear(&table);
    mg.phase = MP_IDLE;
}

static void ms_start_game(u8 g, u32 seed)
{
    if (g >= MG_COUNT) g = 0;
    for (u8 id = 0; id < NUM_BALLS; id++) { prev_on[id] = 0; pot_anim[id] = 0; }
    mini_start(&mg, &table, g, ms_in, seed);
    ms_round_key = 0xFF;
    ms = MS_INTRO; ms_drawn = FALSE; ms_timer = 0;
    sfx_ui(UI_SELECT);
}

static void ms_to_pick(void)
{
    ms = MS_PICK; ms_drawn = FALSE;
    table_clear(&table);
    mg.phase = MP_IDLE;
}

/* an action, ours or the other console's */
static void ms_apply(const net_act_t *a)
{
    switch ((u8)a->called) {
    case MA_SESSION: ms_session((u8)a->a, (u8)a->b, (u8)a->c); ms_settle(); break;
    case MA_START:   ms_start_game((u8)a->a, (u32)a->b); ms_settle(); break;
    case MA_COMMIT: {
        mg_commit_t c; c.aim = (u16)a->a; c.power = (u8)a->b; c.opt = a->flag;
        if (mini_commit(&mg, &table, a->call_pocket, &c)) {
            fx best = 0;
            for (int s = 0; s < MG_SEATS; s++) if ((mg.need >> s) & 1) { fx sp = mini_speed(mg.c[s].power); if (sp > best) best = sp; }
            sfx_cue(fx_div(best, MAX_SHOT_SPEED));
        } else ms_settle();                          /* not every shot is in yet: settled already */
        break; }
    case MA_ABORT: ms_to_pick(); ms_settle(); break;
    case MA_EXIT:  ms_leave(); net_settle_now(); break;
    default: break;
    }
}

/* the other console's action, while the pool game is frozen by its pause (its MINI GAMES) */
static void ms_remote_from_pool(const net_act_t *a)
{
    if ((u8)a->called != MA_SESSION) { net_settle_now(); return; }   /* (never: the session comes first) */
    if (paused) pause_close();
    ms_enter(FALSE, JOY_1);
    ms_apply(a);
}

/* ------------------------------------------------------------------ panels */

static void ms_panel_clear(void)                     /* the big panel (main.c panel_draw), its header band */
{
    panel_draw(QX, QY, QW, QH);
    panel_band(QY, PT_HEAD);
}
static void ms_centre(u16 y, const char *t, bool hi)
{
    u16 n = 0; while (t[n]) n++;
    if (n > QW) n = QW;
    pause_text((u16)(QX + (QW - n) / 2), y, t, hi);
}
static void ms_rule(u16 y) { panel_band(y, PT_SEP); }

static const char *const lv_name[4] = { "BEGINNER", "EASY", "NORMAL", "PRO" };

static void ms_draw_setup(void)
{
    char l[QW + 1], dev[24];
    ms_panel_clear();
    ms_centre(QY, "MINI GAMES - WHO'S PLAYING?", TRUE);
    ms_rule(QY + 1);
    for (int s = 0; s < MG_SEATS; s++) {
        const char *what;
        char v[24];
        if (ms_kind[s] == SK_OFF) what = "SITS OUT";
        else if (ms_kind[s] == SK_CPU) { snprintf(v, sizeof v, "CPU %s", lv_name[ms_level[s]]); what = v; }
        else {
            if (netplay && !net_seat_local(&md_net, s)) snprintf(dev, sizeof dev, "OTHER CONSOLE");
            else joy_name(ms_seat_joy(s), dev, sizeof dev);
            snprintf(v, sizeof v, "PLAYS (%s)", dev); what = v;
        }
        snprintf(l, sizeof l, " %c%-8s %s", ms_row == s ? '>' : ' ', s < game_seats(&game) ? names[s] : "EXTRA", what);
        pause_text(QX, (u16)(QY + 3 + s * 2), l, ms_row == s);
    }
    int n = 0; for (int s = 0; s < MG_SEATS; s++) n += ms_kind[s] != SK_OFF;
    snprintf(l, sizeof l, " %cLET'S PLAY!", ms_row == 4 ? '>' : ' ');
    pause_text(QX, QY + 12, l, ms_row == 4);
    ms_centre(QY + 14, n < 2 ? "AT LEAST 2 PLAYERS (CPUS COUNT)" : "", FALSE);
    ms_rule(QY + QH - 4);
    ms_centre(QY + QH - 3, "U/D SELECT  L/R CHANGE", FALSE);
    ms_centre(QY + QH - 2, "A PLAY  B BACK TO POOL", FALSE);
    ms_centre(QY + QH - 1, "NOTHING IN THE MINI GAMES IS SAVED", FALSE);
}

static void ms_wins_line(char *l, u16 n)
{
    u16 k = 0;
    snprintf(l, n, "WINS:");
    while (l[k]) k++;
    for (int s = 0; s < MG_SEATS; s++) {
        if (!((ms_in >> s) & 1)) continue;
        char nm5[6];
        snprintf(nm5, sizeof nm5, "%s", ms_nm[s]);
        if (k + 1 < n) snprintf(l + k, (int)(n - k), " %s %d", nm5, ms_wins[s]);
        while (l[k]) k++;
    }
}

static void ms_draw_pick(void)
{
    char l[QW + 1];
    ms_panel_clear();
    ms_centre(QY, "MINI GAMES", TRUE);
    ms_rule(QY + 1);
    for (u8 i = 0; i < MS_PICK_ITEMS; i++) {
        const u8 col = i / 11, row = i % 11;
        const char *n = i < MG_COUNT ? mini_name(i) : i == MS_RANDOM ? "RANDOM!" : "BACK TO POOL";
        const bool sel = ms_lead && ms_sel == i;
        snprintf(l, sizeof l, "%c%-16s", sel ? '>' : ' ', n);
        pause_text((u16)(QX + 1 + col * 18), (u16)(QY + 2 + row), l, sel);
    }
    ms_rule(QY + 14);
    if (!ms_lead) {
        ms_centre(QY + 16, "THE OTHER CONSOLE IS CHOOSING", TRUE);
        ms_centre(QY + 17, "A GAME...", FALSE);
    } else if (ms_sel < MG_COUNT) {
        for (int k = 0; k < 3; k++) ms_centre((u16)(QY + 15 + k), mini_rules(ms_sel, k), FALSE);
    } else if (ms_sel == MS_RANDOM) ms_centre(QY + 16, "ANY GAME AT ALL - SURPRISE!", FALSE);
    else ms_centre(QY + 16, "BACK TO THE POOL GAME, AS IT WAS", FALSE);
    ms_wins_line(l, sizeof l);
    ms_centre(QY + 19, l, FALSE);
    ms_centre(QY + 21, ms_lead ? "U/D/L/R SELECT  A PLAY" : "", FALSE);
}

static const char *ms_controls(int line)
{
    const u8 in = mini_input(&mg);
    if (in == MU_POCKET) return line == 0 ? "D-PAD: CHOOSE YOUR POCKET" : "A: LOCK IN   B: CHANGE YOUR MIND";
    if (line == 0) return "L/R AIM (HOLD C: FINE)  U/D POWER";
    if (in == MU_CALL) return "TAP B: CALL 1-5   A: SHOOT";
    return mini_turn_based(mg.game) ? "A: SHOOT" : "A: LOCK IN   B: CHANGE YOUR MIND";
}

static void ms_draw_intro(void)
{
    ms_panel_clear();
    ms_centre(QY + 1, mini_name(mg.game), TRUE);
    ms_rule(QY + 3);
    for (int k = 0; k < 3; k++) ms_centre((u16)(QY + 5 + k), mini_rules(mg.game, k), FALSE);
    ms_rule(QY + 9);
    ms_centre(QY + 11, mini_turn_based(mg.game) ? "ONE AT A TIME" : "EVERYONE SHOOTS AT ONCE!", TRUE);
    ms_centre(QY + 13, ms_controls(0), FALSE);
    ms_centre(QY + 14, ms_controls(1), FALSE);
    ms_centre(QY + 15, "HOLD START: PAUSE", FALSE);
    ms_centre(QY + 18, "A: GO!", TRUE);
}

static void ms_draw_over(void)
{
    char l[QW + 1], v[16];
    ms_panel_clear();
    ms_centre(QY + 1, "GAME OVER", TRUE);
    ms_centre(QY + 2, mini_name(mg.game), FALSE);
    ms_rule(QY + 3);
    uint8_t ord[MG_SEATS];
    const int n = mini_rank(&mg, ord);
    for (int k = 0; k < n; k++) {
        const int s = ord[k];
        mini_seat_text(&mg, s, v, sizeof v);
        snprintf(l, sizeof l, "%c %-8s %8s", (mg.win_mask >> s) & 1 ? '*' : ' ', ms_nm[s], v);
        pause_text(QX + 9, (u16)(QY + 5 + k * 2), l, (mg.win_mask >> s) & 1);
    }
    mini_result_text(&mg, l, sizeof l);
    ms_centre(QY + 14, l, TRUE);
    ms_wins_line(l, sizeof l);
    ms_centre(QY + 16, l, FALSE);
    ms_centre(QY + 19, ms_lead ? "A: CHOOSE ANOTHER GAME" : "A: CONTINUE", FALSE);
    ms_centre(QY + 20, ms_lead ? "B: BACK TO THE POOL GAME" : "THE OTHER CONSOLE CHOOSES NEXT", ms_lead);
}

static void ms_draw_pause(void)
{
    char l[QW + 1];
    panel_draw(10, 9, 20, 9);
    panel_band(9, PT_HEAD);
    ms_centre(9, "PAUSED", TRUE);
    static const char *const it_lead[3] = { "RESUME", "END THIS GAME", "BACK TO POOL" };
    static const char *const it_follow[2] = { "RESUME", "QUIT TO MENU" };
    const u8 n = ms_lead ? 3 : 2;
    for (u8 r = 0; r < n; r++) {
        snprintf(l, sizeof l, "%c%s", ms_prow == r ? '>' : ' ', ms_lead ? it_lead[r] : it_follow[r]);
        pause_text(12, (u16)(11 + r), l, ms_prow == r);
    }
    pause_text(11, 16, netplay ? "THE GAME GOES ON" : "", FALSE);
}

/* ------------------------------------------------------------------ the game screen */

static bool ms_aiming(int s)                 /* a person here is lining up now */
{
    return mg.phase == MP_AIM && ms_human(s) && ms_local(s) && ((mg.need >> s) & 1) && !((mg.done >> s) & 1);
}

static void ms_draw_hud(void)
{
    char b[41], v[16];
    for (int s = 0; s < MG_SEATS; s++) {
        const u16 x = (u16)(s * 10);
        if (!((ms_in >> s) & 1)) { hud_text(x, HUD_TOP, 10, "", PAL2); hud_text(x, HUD_BAR, 10, "", PAL2); continue; }
        mini_seat_text(&mg, s, v, sizeof v);
        char n5[6]; snprintf(n5, sizeof n5, "%s", ms_nm[s]);
        const bool up = mg.phase == MP_AIM && ((mg.need >> s) & 1) && !((mg.done >> s) & 1);
        snprintf(b, sizeof b, "%c%-5s%s", up ? '>' : ' ', n5, v);
        hud_text(x, HUD_TOP, 10, b, up ? PAL3 : PAL2);
        /* the bottom row: what each seat is doing */
        const char *st = "";
        char tmp[12];
        if (mg.phase == MP_AIM && ((mg.need >> s) & 1)) {
            if ((mg.done >> s) & 1) st = "READY";
            else if (ms_cpu(s)) st = ms_local(s) && ms_ready[s] ? "READY" : "THINKING";
            else if (!ms_local(s)) st = "AIMING";
            else if (ms_locked[s]) st = "READY";
            else if (mini_input(&mg) == MU_POCKET) st = "PICK";
            else {
                if (mini_input(&mg) == MU_CALL) snprintf(tmp, sizeof tmp, "%d%% CALL%d", ms_aim[s].power * 100 / 255, ms_aim[s].opt);
                else snprintf(tmp, sizeof tmp, "POW %d%%", ms_aim[s].power * 100 / 255);
                st = tmp;
            }
        } else if (mg.flags[s] & MF_ZOMBIE) st = "ZOMBIE";
        else if (mg.flags[s] & MF_OUT) st = "OUT";
        hud_text(x, HUD_BAR, 10, st, PAL2);
    }
    hud_text(0, HUD_MSG, 40, mini_msg, PAL2);
    /* the prompt and the clock */
    bool any = FALSE;
    for (int s = 0; s < MG_SEATS; s++) any |= ms_aiming(s) && !ms_locked[s];
    if (any) {
        snprintf(b, sizeof b, " %s", ms_controls(0));
        hud_text(0, HUD_HELP - 1, 40, b, PAL0);
        snprintf(b, sizeof b, " %s", ms_controls(1));
        hud_text(0, HUD_HELP, 32, b, PAL0);
        const u16 sec = (u16)((ms_clock + 59) / 60);
        snprintf(b, sizeof b, "%d:%d%d", sec / 60, (sec % 60) / 10, sec % 10);
        hud_text(34, HUD_HELP, 6, b, sec <= 5 ? PAL3 : PAL2);
    } else {
        hud_text(0, HUD_HELP - 1, 40, "", PAL0);
        hud_text(0, HUD_HELP, 40, mg.phase == MP_ROLL ? "" : mg.phase == MP_AIM ? " WAITING..." : "", PAL2);
    }
}

#define MS_TX(px) ((s16)(TABLE_LEFT + (px)))
#define MS_TY(py) ((s16)(TABLE_TOP + (py)))

/* a seat's aim: six dots out from its ball as far as it would roll on its own (up to half the table),
   and a ghost ball where it would stop */
static void ms_draw_aim(int s, bool locked)
{
    const int id = mg.ball[s];
    if (id >= NUM_BALLS || table.balls[id].state != BALL_ON_TABLE) return;
    fx dx, dy;
    aim16_dir(ms_aim[s].aim, &dx, &dy);
    const s16 bx = scr_x(table.balls[id].x), by = scr_y(table.balls[id].y);
    const u32 vv = (u32)mini_speed(ms_aim[s].power) >> 8;     /* speed x 256 */
    u32 d = vv * vv / 524;                                       /* pixels it rolls (mini.c's model) */
    if (d > 128) d = 128;
    if (d < 12) d = 12;
    for (int k = 1; k <= 6; k++) {
        if (locked && (k & 1) == ((anim_tick >> 3) & 1)) continue;   /* locked in: the dots blink */
        const s32 r = (s32)(d * (u32)k / 6);
        const s16 x = (s16)(bx + ((dx * r) >> 16)), y = (s16)(by + ((dy * r) >> 16));
        spr_add(x - 4, y - 4, ATTR_FX(k == 6 ? FT_GHOST : FT_DOT));
    }
}

static void ms_draw_sprites(void)
{
    spr_n = 0;
    if (ms != MS_PLAY || ms_paused) { panel_sparkles(); spr_end(); return; }   /* a panel is up: sparkles, no balls */
    s16 sx[NUM_BALLS], sy[NUM_BALLS];
    bool on[NUM_BALLS];
    /* markers */
    mg_mark_t mk[8];
    const int nm_ = mini_marks(&mg, &table, mk, 8);
    for (int i = 0; i < nm_; i++) {
        const mg_mark_t *k = &mk[i];
        switch (k->kind) {
        case MK_RING: {
            static const s8 rc[8][2] = { {16,0}, {11,11}, {0,16}, {-11,11}, {-16,0}, {-11,-11}, {0,-16}, {11,-11} };
            for (int j = 0; j < 8; j++)
                spr_add((s16)(MS_TX(k->x) + rc[j][0] * k->r / 16 - 4), (s16)(MS_TY(k->y) + rc[j][1] * k->r / 16 - 4), ATTR_GUIDE(FT_SMALL));
            spr_add(MS_TX(k->x) - 4, MS_TY(k->y) - 4, ATTR_GUIDE(FT_DOT));
            break; }
        case MK_POCKET:
            if (anim_tick & 16) spr_add(MS_TX(k->x) - 4, MS_TY(k->y) - 4, k->seat < MG_SEATS ? ball_attr((u8)(1 + k->seat)) : ATTR_GUIDE(FT_GHOST));
            break;
        case MK_DANGER:
            if ((anim_tick & (k->seat ? 4 : 16)) || mg.game != MG_POTATO) spr_add(MS_TX(k->x) - 4, MS_TY(k->y) - 4, ATTR_FX(FT_BADRING));
            break;
        default: spr_add(MS_TX(k->x) - 4, MS_TY(k->y) - 4, ATTR_GUIDE(FT_GHOST)); break;
        }
    }
    /* aims: our people, and our CPUs once they have decided */
    if (mg.phase == MP_AIM && mini_input(&mg) != MU_POCKET)
        for (int s = 0; s < MG_SEATS; s++) {
            if (!((mg.need >> s) & 1) || !ms_local(s)) continue;
            if (ms_human(s) && !((mg.done >> s) & 1)) ms_draw_aim(s, ms_locked[s]);
            else if (ms_cpu(s) && ms_ready[s] && !((mg.done >> s) & 1)) ms_draw_aim(s, TRUE);
        }
    if (mg.phase == MP_AIM && mini_input(&mg) == MU_POCKET)   /* the pockets being chosen */
        for (int s = 0; s < MG_SEATS; s++)
            if (ms_aiming(s) && ((anim_tick >> 2) & 1)) {
                static const s16 pk[6][2] = { {-1,-1}, {257,-1}, {-1,129}, {257,129}, {128,-5}, {128,133} };
                const u8 p = ms_aim[s].opt % 6;
                spr_add(MS_TX(pk[p][0]) - 4 + s, MS_TY(pk[p][1]) - 4, ball_attr((u8)(1 + s)));
            }
    /* balls */
    for (u8 id = 0; id < NUM_BALLS; id++)
        if (!prev_on[id] && table.balls[id].state == BALL_ON_TABLE) roll_reset(id);
    roll_update();
    for (u8 id = 0; id < NUM_BALLS; id++) {
        const ball_t *b = &table.balls[id];
        on[id] = b->state == BALL_ON_TABLE;
        if (on[id]) {
            sx[id] = scr_x(b->x); sy[id] = scr_y(b->y);
            if (!prev_on[id] || pot_anim[id]) pot_anim[id] = 0;
            prev_on[id] = 1;
            pot_x0[id] = sx[id]; pot_y0[id] = sy[id];
            spr_add(sx[id] - 4, sy[id] - 4, ball_attr(id));
        } else {
            if (prev_on[id]) { prev_on[id] = 0; if (mg.phase == MP_ROLL || mg.phase == MP_RESULT) start_pot_anim(id, pot_x0[id], pot_y0[id]); }
            if (pot_anim[id]) {
                u8 f = POT_FRAMES - pot_anim[id];
                s16 x0 = pot_x0[id], y0 = pot_y0[id];
                s16 px = x0 + (pot_x1[id] - x0) * f / POT_FRAMES, py = y0 + (pot_y1[id] - y0) * f / POT_FRAMES;
                u8 st = f < 3 ? 0xFF : (f < 6 ? 0 : (f < 9 ? 1 : 2));
                spr_add(px - 4, py - 4, st == 0xFF ? ball_attr(id) : ATTR_BALL(shrink_tile(id, st)));
                pot_anim[id]--;
            }
        }
    }
    for (u8 id = 0; id < NUM_BALLS; id++) if (on[id]) spr_add(sx[id] - 3, sy[id] - 3, ATTR_FX(FT_SHADOW));
    spr_end();
}

/* ------------------------------------------------------------------ input */

static void ms_aim_pad(int s, u16 pad, u16 pr)
{
    mg_commit_t *c = &ms_aim[s];
    const u8 in = mini_input(&mg);
    if (ms_locked[s]) {
        if ((pr & K_B) && !mini_turn_based(mg.game)) { ms_locked[s] = FALSE; sfx_ui(UI_MOVE); }
        return;
    }
    if (in == MU_POCKET) {                       /* round the pockets: top left, top middle, top right, bottom right... */
        static const u8 ring[6] = { 0, 4, 1, 3, 5, 2 };
        u8 k = 0; while (k < 6 && ring[k] != c->opt) k++;
        if (k >= 6) k = 0;
        if (pr & (K_RIGHT | K_UP)) { k = (u8)((k + 1) % 6); sfx_ui(UI_MOVE); }
        if (pr & (K_LEFT | K_DOWN)) { k = (u8)((k + 5) % 6); sfx_ui(UI_MOVE); }
        c->opt = ring[k];
    } else {
        const bool fine = pad & K_C;
        if (pad & (K_LEFT | K_RIGHT)) {
            if (ms_hold_lr[s] < 255) ms_hold_lr[s]++;
            const s16 d = (pr & (K_LEFT | K_RIGHT)) ? (fine ? 4 : 32) : ms_hold_lr[s] > 12 ? (fine ? 8 : 96) : 0;
            c->aim = (u16)((c->aim + ((pad & K_RIGHT) ? d : -d)) & (AIM16_TURN - 1));
        } else ms_hold_lr[s] = 0;
        if (pad & (K_UP | K_DOWN)) {
            if (ms_hold_ud[s] < 255) ms_hold_ud[s]++;
            const s16 d = (pr & (K_UP | K_DOWN)) ? 1 : ms_hold_ud[s] > 10 ? 2 : 0;
            s16 p = (s16)(c->power + ((pad & K_UP) ? d : -d));
            c->power = (u8)(p < 4 ? 4 : p > 255 ? 255 : p);
        } else ms_hold_ud[s] = 0;
        if (in == MU_CALL && (pr & K_B)) { c->opt = (u8)(c->opt % 5 + 1); sfx_ui(UI_CHANGE); }
    }
    if (pr & K_A) { ms_locked[s] = TRUE; sfx_ui(UI_SELECT); }
}

/* each pad works the first of its seats still lining up */
static void ms_play_input(void)
{
    u16 used = 0;
    for (int s = 0; s < MG_SEATS; s++) {
        if (!ms_aiming(s)) continue;
        const u16 j = ms_seat_joy(s);
        if (used & (1u << j)) continue;
        if (!ms_locked[s] || !mini_turn_based(mg.game)) used |= (u16)(1u << j);
        ms_aim_pad(s, ms_joy_now[j], ms_joy_pressed[j]);
    }
}

/* ------------------------------------------------------------------ one frame */

static void ms_aim_frame(void)
{
    /* a new aiming phase (the table rolled, or a new round): every aim starts again */
    if (ms_round_key != 1) { ms_aim_reset(); ms_round_key = 1; }
    ms_play_input();
    /* the clock: time up locks everyone in where they are */
    bool waiting_person = FALSE;
    for (int s = 0; s < MG_SEATS; s++) waiting_person |= ms_aiming(s) && !ms_locked[s];
    if (waiting_person && !ms_paused) {
        if (ms_clock) ms_clock--;
        if (!ms_clock) for (int s = 0; s < MG_SEATS; s++) if (ms_aiming(s)) ms_locked[s] = TRUE;
    }
    /* our CPUs make up their minds */
    for (int s = 0; s < MG_SEATS; s++) {
        if (!ms_cpu(s) || !ms_local(s) || !((mg.need >> s) & 1) || ((mg.done >> s) & 1) || ms_ready[s]) continue;
        if (ms_cpu_wait[s]) { ms_cpu_wait[s]--; continue; }
        mini_cpu(&mg, &table, s, ms_level[s], &ms_rng, &ms_aim[s]);
        ms_ready[s] = TRUE;
        ms_cpu_wait[s] = 30;                     /* its aim shows for half a second */
        break;                                   /* one a frame */
    }
    /* the next commit, in seat order, when it is ours and ready */
    const int s = mini_next_seat(&mg);
    if (s < 0 || !ms_local(s)) return;
    const bool go = ms_human(s) ? ms_locked[s] : (ms_ready[s] && ms_cpu_wait[s] == 0);
    if (ms_cpu(s) && ms_ready[s] && ms_cpu_wait[s]) ms_cpu_wait[s]--;
    if (!go || !ms_can_act()) return;
    net_act_t a;
    a.kind = NA_MINI; a.called = MA_COMMIT; a.call_pocket = (s8)s; a.flag = ms_aim[s].opt;
    a.a = ms_aim[s].aim; a.b = ms_aim[s].power; a.c = 0; a.d = a.e = 0;
    ms_send(MA_COMMIT, (s8)s, a.flag, a.a, a.b, 0);
    ms_apply(&a);
}

static void ms_mini_pause_input(u16 pr)
{
    const u8 n = ms_lead ? 3 : 2;
    if (pr & K_UP) { ms_prow = (u8)((ms_prow + n - 1) % n); sfx_ui(UI_MOVE); ms_draw_pause(); }
    if (pr & K_DOWN) { ms_prow = (u8)((ms_prow + 1) % n); sfx_ui(UI_MOVE); ms_draw_pause(); }
    if (pr & (K_START | K_B)) { ms_paused = FALSE; ms_table_bg(); sfx_ui(UI_MOVE); return; }
    if (!(pr & K_A)) return;
    sfx_ui(UI_SELECT);
    if (ms_prow == 0) { ms_paused = FALSE; ms_table_bg(); return; }
    if (!ms_lead) { ms_leave(); back_to_title(); return; }           /* QUIT TO MENU (the link game ends) */
    if (!ms_can_act()) return;                                       /* the link is busy: try again */
    ms_paused = FALSE; ms_table_bg();
    if (ms_prow == 1) { ms_send(MA_ABORT, -1, 0, 0, 0, 0); net_act_t a; a.called = MA_ABORT; ms_apply(&a); }
    else { ms_send(MA_EXIT, -1, 0, 0, 0, 0); if (netplay) net_send_pause(&md_net, FALSE); net_act_t a; a.called = MA_EXIT; ms_apply(&a); }
}

/* the mini games' net frame: the link, a lost link, a resync */
static bool ms_net_frame(void)
{
    if (!netplay) return TRUE;
    net_frame(&md_net);
    if (!net_over && (md_net.lost || md_net.peer_quit)) {
        net_over = TRUE;
        snprintf(mini_msg, sizeof mini_msg, "%s", md_net.lost ? " LINK LOST - NOT COUNTED. A: MENU" : " THE OTHER CONSOLE QUIT. A: MENU");
        alone_frames = 0;
#ifdef NP_LINKDBG
        ld_keep(md_net.desyncs, &md_link);
#endif
        mini_msg_serial++;
        ms = MS_PLAY; ms_paused = FALSE; ms_drawn = FALSE;
        ms_table_bg();
    }
    if (net_over) {
        if ((ms_joy_pressed[JOY_1] & (K_A | K_C | K_START)) || left_alone()) { ms_leave(); back_to_title(); }
        return FALSE;
    }
    if (net_need_state(&md_net)) {
        memcpy(md_net_stage, &mg, sizeof mg);
        memcpy(md_net_stage + sizeof mg, &table, sizeof table);
        net_send_state(&md_net);
    }
    if (net_state_ready(&md_net)) {
        memcpy(&mg, md_net_stage, sizeof mg);
        memcpy(&table, md_net_stage + sizeof mg, sizeof table);
        for (u8 i = 0; i < NUM_BALLS; i++) { prev_on[i] = table.balls[i].state == BALL_ON_TABLE; pot_anim[i] = 0; }
        net_state_taken(&md_net, mini_hash(&mg, &table));
        ms_round_key = 0xFF;
        if (mg.phase != MP_IDLE && ms != MS_PLAY) { ms = MS_PLAY; ms_drawn = FALSE; ms_table_bg(); }
    }
    /* the other console's action, when we are where it can apply */
    const bool ready = (ms == MS_PICK || ms == MS_OVER || ms == MS_SETUP) ? TRUE : (mg.phase == MP_AIM);
    if (ready) { net_act_t a; if (net_remote(&md_net, &a) && a.kind == NA_MINI) ms_apply(&a); }
    return TRUE;
}

static u8 ms_levels_packed(void) { u8 v = 0; for (int s = 0; s < MG_SEATS; s++) v |= (u8)((ms_level[s] & 3) << (2 * s)); return v; }

static void ms_setup_input(u16 pr)
{
    if (pr & K_UP) { ms_row = (u8)((ms_row + 4) % 5); sfx_ui(UI_MOVE); ms_drawn = FALSE; }
    if (pr & K_DOWN) { ms_row = (u8)((ms_row + 1) % 5); sfx_ui(UI_MOVE); ms_drawn = FALSE; }
    const s8 d = (pr & K_RIGHT) ? 1 : (pr & K_LEFT) ? -1 : 0;
    if (d && ms_row < 4) {
        const int s = ms_row;
        /* the choices: a person's seat PLAYS / CPU x4 / SITS OUT; an extra seat CPU x4 / SITS OUT */
        const bool person = s < game_seats(&game) && !game_seat_cpu(&game, s);
        u8 v = ms_kind[s] == SK_HUMAN ? 0 : ms_kind[s] == SK_CPU ? (u8)(1 + ms_level[s]) : 5;
        do v = (u8)((v + 6 + d) % 6); while (v == 0 && !person);
        ms_kind[s] = v == 0 ? SK_HUMAN : v == 5 ? SK_OFF : SK_CPU;
        if (v >= 1 && v <= 4) ms_level[s] = (u8)(v - 1);
        sfx_ui(UI_CHANGE); ms_drawn = FALSE;
    }
    if (pr & K_B) { sfx_ui(UI_MOVE); ms_leave(); paused = TRUE; pause_row = 0; pause_confirm = 0; pause_joy = ms_joy; pause_draw(); return; }
    if ((pr & (K_A | K_START)) && ms_row == 4) {
        u8 in = 0, cpu = 0;
        for (int s = 0; s < MG_SEATS; s++) {
            if (ms_kind[s] != SK_OFF) in |= (u8)(1u << s);
            if (ms_kind[s] == SK_CPU) cpu |= (u8)(1u << s);
        }
        int n = 0; for (int s = 0; s < MG_SEATS; s++) n += (in >> s) & 1;
        if (n < 2) { sfx_foul(); return; }
        if (!ms_can_act()) return;
        net_act_t a; a.kind = NA_MINI; a.called = MA_SESSION; a.a = in; a.b = cpu; a.c = ms_levels_packed();
        ms_send(MA_SESSION, -1, 0, a.a, a.b, a.c);
        ms_apply(&a);
    } else if (pr & K_A) { ms_row = 4; ms_drawn = FALSE; sfx_ui(UI_MOVE); }
}

static void ms_pick_input(u16 pr)
{
    if (!ms_lead) return;
    u8 col = ms_sel / 11, row = ms_sel % 11;
    if (pr & K_UP)    { row = (u8)((row + 10) % 11); sfx_ui(UI_MOVE); }
    if (pr & K_DOWN)  { row = (u8)((row + 1) % 11); sfx_ui(UI_MOVE); }
    if (pr & (K_LEFT | K_RIGHT)) { col ^= 1; sfx_ui(UI_MOVE); }
    u8 nsel = (u8)(col * 11 + row);
    if (nsel >= MS_PICK_ITEMS) nsel = MS_PICK_ITEMS - 1;
    if (nsel != ms_sel) { ms_sel = nsel; ms_drawn = FALSE; }
    if (!(pr & (K_A | K_START)) && !(pr & K_B)) return;
    if (!ms_can_act()) return;
    sfx_ui(UI_SELECT);
    net_act_t a; a.kind = NA_MINI;
    if (ms_sel == MS_BACK || (pr & K_B)) {
        a.called = MA_EXIT; ms_send(MA_EXIT, -1, 0, 0, 0, 0);
        if (netplay) net_send_pause(&md_net, FALSE);
        ms_apply(&a); return;
    }
    u8 g = ms_sel;
    ms_rng = ms_rng * 1103515245u + 12345u + vtimer;
    if (g == MS_RANDOM) g = (u8)((ms_rng >> 16) % MG_COUNT);
    a.called = MA_START; a.a = g; a.b = (fx)(ms_rng ^ (vtimer << 16));
    ms_send(MA_START, -1, 0, a.a, a.b, 0);
    ms_apply(&a);
}

/* every frame while the mini games are up (instead of the pool game's frame) */
static void mini_frame(void)
{
    ms_read_pads();
    /* the menus: whoever opened them, pad 1, or any other person of ours at the table */
    u16 pr = ms_joy_pressed[ms_joy] | (ms_joy != JOY_1 ? ms_joy_pressed[JOY_1] : 0);
    for (int s = 0; s < game_seats(&game) && s < MG_SEATS; s++)
        if (!game_seat_cpu(&game, s) && ms_local(s) && ms_seat_joy(s) < 8) pr |= ms_joy_pressed[ms_seat_joy(s)];
    if (!ms_net_frame()) { ms_draw_sprites(); ms_draw_hud(); anim_tick++; return; }
    if (app != APP_MINI) return;                 /* an action just took us back to the pool game */

    switch (ms) {
    case MS_SETUP:
        if (!ms_drawn) { ms_draw_setup(); ms_drawn = TRUE; }
        ms_setup_input(pr);
        if (app == APP_MINI && ms == MS_SETUP && !ms_drawn) { ms_draw_setup(); ms_drawn = TRUE; }
        break;
    case MS_PICK:
        if (!ms_drawn) { hud_clear(); ms_draw_pick(); ms_drawn = TRUE; }
        ms_pick_input(pr);
        if (app == APP_MINI && ms == MS_PICK && !ms_drawn) { ms_draw_pick(); ms_drawn = TRUE; }
        break;
    case MS_INTRO: {
        if (!ms_drawn) { hud_clear(); ms_draw_intro(); ms_drawn = TRUE; }
        u16 any = 0;
        for (u16 j = 0; j < 8; j++) any |= ms_joy_pressed[j];
        if (++ms_timer > 20 && ((any & (K_A | K_START)) || ms_timer > 600 || mg.phase != MP_AIM)) {
            ms = MS_PLAY; ms_drawn = FALSE; ms_table_bg(); hud_clear(); ms_timer = 0;
        }
        break; }
    case MS_PLAY:
        if (!ms_drawn) { ms_table_bg(); ms_drawn = TRUE; }
        /* pause: hold START on any of our people's pads (MODE on a 6-button pad) */
        if (!ms_paused) {
            u16 held = 0, mode = 0;
            for (int s = 0; s < MG_SEATS; s++) if (ms_human(s) && ms_local(s)) { held |= ms_joy_now[ms_seat_joy(s)]; mode |= ms_joy_pressed[ms_seat_joy(s)]; }
            held |= ms_joy_now[ms_joy];
            if (held & K_START) { if (ms_start_held < 255) ms_start_held++; } else ms_start_held = 0;
            if (ms_start_held == MS_PAUSE_HOLD || (mode & K_MODE)) { ms_paused = TRUE; ms_prow = 0; sfx_ui(UI_SELECT); ms_draw_pause(); }
        } else ms_mini_pause_input(pr);
        if (app != APP_MINI) return;
        if (ms_paused && !netplay) break;        /* off the link, the pause stops everything */
        if (mg.phase == MP_AIM) ms_aim_frame();
        else if (mg.phase == MP_ROLL) {
            ms_round_key = 0;
            sfx_physics_before(&table);
            const bool done = mini_step(&mg, &table);
            sfx_physics_after(&table);
            if (done) {
                ms_timer = 0;
                if (mini_sound == 2) sfx_foul(); else if (mini_sound == 1) sfx_ui(UI_CHANGE);
            }
        } else if (mg.phase == MP_RESULT) {
            if (++ms_timer >= MS_RESULT_FRAMES) {
                mini_next(&mg, &table);
                if (mg.phase == MP_AIM || mg.phase == MP_OVER) ms_settle();   /* the action has settled */
                if (mg.phase == MP_OVER) {
                    for (int s = 0; s < MG_SEATS; s++) if ((mg.win_mask >> s) & 1) ms_wins[s]++;
                    sfx_win(); ms_timer = 0;
                }
            }
        } else if (mg.phase == MP_OVER) {
            if (++ms_timer > 90) { ms = MS_OVER; ms_drawn = FALSE; }
        }
        break;
    case MS_OVER:
        if (!ms_drawn) { hud_clear(); ms_draw_over(); ms_drawn = TRUE; }
        if (pr & (K_A | K_START)) { sfx_ui(UI_SELECT); ms_to_pick(); }
        else if ((pr & K_B) && ms_lead && ms_can_act()) {   /* straight back to the pool game */
            sfx_ui(UI_SELECT);
            ms_send(MA_EXIT, -1, 0, 0, 0, 0);
            if (netplay) net_send_pause(&md_net, FALSE);
            net_act_t a; a.kind = NA_MINI; a.called = MA_EXIT; ms_apply(&a);
        }
        break;
    }
    if (app != APP_MINI) return;
    ms_draw_sprites();
    if (ms == MS_PLAY) ms_draw_hud();
    hud_glow();
    anim_tick++;
}

/* the pause menu's MINI GAMES: the setup screen, seats as the pool game has them */
static bool mini_open(u16 joy)
{
    if (netplay && !net_can_act(&md_net)) return FALSE;   /* a shot still rolling, or the link busy */
    ms_enter(TRUE, joy);
    for (int s = 0; s < MG_SEATS; s++) {
        if (s < game_seats(&game)) {
            ms_kind[s] = game_seat_cpu(&game, s) ? SK_CPU : SK_HUMAN;
            const int lv = game_seat_level(&game, s);
            ms_level[s] = (u8)(lv < 0 ? 2 : lv > 3 ? 3 : lv);
        } else { ms_kind[s] = SK_OFF; ms_level[s] = 2; }
    }
    ms = MS_SETUP; ms_row = 4; ms_drawn = FALSE;
    return TRUE;
}
