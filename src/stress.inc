/* stress.inc (included by main.c, debug build) - the link stress test and the recorder's screens.
 *
 * LINK TEST only ever ran with the console idle. This runs the same numbered packets while the console does a real
 * game's work: two PRO CPUs playing on the real physics, with the sprites, music and sounds, then more and more of
 * the same physics on top, then saving, then dead stops. The host decides when each stage ends, so both consoles
 * are always on the same one. */
bool stress_req;                                       /* title.c: A on the LINK TEST screen */
extern bool stress_host(void);

typedef struct { const char *name; u8 secs, game, music, save, stop; u16 burn; } st_def_t;
static const st_def_t ST[] = {
    { "LINK ONLY",      20, 0, 0, 0,  0,   0 },
    { "MUSIC",          20, 0, 1, 0,  0,   0 },
    { "GAME",           45, 1, 0, 0,  0,   0 },
    { "GAME+MUSIC",     60, 1, 1, 0,  0,   0 },
    { "+50% WORK",   30, 1, 1, 0,  0,  50 },
    { "+100% WORK",   30, 1, 1, 0,  0, 100 },
    { "+200% WORK",   30, 1, 1, 0,  0, 200 },
    { "+400% WORK",   30, 1, 1, 0,  0, 400 },
    { "SAVING",         20, 1, 1, 1,  0,   0 },
    { "STOP 10", 15, 1, 1, 0, 10,   0 },
    { "STOP 20", 15, 1, 1, 0, 20,   0 },
    { "FORCE DROPS", 30, 1, 1, 0, 50,   0 },            /* longer than the link waits: how fast does it come back? */
};
#define ST_N ((u8)(sizeof ST / sizeof ST[0]))
typedef struct { u16 load, peak, gap, back, drops, bad, wrong; u8 tag; u32 noise, moves, stomp; } st_res_t;
static st_res_t sres[ST_N];
static u8 sstage; static bool srunning, sdone;
static u32 st_stopped, st_t0, st_moves0, st_bad0, st_sent, st_expect, st_heard; static u16 st_drop0, st_wrong; static bool st_first;
static music_cfg_t st_mus;
static table_t st_tab;                                 /* the spare table the extra work is done on */

static u32 st_hz(void) { return SYS_isPAL() ? 50 : 60; }

static char dbg_tag(void)                              /* what the game is doing, one letter */
{
    if (app == APP_MINI) return 'G';
    if (app != APP_PLAY) return 'L';
    if (save_flash > 55) return 'S';
    if (paused) return 'P';
    const phase_t p = game_phase(&game);
    if (p == PHASE_MOVING) return 'M';
    if (p == PHASE_FRAME_OVER) return 'O';
    if (cpu_to_play()) return cpu_state == CPU_THINK ? 'T' : 'C';
    return watching_turn() ? 'V' : 'A';
}

/* ---- the recorder's screens (plain text over a cleared screen; the title sets the screen up again after) ---- */
static void rp_line(u16 y, const char *s) { hud_text(0, y, 40, s, PAL2); }
static void rp_log(void)
{
    char b[48];
    rp_line(3, " DROPS, IN ORDER");
    rp_line(5, " #  TIME WHY   STEP LW CT DT  T WORK BACK");
    for (u8 i = 0; i < LD_LOG; i++) {
        const ld_drop_t *d = &ld.log[i];
        if (i >= ld.ndrop) { rp_line(7 + i, i ? "" : " NONE"); continue; }
        const u16 s = (u16)(d->vt / st_hz());
        const char hx[] = "0123456789ABCDEF";
        snprintf(b, sizeof b, " %-2u%2u:%u%u %c%c%-2u %2u/%-2u %c%c %c%c %c%c%c%c%3u%%%3u.%us", (unsigned)(i == LD_LOG - 1 ? ld.ndrop : i + 1), (unsigned)(s / 60), (unsigned)(s % 60 / 10), (unsigned)(s % 10),
                 d->cause, d->role, (unsigned)(d->stage + 1), (unsigned)d->nib, (unsigned)d->need,
                 hx[d->low >> 4], hx[d->low & 15], hx[d->ctrl >> 4], hx[d->ctrl & 15], hx[d->data >> 4], hx[d->data & 15], d->seen ? '+' : '-',
                 d->tag, (unsigned)d->load, (unsigned)(d->back / st_hz()), (unsigned)(d->back % st_hz() * 10 / st_hz()));
        rp_line(7 + i, b);
    }
    rp_line(15, " WHY: T=OTHER SIDE WENT SILENT");
    rp_line(16, "      L=NONSENSE LENGTH");
    rp_line(17, " THEN S=SENDING R=RECEIVING W=WAITING");
    rp_line(18, " T: M=BALLS MOVING T=CPU THINKING");
    rp_line(19, "    C=CPU SHOT A=AIMING V=WATCHING");
    rp_line(20, "    S=SAVING O=OVER P=PAUSED");
}
static void rp_head(void)
{
    char b[48];
    snprintf(b, sizeof b, " %s %s %s", NP_VERSION, ld.host ? "HOST" : "JOIN", SYS_isPAL() ? "PAL" : "NTSC");
    rp_line(1, b);
}
static void rp_wait(void) { SYS_doVBlankProcess(); }
static void rp_open(void)
{
    VDP_clearPlane(BG_A, TRUE); VDP_clearPlane(BG_B, TRUE);
    VDP_clearSprites(); VDP_updateSprites(1, DMA_QUEUE);
    hud_clear();
    VDP_waitDMACompletion();
    for (u8 y = 0; y < 28; y++) rp_line(y, "");
}
/* one key press at a time; returns what was pressed */
static u16 rp_key(void)
{
    static u16 prev = 0xFFFF;
    rp_wait();
    audio_frame();
    const u16 p = read_joy(JOY_1), n = p & ~prev;
    prev = p;
    return n;
}

