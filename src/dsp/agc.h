/*
 * agc.h - stage "automaticGainControl": log scaling and AGC.
 *
 * Input:  raw H(b,t) and P(b,t) (linear, uint32, spectrum scale).
 * Output: Hn(b,t) and Pn(b,t) in Q12 (int16), clamped to [a, b].
 *
 * AGC on:
 *   L = log2(x) in Q16.
 *   One peak tracker is shared by H and P, so their relative strength is
 *   kept: instant attack, then linear decay (in the log domain) of
 *   peak_decay_q16 per frame. The peak never drops below gate_q16, so silence
 *   is not amplified into noise.
 *   floor = peak - range_q16. Output maps [floor, peak] linearly onto [a, b].
 *
 * AGC off (pass-through, no log, no adaptive gain):
 *   out = a + (b - a) * min(x, full_scale) / full_scale.
 */
#ifndef AGC_H
#define AGC_H

#include "fixmath.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    /* configure-time constants */
    int32_t  peak_decay_q16;  /* log2 units per frame, Q16 */
    int32_t  range_q16;       /* dynamic range below the peak, log2 Q16 */
    int32_t  gate_q16;        /* lowest allowed peak, log2 Q16 */
    uint32_t full_scale;      /* linear reference when AGC is off */
    q12_t    out_a;           /* output range, Q12 */
    q12_t    out_b;
    int      enabled;

    /* state */
    int32_t  peak_q16;
} agc_t;

void agc_reset(agc_t *agc);
void agc_process(agc_t *agc, uint32_t k,
                 const uint32_t *harm, const uint32_t *perc,
                 q12_t *harm_n, q12_t *perc_n);

#ifdef __cplusplus
}
#endif

#endif
