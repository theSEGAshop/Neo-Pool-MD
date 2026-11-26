/* fxcheck.c - compare src/fixed.h (fast) with tests/ref/fixed.h (original) over many inputs.
 * Built for the host and, through tests/m68k, for the 68000 (where fx_divu16 is the DIVU instruction).
 * Usage: fxcheck [count]   prints "fxcheck: OK n" or the first mismatches. */
#include <stdio.h>
#include <stdlib.h>
/* the original, renamed */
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
#undef FX_SHIFT
#undef FX_ONE
#undef FX_FROM_INT
#undef FX_FROM_FLOAT
#undef FX_TO_FLOAT
#undef FX_TO_INT
#undef FX_MULU
#include "../src/fixed.h"

static uint32_t rng = 12345;
static uint32_t rnd32(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
/* values with a random number of significant bits, random sign: covers tiny, typical and huge */
static int32_t rval(void)
{
    uint32_t v = rnd32(), b = rnd32() % 33;
    v = b == 32 ? v : (v & ((1u << b) - 1));
    if (rnd32() & 1) v = 0u - v;
    return (int32_t)v;
}
static int bad;
static void fail(const char *f, int32_t a, int32_t b, int32_t got, int32_t want)
{
    if (bad++ < 20) printf("MISMATCH %s(%ld, %ld) = %ld, original %ld\n", f, (long)a, (long)b, (long)got, (long)want);
}
int main(int argc, char **argv)
{
    long n = argc > 1 ? atoi(argv[1]) : 1000000;
    static const int32_t edge[] = { 0, 1, -1, 2, -2, 0x7FFF, 0x8000, 0xFFFF, 0x10000, 0x10001, -0x10000, 0x7FFFFFFF,
                                    (int32_t)0x80000000, (int32_t)0x80000001, 0x00FFFFFF, 0x01000000, 46340, 46341, 65535, 65536 };
    int ne = (int)(sizeof edge / sizeof edge[0]);
    for (int i = 0; i < ne; i++)
        for (int j = 0; j < ne; j++) {
            int32_t a = edge[i], b = edge[j];
            if (fx_mul(a, b) != ref_fx_mul(a, b)) fail("fx_mul", a, b, fx_mul(a, b), ref_fx_mul(a, b));
            if (b && fx_div(a, b) != ref_fx_div(a, b)) fail("fx_div", a, b, fx_div(a, b), ref_fx_div(a, b));
            if (fx_len(a, b) != ref_fx_len(a, b)) fail("fx_len", a, b, fx_len(a, b), ref_fx_len(a, b));
        }
    for (long k = 0; k < n; k++) {
        int32_t a = rval(), b = rval();
        if (fx_mul(a, b) != ref_fx_mul(a, b)) fail("fx_mul", a, b, fx_mul(a, b), ref_fx_mul(a, b));
        if (b && fx_div(a, b) != ref_fx_div(a, b)) fail("fx_div", a, b, fx_div(a, b), ref_fx_div(a, b));
        if (fx_len(a, b) != ref_fx_len(a, b)) fail("fx_len", a, b, fx_len(a, b), ref_fx_len(a, b));
        uint32_t u = (uint32_t)a;
        if (fx_isqrt32(u) != ref_fx_isqrt32(u)) fail("fx_isqrt32", a, 0, (int32_t)fx_isqrt32(u), (int32_t)ref_fx_isqrt32(u));
    }
    /* every square root around every perfect square boundary up to 2^32 (step 7 to keep it quick) */
    for (uint32_t r = 1; r < 65536; r += 7) {
        uint32_t s = r * r;
        for (int d = -2; d <= 2; d++) { uint32_t u = s + (uint32_t)d;
            if (fx_isqrt32(u) != ref_fx_isqrt32(u)) fail("fx_isqrt32", (int32_t)u, 0, (int32_t)fx_isqrt32(u), (int32_t)ref_fx_isqrt32(u)); }
    }
    if (bad) { printf("fxcheck: %d MISMATCHES\n", bad); return 1; }
    printf("fxcheck: OK %ld random + edge cases\n", n);
    return 0;
}
