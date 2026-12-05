/*
 * fft_q15.h - in-place radix-2 decimation-in-time FFT on Q15 complex data.
 *
 * Block floating point: before each butterfly stage the data is scaled down
 * only when it could overflow, and the number of right shifts is returned.
 * The true transform is X = out * 2^shift.
 */
#ifndef FFT_Q15_H
#define FFT_Q15_H

#include "fixmath.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FFT_MAX_LOG2N 11u
#define FFT_MAX_N     (1u << FFT_MAX_LOG2N)

/*
 * x:     N = 2^log2n complex samples, transformed in place.
 * tw:    N/2 twiddles, tw[k] = exp(-j*2*pi*k/N) in Q15 (made at configure time).
 * Returns the total right shift applied.
 */
int32_t fft_q15(cq15_t *x, uint32_t log2n, const cq15_t *tw);

#ifdef __cplusplus
}
#endif

#endif
