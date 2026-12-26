/* backup_console.c - the console's side of the save backup in Options > REWARDS (src/items.c, src/stats.c) on
 * stdin/stdout, for tests/web_backup_test.mjs: the link page's GiftProto takes a backup, then sends it back.
 * Lines out: "P <hex>" a packet for the page, "W" waiting for a line, and results; in: "P <hex>" or "N".
 * cc -std=gnu11 -I../src -o backup_console backup_console.c ../src/items.c ../src/stats.c ../src/tourney.c ../src/modes.c ../src/physics.c ../src/rules.c ../src/cpu.c ../src/aim.c */
#include "items.h"
#include <stdio.h>
#include <string.h>
static uint8_t mem[0x8000];
void np_sram_read(uint16_t off, uint8_t *dst, uint16_t n) { for (uint16_t i = 0; i < n; i++) dst[i] = mem[(off + i) & 0x7FFF]; }
void np_sram_write(uint16_t off, const uint8_t *src, uint16_t n) { for (uint16_t i = 0; i < n; i++) mem[(off + i) & 0x7FFF] = src[i]; }
static uint8_t inbox[48]; static int in_n = -1;
static bool snd(void *x, const uint8_t *p, uint8_t n) { (void)x; printf("P "); for (int i = 0; i < n; i++) printf("%02x", p[i]); printf("\n"); return true; }
static int rcv(void *x, uint8_t *p) { (void)x; if (in_n < 0) return -1; memcpy(p, inbox, in_n); int n = in_n; in_n = -1; return n; }
static bool ask(void)
{
    printf("W\n");
    char line[256];
    if (!fgets(line, sizeof line, stdin)) return false;
    if (line[0] == 'P') { in_n = 0; for (char *c = line + 2; c[0] && c[1] && c[0] != '\n'; c += 2) { unsigned v; sscanf(c, "%2x", &v); inbox[in_n++] = (uint8_t)v; } }
    return true;
}
int main(void)
{
    static save_t S;
    const uint8_t code[4] = { PB_UP, PB_UP, PB_A, PB_C };
    setvbuf(stdout, 0, _IONBF, 0);
    memset(mem, 0xFF, sizeof mem);
    save_load(&S);
    items_open();
    profile_create(&S, 0, "ACE", PK_PERSON, 0, code, 4);
    profile_create(&S, 5, "BOT", PK_CPU, 2, code, 4);
    for (int round = 0; round < 3; round++) {
        S.prof[0].shots = round == 0 ? 111 : 222;
        save_write(&S);
        rewards_t r;
        rewards_begin(&r, &S, snd, rcv, 0);
        int guard = 0;
        for (; guard < 5000; guard++) {
            rewards_poll(&r);
            if (r.reply_n || r.state < RW_WAIT) continue;
            if (round == 0 && r.state == RW_DONE) break;
            if (round == 1 && r.restore_ready) break;
            if (round == 2 && r.state == RW_DONE && !r.rs_on && strstr(r.msg, "DAMAGED")) break;
            if (!ask()) return 2;
        }
        rewards_poll(&r);                              /* the last answer out */
        if (round == 0) {
            printf("BANK "); const int b = save_newest_bank();
            for (unsigned i = 0; i < sizeof(save_t); i++) printf("%02x", mem[b * SAVE_BANK_SIZE + i]);
            printf("\n");
        } else if (round == 1) {
            const save_t *im = save_restore_image();
            printf("READY %d SAVES %d\n", r.restore_ready, im ? save_count(im) : -1);
            const bool took = save_restore_take(&S) && save_write(&S);
            rewards_restore_answer(&r, took ? RO_DONE : RO_BAD);
            rewards_poll(&r);
            save_t L; save_load(&L);
            printf("RESTORED %d SHOTS %u\n", took, (unsigned)L.prof[0].shots);
        } else printf("MSG %s SHOTS %u\n", r.msg, (unsigned)S.prof[0].shots);
        printf("ROUND %d\n", round);
    }
    printf("DONE\n");
    return 0;
}
