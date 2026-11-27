/* gift_console.c - the console's side of Options > REWARDS (src/items.c) on stdin/stdout, for
 * tests/web_gift_test.mjs: it plays the link page's GiftProto against the game's own code.
 * Lines out: "P <hex>" a packet for the page, "W" waiting for a line; in: "P <hex>" or "N". */
#include "items.h"
#include <stdio.h>
#include <string.h>
static uint8_t mem[0x8000];
void np_sram_read(uint16_t off, uint8_t *dst, uint16_t n) { for (uint16_t i = 0; i < n; i++) dst[i] = mem[(off + i) & 0x7FFF]; }
void np_sram_write(uint16_t off, const uint8_t *src, uint16_t n) { for (uint16_t i = 0; i < n; i++) mem[(off + i) & 0x7FFF] = src[i]; }
static uint8_t inbox[48]; static int in_n = -1;
static bool snd(void *x, const uint8_t *p, uint8_t n) { (void)x; printf("P "); for (int i = 0; i < n; i++) printf("%02x", p[i]); printf("\n"); return true; }
static int rcv(void *x, uint8_t *p) { (void)x; if (in_n < 0) return -1; memcpy(p, inbox, in_n); int n = in_n; in_n = -1; return n; }
int main(void)
{
    static save_t S;
    setvbuf(stdout, 0, _IONBF, 0);
    items_open();
    save_defaults(&S);
    profile_create(&S, 0, "ACE     ", PK_PERSON, 0, (const uint8_t *)"\1\2\3\4", 4);
    profile_create(&S, 3, "BOT     ", PK_CPU, 3, (const uint8_t *)"\1\2\3\4", 4);
    S.prof[0].mode[0].played = 30; S.prof[0].mode[0].won = 6; S.prof[0].best_run = 9; S.prof[0].cpu_won[3] = 2;
    for (int m = 0; m < 11; m++) S.prof[3].mode[m].played = 1;
    S.prof[3].mode[2].won = 26; S.prof[3].time_s = 3600 * 25;
    items_put(1, IT_TABLE, 0, "CLASSIC BLUE", (const uint8_t *)"\1\0", 2);   /* ACE has #1 already */
    for (int round = 0; round < 2; round++) {
        rewards_t r;
        rewards_begin(&r, &S, snd, rcv, 0);
        for (int guard = 0; guard < 20000 && r.state != RW_DONE; guard++) {
            rewards_poll(&r);
            if (r.reply_n || r.state < RW_WAIT) continue;
            printf("W\n");
            char line[256];
            if (!fgets(line, sizeof line, stdin)) return 2;
            if (line[0] == 'P') { in_n = 0; for (char *c = line + 2; c[0] && c[1] && c[0] != '\n'; c += 2) { unsigned v; sscanf(c, "%2x", &v); inbox[in_n++] = (uint8_t)v; } }
        }
        rewards_poll(&r);                              /* the last answer out */
        uint32_t lo, hi;
        items_owned_mask(0, &lo, &hi); printf("ACE %08x %08x\n", (unsigned)lo, (unsigned)hi);
        items_owned_mask(3, &lo, &hi); printf("BOT %08x %08x\n", (unsigned)lo, (unsigned)hi);
        printf("COUNT %d FREE %u MSG %s\n", items_count(), items_free(), r.msg);
        uint8_t buf[ITEM_DATA_MAX]; int good = 0;
        for (int k = 0; k < items_count(); k++) good += items_read(items_at(k)->id, buf, sizeof buf);
        printf("READBACK %d\n", good);
        printf("ROUND %d\n", round);
    }
    printf("DONE\n");
    return 0;
}
