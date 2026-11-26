/* save_md.c - the Mega Drive side of the save: SGDK's SRAM access (8-bit SRAM on odd addresses,
 * declared in the ROM header, src/boot/rom_head.c). */
#include <stdint.h>
#include <genesis.h>
#include "stats.h"

void np_sram_read(uint16_t off, uint8_t *dst, uint16_t n)
{
    SRAM_enableRO();
    for (uint16_t i = 0; i < n; i++) dst[i] = SRAM_readByte((u32)off + i);
    SRAM_disable();
}

void np_sram_write(uint16_t off, const uint8_t *src, uint16_t n)
{
    SRAM_enable();
    for (uint16_t i = 0; i < n; i++) SRAM_writeByte((u32)off + i, src[i]);
    SRAM_disable();
}
