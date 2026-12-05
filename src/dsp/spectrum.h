/*
 * spectrum.h - stage "compute1DSpectrum": windowed FFT and magnitude.
 *
 * Input:  frame of N q31 samples.
 * Output: N/2+1 linear magnitudes, uint32. The scale is |X[k]|/N in q31
 *         input units, so it does not depend on N: a full-scale sine reads
 *         about 2^29 in its bin (Hann coherent gain 0.5, one-sided 0.5).
 *         Phase is discarded.
 *
 * Steps (all integer):
 *   1. Normalise the frame into Q15 by the peak's leading zeros
 *      (block exponent s, so x16 = x * 2^(s-16)).
 *   2. Multiply by the Q15 Hann window.
 *   3. Q15 FFT with conditional per-stage scaling (exponent e).
 *   4. mag16 = isqrt(re^2 + im^2), then shift by e + 16 - s - log2(N).
 */
#ifndef SPECTRUM_H
#define SPECTRUM_H

#include "fixmath.h"
#include "fft_q15.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SPEC_MAX_BINS (FFT_MAX_N / 2u + 1u)

typedef struct {
    uint32_t n;
    uint32_t log2n;
    q15_t    window[FFT_MAX_N];      /* Hann, Q15 (configure time) */
    cq15_t   twiddle[FFT_MAX_N / 2]; /* exp(-j2pik/N), Q15 (configure time) */
    cq15_t   work[FFT_MAX_N];
    int32_t  last_norm_shift;        /* for diagnostics */
    int32_t  last_fft_shift;
} spectrum_t;

/* Tables must already be filled by the design code. */
void spectrum_init(spectrum_t *sp, uint32_t log2n);

/* mag must hold n/2+1 entries. */
void spectrum_process(spectrum_t *sp, const q31_t *frame, uint32_t *mag);

#ifdef __cplusplus
}
#endif

#endif
