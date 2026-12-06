/* wb_pipeline_configure.c - white-box access to src/dsp_design/pipeline_configure.c
 * (see wb.h). Compiled with the design flags (float allowed). */
#define pipeline_configure wbcopy_pipeline_configure
#include "../../src/dsp_design/pipeline_configure.c"
#undef pipeline_configure

#include "wb.h"

uint32_t wb_cfg_clamp_u32(uint32_t v, uint32_t lo, uint32_t hi) { return clamp_u32(v, lo, hi); }
int32_t wb_cfg_clamp_i32(int32_t v, int32_t lo, int32_t hi) { return clamp_i32(v, lo, hi); }
uint32_t wb_cfg_log2_floor(uint32_t v) { return log2_floor(v); }
void wb_cfg_validate(pipeline_params_t *p) { validate(p); }
void wb_cfg_design_spectrum(spectrum_t *sp, uint32_t n) { design_spectrum(sp, n); }
void wb_cfg_design_bands(log_bands_t *lb, uint32_t k, uint32_t n) { design_bands(lb, k, n); }

void wb_cfg_design_agc(agc_t *agc, const pipeline_params_t *p, uint32_t hop)
{
    design_agc(agc, p, hop);
}

void wb_cfg_design_leds(led_render_t *lr, const pipeline_params_t *p, uint32_t k_eff,
                        q12_t a, q12_t b)
{
    design_leds(lr, p, k_eff, a, b);
}
