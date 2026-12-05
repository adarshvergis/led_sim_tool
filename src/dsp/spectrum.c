/*
 * spectrum.c - stage "compute1DSpectrum".
 */
#include "spectrum.h"

void spectrum_init(spectrum_t *sp, uint32_t log2n)
{
    sp->log2n = log2n;
    sp->n = 1u << log2n;
    sp->last_norm_shift = 0;
    sp->last_fft_shift = 0;
}

void spectrum_process(spectrum_t *sp, const q31_t *frame, uint32_t *mag)
{
    const uint32_t n = sp->n;

    /* 1. Block normalisation: shift so the peak fills the int16 range. */
    uint32_t peak = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t a = fx_abs32(frame[i]);
        if (a > peak) peak = a;
    }
    int32_t s = fx_clz32(peak) - 1;     /* peak << s stays below 2^31 */
    if (s < 0) s = 0;
    if (s > 23) s = 23;                 /* 24-bit data: no further detail */

    /* 2. Q31 -> Q15 with exponent s, then window. */
    for (uint32_t i = 0; i < n; i++) {
        int32_t x16;
        if (s <= 16) x16 = frame[i] >> (16 - s);
        else         x16 = frame[i] * ((int32_t)1 << (s - 16));  /* no UB on negatives */
        x16 = fx_sat16(x16);
        sp->work[i].re = (int16_t)((x16 * (int32_t)sp->window[i] + (1 << 14)) >> 15);
        sp->work[i].im = 0;
    }

    /* 3. FFT. */
    int32_t e = fft_q15(sp->work, sp->log2n, sp->twiddle);
    sp->last_norm_shift = s;
    sp->last_fft_shift = e;

    /* 4. Magnitude, rescaled to |X|/N in q31 units. */
    int32_t out_shift = e + 16 - s - (int32_t)sp->log2n;
    const uint32_t bins = n / 2u + 1u;
    for (uint32_t k = 0; k < bins; k++) {
        int32_t re = sp->work[k].re, im = sp->work[k].im;
        uint32_t p = (uint32_t)(re * re) + (uint32_t)(im * im);
        uint32_t m = fx_isqrt32(p);                     /* < 2^16 */
        if (out_shift >= 0) {
            mag[k] = (out_shift > 16) ? 0xFFFFFFFFu : (m << out_shift);
        } else {
            mag[k] = (-out_shift >= 32) ? 0u : (m >> (-out_shift));
        }
    }
}
