/*
 * agc.c - stage "automaticGainControl".
 */
#include "agc.h"

void agc_reset(agc_t *agc)
{
    agc->peak_q16 = agc->gate_q16;
}

static q12_t map_log(const agc_t *agc, uint32_t x, int32_t floor_q16)
{
    int32_t l = fx_log2_q16(x);
    int32_t num = fx_clamp32(l - floor_q16, 0, agc->range_q16);
    int32_t span = agc->out_b - agc->out_a;
    return (q12_t)(agc->out_a + (int32_t)(((int64_t)span * num) / agc->range_q16));
}

static q12_t map_linear(const agc_t *agc, uint32_t x)
{
    uint32_t v = (x > agc->full_scale) ? agc->full_scale : x;
    int32_t span = agc->out_b - agc->out_a;
    return (q12_t)(agc->out_a + (int32_t)(((int64_t)span * v) / agc->full_scale));
}

void agc_process(agc_t *agc, uint32_t k,
                 const uint32_t *harm, const uint32_t *perc,
                 q12_t *harm_n, q12_t *perc_n)
{
    if (!agc->enabled) {
        for (uint32_t b = 0; b < k; b++) {
            harm_n[b] = map_linear(agc, harm[b]);
            perc_n[b] = map_linear(agc, perc[b]);
        }
        return;
    }

    /* Shared peak tracker over both vectors. */
    uint32_t vmax = 0;
    for (uint32_t b = 0; b < k; b++) {
        if (harm[b] > vmax) vmax = harm[b];
        if (perc[b] > vmax) vmax = perc[b];
    }
    int32_t lmax = fx_log2_q16(vmax);

    if (lmax > agc->peak_q16) agc->peak_q16 = lmax;
    else                      agc->peak_q16 -= agc->peak_decay_q16;
    if (agc->peak_q16 < agc->gate_q16) agc->peak_q16 = agc->gate_q16;

    int32_t floor_q16 = agc->peak_q16 - agc->range_q16;
    for (uint32_t b = 0; b < k; b++) {
        harm_n[b] = map_log(agc, harm[b], floor_q16);
        perc_n[b] = map_log(agc, perc[b], floor_q16);
    }
}
