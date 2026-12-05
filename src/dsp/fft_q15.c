/*
 * fft_q15.c - radix-2 DIT FFT, Q15, with conditional block scaling.
 */
#include "fft_q15.h"

/* A butterfly output component is at most |a| + sqrt(2)*|b| <= 2.42*max, so
 * inputs at or below this bound cannot overflow int16. */
#define FFT_SAFE_MAX 13500

static uint32_t bit_reverse(uint32_t v, uint32_t bits)
{
    uint32_t r = 0;
    for (uint32_t i = 0; i < bits; i++) {
        r = (r << 1) | (v & 1u);
        v >>= 1;
    }
    return r;
}

static uint32_t max_abs(const cq15_t *x, uint32_t n)
{
    uint32_t m = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t a = fx_abs32(x[i].re);
        uint32_t b = fx_abs32(x[i].im);
        if (a > m) m = a;
        if (b > m) m = b;
    }
    return m;
}

int32_t fft_q15(cq15_t *x, uint32_t log2n, const cq15_t *tw)
{
    const uint32_t n = 1u << log2n;
    int32_t shift_total = 0;

    for (uint32_t i = 0; i < n; i++) {
        uint32_t j = bit_reverse(i, log2n);
        if (j > i) {
            cq15_t t = x[i];
            x[i] = x[j];
            x[j] = t;
        }
    }

    uint32_t peak = max_abs(x, n);

    for (uint32_t size = 2; size <= n; size <<= 1) {
        /* Scale the block down until this stage cannot overflow. */
        int32_t s = 0;
        while ((peak >> s) > FFT_SAFE_MAX) s++;
        if (s > 0) {
            for (uint32_t i = 0; i < n; i++) {
                x[i].re = (int16_t)(x[i].re >> s);
                x[i].im = (int16_t)(x[i].im >> s);
            }
            shift_total += s;
        }

        const uint32_t half = size >> 1;
        const uint32_t step = n / size;
        peak = 0;

        for (uint32_t start = 0; start < n; start += size) {
            for (uint32_t k = 0; k < half; k++) {
                const cq15_t w = tw[k * step];
                cq15_t *a = &x[start + k];
                cq15_t *b = &x[start + k + half];

                int32_t tr = ((int32_t)b->re * w.re - (int32_t)b->im * w.im + (1 << 14)) >> 15;
                int32_t ti = ((int32_t)b->re * w.im + (int32_t)b->im * w.re + (1 << 14)) >> 15;

                int32_t ar = a->re, ai = a->im;
                int32_t o0r = ar + tr, o0i = ai + ti;
                int32_t o1r = ar - tr, o1i = ai - ti;

                a->re = fx_sat16(o0r);
                a->im = fx_sat16(o0i);
                b->re = fx_sat16(o1r);
                b->im = fx_sat16(o1i);

                uint32_t m0 = fx_abs32(o0r), m1 = fx_abs32(o0i);
                uint32_t m2 = fx_abs32(o1r), m3 = fx_abs32(o1i);
                if (m0 > peak) peak = m0;
                if (m1 > peak) peak = m1;
                if (m2 > peak) peak = m2;
                if (m3 > peak) peak = m3;
            }
        }
    }
    return shift_total;
}
