/* fixed.h - 16.16 fixed-point maths (no floating point at runtime).
 * Pure integer code so it behaves identically on a PC and on the Neo Geo's 68000. */
#ifndef FIXED_H
#define FIXED_H

#include <stdint.h>

typedef int32_t fx;

/* The fixed-point macros assume a 32-bit int (true for m68k-neogeo-elf-gcc unless built with -mshort). */
typedef char fx_needs_32bit_int[sizeof(int) >= 4 ? 1 : -1];

#define FX_SHIFT 16
#define FX_ONE   ((fx)65536)

/* Compile-time constant helpers (folded by the compiler; no FPU needed). */
#define FX_FROM_INT(i)   ((fx)((i) * 65536))
#define FX_FROM_FLOAT(f) ((fx)((f) * 65536.0 + ((f) >= 0 ? 0.5 : -0.5)))
/* Host-side debugging/tests only. */
#define FX_TO_FLOAT(x)   ((double)(x) / 65536.0)
#define FX_TO_INT(x)     ((s16)((x) >> 16))

/* The 68000 has only a 16x16 -> 32 multiply, so a 64-bit multiply (what ((int64_t)a * b) compiles to)
 * goes through a slow library routine of many multiplies. This builds the same result, floor(a*b / 65536),
 * from four 16x16 multiplies on the magnitudes (the casts let the compiler emit a single MULU.W each). */
#define FX_MULU(p, q) ((uint32_t)(uint16_t)(p) * (uint32_t)(uint16_t)(q))
static inline fx fx_mul(fx a, fx b)
{
    uint32_t ua = a < 0 ? 0u - (uint32_t)a : (uint32_t)a;
    uint32_t ub = b < 0 ? 0u - (uint32_t)b : (uint32_t)b;
    uint32_t ah = ua >> 16, al = ua & 0xFFFFu, bh = ub >> 16, bl = ub & 0xFFFFu;
    uint32_t lo = FX_MULU(al, bl);
    uint32_t q = (FX_MULU(ah, bh) << 16) + FX_MULU(ah, bl) + FX_MULU(al, bh) + (lo >> 16);
    if ((a < 0) != (b < 0))                       /* negative: floor, so round the magnitude up */
        return (fx)(0u - (q + ((lo & 0xFFFFu) != 0)));
    return (fx)q;
}

/* (a << 16) / b, truncating toward zero, using only 32-bit shifts, compares and subtracts.
 * This deliberately avoids the compiler's 64-bit division routine (__divdi3), which gave wrong
 * results on the Neo Geo build. Same results as ((int64_t)a * 65536) / b, including the low 32 bits
 * when the quotient overflows. b must not be 0.
 * Speed: the divisor is lined up under the dividend first, so a quotient near 1 (the usual case here)
 * costs about 17 steps instead of 48. */
static inline fx fx_div(fx a, fx b)
{
    uint32_t ua = a < 0 ? 0u - (uint32_t)a : (uint32_t)a;
    uint32_t ub = b < 0 ? 0u - (uint32_t)b : (uint32_t)b;
    uint32_t q = 0, r = ua, d = ub;
    int n = 0;
    while (!(d & 0x80000000u) && (d << 1) <= r) { d <<= 1; n++; }
    for (;;) {                                   /* integer part of ua / ub */
        q <<= 1;
        if (r >= d) { r -= d; q |= 1u; }
        if (n-- == 0) break;
        d >>= 1;
    }
    for (int i = 0; i < 16; i++) {               /* then 16 fraction bits: the "* 65536" */
        r <<= 1;                                 /* r < ub <= 2^31, so this cannot overflow */
        q <<= 1;
        if (r >= ub) { r -= ub; q |= 1u; }
    }
    return (fx)(((a < 0) != (b < 0)) ? 0u - q : q);
}
static inline fx fx_abs(fx a)       { return a < 0 ? -a : a; }

/* Integer square root of a 32-bit value (bitwise, no division). */
static inline uint32_t fx_isqrt32(uint32_t n)
{
    uint32_t res = 0, bit = (uint32_t)1 << 30;
    while (bit > n) bit >>= 2;
    while (bit) {
        if (n >= res + bit) { n -= res + bit; res = (res >> 1) + bit; }
        else                { res >>= 1; }
        bit >>= 2;
    }
    return res;
}

/* Length of vector (x,y). Both magnitudes are shifted right until they fit in 15 bits so that the
 * squares add up inside 32 bits (cheap 16x16 multiplies, no 64-bit maths), then the root is shifted
 * back. Exact when the inputs are small (|x|,|y| < 0.5); otherwise within one part in ~30000. */
static inline fx fx_len(fx x, fx y)
{
    uint32_t ax = x < 0 ? 0u - (uint32_t)x : (uint32_t)x;
    uint32_t ay = y < 0 ? 0u - (uint32_t)y : (uint32_t)y;
    uint32_t m = ax | ay;
    int sh = 0;
    while (m >= 0x8000u) { m >>= 1; sh++; }
    ax >>= sh; ay >>= sh;
    return (fx)(fx_isqrt32(FX_MULU(ax, ax) + FX_MULU(ay, ay)) << sh);
}

#endif
