/* items_test.c - the reward items' store (src/items.c) on a fake save memory of 8, 16 and 32 KB:
 * sizes detected without harming the saves, items kept, owners, removal, damage; and the transfer's
 * console side driven by a scripted page.  cc -std=gnu11 -I../src -o items_test items_test.c ../src/items.c ../src/stats.c ../src/modes.c ../src/physics.c ../src/rules.c ../src/cpu.c ../src/aim.c */
#include "items.h"
#include <stdio.h>
#include <string.h>
static uint8_t mem[0x8000]; static uint16_t mask = 0x7FFF;
void np_sram_read(uint16_t off, uint8_t *dst, uint16_t n) { for (uint16_t i = 0; i < n; i++) dst[i] = mem[(off + i) & mask]; }
static int writes;
void np_sram_write(uint16_t off, const uint8_t *src, uint16_t n) { writes++; for (uint16_t i = 0; i < n; i++) mem[(off + i) & mask] = src[i]; }
static int fails, checks;
#define CHECK(c, m) do { checks++; if (!(c)) { fails++; printf("FAIL %d: %s\n", __LINE__, m); } } while (0)

static save_t S;
/* a scripted page: queue of packets to the console, and what it sent */
static uint8_t to_con[64][48]; static int to_n[64], qh, qt;
static uint8_t from_con[64][48]; static int from_n[64], fn;
static bool c_send(void *x, const uint8_t *p, uint8_t n) { (void)x; memcpy(from_con[fn], p, n); from_n[fn++] = n; return true; }
static int c_recv(void *x, uint8_t *p) { (void)x; if (qh == qt) return -1; memcpy(p, to_con[qh], to_n[qh]); return to_n[qh++]; }
static void q(const uint8_t *p, int n) { memcpy(to_con[qt], p, n); to_n[qt++] = n; }

