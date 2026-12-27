/* savetest.h - SAVE TEST (debug build: OPTIONS > MEMORY > SAVE TEST): does the cartridge's save memory keep what it's
 * given? A known pattern goes into 960 bytes the game doesn't use (the end of the reward items' room, only while no item
 * is there). At the next power-on, before the game writes anything, it's compared: all there, one value all over (the
 * memory was wiped, or a blank save file was loaded over it), partly there (it faded: the battery), or nothing like it.
 * The two copies of the saves are looked at in the same way. No hardware here: np_sram_read / np_sram_write. */
#ifndef SAVETEST_H
#define SAVETEST_H
#include <stdint.h>
#include <stdbool.h>

#define SVT_AT  0x7C00
#define SVT_LEN 960
enum { SV_KEPT, SV_BLANK, SV_FADED, SV_LOST };   /* all there / one value all over / some of it / no more than chance */
enum { SW_NONE, SW_OK, SW_BAD, SW_NOROOM };
typedef struct {
    uint8_t res, fill, pct;                      /* at power-on: SV_*, the value it's all of, bits still right (%) */
    uint8_t bank[2], bfill[2]; uint16_t seq[2];  /* the saves' copies at power-on: BK_* */
    uint8_t wrote;                               /* SW_*: the last WRITE THE TEST */
} savetest_t;

void savetest_boot(savetest_t *t);               /* once, straight after save_load and before anything is written */
void savetest_write(savetest_t *t, uint16_t items_end);   /* items_end: where the reward items stop (0: no items store) */
#endif
