/* Host tests for src/stats.c: save banks, checksum, interrupted writes, version change, and the
 * statistics bookkeeping over real rule results.   make -C tests stats */
#include <stdio.h>
#include <string.h>
#include "stats.h"

static uint8_t sram[0x10000];
static int cut_after = -1;           /* simulate a power cut: stop writing after this many bytes */
void np_sram_read(uint16_t off, uint8_t *dst, uint16_t n) { memcpy(dst, sram + off, n); }
void np_sram_write(uint16_t off, const uint8_t *src, uint16_t n)
{
    for (uint16_t i = 0; i < n; i++) { if (cut_after == 0) return; if (cut_after > 0) cut_after--; sram[off + i] = src[i]; }
}

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static save_t S, L;
static table_t T;
static game_t G;

static void shot(int called) { game_snapshot(&G, &T, called, false); memset(&T.ev, 0, sizeof T.ev); T.ev.first_contact = -1; }
static void hit(int id) { T.ev.first_contact = (int8_t)id; T.ev.cushion_after_contact_mask |= 1; T.ev.cushion_mask |= 1; }
static void pot(int id) { T.ev.potted[T.ev.potted_count++] = (uint8_t)id; T.balls[id].state = BALL_POTTED; }

int main(void)
{
    printf("save_t: %u bytes (bank %u)\n", (unsigned)sizeof(save_t), SAVE_BANK_SIZE);
    memset(sram, 0xFF, sizeof sram);                        /* blank SRAM */
    CHECK(!save_load(&L) && L.magic == SAVE_MAGIC && L.mode == GM_ENGLISH, "blank SRAM -> defaults");

    save_defaults(&S);
    profile_init(&S.prof[0], "DANIEL");
    S.prof[0].shots = 1234;
    CHECK(save_write(&S), "first write verifies");
    memset(&L, 0, sizeof L);
    CHECK(save_load(&L) && memcmp(L.prof[0].name, "DANIEL  ", 8) == 0 && L.prof[0].shots == 1234, "round trip");
    uint16_t seq1 = L.seq;

    S.prof[0].shots = 2000;
    CHECK(save_write(&S), "second write");
    CHECK(save_load(&L) && L.prof[0].shots == 2000 && L.seq == seq1 + 1, "newest copy wins");
    /* a tournament part-way through comes back with the save (save_t.tn), and fits the bank */
    {
        const uint8_t ent[5] = { 0, 3, 4, 7, 9 };
        tn_start(&S.tn, GM_NINE, TN_KNOCKOUT, 3, 5, ent);
        tn_record(&S.tn, true); tn_record(&S.tn, false);
        S.prof[0].tourney_won = 2; S.prof[0].tourney_played = 5;
        CHECK(save_write(&S) && save_load(&L), "tournament: written and read back");
        CHECK(L.tn.on && L.tn.n == 5 && L.tn.nm == S.tn.nm && L.tn.m[0].wa == 1 && L.tn.m[0].wb == 1 &&
              memcmp(&L.tn, &S.tn, sizeof L.tn) == 0, "tournament: the bracket and scores kept");
        CHECK(L.prof[0].tourney_won == 2 && L.prof[0].tourney_played == 5, "tournament stats kept");
        CHECK(sizeof(save_t) + 256 <= SAVE_BANK_SIZE, "room to spare in the bank (%u of %u)", (unsigned)sizeof(save_t), SAVE_BANK_SIZE);
        memset(&S.tn, 0, sizeof S.tn);
    }
    CHECK(memcmp(sram, sram + SAVE_BANK_SIZE, 16) != 0, "the two writes went to different banks");

    S.prof[0].shots = 3000;
    cut_after = 300;                                        /* power cut halfway through the third write */
    CHECK(!save_write(&S), "interrupted write is detected");
    cut_after = -1;
    CHECK(save_load(&L) && L.prof[0].shots == 2000, "interrupted write: previous save survives");

    CHECK(save_write(&S) && save_load(&L) && L.prof[0].shots == 3000, "write after the cut works");
    sram[SAVE_BANK_SIZE * 0 + 100] ^= 0x5A;                 /* corrupt whichever bank: one of them stays good */
    sram[SAVE_BANK_SIZE * 1 + 100] ^= 0x00;
    CHECK(save_load(&L) && (L.prof[0].shots == 3000 || L.prof[0].shots == 2000), "single corrupt bank: the other is used");

    save_t old = S; old.version = 0; old.checksum = save_checksum(&old);
    memcpy(sram, &old, sizeof old); memcpy(sram + SAVE_BANK_SIZE, &old, sizeof old);
    CHECK(!save_load(&L) && L.prof[0].used == 0, "other version: ignored, defaults");

    /* version 2 (6 saves, no passcodes): not read; the game starts fresh */
    {
        save_t v2 = S; v2.version = 2; v2.checksum = save_checksum(&v2);
        memcpy(sram, &v2, sizeof v2);
        CHECK(!save_load(&L) && L.prof[0].used == 0 && L.master == 0xFF, "version 2 save: ignored, fresh start");
        memset(sram, 0xFF, sizeof sram); save_load(&L);
    }

    /* ---- protection and recovery (2026-12-18) ---- */
    {
        const uint8_t code[4] = { PB_UP, PB_UP, PB_A, PB_C };
        static uint8_t snap[0x2000];
        memset(sram, 0xFF, sizeof sram);
        CHECK(!save_load(&L) && save_status() == SL_NEW && !save_locked(), "blank SRAM: a new cartridge, saves allowed");
        save_defaults(&S);
        profile_create(&S, 0, "DANIEL", PK_PERSON, 0, code, 4);
        profile_create(&S, 2, "ROBO", PK_CPU, 1, code, 4);
        S.prof[0].shots = 50;
        CHECK(save_write(&S) && save_write(&S), "two saves");     /* the second: nothing changed */
        memcpy(snap, sram, sizeof snap);
        const uint16_t seq = S.seq;
        save_flash = 0;
        CHECK(save_write(&S) && memcmp(snap, sram, sizeof snap) == 0 && S.seq == seq && !save_flash,
              "nothing changed: nothing written, no SAVING...");
        S.prof[0].shots = 60;
        CHECK(save_write(&S) && memcmp(snap, sram, sizeof snap) != 0 && save_flash, "a change is written");
        S.prof[0].shots = 70;
        CHECK(save_write(&S), "and another (both banks good)");
        CHECK(save_load(&L) && L.prof[0].shots == 70 && save_status() == SL_OK, "newest is 70");

        /* the older copy taken back */
        bank_info_t b0, b1;
        save_bank_info(0, &b0); save_bank_info(1, &b1);
        CHECK(b0.state == BK_GOOD && b1.state == BK_GOOD && b0.saves == 2 && b1.saves == 2 && b0.newest != b1.newest,
              "both copies good, one is in use");
        const int older = b0.newest ? 1 : 0;
        CHECK(save_take_bank(&S, older) && S.prof[0].shots == 60, "older copy taken: 60");
        CHECK(save_write(&S) && save_load(&L) && L.prof[0].shots == 60, "it is the one loaded next time");

        /* both copies damaged: kept, nothing written, salvage */
        memcpy(&L, &S, sizeof L);
        L.prof[2].name[0] = 1;                          /* this save's name is unreadable */
        L.prof[0].shots = 99;                           /* checksum now wrong */
        memcpy(sram, &L, sizeof L); memcpy(sram + SAVE_BANK_SIZE, &L, sizeof L);
        sram[100] ^= 0x55; sram[SAVE_BANK_SIZE + 100] ^= 0x55;
        memcpy(snap, sram, sizeof snap);
        CHECK(!save_load(&S) && save_status() == SL_DAMAGED && save_locked() && save_count(&S) == 0,
              "unreadable saves: defaults in memory, locked");
        S.prof[0].shots = 1; profile_create(&S, 1, "X", PK_PERSON, 0, code, 4);
        CHECK(!save_write(&S) && memcmp(snap, sram, sizeof snap) == 0, "locked: no write over them (the old wipe)");
        save_bank_info(0, &b0);
        CHECK(b0.state == BK_DAMAGED && b0.saves == 1 && memcmp(b0.names[0], "DANIEL", 6) == 0, "damaged copy: 1 save readable");
        CHECK(save_take_bank(&S, 0) && S.prof[0].used && !S.prof[2].used && S.master == 0 && S.seat_profile[0] == 0xFF,
              "salvaged: DANIEL kept, the bad save dropped");
        CHECK(!save_locked() && save_write(&S) && save_load(&L) && L.prof[0].used && save_status() == SL_OK,
              "salvaged saves written and read back");

        /* junk: locked until START FRESH */
        for (int i = 0; i < 0x2000; i++) sram[i] = (uint8_t)(i * 37 + 11);
        CHECK(!save_load(&S) && save_locked(), "junk in SRAM: locked");
        save_bank_info(1, &b1);
        CHECK(b1.state == BK_JUNK && !b1.saves, "junk: nothing to take");
        CHECK(!save_take_bank(&S, 1), "junk can't be taken");
        save_unlock();
        CHECK(save_write(&S) && save_load(&L), "start fresh: writes again");

        /* other version: also left alone until the player chooses */
        save_t o = L; o.version = SAVE_VERSION + 1; o.checksum = save_checksum(&o);
        memcpy(sram, &o, sizeof o); memcpy(sram + SAVE_BANK_SIZE, &o, sizeof o);
        CHECK(!save_load(&S) && save_locked(), "another version's saves: locked");
        save_bank_info(0, &b0);
        CHECK(b0.state == BK_OLD, "reported as another version");
        save_unlock();

        /* a backup coming back from the link page */
        memset(sram, 0xFF, sizeof sram); save_load(&S);
        save_defaults(&S); profile_create(&S, 4, "KEEP", PK_PERSON, 0, code, 4); S.prof[4].shots = 777; S.seq = 40;
        S.magic = SAVE_MAGIC; S.version = SAVE_VERSION; S.size = sizeof S; S.checksum = save_checksum(&S);
        save_t img = S;
        save_defaults(&S); profile_create(&S, 0, "NOW", PK_PERSON, 0, code, 4); save_write(&S);
        uint8_t *buf = save_restore_buffer();
        memcpy(buf, &img, sizeof img); buf[200] ^= 1;
        CHECK(!save_restore_check() && !save_restore_image(), "a damaged backup is refused");
        memcpy(save_restore_buffer(), &img, sizeof img);
        CHECK(save_restore_check() && save_restore_image() && save_restore_image()->prof[4].shots == 777, "a good backup is shown");
        CHECK(save_restore_take(&S) && S.prof[4].shots == 777 && !S.prof[0].used, "taken");
        CHECK(save_write(&S) && save_load(&L) && L.prof[4].shots == 777 && !L.prof[0].used, "restored for good");
        memcpy(save_restore_buffer(), &img, sizeof img); save_restore_check();
        save_write(&L); L.prof[4].shots++; save_write(&L);   /* a write in between reuses the buffer */
        CHECK(!save_restore_take(&S), "a stale backup buffer isn't taken");
        memset(sram, 0xFF, sizeof sram); save_load(&L);
    }

    /* ten saves, the master, passcodes */
    {
        save_defaults(&S);
        const uint8_t code[4] = { PB_UP, PB_UP, PB_A, PB_C }, other[5] = { PB_B, PB_B, PB_LEFT, PB_RIGHT, PB_DOWN };
        CHECK(NUM_PROFILES == 10 && sizeof(save_t) <= SAVE_BANK_SIZE, "10 saves fit a bank (%u bytes)", (unsigned)sizeof(save_t));
        profile_create(&S, 3, "ALEX", PK_PERSON, 0, code, 4);
        CHECK(S.master == 3 && S.prof[3].used && S.prof[3].kind == PK_PERSON, "the first save made is the master");
        profile_create(&S, 0, "ROBO", PK_CPU, 2, other, 5);
        CHECK(S.master == 3 && S.prof[0].kind == PK_CPU && S.prof[0].cpu_level == 2, "a later save does not take the master");
        profile_create(&S, 9, "SAM", PK_PERSON, 0, code, 4);
        CHECK(pass_match(&S.prof[3], code, 4) && !pass_match(&S.prof[3], other, 4) && !pass_match(&S.prof[3], code, 3),
              "passcode: only the exact code matches");
        CHECK(pass_match(&S.prof[0], other, 5) && !pass_match(&S.prof[0], other, 4), "a 5-press code needs all 5");
        S.seat_profile[1] = 9;
        profile_erase(&S, 9);
        CHECK(!S.prof[9].used && S.seat_profile[1] == 0xFF, "erase: the save and its seat are cleared");
        profile_erase(&S, 3);
        CHECK(S.prof[3].used && S.master == 3, "the master cannot be erased on its own");
        CHECK(save_count(&S) == 2 && save_write(&S) && save_load(&L) && L.master == 3 && L.prof[0].pass_len == 5 &&
              pass_match(&L.prof[3], code, 4), "master and passcodes survive a save");
        S.mus.timer = 4; S.cfg[GM_NINE].push_out = !S.cfg[GM_NINE].push_out;
        const game_config_t keep = S.cfg[GM_NINE];
        saves_wipe(&S);
        CHECK(save_count(&S) == 0 && S.master == 0xFF && S.mus.timer == 4 && memcmp(&S.cfg[GM_NINE], &keep, sizeof keep) == 0,
              "wipe: every save goes, music and rules stay");
        profile_create(&S, 5, "NEW", PK_PERSON, 0, code, 4);
        CHECK(S.master == 5, "after a wipe the next save made is the master");
        memset(sram, 0xFF, sizeof sram); save_load(&L);
    }

    /* statistics over a scripted 9-ball game: P1 (profile 0) v CPU */
    save_defaults(&S);
    profile_init(&S.prof[0], "DANIEL");
    game_config_t c; game_config_default(&c, GM_NINE); c.cpu_mask = 2; c.cpu_level = 2;
    game_init(&G, &c); game_new_frame(&G, &T, 0);
    game_place_cue(&G, &T, T.balls[0].x, T.balls[0].y);
    stats_ctx_t x; int8_t sp[GM_MAX_PLAYERS] = { 0, -1, -1, -1 };
    stats_game_begin(&x, &G, sp);
    shot(-1); hit(1); pot(2); pot(3); game_evaluate(&G, &T); stats_shot(&S, &x, &G);        /* break, 2 down */
    shot(-1); hit(1); pot(1); game_evaluate(&G, &T); stats_shot(&S, &x, &G);               /* run 3 */
    shot(-1); hit(4); game_evaluate(&G, &T); stats_shot(&S, &x, &G);                       /* safety */
    shot(-1); hit(5); game_evaluate(&G, &T); stats_shot(&S, &x, &G);                       /* CPU fouls (wrong ball) */
    game_place_cue(&G, &T, FX_FROM_INT(40), FX_FROM_INT(64));
    shot(-1); hit(4); pot(0); game_evaluate(&G, &T); stats_shot(&S, &x, &G);               /* P1 scratches */
    game_place_cue(&G, &T, FX_FROM_INT(40), FX_FROM_INT(64));
    shot(-1); hit(4); pot(4); game_evaluate(&G, &T); stats_shot(&S, &x, &G);               /* CPU */
    shot(-1); hit(5); pot(9); game_evaluate(&G, &T); stats_shot(&S, &x, &G);               /* CPU wins on a combo */
    x.frames = 3600;
    stats_game_end(&S, &x, &G);
    const profile_t *p = &S.prof[0];
    CHECK(p->shots == 4 && p->pots == 3 && p->pot_shots == 2, "shots/pots %u/%u/%u", (unsigned)p->shots, (unsigned)p->pots, (unsigned)p->pot_shots);
    CHECK(p->breaks == 1 && p->break_pots == 2 && p->best_run == 3, "break and run counts");
    CHECK(p->safeties == 1 && p->safety_wins == 1, "safety %u/%u", p->safeties, p->safety_wins);
    CHECK(p->fouls[SF_SCRATCH] == 1, "scratch counted");
    CHECK(p->mode[GM_NINE].played == 1 && p->mode[GM_NINE].lost == 1 && p->cpu_lost[2] == 1 && p->streak == 0, "loss v CPU pro");
    CHECK(p->time_s == 60, "time %u", (unsigned)p->time_s);
    CHECK(S.prof[1].shots == 0, "CPU shots are not recorded");
    CHECK(profile_pot_pct(p) == 50, "pot %% %d", profile_pot_pct(p));

    /* break and run in US 8-ball (shortened rack) */
    game_config_default(&c, GM_US8); c.cpu_mask = 2;
    game_init(&G, &c); game_new_frame(&G, &T, 0);
    game_place_cue(&G, &T, T.balls[0].x, T.balls[0].y);
    stats_game_begin(&x, &G, sp);
    shot(-1); hit(1); pot(1); pot(2); pot(3); game_evaluate(&G, &T); stats_shot(&S, &x, &G);
    for (int b = 4; b <= 7; b++) { shot(-1); hit(b); pot(b); game_evaluate(&G, &T); stats_shot(&S, &x, &G); }
    shot(-1); hit(8); pot(8); game_evaluate(&G, &T); stats_shot(&S, &x, &G);
    stats_game_end(&S, &x, &G);
    CHECK(G.winner == 0 && p->break_runs == 1 && p->cpu_won[CPU_NORMAL] == 1 && p->streak == 1 && p->best_run >= 8, "break and run: %d %u %u", G.winner, p->break_runs, p->best_run);
    CHECK(save_write(&S) && save_load(&L) && L.prof[0].break_runs == 1, "stats survive a save");

    /* quitting from the pause menu: before the break nothing counts; after it, an abandoned game only */
    profile_t before = *p;
    game_init(&G, &c); game_new_frame(&G, &T, 0); stats_game_begin(&x, &G, sp);
    x.frames = 600; stats_game_abandon(&S, &x, &G);
    CHECK(p->abandoned == 0 && p->time_s == before.time_s + 10, "quit before the break: time only");
    game_init(&G, &c); game_new_frame(&G, &T, 0);
    game_place_cue(&G, &T, T.balls[0].x, T.balls[0].y);
    stats_game_begin(&x, &G, sp);
    shot(-1); hit(1); pot(2); game_evaluate(&G, &T); stats_shot(&S, &x, &G);
    stats_game_abandon(&S, &x, &G);
    CHECK(p->abandoned == 1 && p->mode[GM_US8].played == before.mode[GM_US8].played && p->streak == before.streak
          && p->cpu_won[1] == before.cpu_won[1] && p->shots == before.shots + 1, "abandoned: not played/won/lost, shots kept");

    /* a CPU save in the CPU seat: it gets its own stats, and the person's CPU record uses its level */
    {
        save_defaults(&S);
        profile_init(&S.prof[0], "DANIEL");
        profile_init(&S.prof[4], "ROBO"); S.prof[4].kind = PK_CPU; S.prof[4].cpu_level = 0;
        game_config_default(&c, GM_US8); c.cpu_mask = 2; c.cpu_level = 2;
        game_init(&G, &c); G.cpu_seat_level[1] = 0;
        CHECK(game_seat_level(&G, 1) == 0 && game_seat_level(&G, 0) == 2, "seat level: the CPU save's own, else the setting");
        game_new_frame(&G, &T, 0);
        game_place_cue(&G, &T, T.balls[0].x, T.balls[0].y);
        int8_t sp2[GM_MAX_PLAYERS] = { 0, 4, -1, -1 };
        stats_game_begin(&x, &G, sp2);
        shot(-1); hit(1); pot(1); pot(2); pot(3); game_evaluate(&G, &T); stats_shot(&S, &x, &G);
        for (int b = 4; b <= 7; b++) { shot(-1); hit(b); pot(b); game_evaluate(&G, &T); stats_shot(&S, &x, &G); }
        shot(-1); hit(8); pot(8); game_evaluate(&G, &T); stats_shot(&S, &x, &G);
        stats_game_end(&S, &x, &G);
        CHECK(S.prof[0].cpu_won[0] == 1 && S.prof[0].cpu_won[2] == 0, "a win over an EASY CPU save counts as easy: winner %d won %u/%u/%u level %d", G.winner, S.prof[0].cpu_won[0], S.prof[0].cpu_won[1], S.prof[0].cpu_won[2], game_seat_level(&G, 1));
        CHECK(S.prof[4].mode[GM_US8].played == 1 && S.prof[4].mode[GM_US8].lost == 1 && S.prof[4].games_vs_humans == 1,
              "the CPU save records its own game");
        CHECK(S.prof[4].cpu_won[0] + S.prof[4].cpu_lost[0] + S.prof[4].cpu_lost[1] + S.prof[4].cpu_lost[2] == 0,
              "the CPU save's record v CPU stays empty against a person");
    }

    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
