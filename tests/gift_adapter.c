/* gift_adapter.c - the adapter's channel (adapter/chan.c, unchanged) with the console's REWARDS side behind it,
 * on stdin/stdout for tests/web_gift_test.mjs: the link page's Gift speaks to the real channel code.
 * In: "T <ms>" time, "M <hex>" a message from the room. Out: "M <hex>" a message to the room, "W" ready, "DONE". */
#include "../adapter/chan.h"
#include "items.h"
#include <stdio.h>
#include <string.h>
static uint8_t mem[0x8000];
void np_sram_read(uint16_t off, uint8_t *dst, uint16_t n) { for (uint16_t i = 0; i < n; i++) dst[i] = mem[(off + i) & 0x7FFF]; }
void np_sram_write(uint16_t off, const uint8_t *src, uint16_t n) { for (uint16_t i = 0; i < n; i++) mem[(off + i) & 0x7FFF] = src[i]; }
/* the bridge, reduced to a queue for the console */
static uint8_t q[64][LINK_MAX]; static int qn_[64], qh, qt; static bool peer;
void bridge_relay_up(bridge_t *b, bool up) { (void)b; (void)up; }
void bridge_relay_in(bridge_t *b, const uint8_t *f, uint16_t n) {
    if (f[0] == 'D') { b->qn++; memcpy(q[qt & 63], f + 1, n - 1); qn_[qt & 63] = n - 1; qt++; }
    if (f[0] == 'P') peer = true;
}
static bridge_t B; static chan_t C;
static bool out(void *x, const uint8_t *m, uint16_t n) { (void)x; printf("M "); for (int i = 0; i < n; i++) printf("%02x", m[i]); printf("\n"); return true; }
static bool snd(void *x, const uint8_t *p, uint8_t n) { uint8_t f[1 + LINK_MAX]; f[0] = 'D'; memcpy(f + 1, p, n); (void)x;
    return C.peer && (uint16_t)(C.tx_next - C.tx_base) < CH_WIN && chan_from_bridge(&C, f, (uint16_t)(n + 1)); }
static int rcv(void *x, uint8_t *p) { (void)x; if (qh == qt) return -1; int n = qn_[qh & 63]; memcpy(p, q[qh & 63], n); qh++; B.qn--; return n; }
int main(void)
{
    static save_t S;
    setvbuf(stdout, 0, _IONBF, 0);
    items_open(); save_defaults(&S);
    profile_create(&S, 0, "ACE     ", PK_PERSON, 0, (const uint8_t *)"\1\2\3\4", 4);
    S.prof[0].mode[0].played = 120; S.prof[0].mode[0].won = 30; S.prof[0].best_streak = 6; S.prof[0].link_played = 12;
    chan_init(&C, &B, out, 0);
    chan_up(&C, true, 0x1234, 0);
    rewards_t r; bool started = false;
    char line[512];
    while (fgets(line, sizeof line, stdin)) {
        if (line[0] == 'T') { unsigned t; sscanf(line + 2, "%u", &t); chan_tick(&C, t); }
        else if (line[0] == 'M') {
            uint8_t m[256]; int n = 0;
            for (char *c = line + 2; c[0] && c[1] && c[0] != '\n'; c += 2) { unsigned v; sscanf(c, "%2x", &v); m[n++] = (uint8_t)v; }
            chan_in(&C, "pagepage", m, (uint16_t)n);
        }
        if (peer && !started) { started = true; rewards_begin(&r, &S, snd, rcv, 0); }
        if (started) for (int k = 0; k < 8; k++) rewards_poll(&r);
        if (started && r.state == RW_DONE && !r.reply_n) {
            uint32_t lo, hi; items_owned_mask(0, &lo, &hi);
            printf("ACE %08x %08x %d %s\nDONE\n", (unsigned)lo, (unsigned)hi, r.kept, r.msg);
            return 0;
        }
        printf("W\n");
    }
    return 1;
}
