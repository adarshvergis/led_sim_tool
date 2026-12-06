/*
 * wb.h - white-box access to the file-local (static) functions of src/dsp and
 * src/dsp_design.
 *
 * Each tests/wb/wb_<file>.c includes src/.../<file>.c, compiled with the same
 * flags as the original, and wraps its static functions in the wb_* functions
 * below. The included file's public symbols are renamed (wbcopy_*) so that
 * they do not clash with the real objects the tests also link.
 */
#ifndef WB_H
#define WB_H

#include "pipeline.h"

#ifdef __cplusplus
extern "C" {
#endif

/* fft_q15.c */
uint32_t wb_fft_bit_reverse(uint32_t v, uint32_t bits);
uint32_t wb_fft_max_abs(const cq15_t *x, uint32_t n);

/* hpss_median.c */
uint32_t wb_hpss_clamp_len(uint32_t v, uint32_t max);

/* agc.c */
q12_t wb_agc_map_log(const agc_t *agc, uint32_t x, int32_t floor_q16);
q12_t wb_agc_map_linear(const agc_t *agc, uint32_t x);

/* led_render.c */
uint8_t  wb_led_intensity8(const led_render_t *lr, q12_t x);
uint32_t wb_led_half_pos_q8(uint32_t i, uint32_t len, uint32_t k);
void     wb_led_policy_a(const led_render_t *lr, const q12_t *hn, const q12_t *pn,
                         led_rgb_t *out);

/* pipeline_configure.c */
uint32_t wb_cfg_clamp_u32(uint32_t v, uint32_t lo, uint32_t hi);
int32_t  wb_cfg_clamp_i32(int32_t v, int32_t lo, int32_t hi);
uint32_t wb_cfg_log2_floor(uint32_t v);
void     wb_cfg_validate(pipeline_params_t *p);
void     wb_cfg_design_spectrum(spectrum_t *sp, uint32_t n);
void     wb_cfg_design_bands(log_bands_t *lb, uint32_t k, uint32_t n);
void     wb_cfg_design_agc(agc_t *agc, const pipeline_params_t *p, uint32_t hop);
void     wb_cfg_design_leds(led_render_t *lr, const pipeline_params_t *p, uint32_t k_eff,
                            q12_t a, q12_t b);

#ifdef __cplusplus
}
#endif

#endif
