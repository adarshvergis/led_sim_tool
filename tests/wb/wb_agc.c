/* wb_agc.c - white-box access to src/dsp/agc.c (see wb.h). */
#define agc_reset   wbcopy_agc_reset
#define agc_process wbcopy_agc_process
#include "../../src/dsp/agc.c"
#undef agc_reset
#undef agc_process

#include "wb.h"

q12_t wb_agc_map_log(const agc_t *agc, uint32_t x, int32_t floor_q16)
{
    return map_log(agc, x, floor_q16);
}

q12_t wb_agc_map_linear(const agc_t *agc, uint32_t x) { return map_linear(agc, x); }
