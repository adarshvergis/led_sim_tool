/*
 * pipeline_configure.c - configure-time design code.
 *
 * This is the only DSP code allowed to use float/double, like the firmware's
 * configure() functions (soft-float on the C3, run once per parameter
 * change, never per frame). It builds the window, twiddle, band, AGC and
 * gamma tables, then resets every stage.
 */
#include <math.h>
#include <string.h>

#include "pipeline.h"

#define PI_D 3.14159265358979323846

static uint32_t clamp_u32(uint32_t v, uint32_t lo, uint32_t hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static int32_t clamp_i32(int32_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static uint32_t log2_floor(uint32_t v)
{
    uint32_t r = 0;
    while ((1u << (r + 1u)) <= v) r++;
    return r;
}

static void validate(pipeline_params_t *p)
{
    static const uint32_t rates[] = { 2000u, 4000u, 8000u, 16000u, 32000u };
    uint32_t best = rates[0];
    for (uint32_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++) {
        if (p->sample_rate >= rates[i]) best = rates[i];
    }
    p->sample_rate = best;

    p->n = 1u << clamp_u32(log2_floor(clamp_u32(p->n, 64u, AC_MAX_N)), 6u, FFT_MAX_LOG2N);
    p->overlap_pct = clamp_u32(p->overlap_pct, 0u, 100u);
    p->k = clamp_u32(p->k, 4u, LB_MAX_K);
    p->lt = clamp_u32(p->lt, HPSS_MIN_L, HPSS_MAX_LT);
    p->lf = clamp_u32(p->lf, HPSS_MIN_L, HPSS_MAX_LF);
    p->a_tenths = clamp_i32(p->a_tenths, -50, 0);
    p->b_tenths = clamp_i32(p->b_tenths, 0, 50);
    if (p->b_tenths <= p->a_tenths) p->b_tenths = p->a_tenths + 1;
    p->n_leds = clamp_u32(p->n_leds, 2u, LED_MAX_COUNT);
    if (p->policy >= led_policy_count) p->policy = 0u;
    p->log_stage_on = p->log_stage_on ? 1u : 0u;
    p->agc_on = p->agc_on ? 1u : 0u;
}

static void design_spectrum(spectrum_t *sp, uint32_t n)
{
    /* Periodic Hann window. */
    for (uint32_t i = 0; i < n; i++) {
        double w = 0.5 - 0.5 * cos(2.0 * PI_D * (double)i / (double)n);
        long q = lround(w * 32768.0);
        sp->window[i] = (q15_t)(q > 32767 ? 32767 : q);
    }
    /* Twiddles exp(-j*2*pi*k/N). */
    for (uint32_t k = 0; k < n / 2u; k++) {
        double a = 2.0 * PI_D * (double)k / (double)n;
        long c = lround(cos(a) * 32768.0);
        long s = lround(-sin(a) * 32768.0);
        sp->twiddle[k].re = (int16_t)(c > 32767 ? 32767 : (c < -32768 ? -32768 : c));
        sp->twiddle[k].im = (int16_t)(s > 32767 ? 32767 : (s < -32768 ? -32768 : s));
    }
}

static void design_bands(log_bands_t *lb, uint32_t k, uint32_t n)
{
    /* Edge e_i = top^(i/K) in bin units, i = 0..K, from bin 1 to bin N/2. */
    const double top = (double)(n / 2u);
    lb->k = k;
    for (uint32_t b = 0; b < k; b++) {
        double e0 = pow(top, (double)b / (double)k);
        double e1 = pow(top, (double)(b + 1u) / (double)k);
        uint32_t lo = (uint32_t)floor(e0 + 1e-9);
        uint32_t next = (uint32_t)floor(e1 + 1e-9);
        if (lo < 1u) lo = 1u;
        if (lo > n / 2u) lo = n / 2u;
        uint32_t hi = (next > lo) ? next - 1u : lo;
        if (b == k - 1u) hi = n / 2u;
        lb->lo[b] = (uint16_t)lo;
        lb->hi[b] = (uint16_t)hi;
    }
}

static void design_agc(agc_t *agc, const pipeline_params_t *p, uint32_t hop)
{
    const double db_per_log2 = 20.0 * log10(2.0);           /* 6.0206 dB */
    const double fps = (double)p->sample_rate / (double)hop;

    agc->peak_decay_q16 = (int32_t)lround((AGC_PEAK_DECAY_DB_PER_S / db_per_log2) / fps * 65536.0);
    if (agc->peak_decay_q16 < 1) agc->peak_decay_q16 = 1;
    agc->range_q16 = (int32_t)lround((AGC_RANGE_DB / db_per_log2) * 65536.0);
    agc->gate_q16 = (int32_t)lround((AGC_FULL_SCALE_LOG2 + AGC_GATE_DB / db_per_log2) * 65536.0);
    agc->full_scale = 1u << AGC_FULL_SCALE_LOG2;
    agc->out_a = (q12_t)lround(p->a_tenths * 0.1 * 4096.0);
    agc->out_b = (q12_t)lround(p->b_tenths * 0.1 * 4096.0);
    agc->enabled = p->agc_on;
    agc_reset(agc);
}

static void design_leds(led_render_t *lr, const pipeline_params_t *p, uint32_t k_eff,
                        q12_t a, q12_t b)
{
    lr->n_leds = p->n_leds;
    lr->k = k_eff;
    lr->in_a = a;
    lr->in_b = b;
    lr->policy = p->policy;
    for (uint32_t i = 0; i < 256u; i++) {
        lr->gamma[i] = (uint8_t)lround(255.0 * pow((double)i / 255.0, 2.2));
    }
}

void pipeline_configure(pipeline_t *pl, const pipeline_params_t *params)
{
    pipeline_params_t p = *params;
    validate(&p);

    memset(pl, 0, sizeof(*pl));
    pl->params = p;

    const uint32_t log2n = log2_floor(p.n);
    pl->hop = audio_capture_hop(p.n, p.overlap_pct);
    pl->bins = p.n / 2u + 1u;
    pl->k_eff = p.log_stage_on ? p.k : pl->bins;

    audio_capture_init(&pl->cap, p.n, pl->hop);

    design_spectrum(&pl->spec, p.n);
    spectrum_init(&pl->spec, log2n);

    design_bands(&pl->lb, p.k, p.n);

    hpss_init(&pl->hpss, pl->k_eff, p.lt, p.lf);

    design_agc(&pl->agc, &p, pl->hop);

    design_leds(&pl->lr, &p, pl->k_eff, pl->agc.out_a, pl->agc.out_b);
}