static void rp_summary(void)                           /* a link game's own page */
{
    char b[48];
    rp_line(3, " LINK PLAY REPORT");
    const u32 s = (ld.t1 - ld.t0) / st_hz();
    snprintf(b, sizeof b, " PLAYED FOR       %u:%u%u", (unsigned)(s / 60), (unsigned)(s % 60 / 10), (unsigned)(s % 10)); rp_line(5, b);
    snprintf(b, sizeof b, " DROPS            %u", (unsigned)ld.ndrop); rp_line(7, b);
    snprintf(b, sizeof b, " SLOWEST RETURN   %u FRAMES", (unsigned)ld.back); rp_line(8, b);
    snprintf(b, sizeof b, " LONGEST SILENCE  %u FRAMES (%c) OF %u", (unsigned)ld.gap, ld.gap_tag, (unsigned)LINK_TIMEOUT); rp_line(9, b);
    snprintf(b, sizeof b, " STROBE GLITCHES  %u", (unsigned)ld.glitch); rp_line(11, b);
    snprintf(b, sizeof b, " UNSTEADY DATA    %u", (unsigned)ld.unsteady); rp_line(12, b);
    snprintf(b, sizeof b, " BAD CHECKSUMS    %u", (unsigned)ld.bad); rp_line(13, b);
    snprintf(b, sizeof b, " PORT CHANGED     %u", (unsigned)ld.stomp); rp_line(14, b);
    snprintf(b, sizeof b, " WORK  AVERAGE    %u%%", (unsigned)ld_pct(ld.frames ? ld.work_sum / ld.frames : 0)); rp_line(16, b);
    snprintf(b, sizeof b, " WORK  BUSIEST    %u%%", (unsigned)ld_pct(ld.work_max)); rp_line(17, b);
    snprintf(b, sizeof b, " OUT OF STEP      %u", (unsigned)ld.desyncs); rp_line(18, b);
}
static void rp_stress(void)
{
    char b[48];
    rp_line(3, " # STAGE      WORK PEAK MOVE  GAP NOI DR");
    for (u8 i = 0; i < ST_N; i++) {
        const st_res_t *r = &sres[i];
        if (i > sstage || (i == sstage && !sdone)) { snprintf(b, sizeof b, "%2u %-11s  -", (unsigned)(i + 1), ST[i].name); rp_line(5 + i, b); continue; }
        snprintf(b, sizeof b, "%2u %-11s %3u%%%4u%5u%4u%c%4u%3u", (unsigned)(i + 1), ST[i].name, (unsigned)r->load, (unsigned)r->peak,
                 (unsigned)(r->moves > 99999 ? 99999 : r->moves), (unsigned)(r->gap > 999 ? 999 : r->gap), r->tag ? r->tag : ' ', (unsigned)(r->noise > 999 ? 999 : r->noise), (unsigned)(r->drops > 99 ? 99 : r->drops));
        rp_line(5 + i, b);
    }
    u32 bad = 0, wr = 0, stp = 0; u16 back = 0;
    for (u8 i = 0; i < ST_N; i++) { bad += sres[i].bad; wr += sres[i].wrong; stp += sres[i].stomp; if (sres[i].back > back) back = sres[i].back; }
    snprintf(b, sizeof b, " BAD %u  WRONG %u  PORT %u  RETURN %u", (unsigned)bad, (unsigned)wr, (unsigned)stp, (unsigned)back); rp_line(18, b);
    rp_line(20, " MOVES: A SECOND. GAP: LONGEST SILENCE,");
    rp_line(21, " FRAMES, 30 = DROPPED. NOI: LINE NOISE.");
    rp_line(22, " DR: DROPS (12 FORCES THEM ON PURPOSE).");
}
static void dbg_report(bool st)
{
    u8 page = 0; bool draw = TRUE;
    const ld_t now = ld;
    if (!st) ld = ld_last;
    else ld.host = md_link.host;
    rp_open();
    for (;;) {
        if (draw) {
            for (u8 y = 3; y < 24; y++) rp_line(y, "");
            rp_head();
            if (page) rp_log(); else if (st) rp_stress(); else rp_summary();
            rp_line(25, page ? " LEFT/RIGHT: RESULTS     B: BACK" : " LEFT/RIGHT: DROP LOG    B: BACK");
            draw = FALSE;
        }
        const u16 k = rp_key();
        if (k & (K_LEFT | K_RIGHT)) { page ^= 1; draw = TRUE; }
        if (k & (K_B | K_START)) { ld = now; return; }
    }
}

