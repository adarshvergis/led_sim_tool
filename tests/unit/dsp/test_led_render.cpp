// test_led_render.cpp - src/dsp/led_render.c (stage Dominance Policy & LED Rendering).
#include "test_util.h"
#include "wb.h"

namespace {

// A renderer with the real gamma table.
led_render_t make_lr(uint32_t n_leds, uint32_t k, int32_t a_tenths = 0, int32_t b_tenths = 10)
{
    pipeline_params_t p = default_params();
    p.n_leds = n_leds;
    p.a_tenths = a_tenths;
    p.b_tenths = b_tenths;
    agc_t agc;
    wb_cfg_design_agc(&agc, &p, 256);
    led_render_t lr;
    wb_cfg_design_leds(&lr, &p, k, agc.out_a, agc.out_b);
    return lr;
}

int peak(const led_rgb_t &c) { return std::max({ c.r, c.g, c.b }); }
bool lit(const led_rgb_t &c) { return peak(c) > 0; }

rc::Gen<std::vector<q12_t>> q12_vec(uint32_t k, q12_t lo, q12_t hi)
{
    // Slightly outside [lo, hi] too: the renderer must clamp.
    return rc::gen::container<std::vector<q12_t>>(
        k, rc::gen::map(rc::gen::inRange<int32_t>(lo - 200, hi + 201),
                        [](int32_t v) { return (q12_t)v; }));
}

std::vector<led_rgb_t> render_a(const led_render_t &lr, const std::vector<q12_t> &hn,
                                const std::vector<q12_t> &pn)
{
    std::vector<led_rgb_t> out(lr.n_leds + 2, led_rgb_t{ 1, 2, 3 });
    wb_led_policy_a(&lr, hn.data(), pn.data(), out.data());
    EXPECT_TRUE((out[lr.n_leds] == led_rgb_t{ 1, 2, 3 }));       // canaries
    EXPECT_TRUE((out[lr.n_leds + 1] == led_rgb_t{ 1, 2, 3 }));
    out.resize(lr.n_leds);
    return out;
}

} // namespace

// ================================================================ led_scale8

TEST(LedScale8, KnownValues)
{
    EXPECT_EQ(led_scale8(255, 255), 255);
    EXPECT_EQ(led_scale8(200, 255), 200);       // full scale keeps the value
    EXPECT_EQ(led_scale8(255, 0), 0);
    EXPECT_EQ(led_scale8(128, 127), 64);
    EXPECT_EQ(led_scale8(0, 200), 0);
}

RC_GTEST_PROP(LedScale8, FormulaBoundsAndMonotone, (uint8_t v, uint8_t s, uint8_t s2))
{
    const uint8_t r = led_scale8(v, s);
    RC_ASSERT(r == ((uint32_t)v * (s + 1u)) >> 8);
    RC_ASSERT(r <= v);
    if (s <= s2) RC_ASSERT(r <= led_scale8(v, s2));
    RC_ASSERT(led_scale8(v, 255) == v);
}

// ================================================================ led_hsv

TEST(LedHsv, EverySector)
{
    EXPECT_EQ(led_hsv(0, 255, 255), (led_rgb_t{ 255, 0, 0 }));     // 0: red
    EXPECT_EQ(led_hsv(60, 255, 255), (led_rgb_t{ 255, 255, 0 }));  // 1: yellow
    EXPECT_EQ(led_hsv(120, 255, 255), (led_rgb_t{ 0, 255, 0 }));   // 2: green
    EXPECT_EQ(led_hsv(180, 255, 255), (led_rgb_t{ 0, 255, 255 })); // 3: cyan
    EXPECT_EQ(led_hsv(240, 255, 255), (led_rgb_t{ 0, 0, 255 }));   // 4: blue
    EXPECT_EQ(led_hsv(300, 255, 255), (led_rgb_t{ 255, 0, 255 })); // 5: magenta
    EXPECT_EQ(led_hsv(30, 255, 255), (led_rgb_t{ 255, 127, 0 }));  // between: orange
    EXPECT_EQ(led_hsv(270, 255, 255), (led_rgb_t{ 127, 0, 255 })); // violet (top band)
}

TEST(LedHsv, NoSaturationIsGreyAndZeroValueIsBlack)
{
    for (uint32_t h = 0; h < 360; h += 37) {
        EXPECT_EQ(led_hsv(h, 0, 200), (led_rgb_t{ 200, 200, 200 })) << h;
        EXPECT_EQ(led_hsv(h, 255, 0), (led_rgb_t{ 0, 0, 0 })) << h;
    }
}

