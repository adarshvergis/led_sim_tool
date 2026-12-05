/*
 * log_bands.c - stage "logStage".
 */
#include "log_bands.h"

void log_bands_process(const log_bands_t *lb, const uint32_t *mag, uint32_t *bands)
{
    for (uint32_t b = 0; b < lb->k; b++) {
        uint64_t sum = 0;
        uint32_t lo = lb->lo[b], hi = lb->hi[b];
        for (uint32_t i = lo; i <= hi; i++) sum += mag[i];
        bands[b] = (uint32_t)(sum / (hi - lo + 1u));
    }
}
