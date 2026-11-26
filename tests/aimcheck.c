/* aimcheck.c - src/fineaim.c against the core's aim.c and against brute force.
 *  - every coarse angle: aim16_dir(64 a) == aim_dir(a) exactly (so coarse aiming/shots are unchanged)
 *  - every fine angle: aim16_from_vector(aim16_dir(a)) == a (round trip)
 *  - random vectors: aim16_from_vector within ~half a fine step of atan2
 *  - fx_asin_centideg against libm */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "fineaim.h"
#include "aim.h"
int main(void)
{
    int bad = 0;
    for (int a = 0; a < 256; a++) {
        fx x0, y0, x1, y1;
        aim_dir((uint8_t)a, &x0, &y0); aim16_dir((uint16_t)(a * 64), &x1, &y1);
        if (x0 != x1 || y0 != y1) { if (bad++ < 5) printf("coarse %d differs\n", a); }
    }
    for (int a = 0; a < AIM16_TURN; a++) {
        fx x, y; aim16_dir((uint16_t)a, &x, &y);
        uint16_t b = aim16_from_vector(x, y);
        if (b != a) { if (bad++ < 5) printf("round trip %d -> %d\n", a, b); }
    }
    srand(1);
    double worst = 0;
    for (int i = 0; i < 200000; i++) {
        fx dx = (fx)(((rand() & 0x7FFF) << 10 | (rand() & 1023)) - (1 << 24)), dy = (fx)(((rand() & 0x7FFF) << 9 | (rand() & 511)) - (1 << 23));
        if (fx_len(dx, dy) < FX_FROM_INT(12)) continue;               /* ball to ball: at least 12.8 px */
        uint16_t g = aim16_from_vector(dx, dy);
        double want = atan2((double)dy, (double)dx) / (2 * M_PI) * AIM16_TURN;
        double e = fabs(fmod(g - want + 1.5 * AIM16_TURN, AIM16_TURN) - AIM16_TURN / 2.0);
        if (e > worst) worst = e;
        if (e > 0.6) { if (bad++ < 5) printf("vector %ld %ld: %u vs %.3f\n", (long)dx, (long)dy, g, want); }
    }
    printf("aim16_from_vector: worst error %.3f fine steps (0.5 = exact rounding)\n", worst);
    for (int i = 0; i <= 65536; i += 7) {
        double want = asin(i / 65536.0) * 18000.0 / M_PI;
        int got = fx_asin_centideg(i);
        if (fabs(got - want) > 2.3 && i < 65000) { if (bad++ < 5) printf("asin %d: %d vs %.2f\n", i, got, want); }
    }
    if (aim16_centideg(64) != 141 || aim16_centideg(16383) != 35998) { bad++; printf("centideg\n"); }
    printf(bad ? "aimcheck: %d FAILED\n" : "aimcheck: OK\n", bad);
    return bad != 0;
}
