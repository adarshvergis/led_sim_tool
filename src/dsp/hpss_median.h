/*
 * hpss_median.h - stage "biDirectionalMedianFiltering": causal HPSS.
 *
 * Input:  current band vector B(b,t), pushed into a ring of the last Lt frames.
 * Output: harmonic H(b,t) and percussive P(b,t), K values each.
 *   H[b] = median over time of B[b] across the stored frames (fewer than
 *          Lt while the ring is still filling).
 *   P[b] = median over frequency of the current frame across Lf neighbouring
 *          bands centred on b (window b - Lf/2 .. b - Lf/2 + Lf - 1, shrunk
 *          at the edges).
 * For an even count the median is the floor mean of the two middle values.
 */
#ifndef HPSS_MEDIAN_H
#define HPSS_MEDIAN_H

#include "fixmath.h"
#include "spectrum.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HPSS_MAX_K   SPEC_MAX_BINS  /* logStage off: K = N/2+1 */
#define HPSS_MAX_LT  15u
#define HPSS_MAX_LF  15u
#define HPSS_MIN_L   2u

typedef struct {
    uint32_t hist[HPSS_MAX_LT][HPSS_MAX_K];
    uint32_t k;
    uint32_t lt;
    uint32_t lf;
    uint32_t head;    /* next row to write */
    uint32_t count;   /* rows filled, up to lt */
} hpss_t;

void hpss_init(hpss_t *h, uint32_t k, uint32_t lt, uint32_t lf);
void hpss_process(hpss_t *h, const uint32_t *bands, uint32_t *harm, uint32_t *perc);

#ifdef __cplusplus
}
#endif

#endif