TEST(LedHsv, HueWrapsAt360)
{
    EXPECT_EQ(led_hsv(360, 255, 255), led_hsv(0, 255, 255));
    EXPECT_EQ(led_hsv(725, 200, 100), led_hsv(5, 200, 100));
}

RC_GTEST_PROP(LedHsv, MaxIsValueAndMinIsGreyLevel, (uint32_t hue, uint8_t sat, uint8_t val))
{
    const led_rgb_t c = led_hsv(hue, sat, val);
    RC_ASSERT(std::max({ c.r, c.g, c.b }) == val);
    RC_ASSERT(std::min({ c.r, c.g, c.b }) == (uint32_t)val * (255u - sat) / 255u);
}

RC_GTEST_PROP(LedHsv, PeriodicIn360, (uint8_t sat, uint8_t val))
{
    const uint32_t hue = *rc::gen::inRange<uint32_t>(0, 360);
    const uint32_t turns = *rc::gen::inRange<uint32_t>(1, 1000);
    RC_ASSERT(led_hsv(hue + 360u * turns, sat, val) == led_hsv(hue, sat, val));
}

RC_GTEST_PROP(LedHsv, ContinuousInHue, (uint8_t sat, uint8_t val))
{
    // One degree moves a channel by at most 255/60 plus rounding.
    const uint32_t hue = *rc::gen::inRange<uint32_t>(0, 360);
    const led_rgb_t a = led_hsv(hue, sat, val), b = led_hsv(hue + 1u, sat, val);
    RC_ASSERT(std::abs(a.r - b.r) <= 6);
    RC_ASSERT(std::abs(a.g - b.g) <= 6);
    RC_ASSERT(std::abs(a.b - b.b) <= 6);
}

// ================================================================ led_sample_bands

TEST(LedSampleBands, InterpolatesAndClampsAtTheEnd)
{
    const q12_t v[] = { 0, 1000, -1000 };
    EXPECT_EQ(led_sample_bands(v, 3, 0), 0);
    EXPECT_EQ(led_sample_bands(v, 3, 128), 500);          // halfway
    EXPECT_EQ(led_sample_bands(v, 3, 256), 1000);         // exactly band 1
    EXPECT_EQ(led_sample_bands(v, 3, 256 + 64), 500);     // a quarter towards -1000
    EXPECT_EQ(led_sample_bands(v, 3, 512), -1000);        // last band: i >= k-1
    EXPECT_EQ(led_sample_bands(v, 3, 100000), -1000);     // beyond the end
}

TEST(LedSampleBands, SingleBand)
{
    const q12_t v[] = { 1234 };
    EXPECT_EQ(led_sample_bands(v, 1, 0), 1234);
    EXPECT_EQ(led_sample_bands(v, 1, 999), 1234);
}

RC_GTEST_PROP(LedSampleBands, BetweenNeighboursAndExactAtBands, ())
{
    const uint32_t k = *rc::gen::inRange<uint32_t>(1, 64);
    const auto v = *rc::gen::container<std::vector<q12_t>>(k, rc::gen::arbitrary<q12_t>());
    const uint32_t pos = *rc::gen::inRange<uint32_t>(0, k * 256u + 512u);
    const q12_t got = led_sample_bands(v.data(), k, pos);
    const uint32_t i = pos >> 8;
    if (i >= k - 1) {
        RC_ASSERT(got == v[k - 1]);
    } else {
        RC_ASSERT(got >= std::min(v[i], v[i + 1]) && got <= std::max(v[i], v[i + 1]));
        if ((pos & 0xFFu) == 0) RC_ASSERT(got == v[i]);
    }
}

// ================================================================ intensity8

TEST(LedIntensity8, ClampsAndUsesGamma)
{
    const led_render_t lr = make_lr(60, 24);           // [0, 1] = [0, 4096]
    EXPECT_EQ(wb_led_intensity8(&lr, -100), lr.gamma[0]);
    EXPECT_EQ(wb_led_intensity8(&lr, 0), 0);
    EXPECT_EQ(wb_led_intensity8(&lr, 4096), 255);
    EXPECT_EQ(wb_led_intensity8(&lr, 9999), 255);
    EXPECT_EQ(wb_led_intensity8(&lr, 2048), lr.gamma[127]);
}

TEST(LedIntensity8, EmptyRangeIsDark)
{
    led_render_t lr = make_lr(60, 24);
    lr.in_b = lr.in_a;                                  // span <= 0 branch
    EXPECT_EQ(wb_led_intensity8(&lr, 4096), 0);
    lr.in_b = (q12_t)(lr.in_a - 1);
    EXPECT_EQ(wb_led_intensity8(&lr, 4096), 0);
}

