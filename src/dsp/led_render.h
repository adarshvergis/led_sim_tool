/*
 * led_render.h - stage "Dominance Policy & LED Rendering".
 *
 * Input:  Hn(b,t), Pn(b,t) in Q12 within [a, b].
 * Output: RGB array for the strip (one byte per channel, as sent to WS2812B).
 *
 * The policy is chosen from led_policies[] (shown in a dropdown in the GUI).
 * To add a policy, write a render function and append it to the table in
 * led_render.c.
 */
#ifndef LED_RENDER_H
#define LED_RENDER_H

#include "fixmath.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LED_MAX_COUNT 300u

typedef struct {
    uint8_t r, g, b;
} led_rgb_t;

typedef struct {
    uint32_t n_leds;
    uint32_t k;               /* bands in Hn/Pn */
    q12_t    in_a;            /* input range [a, b] (Q12) */
    q12_t    in_b;
    uint8_t  gamma[256];      /* gamma 2.2 (configure time) */
    uint32_t policy;          /* index into led_policies[] */
} led_render_t;

typedef void (*led_policy_fn)(const led_render_t *lr, const q12_t *hn,
                              const q12_t *pn, led_rgb_t *out);

typedef struct {
    const char   *name;
    const char   *description;
    led_policy_fn render;
} led_policy_t;

extern const led_policy_t led_policies[];
extern const uint32_t     led_policy_count;

void led_render_process(const led_render_t *lr, const q12_t *hn,
                        const q12_t *pn, led_rgb_t *out);

/* Helpers, exposed for tests. */
led_rgb_t led_hsv(uint32_t hue_deg, uint8_t sat, uint8_t val);
uint8_t   led_scale8(uint8_t v, uint8_t scale);

/* Value of vector v (k entries) at fractional band position pos_q8
 * (band index * 256), linearly interpolated. */
q12_t led_sample_bands(const q12_t *v, uint32_t k, uint32_t pos_q8);

#ifdef __cplusplus
}
#endif

#endif
