/*
 * pipeline.c - per-frame chain (integer only).
 */
#include "pipeline.h"

void pipeline_params_default(pipeline_params_t *p)
{
    p->sample_rate = 16000u;
    p->n = 512u;
    p->overlap_pct = 50u;
    p->k = 24u;
    p->lt = 9u;
    p->lf = 5u;
    p->a_tenths = 0;
    p->b_tenths = 10;
    p->n_leds = 60u;
    p->policy = 0u;
    p->log_stage_on = 1u;
    p->agc_on = 1u;
}

int pipeline_push(pipeline_t *pl, q31_t sample)
{
    if (!audio_capture_push(&pl->cap, sample)) return 0;
    pipeline_process_frame(pl);
    return 1;
}

void pipeline_process_frame(pipeline_t *pl)
{
    /* audioCapture output */
    audio_capture_frame(&pl->cap, pl->frame);

    /* compute1DSpectrum */
    spectrum_process(&pl->spec, pl->frame, pl->mag);

    /* logStage (or pass the linear bins straight through) */
    if (pl->params.log_stage_on) {
        log_bands_process(&pl->lb, pl->mag, pl->bands);
    } else {
        for (uint32_t i = 0; i < pl->bins; i++) pl->bands[i] = pl->mag[i];
    }

    /* biDirectionalMedianFiltering */
    hpss_process(&pl->hpss, pl->bands, pl->harm, pl->perc);

    /* automaticGainControl (pass-through mapping when disabled) */
    agc_process(&pl->agc, pl->k_eff, pl->harm, pl->perc, pl->harm_n, pl->perc_n);

    /* Dominance policy & LED rendering */
    led_render_process(&pl->lr, pl->harm_n, pl->perc_n, pl->leds);

    pl->frame_count++;
}
