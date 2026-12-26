/* save_md.c - the Mega Drive side of the save: SGDK's SRAM access (8-bit SRAM on odd addresses,
 * declared in the ROM header, src/boot/rom_head.c). */
#include <stdint.h>
#include <genesis.h>
#include "stats.h"
#include "link_md.h"
#include "linkdbg.h"
#ifdef NP_LINKDBG
#define SAVING_NOW() (ld.tag = 'S')
#else
#define SAVING_NOW() ((void)0)
#endif

/* A whole save takes a quarter of a second, half of what the link waits before it calls the other console lost:
 * the link gets a moment every 32 bytes (nothing at all when it's closed). It only touches port 2 and its own
 * variables, so the save memory can stay switched on meanwhile. */
#define LINK_NOW(i) do { if (((i) & 31) == 31) link_md_service(); } while (0)

void np_sram_read(uint16_t off, uint8_t *dst, uint16_t n)
{
    SAVING_NOW();
    SRAM_enableRO();
    for (uint16_t i = 0; i < n; i++) { dst[i] = SRAM_readByte((u32)off + i); LINK_NOW(i); }
    SRAM_disable();
}

void np_sram_write(uint16_t off, const uint8_t *src, uint16_t n)
{
    SAVING_NOW();
    SRAM_enable();
    for (uint16_t i = 0; i < n; i++) { SRAM_writeByte((u32)off + i, src[i]); LINK_NOW(i); }
    SRAM_disable();
}