RC_GTEST_PROP(LedIntensity8, MonotoneInInput, ())
{
    const int32_t a = *rc::gen::inRange<int32_t>(-50, 1), b = *rc::gen::inRange<int32_t>(1, 51);
    const led_render_t lr = make_lr(60, 24, a, b);
    q12_t x = *rc::gen::arbitrary<q12_t>(), y = *rc::gen::arbitrary<q12_t>();
    if (x > y) std::swap(x, y);
    RC_ASSERT(wb_led_intensity8(&lr, x) <= wb_led_intensity8(&lr, y));
}

// ================================================================ half_pos_q8

TEST(LedHalfPosQ8, Branches)
{
    EXPECT_EQ(wb_led_half_pos_q8(0, 1, 24), 0u);       // one LED in the half
    EXPECT_EQ(wb_led_half_pos_q8(0, 0, 24), 0u);
    EXPECT_EQ(wb_led_half_pos_q8(5, 30, 1), 0u);       // one band
    EXPECT_EQ(wb_led_half_pos_q8(0, 30, 24), 0u);      // centre: bass
    EXPECT_EQ(wb_led_half_pos_q8(29, 30, 24), 23u * 256u);  // edge: top band
}

RC_GTEST_PROP(LedHalfPosQ8, EndpointsAndMonotone, ())
{
    const uint32_t len = *rc::gen::inRange<uint32_t>(2, LED_MAX_COUNT + 1);
    const uint32_t k = *rc::gen::inRange<uint32_t>(2, HPSS_MAX_K + 1);
    const uint32_t i = *rc::gen::inRange<uint32_t>(0, len - 1);
    const uint32_t a = wb_led_half_pos_q8(i, len, k), b = wb_led_half_pos_q8(i + 1, len, k);
    RC_ASSERT(a <= b);
    RC_ASSERT(b <= (k - 1u) * 256u);
    RC_ASSERT(wb_led_half_pos_q8(len - 1, len, k) == (k - 1u) * 256u);
}

// ================================================================ policy_a

TEST(LedPolicyA, LayoutForOddEvenAndTwoLeds)
{
    for (uint32_t n : { 7u, 60u, 2u }) {
        const uint32_t k = 24, nl = n / 2u;
        const led_render_t lr = make_lr(n, k);
        std::vector<q12_t> hn(k, lr.in_a), pn(k, lr.in_a);

        hn[k - 1] = lr.in_b;                          // only the top harmonic band
        auto out = render_a(lr, hn, pn);
        if (nl > 1) {
            EXPECT_TRUE(lit(out[0])) << n;            // left edge
            EXPECT_FALSE(lit(out[nl - 1])) << n;      // centre
        }
        for (uint32_t j = nl; j < n; j++) EXPECT_FALSE(lit(out[j])) << n;

        hn[k - 1] = lr.in_a;
        pn[0] = lr.in_b;                              // only the bass percussive band
        out = render_a(lr, hn, pn);
        EXPECT_TRUE(lit(out[nl])) << n;
        if (n - nl > 1) {
            EXPECT_FALSE(lit(out[n - 1])) << n;
        }
        for (uint32_t j = 0; j < nl; j++) EXPECT_FALSE(lit(out[j])) << n;
    }
}

TEST(LedPolicyA, ColoursAtFullBrightness)
{
    const led_render_t lr = make_lr(60, 24);
    std::vector<q12_t> full(24, lr.in_b);
    const auto out = render_a(lr, full, full);
    EXPECT_EQ(out[29], led_hsv(0, 255, 255));         // centre-left: bass, red
    EXPECT_EQ(out[0], led_hsv(270, 255, 255));        // left edge: violet
    EXPECT_EQ(out[30], (led_rgb_t{ 255, 180, 110 })); // right half: warm white
    EXPECT_EQ(out[59], (led_rgb_t{ 255, 180, 110 }));
}

TEST(LedPolicyA, SingleBandHasHueZero)
{
    const led_render_t lr = make_lr(10, 1);
    std::vector<q12_t> full(1, lr.in_b);
    const auto out = render_a(lr, full, full);
    for (uint32_t j = 0; j < 5; j++) EXPECT_EQ(out[j], led_hsv(0, 255, 255));
}