int main(void)
{
    /* sizes: 8 KB repeats at 0x2000: no items, and the save untouched */
    memset(mem, 0x11, sizeof mem); mask = 0x1FFF;
    CHECK(!items_open() && !items_ok(), "8 KB: no room");
    int bad = 0; for (int i = 0; i < 0x2000; i++) bad += mem[i] != 0x11;
    CHECK(bad == 0, "8 KB: the saves untouched by the check");
    mask = 0x3FFF; memset(mem, 0x22, sizeof mem);
    CHECK(items_open() && items_free() > 8000 && items_free() < 8192, "16 KB: 8 KB of items");
    bad = 0; for (int i = 0; i < 0x2000; i++) bad += mem[i] != 0x22;
    CHECK(bad == 0, "16 KB: the saves untouched");
    mask = 0x7FFF; memset(mem, 0, sizeof mem);
    CHECK(items_open() && items_free() > 24000, "32 KB: 24 KB of items");
    writes = 0;
    CHECK(items_open() && items_free() > 24000 && writes == 0, "32 KB again: the size is remembered, nothing written at power-on");
    mask = 0x3FFF; memset(mem, 0x22, sizeof mem); items_open();
    writes = 0;
    CHECK(items_open() && items_free() < 8192 && writes == 0, "16 KB again: nothing written");
    mask = 0x7FFF; memset(mem, 0, sizeof mem); items_open();

    uint8_t a[1000], b[3000], buf[3072];
    for (int i = 0; i < 1000; i++) a[i] = (uint8_t)(i * 7);
    for (int i = 0; i < 3000; i++) b[i] = (uint8_t)(i * 13 + 1);
    CHECK(items_put(5, IT_SKIN, 0, "GOLD LEAF", a, 1000) == IP_STORED, "kept");
    CHECK(items_put(6, IT_CUE, 2, "MAPLE CUE", b, 864) == IP_STORED, "kept 2");
    CHECK(items_put(14, IT_CARPET, 0, "CIRCUIT", b, 2000) == IP_STORED, "kept 3");
    CHECK(items_put(5, IT_SKIN, 3, "GOLD LEAF", a, 1000) == IP_HAD && items_owned(5, 3) && items_owned(5, 0), "second owner");
    CHECK(items_read(5, buf, sizeof buf) && !memcmp(buf, a, 1000), "read back");
    /* again from the memory (a power cycle) */
    CHECK(items_open() && items_count() == 3 && items_owned(6, 2) && !items_owned(6, 0), "kept over a power cycle");
    CHECK(items_cycle(IT_TABLE, 0, 0, 1) == 5 && items_cycle(IT_TABLE, 0, 5, 1) == 0, "cycle tables");
    CHECK(items_cycle(IT_CARPET, 0, 0, -1) == 14, "cycle carpets backwards");
    uint32_t lo, hi; items_owned_mask(0, &lo, &hi);
    CHECK(lo == ((1u << 5) | (1u << 14)) && hi == 0, "owned mask");
    /* a save erased: its only item goes, the others move down and still read */
    items_drop_owner(2);
    CHECK(items_count() == 2 && !items_get(6) && items_read(14, buf, sizeof buf) && !memcmp(buf, b, 2000), "orphan removed, the rest intact");
    items_drop_owner(0);
    CHECK(items_count() == 1 && items_owned(5, 3) && items_read(5, buf, sizeof buf), "owner 3 keeps gold leaf");
    CHECK(items_open() && items_count() == 1, "after a power cycle");
    /* damage */
    mem[ITEM_SRAM_BASE + 8 + ITEM_HDR + 10] ^= 0xFF;
    CHECK(!items_read(5, buf, sizeof buf), "damage found");
    /* full */
    items_wipe();
    int k = 0; while (items_put((uint8_t)(1 + k), IT_CARPET, 1, "X", b, 3000) == IP_STORED) k++;
    CHECK(k == 8 && items_put(60, IT_CUE, 1, "Y", b, 3000) == IP_FULL, "fills up, then no room");
    items_wipe();
    CHECK(items_count() == 0 && items_free() > 24000, "wiped");

    /* the transfer */
    save_defaults(&S);
    profile_create(&S, 0, "ACE     ", PK_PERSON, 0, (const uint8_t *)"\1\2\3\4", 4);
    profile_create(&S, 4, "BOT     ", PK_CPU, 3, (const uint8_t *)"\1\2\3\4", 4);
    S.prof[0].mode[0].played = 12; S.prof[0].mode[0].won = 7; S.prof[0].cpu_won[3] = 1; S.prof[0].time_s = 3600 * 21;
    rewards_t r;
    rewards_begin(&r, &S, c_send, c_recv, 0);
    for (int i = 0; i < 20; i++) rewards_poll(&r);
    CHECK(fn == 4 && from_con[0][0] == 'H' && from_con[0][3] == 2, "hello: 2 saves");
    CHECK(from_con[1][0] == 'P' && from_n[1] == 45 && from_con[1][1] == 0 && (from_con[1][2] & 0x80), "ACE, the master");
    CHECK(from_con[1][11] == 0 && from_con[1][12] == 12 && from_con[1][13] == 0 && from_con[1][14] == 7, "played 12 won 7");
    CHECK(from_con[1][24] == 8 && from_con[1][36] == 21, "PRO beaten; 21 hours");
    CHECK(from_con[2][1] == 4 && from_con[3][0] == 'Z', "BOT, then Z");
    /* an item for ACE, in chunks */
    uint8_t it[48] = { 'I', 6, IT_CUE, 0, 0x03, 0x60 }; memcpy(it + 6, "MAPLE CUE       ", 16); q(it, 22);
    fn = 0;
    for (int i = 0; i < 5; i++) rewards_poll(&r);
    CHECK(fn == 1 && from_con[0][0] == 'R' && from_con[0][2] == 0, "R: send it");
    for (int off = 0; off < 864; off += 44) {
        uint8_t c[48] = { 'C', 6, (uint8_t)(off >> 8), (uint8_t)off };
        const int n = 864 - off < 44 ? 864 - off : 44;
        memcpy(c + 4, b + off, n); q(c, 4 + n);
    }
    const uint16_t sum = items_fletcher(b, 864);
    uint8_t e[4] = { 'E', 6, (uint8_t)(sum >> 8), (uint8_t)sum }; q(e, 4);
    const uint8_t qq = 'Q'; q(&qq, 1);
    fn = 0;
    for (int i = 0; i < 60; i++) rewards_poll(&r);
    CHECK(fn == 1 && from_con[0][0] == 'K' && from_con[0][2] == 0 && items_owned(6, 0), "stored for ACE");
    CHECK(r.state == RW_DONE && r.kept == 1, "done");
    printf("%s\n", r.msg);
    /* the same item for BOT: 'R' 1, kept already, owner added */
    rewards_begin(&r, &S, c_send, c_recv, 0); qh = qt = 0;
    for (int i = 0; i < 20; i++) rewards_poll(&r);
    it[3] = 4; q(it, 22); fn = 0;
    for (int i = 0; i < 5; i++) rewards_poll(&r);
    CHECK(fn == 1 && from_con[0][0] == 'R' && from_con[0][2] == 1 && items_owned(6, 4), "BOT already: owner added");
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
