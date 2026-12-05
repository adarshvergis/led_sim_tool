/*
 * led_render.c - LED policies and integer colour helpers.
 */
#include "led_render.h"

/* Warm white used for percussive hits (before scaling). */
#define WARM_R 255u
#define WARM_G 180u
#define WARM_B 110u

/* Harmonic hue span: bass = 0 deg (red) ... highest band = 270 deg (violet). */
#define HUE_SPAN 270u

uint8_t led_scale8(uint8_t v, uint8_t scale)
{
    return (uint8_t)(((uint32_t)v * ((uint32_t)scale + 1u)) >> 8);
}

led_rgb_t led_hsv(uint32_t hue_deg, uint8_t sat, uint8_t val)
{
    led_rgb_t c;
    hue_deg %= 360u;
    uint32_t sector = hue_deg / 60u;
    uint32_t frac = ((hue_deg % 60u) * 255u) / 60u;           /* 0..255 */
    uint32_t p = ((uint32_t)val * (255u - sat)) / 255u;
    uint32_t q = ((uint32_t)val * (255u - (sat * frac) / 255u)) / 255u;
    uint32_t t = ((uint32_t)val * (255u - (sat * (255u - frac)) / 255u)) / 255u;

    switch (sector) {
    case 0:  c.r = val;          c.g = (uint8_t)t;  c.b = (uint8_t)p;  break;
    case 1:  c.r = (uint8_t)q;   c.g = val;         c.b = (uint8_t)p;  break;
    case 2:  c.r = (uint8_t)p;   c.g = val;         c.b = (uint8_t)t;  break;
    case 3:  c.r = (uint8_t)p;   c.g = (uint8_t)q;  c.b = val;         break;
    case 4:  c.r = (uint8_t)t;   c.g = (uint8_t)p;  c.b = val;         break;
    default: c.r = val;          c.g = (uint8_t)p;  c.b = (uint8_t)q;  break;
    }
    return c;
}

q12_t led_sample_bands(const q12_t *v, uint32_t k, uint32_t pos_q8)
{
    uint32_t i = pos_q8 >> 8;
    uint32_t f = pos_q8 & 0xFFu;
    if (i >= k - 1u) return v[k - 1u];
    int32_t a = v[i], b = v[i + 1u];
    return (q12_t)(a + (((b - a) * (int32_t)f) >> 8));
}

/* Map a Q12 value in [in_a, in_b] to a gamma-corrected 8-bit brightness. */
static uint8_t intensity8(const led_render_t *lr, q12_t x)
{
    int32_t span = lr->in_b - lr->in_a;
    if (span <= 0) return 0;
    int32_t num = fx_clamp32(x - lr->in_a, 0, span);
    uint32_t lin = (uint32_t)((num * 255) / span);     /* 0..255 */
    return lr->gamma[lin];
}

/* Band position for LED i of a half with 'len' LEDs, where i = 0 is the
 * centre (bass) and i = len-1 is the outer edge (highest band). Q8. */
static uint32_t half_pos_q8(uint32_t i, uint32_t len, uint32_t k)
{
    if (len <= 1u || k <= 1u) return 0;
    return (i * (k - 1u) * 256u) / (len - 1u);
}

/*
 * Policy A: left half harmonic, right half percussive, mirrored at the
 * centre (bass in the middle, high frequencies at both ends).
 *   Harmonic:   hue from band position, brightness from Hn.
 *   Percussive: warm white, brightness from Pn.
 */
static void policy_a(const led_render_t *lr, const q12_t *hn, const q12_t *pn,
                     led_rgb_t *out)
{
    const uint32_t n = lr->n_leds;
    const uint32_t k = lr->k;
    const uint32_t n_left = n / 2u;
    const uint32_t n_right = n - n_left;

    for (uint32_t j = 0; j < n_left; j++) {
        uint32_t i = n_left - 1u - j;                    /* distance from centre */
        uint32_t pos = half_pos_q8(i, n_left, k);
        uint8_t v = intensity8(lr, led_sample_bands(hn, k, pos));
        uint32_t hue = (k > 1u) ? (pos * HUE_SPAN) / ((k - 1u) * 256u) : 0u;
        out[j] = led_hsv(hue, 255, v);
    }
    for (uint32_t j = 0; j < n_right; j++) {
        uint32_t pos = half_pos_q8(j, n_right, k);
        uint8_t v = intensity8(lr, led_sample_bands(pn, k, pos));
        led_rgb_t c = { led_scale8(WARM_R, v), led_scale8(WARM_G, v), led_scale8(WARM_B, v) };
        if (v == 0) c.r = c.g = c.b = 0;
        out[n_left + j] = c;
    }
}

const led_policy_t led_policies[] = {
    { "Policy A",
      "Left half harmonic (hue = band), right half percussive (warm white); bass at centre",
      policy_a },
};
const uint32_t led_policy_count = sizeof(led_policies) / sizeof(led_policies[0]);

void led_render_process(const led_render_t *lr, const q12_t *hn,
                        const q12_t *pn, led_rgb_t *out)
{
    uint32_t p = (lr->policy < led_policy_count) ? lr->policy : 0u;
    led_policies[p].render(lr, hn, pn, out);
}