/* ---- the stress test ---- */
static void st_pick(void)                              /* PRO v PRO, 8-ball and 9-ball in turn */
{
    static u8 turn;
    memset(&demo_g, 0, sizeof demo_g);
    game_config_default(&demo_g.cfg, (turn++ & 1) ? GM_NINE : GM_US8);
    demo_g.cfg.players = 2; demo_g.cfg.cpu_mask = 3; demo_g.cfg.cpu_level = CPU_PRO;
    for (u8 i = 0; i < GM_MAX_PLAYERS; i++) { demo_g.seat[i] = 0xFF; demo_g.level[i] = i < 2 ? CPU_PRO : -1; }
}

static void st_begin_stage(u8 n)
{
    sstage = n;
    st_mus.volume = ST[n].music ? MV_HIGH : MV_OFF; st_mus.sfx = ST[n].game ? MV_HIGH : MV_OFF;
    music_apply();
    st_t0 = vtimer; st_moves0 = md_link.moves; st_bad0 = md_link.frames_bad; st_drop0 = ld.ndrop; st_wrong = 0; st_first = TRUE;
    ld_stage(n);
}
static void st_end_stage(void)
{
    st_res_t *r = &sres[sstage];
    const u32 t = vtimer - st_t0;
    r->load = ld_pct(ld.frames ? ld.work_sum / ld.frames : 0); r->peak = ld_pct(ld.work_max);
    r->gap = ld.gap; r->tag = ld.gap_tag; r->back = ld.back; r->noise = ld.glitch + ld.unsteady; r->stomp = ld.stomp;
    r->moves = t ? (md_link.moves - st_moves0) * st_hz() / t : 0;
    r->bad = (u16)(md_link.frames_bad - st_bad0); r->drops = (u16)(ld.ndrop - st_drop0); r->wrong = st_wrong;
}

/* title.c: C on the LINK TEST screen - the last link game's report again */
bool report_req;
static void report_again(void)
{
    report_req = FALSE;
    link_md_close();
    if (ld_last.t1) { load_graphics(); dbg_report(FALSE); }
    idle_frames = 0;
    title_enter();
}

static void stress_begin(void)
{
    stress = TRUE; stress_req = FALSE; srunning = sdone = FALSE; sstage = 0;
    memset(sres, 0, sizeof sres);
    st_sent = 0; st_expect = 0;
    st_mus = save.mus; st_mus.volume = MV_OFF; audio_bind(&st_mus); music_apply();
    link_md_open();
    link_start(&md_link, stress_host());
    demo = TRUE; demo_prev_any = read_joy(JOY_ALL);
    ld_clear();
    st_pick(); demo_frames = 0; demo_wait = 0;
    start_match();
    set_msg(" STRESS TEST: WAITING FOR THE OTHER ONE");
}
static void stress_end(void)
{
    dbg_report(TRUE);
    link_md_close();
    stress = FALSE; demo = FALSE; paused = FALSE; start_held = 0;
    audio_bind(&save.mus);
    app = APP_SETUP; idle_frames = 0;
    title_enter(); music_apply(); music_title(); set_msg("");
}

