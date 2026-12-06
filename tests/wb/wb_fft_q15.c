/* wb_fft_q15.c - white-box access to src/dsp/fft_q15.c (see wb.h). */
#define fft_q15 wbcopy_fft_q15
#include "../../src/dsp/fft_q15.c"
#undef fft_q15

#include "wb.h"

uint32_t wb_fft_bit_reverse(uint32_t v, uint32_t bits) { return bit_reverse(v, bits); }
uint32_t wb_fft_max_abs(const cq15_t *x, uint32_t n) { return max_abs(x, n); }
