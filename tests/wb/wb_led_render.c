/* wb_led_render.c - white-box access to src/dsp/led_render.c (see wb.h). */
#define led_scale8         wbcopy_led_scale8
#define led_hsv            wbcopy_led_hsv
#define led_sample_bands   wbcopy_led_sample_bands
#define led_policies       wbcopy_led_policies
#define led_policy_count   wbcopy_led_policy_count
#define led_render_process wbcopy_led_render_process
#include "../../src/dsp/led_render.c"
#undef led_scale8
#undef led_hsv
#undef led_sample_bands
#undef led_policies
#undef led_policy_count
#undef led_render_process

#include "wb.h"

uint8_t wb_led_intensity8(const led_render_t *lr, q12_t x) { return intensity8(lr, x); }

uint32_t wb_led_half_pos_q8(uint32_t i, uint32_t len, uint32_t k)
{
    return half_pos_q8(i, len, k);
}

void wb_led_policy_a(const led_render_t *lr, const q12_t *hn, const q12_t *pn, led_rgb_t *out)
{
    policy_a(lr, hn, pn, out);
}
