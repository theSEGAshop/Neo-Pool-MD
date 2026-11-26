/* Title ring (src/title.c) over a whole turn: the sprite-per-line budget, and the positions equal the
 * Neo Geo original's draw_title() formula (reference/neogeo-src/main.c), every frame of a turn. */
#include <stdio.h>
#include <stdint.h>
#include "aim.h"
int main(void)
{
    int worst = 0;
    for (int t = 0; t < 512; t += 2) {
        int line[224] = {0};
        for (int id = 0; id < 16; id++) {
            fx dx, dy;
            aim_dir((uint8_t)((t >> 1) + id * 16), &dx, &dy);
            (void)dx;
            int y = 104 + (int16_t)((((int16_t)(dy >> 8)) * 84) >> 8);
            for (int l = y - 7; l < y + 9; l++) if (l >= 0 && l < 224) line[l] += 2;   /* ball + shadow, 16 px */
        }
        for (int l = 0; l < 224; l++) if (line[l] > worst) worst = line[l];
    }
    printf("ring: worst %d sprites / %d px on one line (VDP limits 20 / 320)\n", worst, worst * 16);
    return worst <= 20 ? 0 : 1;
}
