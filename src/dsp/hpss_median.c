/*
 * hpss_median.c - stage "biDirectionalMedianFiltering".
 */
#include "hpss_median.h"

static uint32_t clamp_len(uint32_t v, uint32_t max)
{
    if (v < HPSS_MIN_L) return HPSS_MIN_L;
    if (v > max) return max;
    return v;
}

void hpss_init(hpss_t *h, uint32_t k, uint32_t lt, uint32_t lf)
{
    h->k = (k > HPSS_MAX_K) ? HPSS_MAX_K : k;
    h->lt = clamp_len(lt, HPSS_MAX_LT);
    h->lf = clamp_len(lf, HPSS_MAX_LF);
    h->head = 0;
    h->count = 0;
}

void hpss_process(hpss_t *h, const uint32_t *bands, uint32_t *harm, uint32_t *perc)
{
    const uint32_t k = h->k;
    uint32_t win[HPSS_MAX_LT > HPSS_MAX_LF ? HPSS_MAX_LT : HPSS_MAX_LF];

    /* Push the current frame into the history ring. */
    for (uint32_t b = 0; b < k; b++) h->hist[h->head][b] = bands[b];
    h->head = (h->head + 1u == h->lt) ? 0u : h->head + 1u;
    if (h->count < h->lt) h->count++;

    /* Horizontal (harmonic): median over time, per band. Row order does not
     * matter for a median, so the first 'count' rows are used directly. */
    for (uint32_t b = 0; b < k; b++) {
        for (uint32_t r = 0; r < h->count; r++) win[r] = h->hist[r][b];
        harm[b] = fx_median_u32(win, h->count);
    }

    /* Vertical (percussive): median over neighbouring bands, current frame. */
    const int32_t before = (int32_t)(h->lf / 2u);
    for (uint32_t b = 0; b < k; b++) {
        int32_t lo = (int32_t)b - before;
        int32_t hi = lo + (int32_t)h->lf - 1;
        if (lo < 0) lo = 0;
        if (hi > (int32_t)k - 1) hi = (int32_t)k - 1;
        uint32_t cnt = 0;
        for (int32_t i = lo; i <= hi; i++) win[cnt++] = bands[i];
        perc[b] = fx_median_u32(win, cnt);
    }
}