/* each frame of the test, after the game's own work. FALSE: it has ended */
static bool stress_frame(void)
{
    link_t *l = &md_link;
    u8 b[LINK_MAX]; int n;
    link_frame(l);
    if (link_connected(l)) {
        while ((n = link_recv(l, b)) >= 0) {
            st_heard = vtimer;
            const u32 k = (u32)b[0] << 24 | (u32)b[1] << 16 | (u32)b[2] << 8 | b[3];
            bool ok = n == 24 && b[5] == 0x5A;
            for (u8 i = 6; ok && i < 24; i++) ok = b[i] == (u8)(k * 31 + i * 7);
            if (!ok || (!st_first && k != st_expect)) st_wrong++;
            st_first = FALSE; st_expect = k + 1;
            if (ok && !l->host && srunning && b[4] > sstage) {      /* the host has moved on */
                st_end_stage();
                if (b[4] >= ST_N) { sdone = TRUE; ld.off = TRUE; return FALSE; }
                st_begin_stage(b[4]);
            }
        }
        if (!srunning && !sdone) { srunning = TRUE; st_heard = vtimer; ld_clear(); st_begin_stage(0); set_msg(""); }
        if (link_can_send(l)) {
            b[0] = (u8)(st_sent >> 24); b[1] = (u8)(st_sent >> 16); b[2] = (u8)(st_sent >> 8); b[3] = (u8)st_sent;
            b[4] = sdone ? ST_N : sstage; b[5] = 0x5A;
            for (u8 i = 6; i < 24; i++) b[i] = (u8)(st_sent * 31 + i * 7);
            if (link_send(l, b, 24)) st_sent++;
        }
    }
    if (!srunning) return TRUE;
    const u32 t = vtimer - st_t0;
    if (sdone) return t < 3 * st_hz();                 /* the host: a moment for the other to hear it's over */
    const st_def_t *s = &ST[sstage];
    if (t >= (u32)(s->secs + (l->host ? 0 : 8)) * st_hz()) {    /* the joiner only if it can't hear the host */
        st_end_stage();
        if (sstage + 1 >= ST_N) { sdone = TRUE; ld.off = TRUE; if (!l->host) return FALSE; st_t0 = vtimer; return TRUE; }
        st_begin_stage((u8)(sstage + 1));
        return TRUE;
    }
    if (s->save && anim_tick % 60 == 0) save_write(&save);
    if (s->burn) {                                     /* more of a game's own work: a break, over and over */
        const u32 t0 = getSubTick(), want = (u32)s->burn * (SYS_isPAL() ? 1536 : 1280) / 100;
        while (getSubTick() - t0 < want) {
            if (!table_is_moving(&st_tab)) {
                table_clear(&st_tab); table_rack(&st_tab); table_place_cue(&st_tab, FX_FROM_INT(40), FX_FROM_INT(64));
                table_shoot_spin(&st_tab, FX_ONE, 0, FX_ONE, 0, SPIN_ROLL_TOP);
            }
            const phys_sound_t keep = phys_sound;
            table_step(&st_tab);
            phys_sound = keep;
        }
    }
    if (s->stop && t > st_hz() && vtimer - st_stopped > (s->stop > 30 ? 6 : 1) * st_hz() && (s->stop <= 30 || l->host)) { const u32 v = vtimer; while (vtimer - v < s->stop) ; st_stopped = vtimer; }
    return TRUE;
}

/* the row under the table: how it's going, twice a second */
static void dbg_row(void)
{
    static u8 wait;
    if (++wait < 30) return;
    wait = 0;
    char b[48];
    if (stress) {
        if (!srunning || sdone) return;
        snprintf(b, sizeof b, " %u/%u %-11s WK%3u%% GAP%2u DR%u", (unsigned)(sstage + 1), (unsigned)ST_N, ST[sstage].name, (unsigned)ld_pct(ld.work), (unsigned)ld.gap, (unsigned)ld.ndrop);
    } else if (netplay) {
        snprintf(b, sizeof b, " %s WK%3u%% GAP%2u%c NOI%-3u BAD%-2u DR%u", net_over ? (md_net.lost ? "LOST" : "QUIT") : link_connected(&md_link) ? "LINK" : "DOWN", (unsigned)ld_pct(ld.work), (unsigned)ld.gap, ld.gap_tag,
                 (unsigned)(ld.glitch + ld.unsteady), (unsigned)md_link.frames_bad, (unsigned)ld.ndrop);
    } else return;
    hud_text(0, HUD_BAR + 1, 40, b, PAL2);
}
