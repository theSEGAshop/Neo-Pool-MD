/* fxbench.c - 68000 cycles per call of the original and new fixed-point functions (run under tests/m68k/run68k).
 * Inputs are typical of the physics: velocities and offsets of a few units, normals below 1.0. */
#include <stdio.h>
#define fx_mul ref_fx_mul
#define fx_div ref_fx_div
#define fx_abs ref_fx_abs
#define fx_isqrt32 ref_fx_isqrt32
#define fx_len ref_fx_len
#include "ref/fixed.h"
#undef fx_mul
#undef fx_div
#undef fx_abs
#undef fx_isqrt32
#undef fx_len
#undef FIXED_H
#undef FX_MULU
#include "../src/fixed.h"
#define N 64
static volatile int32_t va[N], vb[N], sink;
static volatile uint32_t *const T = (volatile uint32_t *)0xFFFFF8;
#define BENCH(expr) do { *T = 1; for (int k = 0; k < N; k++) { int32_t a = va[k], b = vb[k]; sink = (expr); } *T = 0; } while (0)
int main(void)
{
    uint32_t s = 1;
    for (int k = 0; k < N; k++) {                  /* a: offsets up to +-6.5 units, b: lengths 1..6.5 units */
        s = s * 1103515245u + 12345u; va[k] = (int32_t)((s >> 8) % 851968u) - 425984;
        s = s * 1103515245u + 12345u; vb[k] = 65536 + (int32_t)((s >> 8) % 360448u);
    }
    BENCH(0);
    BENCH(ref_fx_mul(a, b)); BENCH(fx_mul(a, b));
    BENCH(ref_fx_mul(a, 18725)); BENCH(fx_mul(a, 18725));
    BENCH(ref_fx_div(a, b)); BENCH(fx_div(a, b));
    BENCH(ref_fx_len(a, b)); BENCH(fx_len(a, b));
    BENCH(ref_fx_len(a >> 4, b >> 5)); BENCH(fx_len(a >> 4, b >> 5));
    printf("(64 calls per window: empty, mul ref/new, mul-by-const ref/new, div ref/new, len ref/new, small len ref/new)\n");
    return 0;
}
