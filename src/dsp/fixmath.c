/*
 * fixmath.c - integer helpers (no FPU).
 */
#include "fixmath.h"

uint32_t fx_isqrt32(uint32_t x)
{
    uint32_t res = 0;
    uint32_t bit = (uint32_t)1 << 30;

    while (bit > x) bit >>= 2;
    while (bit != 0) {
        if (x >= res + bit) {
            x -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return res;
}

uint32_t fx_isqrt64(uint64_t x)
{
    uint64_t res = 0;
    uint64_t bit = (uint64_t)1 << 62;

    while (bit > x) bit >>= 2;
    while (bit != 0) {
        if (x >= res + bit) {
            x -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return (uint32_t)res;
}

int32_t fx_log2_q16(uint32_t x)
{
    if (x <= 1) return 0;

    int32_t ipart = 31 - fx_clz32(x);
    /* Mantissa m in [1,2) as Q30. */
    uint32_t m = (ipart >= 30) ? (x >> (ipart - 30)) : (x << (30 - ipart));
    int32_t frac = 0;

    /* Fractional bits by repeated squaring: if m^2 >= 2, the next bit is 1. */
    for (int32_t i = 15; i >= 0; i--) {
        uint64_t sq = ((uint64_t)m * m) >> 30;          /* Q30 */
        if (sq >= ((uint64_t)2 << 30)) {
            frac |= (int32_t)1 << i;
            sq >>= 1;
        }
        m = (uint32_t)sq;
    }
    return (ipart << 16) | frac;
}

uint32_t fx_median_u32(uint32_t *buf, uint32_t n)
{
    for (uint32_t i = 1; i < n; i++) {
        uint32_t v = buf[i];
        uint32_t j = i;
        while (j > 0 && buf[j - 1] > v) {
            buf[j] = buf[j - 1];
            j--;
        }
        buf[j] = v;
    }
    if (n & 1u) return buf[n >> 1];
    uint32_t a = buf[(n >> 1) - 1];
    uint32_t b = buf[n >> 1];
    return (a >> 1) + (b >> 1) + (a & b & 1u);
}
