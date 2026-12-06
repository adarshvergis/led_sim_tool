/* wb_hpss_median.c - white-box access to src/dsp/hpss_median.c (see wb.h). */
#define hpss_init    wbcopy_hpss_init
#define hpss_process wbcopy_hpss_process
#include "../../src/dsp/hpss_median.c"
#undef hpss_init
#undef hpss_process

#include "wb.h"

uint32_t wb_hpss_clamp_len(uint32_t v, uint32_t max) { return clamp_len(v, max); }