RC_GTEST_PROP(LedPolicyA, HalvesAreIndependent, ())
{
    const uint32_t n = *rc::gen::inRange<uint32_t>(2, LED_MAX_COUNT + 1);
    const uint32_t k = *rc::gen::inRange<uint32_t>(1, 64);
    const led_render_t lr = make_lr(n, k);
    const auto hn = *q12_vec(k, lr.in_a, lr.in_b), pn = *q12_vec(k, lr.in_a, lr.in_b);
    const auto pn2 = *q12_vec(k, lr.in_a, lr.in_b), hn2 = *q12_vec(k, lr.in_a, lr.in_b);
    const auto base = render_a(lr, hn, pn);
    const auto new_p = render_a(lr, hn, pn2);       // left half must not change
    const auto new_h = render_a(lr, hn2, pn);       // right half must not change
    for (uint32_t j = 0; j < n / 2u; j++) RC_ASSERT(base[j] == new_p[j]);
    for (uint32_t j = n / 2u; j < n; j++) RC_ASSERT(base[j] == new_h[j]);
}

RC_GTEST_PROP(LedPolicyA, SilenceIsDarkAndPercussionIsWarm, ())
{
    const uint32_t n = *rc::gen::inRange<uint32_t>(2, LED_MAX_COUNT + 1);
    const uint32_t k = *rc::gen::inRange<uint32_t>(1, 64);
    const led_render_t lr = make_lr(n, k);
    const std::vector<q12_t> off(k, lr.in_a);
    for (const auto &c : render_a(lr, off, off)) RC_ASSERT(!lit(c));

    const auto pn = *q12_vec(k, lr.in_a, lr.in_b);
    const auto out = render_a(lr, off, pn);
    for (uint32_t j = n / 2u; j < n; j++) RC_ASSERT(out[j].r >= out[j].g && out[j].g >= out[j].b);
}

RC_GTEST_PROP(LedPolicyA, BrighterInputNeverDimsAnLed, ())
{
    const uint32_t n = *rc::gen::inRange<uint32_t>(2, LED_MAX_COUNT + 1);
    const uint32_t k = *rc::gen::inRange<uint32_t>(1, 64);
    const led_render_t lr = make_lr(n, k);
    const auto hn = *q12_vec(k, lr.in_a, lr.in_b), pn = *q12_vec(k, lr.in_a, lr.in_b);
    auto hn2 = hn, pn2 = pn;
    for (auto &v : hn2) v = (q12_t)std::min<int32_t>(v + *rc::gen::inRange<int32_t>(0, 3000), 32767);
    for (auto &v : pn2) v = (q12_t)std::min<int32_t>(v + *rc::gen::inRange<int32_t>(0, 3000), 32767);
    const auto a = render_a(lr, hn, pn), b = render_a(lr, hn2, pn2);
    for (uint32_t j = 0; j < n; j++) RC_ASSERT(peak(a[j]) <= peak(b[j]));
}

// ================================================================ table + dispatch

TEST(LedPolicies, TableIsComplete)
{
    ASSERT_GE(led_policy_count, 1u);
    for (uint32_t i = 0; i < led_policy_count; i++) {
        EXPECT_NE(led_policies[i].name, nullptr);
        EXPECT_NE(led_policies[i].description, nullptr);
        EXPECT_NE(led_policies[i].render, nullptr);
    }
    EXPECT_STREQ(led_policies[0].name, "Policy A");
}

TEST(LedRenderProcess, DispatchesToPolicyA)
{
    led_render_t lr = make_lr(60, 24);
    std::vector<q12_t> hn(24), pn(24);
    for (uint32_t b = 0; b < 24; b++) {
        hn[b] = (q12_t)(b * 170);
        pn[b] = (q12_t)(4096 - b * 170);
    }
    std::vector<led_rgb_t> got(60);
    led_render_process(&lr, hn.data(), pn.data(), got.data());
    EXPECT_EQ(got, render_a(lr, hn, pn));
}

RC_GTEST_PROP(LedRenderProcess, InvalidPolicyFallsBackToFirst, ())
{
    const uint32_t n = *rc::gen::inRange<uint32_t>(2, LED_MAX_COUNT + 1);
    const uint32_t k = *rc::gen::inRange<uint32_t>(1, 64);
    led_render_t lr = make_lr(n, k);
    const auto hn = *q12_vec(k, lr.in_a, lr.in_b), pn = *q12_vec(k, lr.in_a, lr.in_b);
    std::vector<led_rgb_t> first(n), other(n);
    lr.policy = 0;
    led_render_process(&lr, hn.data(), pn.data(), first.data());
    lr.policy = *rc::gen::inRange<uint32_t>(led_policy_count, 0xFFFFFFFFu);
    led_render_process(&lr, hn.data(), pn.data(), other.data());
    RC_ASSERT(first == other);
}
