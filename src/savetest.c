/* savetest.c - see savetest.h. */
#include <string.h>
#include "savetest.h"
#include "stats.h"

static uint8_t pat(uint16_t i) { return (uint8_t)((i * 73u + (i >> 3) * 29u + 0x5A) ^ (i >> 5)); }
static uint8_t bits(uint8_t v) { uint8_t n = 0; while (v) { n++; v &= (uint8_t)(v - 1); } return n; }

static void look(savetest_t *t)
{
    uint8_t b[32], first = 0; bool same = true; uint16_t wrong = 0;
    for (uint16_t i = 0; i < SVT_LEN; i += 32) {
        np_sram_read((uint16_t)(SVT_AT + i), b, 32);
        if (!i) first = b[0];
        for (uint16_t k = 0; k < 32; k++) {
            if (b[k] != first) same = false;
            wrong = (uint16_t)(wrong + bits((uint8_t)(b[k] ^ pat((uint16_t)(i + k)))));
        }
    }
    const uint16_t all = SVT_LEN * 8;
    t->fill = first;
    t->pct = (uint8_t)((uint32_t)(all - wrong) * 100 / all);          /* 99 at most unless every bit is right */
    t->res = !wrong ? SV_KEPT : same ? SV_BLANK : t->pct >= 65 ? SV_FADED : SV_LOST;
}

void savetest_boot(savetest_t *t)
{
    memset(t, 0, sizeof *t);
    look(t);
    for (int i = 0; i < 2; i++) {
        bank_info_t bi;
        save_bank_info(i, &bi);
        t->bank[i] = bi.state; t->seq[i] = bi.seq;
        np_sram_read((uint16_t)(i * SAVE_BANK_SIZE), &t->bfill[i], 1);
    }
}

void savetest_write(savetest_t *t, uint16_t items_end)
{
    if (!items_end || items_end > SVT_AT) { t->wrote = SW_NOROOM; return; }
    uint8_t b[32];
    for (uint16_t i = 0; i < SVT_LEN; i += 32) {
        for (uint16_t k = 0; k < 32; k++) b[k] = pat((uint16_t)(i + k));
        np_sram_write((uint16_t)(SVT_AT + i), b, 32);
    }
    savetest_t n;
    look(&n);
    t->wrote = n.res == SV_KEPT ? SW_OK : SW_BAD;
}
