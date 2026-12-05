/*
 * log_bands.h - stage "logStage": logarithmic band compression.
 *
 * Input:  N/2+1 linear magnitude bins M(f,t).
 * Output: K band values B(b,t), each the mean of its bins.
 *
 * Band edges are spaced geometrically in bin index from bin 1 to bin N/2
 * (DC is skipped) and are computed at configure time. Every band covers at
 * least one bin; when K exceeds the number of distinct bins, neighbouring
 * low bands share a bin.
 */
#ifndef LOG_BANDS_H
#define LOG_BANDS_H

#include "fixmath.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LB_MAX_K 48u

typedef struct {
    uint32_t k;
    uint16_t lo[LB_MAX_K];   /* first bin, inclusive */
    uint16_t hi[LB_MAX_K];   /* last bin, inclusive */
} log_bands_t;

void log_bands_process(const log_bands_t *lb, const uint32_t *mag, uint32_t *bands);

#ifdef __cplusplus
}
#endif

#endif
