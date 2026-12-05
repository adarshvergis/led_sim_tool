/*
 * pipeline.h - the HPSS music-processing chain.
 *
 *   audioCapture -> compute1DSpectrum -> logStage (optional)
 *     -> biDirectionalMedianFiltering -> automaticGainControl (optional)
 *     -> LED render (policy)
 *
 * pipeline_configure() (src/dsp_design, float allowed) builds every table from
 * the parameters and resets all state. pipeline_push() and
 * pipeline_process_frame() are the per-sample/per-frame path: integer only.
 */
#ifndef PIPELINE_H
#define PIPELINE_H

#include "fixmath.h"
#include "audio_capture.h"
#include "spectrum.h"
#include "log_bands.h"
#include "hpss_median.h"
#include "agc.h"
#include "led_render.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Fixed AGC tuning (not exposed in the GUI). */
#define AGC_PEAK_DECAY_DB_PER_S  6    /* peak release */
#define AGC_RANGE_DB             36   /* window below the peak mapped to [a,b] */
#define AGC_GATE_DB              (-60)/* lowest peak, re a full-scale sine */
#define AGC_FULL_SCALE_LOG2      29   /* a full-scale sine reads ~2^29 */

typedef struct {
    uint32_t sample_rate;   /* Hz: 2000, 4000, 8000, 16000, 32000 */
    uint32_t n;             /* frame length: 64 .. 2048, power of two */
    uint32_t overlap_pct;   /* 0 .. 100 */
    uint32_t k;             /* bands when logStage is on: 4..48 */
    uint32_t lt;            /* harmonic median length (frames): 2..15 */
    uint32_t lf;            /* percussive median length (bands): 2..15 */
    int32_t  a_tenths;      /* AGC output min, x0.1: -50..0 */
    int32_t  b_tenths;      /* AGC output max, x0.1: 0..50 */
    uint32_t n_leds;        /* 2 .. LED_MAX_COUNT */
    uint32_t policy;        /* index into led_policies[] */
    uint8_t  log_stage_on;
    uint8_t  agc_on;
} pipeline_params_t;

typedef struct {
    pipeline_params_t params;   /* validated copy */
    uint32_t hop;               /* M */
    uint32_t bins;              /* N/2 + 1 */
    uint32_t k_eff;             /* K, or N/2+1 when logStage is off */
    uint32_t frame_count;

    audio_capture_t cap;
    spectrum_t      spec;
    log_bands_t     lb;
    hpss_t          hpss;
    agc_t           agc;
    led_render_t    lr;

    /* stage outputs of the latest frame */
    q31_t     frame[AC_MAX_N];
    uint32_t  mag[SPEC_MAX_BINS];
    uint32_t  bands[HPSS_MAX_K];
    uint32_t  harm[HPSS_MAX_K];
    uint32_t  perc[HPSS_MAX_K];
    q12_t     harm_n[HPSS_MAX_K];
    q12_t     perc_n[HPSS_MAX_K];
    led_rgb_t leds[LED_MAX_COUNT];
} pipeline_t;

/* Default parameters from the requirements. */
void pipeline_params_default(pipeline_params_t *p);

/* Configure-time: validate params, build tables, reset state. */
void pipeline_configure(pipeline_t *pl, const pipeline_params_t *p);

/* Per sample. Returns 1 when a frame was processed (outputs updated). */
int pipeline_push(pipeline_t *pl, q31_t sample);

/* Run stages 2..6 on the current capture window. */
void pipeline_process_frame(pipeline_t *pl);

/* INMP441 model: keep the top 24 bits of a 32-bit sample. */
static inline q31_t pipeline_mic_quantise(int32_t s)
{
    return (q31_t)((uint32_t)s & 0xFFFFFF00u);
}

#ifdef __cplusplus
}
#endif

#endif
