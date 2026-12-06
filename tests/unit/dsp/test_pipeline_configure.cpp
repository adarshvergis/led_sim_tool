// test_pipeline_configure.cpp - src/dsp_design/pipeline_configure.c: the
// configure-time design code (validation and table design).
#include "test_util.h"
#include "wb.h"

namespace {

constexpr double kDbPerOctave = 6.020599913279624;   // 20 log10(2)

bool is_pow2(uint32_t v) { return v && !(v & (v - 1u)); }

} // namespace

// ================================================================ clamp_u32 / clamp_i32

TEST(CfgClamp, Branches)
{
    EXPECT_EQ(wb_cfg_clamp_u32(1, 5, 9), 5u);
    EXPECT_EQ(wb_cfg_clamp_u32(10, 5, 9), 9u);
    EXPECT_EQ(wb_cfg_clamp_u32(7, 5, 9), 7u);
    EXPECT_EQ(wb_cfg_clamp_i32(-10, -5, 5), -5);
    EXPECT_EQ(wb_cfg_clamp_i32(10, -5, 5), 5);
    EXPECT_EQ(wb_cfg_clamp_i32(3, -5, 5), 3);
}

RC_GTEST_PROP(CfgClamp, U32ResultInRange, ())
{
    const uint32_t v = *tgen::u32();
    uint32_t lo = *tgen::u32(), hi = *tgen::u32();
    if (lo > hi) std::swap(lo, hi);
    const uint32_t r = wb_cfg_clamp_u32(v, lo, hi);
    RC_ASSERT(r >= lo && r <= hi);
    RC_ASSERT(r == std::min(std::max(v, lo), hi));
}

RC_GTEST_PROP(CfgClamp, I32ResultInRange, ())
{
    const int32_t v = *tgen::i32();
    int32_t lo = *tgen::i32(), hi = *tgen::i32();
    if (lo > hi) std::swap(lo, hi);
    const int32_t r = wb_cfg_clamp_i32(v, lo, hi);
    RC_ASSERT(r >= lo && r <= hi);
    RC_ASSERT(r == std::min(std::max(v, lo), hi));
}

// ================================================================ log2_floor

TEST(CfgLog2Floor, KnownValues)
{
    EXPECT_EQ(wb_cfg_log2_floor(0), 0u);     // loop never runs
    EXPECT_EQ(wb_cfg_log2_floor(1), 0u);
    EXPECT_EQ(wb_cfg_log2_floor(2), 1u);
    EXPECT_EQ(wb_cfg_log2_floor(3), 1u);
    EXPECT_EQ(wb_cfg_log2_floor(2048), 11u);
    EXPECT_EQ(wb_cfg_log2_floor(2049), 11u);
}

// Domain: v < 2^31. At v >= 2^31 the loop evaluates 1u << 32, which is
// undefined behaviour (on x86 it never terminates). The design code only
// calls it with N <= 2048.
RC_GTEST_PROP(CfgLog2Floor, IsFloorLog2BelowTwoToThe31, ())
{
    const uint32_t v = *rc::gen::inRange<uint32_t>(1, 0x80000000u);
    const uint32_t r = wb_cfg_log2_floor(v);
    RC_ASSERT((1ull << r) <= v);
    RC_ASSERT((1ull << (r + 1)) > v);
}

// ================================================================ validate

TEST(CfgValidate, SampleRateSnapsDownToASupportedRate)
{
    for (auto c : std::vector<std::pair<uint32_t, uint32_t>>{
             { 0, 2000 }, { 1999, 2000 }, { 2000, 2000 }, { 3999, 2000 }, { 4000, 4000 },
             { 11025, 8000 }, { 16000, 16000 }, { 44100, 32000 }, { 0xFFFFFFFFu, 32000 } }) {
        pipeline_params_t p = default_params();
        p.sample_rate = c.first;
        wb_cfg_validate(&p);
        EXPECT_EQ(p.sample_rate, c.second) << c.first;
    }
}

TEST(CfgValidate, FrameLengthIsAPowerOfTwoIn64To2048)
{
    for (auto c : std::vector<std::pair<uint32_t, uint32_t>>{
             { 0, 64 }, { 63, 64 }, { 100, 64 }, { 128, 128 }, { 1000, 512 }, { 2048, 2048 },
             { 4096, 2048 }, { 0xFFFFFFFFu, 2048 } }) {
        pipeline_params_t p = default_params();
        p.n = c.first;
        wb_cfg_validate(&p);
        EXPECT_EQ(p.n, c.second) << c.first;
    }
}

TEST(CfgValidate, EveryOtherFieldIsClamped)
{
    pipeline_params_t p;
    p.sample_rate = 16000;
    p.n = 512;
    p.overlap_pct = 250;
    p.k = 1;
    p.lt = 0;
    p.lf = 99;
    p.a_tenths = -999;
    p.b_tenths = 999;
    p.n_leds = 1;
    p.policy = 77;
    p.log_stage_on = 9;
    p.agc_on = 0;
    wb_cfg_validate(&p);
    EXPECT_EQ(p.overlap_pct, 100u);
    EXPECT_EQ(p.k, 4u);
    EXPECT_EQ(p.lt, HPSS_MIN_L);
    EXPECT_EQ(p.lf, HPSS_MAX_LF);
    EXPECT_EQ(p.a_tenths, -50);
    EXPECT_EQ(p.b_tenths, 50);
    EXPECT_EQ(p.n_leds, 2u);
    EXPECT_EQ(p.policy, 0u);
    EXPECT_EQ(p.log_stage_on, 1u);
    EXPECT_EQ(p.agc_on, 0u);

    p.k = 1000; p.lt = 1000; p.lf = 0; p.n_leds = 100000; p.a_tenths = 5; p.b_tenths = -5;
    wb_cfg_validate(&p);
    EXPECT_EQ(p.k, LB_MAX_K);
    EXPECT_EQ(p.lt, HPSS_MAX_LT);
    EXPECT_EQ(p.lf, HPSS_MIN_L);
    EXPECT_EQ(p.n_leds, LED_MAX_COUNT);
    EXPECT_EQ(p.a_tenths, 0);
    EXPECT_EQ(p.b_tenths, 1);       // b <= a: b = a + 1
}

RC_GTEST_PROP(CfgValidate, OutputIsAlwaysValid, ())
{
    pipeline_params_t p = *tgen::any_params();
    wb_cfg_validate(&p);
    const uint32_t rates[] = { 2000, 4000, 8000, 16000, 32000 };
    RC_ASSERT(std::find(std::begin(rates), std::end(rates), p.sample_rate) != std::end(rates));
    RC_ASSERT(is_pow2(p.n) && p.n >= 64u && p.n <= 2048u);
    RC_ASSERT(p.overlap_pct <= 100u);
    RC_ASSERT(p.k >= 4u && p.k <= LB_MAX_K);
    RC_ASSERT(p.lt >= HPSS_MIN_L && p.lt <= HPSS_MAX_LT);
    RC_ASSERT(p.lf >= HPSS_MIN_L && p.lf <= HPSS_MAX_LF);
    RC_ASSERT(p.a_tenths >= -50 && p.a_tenths <= 0);
    RC_ASSERT(p.b_tenths >= 0 && p.b_tenths <= 50);
    RC_ASSERT(p.b_tenths > p.a_tenths);
    RC_ASSERT(p.n_leds >= 2u && p.n_leds <= LED_MAX_COUNT);
    RC_ASSERT(p.policy < led_policy_count);
    RC_ASSERT(p.log_stage_on <= 1u && p.agc_on <= 1u);
}

RC_GTEST_PROP(CfgValidate, Idempotent, ())
{
    pipeline_params_t p = *tgen::any_params();
    wb_cfg_validate(&p);
    pipeline_params_t q = p;
    wb_cfg_validate(&q);
    RC_ASSERT(q == p);
}

RC_GTEST_PROP(CfgValidate, KeepsValidChoices, ())
{
    const pipeline_params_t p = *tgen::valid_params();
    pipeline_params_t q = p;
    wb_cfg_validate(&q);
    RC_ASSERT(q == p);
}

RC_GTEST_PROP(CfgValidate, RateIsTheLargestSupportedNotAboveTheRequest, ())
{
    pipeline_params_t p = default_params();
    p.sample_rate = *tgen::u32();
    const uint32_t req = p.sample_rate;
    wb_cfg_validate(&p);
    if (req >= 2000u) {
        RC_ASSERT(p.sample_rate <= req);
        RC_ASSERT(p.sample_rate == 32000u || p.sample_rate * 2u > req);
    } else {
        RC_ASSERT(p.sample_rate == 2000u);
    }
}

// ================================================================ design_spectrum

TEST(CfgDesignSpectrum, WindowAndTwiddleLandmarks)
{
    auto sp = std::make_unique<spectrum_t>();
    wb_cfg_design_spectrum(sp.get(), 512);
    EXPECT_EQ(sp->window[0], 0);
    EXPECT_EQ(sp->window[256], 32767);            // 1.0 clamped to Q15
    EXPECT_EQ(sp->window[128], 16384);            // 0.5
    EXPECT_EQ(sp->twiddle[0].re, 32767);          // cos 0 = 1, clamped
    EXPECT_EQ(sp->twiddle[0].im, 0);
    EXPECT_EQ(sp->twiddle[128].re, 0);            // -j
    EXPECT_EQ(sp->twiddle[128].im, -32768);
}

RC_GTEST_PROP(CfgDesignSpectrum, TablesMatchTheirDefinitions, ())
{
    const uint32_t n = *tgen::pow2(1, 11);
    auto sp = std::make_unique<spectrum_t>();
    wb_cfg_design_spectrum(sp.get(), n);
    for (uint32_t i = 0; i < n; i++) {
        const double w = std::min(32767.0, 32768.0 * (0.5 - 0.5 * std::cos(2 * ref::kPi * i / n)));
        RC_ASSERT(std::fabs(sp->window[i] - w) <= 0.5 + 1e-9);
        RC_ASSERT(sp->window[i] >= 0);
        if (i > 0) RC_ASSERT(sp->window[i] == sp->window[n - i]);   // periodic Hann
    }
    for (uint32_t k = 0; k < n / 2; k++) {
        const double c = std::clamp(32768.0 * std::cos(2 * ref::kPi * k / n), -32768.0, 32767.0);
        const double s = std::clamp(-32768.0 * std::sin(2 * ref::kPi * k / n), -32768.0, 32767.0);
        RC_ASSERT(std::fabs(sp->twiddle[k].re - c) <= 0.5 + 1e-9);
        RC_ASSERT(std::fabs(sp->twiddle[k].im - s) <= 0.5 + 1e-9);
    }
}

// ================================================================ design_bands

TEST(CfgDesignBands, Typical)
{
    log_bands_t lb;
    wb_cfg_design_bands(&lb, 4, 512);       // edges 256^(i/4): 1, 4, 16, 64, 256
    EXPECT_EQ(lb.k, 4u);
    EXPECT_EQ(lb.lo[0], 1); EXPECT_EQ(lb.hi[0], 3);
    EXPECT_EQ(lb.lo[1], 4); EXPECT_EQ(lb.hi[1], 15);
    EXPECT_EQ(lb.lo[2], 16); EXPECT_EQ(lb.hi[2], 63);
    EXPECT_EQ(lb.lo[3], 64); EXPECT_EQ(lb.hi[3], 256);
}

TEST(CfgDesignBands, MoreBandsThanBinsShareBins)
{
    log_bands_t lb;
    wb_cfg_design_bands(&lb, 48, 64);       // 32 bins for 48 bands
    EXPECT_TRUE(ref::bands_well_formed(lb, 64));
    EXPECT_EQ(lb.lo[0], 1);
    EXPECT_EQ(lb.lo[1], 1);                 // shared
}

RC_GTEST_PROP(CfgDesignBands, WellFormedForEveryValidSize, ())
{
    const uint32_t n = *tgen::pow2(6, 11);
    const uint32_t k = *rc::gen::inRange<uint32_t>(1, LB_MAX_K + 1);
    log_bands_t lb;
    wb_cfg_design_bands(&lb, k, n);
    RC_ASSERT(lb.k == k);
    RC_ASSERT(ref::bands_well_formed(lb, n));
    // Band starts follow the geometric edges top^(b/K).
    for (uint32_t b = 0; b < k; b++) {
        const double e = std::pow(n / 2.0, (double)b / k);
        RC_ASSERT(lb.lo[b] == std::max<uint32_t>(1u, (uint32_t)std::floor(e + 1e-9)));
    }
}

// ================================================================ design_agc

TEST(CfgDesignAgc, ConstantsMeanWhatTheReadmeSays)
{
    const pipeline_params_t p = default_params();          // 16 kHz, hop 256
    agc_t agc;
    std::memset(&agc, 0x99, sizeof(agc));
    wb_cfg_design_agc(&agc, &p, 256);
    EXPECT_NEAR(agc.range_q16 / 65536.0 * kDbPerOctave, AGC_RANGE_DB, 0.001);
    EXPECT_NEAR((agc.gate_q16 / 65536.0 - AGC_FULL_SCALE_LOG2) * kDbPerOctave, AGC_GATE_DB, 0.001);
    EXPECT_NEAR(agc.peak_decay_q16 / 65536.0 * kDbPerOctave * 62.5, AGC_PEAK_DECAY_DB_PER_S, 0.01);
    EXPECT_EQ(agc.full_scale, 1u << 29);
    EXPECT_EQ(agc.out_a, 0);
    EXPECT_EQ(agc.out_b, Q12_ONE);
    EXPECT_EQ(agc.enabled, 1);
    EXPECT_EQ(agc.peak_q16, agc.gate_q16);                 // reset
}

TEST(CfgDesignAgc, DecayNeverRoundsToZero)
{
    // 1 MHz with hop 1 would give 0.33 LSB per frame: raised to 1.
    pipeline_params_t p = default_params();
    p.sample_rate = 1000000;
    agc_t agc;
    wb_cfg_design_agc(&agc, &p, 1);
    EXPECT_EQ(agc.peak_decay_q16, 1);
}

RC_GTEST_PROP(CfgDesignAgc, OutputRangeAndDecayFollowParams, ())
{
    const pipeline_params_t p = *tgen::valid_params();
    const uint32_t hop = audio_capture_hop(p.n, p.overlap_pct);
    agc_t agc;
    wb_cfg_design_agc(&agc, &p, hop);
    RC_ASSERT(std::abs(agc.out_a - p.a_tenths * 409.6) <= 0.5);
    RC_ASSERT(std::abs(agc.out_b - p.b_tenths * 409.6) <= 0.5);
    RC_ASSERT(agc.out_a < agc.out_b);
    RC_ASSERT(agc.enabled == p.agc_on);
    RC_ASSERT(agc.peak_decay_q16 >= 1);
    const double fps = (double)p.sample_rate / hop;
    const double db_per_s = agc.peak_decay_q16 / 65536.0 * kDbPerOctave * fps;
    RC_ASSERT(std::fabs(db_per_s - AGC_PEAK_DECAY_DB_PER_S) <= 0.5 / 65536.0 * kDbPerOctave * fps + 1e-9);
}

// ================================================================ design_leds

TEST(CfgDesignLeds, CopiesFieldsAndBuildsGamma)
{
    pipeline_params_t p = default_params();
    p.n_leds = 123;
    p.policy = 0;
    led_render_t lr;
    std::memset(&lr, 0x77, sizeof(lr));
    wb_cfg_design_leds(&lr, &p, 37, -100, 200);
    EXPECT_EQ(lr.n_leds, 123u);
    EXPECT_EQ(lr.k, 37u);
    EXPECT_EQ(lr.in_a, -100);
    EXPECT_EQ(lr.in_b, 200);
    EXPECT_EQ(lr.policy, 0u);
    EXPECT_EQ(lr.gamma[0], 0);
    EXPECT_EQ(lr.gamma[255], 255);
    EXPECT_EQ(lr.gamma[128], 56);           // 255 * (128/255)^2.2 = 55.9
}

TEST(CfgDesignLeds, GammaIsMonotoneAndMatchesPowerLaw)
{
    led_render_t lr;
    const pipeline_params_t p = default_params();
    wb_cfg_design_leds(&lr, &p, 24, 0, 4096);
    for (int i = 0; i < 256; i++) {
        EXPECT_NEAR(lr.gamma[i], 255.0 * std::pow(i / 255.0, 2.2), 0.5 + 1e-9) << i;
        if (i > 0) {
            EXPECT_GE(lr.gamma[i], lr.gamma[i - 1]) << i;
        }
    }
}

// ================================================================ pipeline_configure

TEST(PipelineConfigure, DefaultLayout)
{
    auto pl = make_pipeline(default_params());
    EXPECT_EQ(pl->hop, 256u);
    EXPECT_EQ(pl->bins, 257u);
    EXPECT_EQ(pl->k_eff, 24u);
    EXPECT_EQ(pl->frame_count, 0u);
    EXPECT_EQ(pl->spec.n, 512u);
    EXPECT_EQ(pl->spec.log2n, 9u);
    EXPECT_EQ(pl->cap.n, 512u);
    EXPECT_EQ(pl->cap.hop, 256u);
    EXPECT_EQ(pl->hpss.k, 24u);
    EXPECT_EQ(pl->lr.k, 24u);
    EXPECT_EQ(pl->lr.n_leds, 60u);
}

TEST(PipelineConfigure, LogStageOffUsesEveryBin)
{
    pipeline_params_t p = default_params();
    p.log_stage_on = 0;
    p.n = 2048;
    auto pl = make_pipeline(p);
    EXPECT_EQ(pl->k_eff, 1025u);
    EXPECT_EQ(pl->hpss.k, 1025u);
    EXPECT_EQ(pl->lr.k, 1025u);
}

RC_GTEST_PROP(PipelineConfigure, StateIsConsistentForAnyParams, ())
{
    const pipeline_params_t in = *tgen::any_params();
    auto pl = make_pipeline(in);
    pipeline_params_t v = in;
    wb_cfg_validate(&v);
    RC_ASSERT(pl->params == v);                              // validated copy
    RC_ASSERT(pl->hop == audio_capture_hop(v.n, v.overlap_pct));
    RC_ASSERT(pl->bins == v.n / 2u + 1u);
    RC_ASSERT(pl->k_eff == (v.log_stage_on ? v.k : pl->bins));
    RC_ASSERT(pl->frame_count == 0u);
    // Every stage reset.
    RC_ASSERT(pl->cap.n == v.n && pl->cap.hop == pl->hop);
    RC_ASSERT(pl->cap.filled == 0u && pl->cap.since == 0u && pl->cap.wr == 0u);
    RC_ASSERT(pl->spec.n == v.n && (1u << pl->spec.log2n) == v.n);
    RC_ASSERT(pl->hpss.k == pl->k_eff && pl->hpss.lt == v.lt && pl->hpss.lf == v.lf);
    RC_ASSERT(pl->hpss.count == 0u && pl->hpss.head == 0u);
    RC_ASSERT(pl->agc.peak_q16 == pl->agc.gate_q16);
    RC_ASSERT(pl->agc.enabled == v.agc_on);
    RC_ASSERT(pl->lr.in_a == pl->agc.out_a && pl->lr.in_b == pl->agc.out_b);
    RC_ASSERT(pl->lr.n_leds == v.n_leds && pl->lr.k == pl->k_eff && pl->lr.policy == v.policy);
    RC_ASSERT(ref::bands_well_formed(pl->lb, v.n));
    // Outputs cleared.
    for (uint32_t i = 0; i < HPSS_MAX_K; i++) RC_ASSERT(pl->harm[i] == 0u && pl->harm_n[i] == 0);
}

RC_GTEST_PROP(PipelineConfigure, TablesEqualTheDesignFunctions, ())
{
    const pipeline_params_t p = *tgen::valid_params();
    auto pl = make_pipeline(p);
    auto sp = std::make_unique<spectrum_t>();
    wb_cfg_design_spectrum(sp.get(), p.n);
    RC_ASSERT(std::memcmp(sp->window, pl->spec.window, p.n * sizeof(q15_t)) == 0);
    RC_ASSERT(std::memcmp(sp->twiddle, pl->spec.twiddle, p.n / 2 * sizeof(cq15_t)) == 0);
    log_bands_t lb;
    wb_cfg_design_bands(&lb, p.k, p.n);
    RC_ASSERT(std::memcmp(lb.lo, pl->lb.lo, p.k * sizeof(uint16_t)) == 0);
    RC_ASSERT(std::memcmp(lb.hi, pl->lb.hi, p.k * sizeof(uint16_t)) == 0);
}

RC_GTEST_PROP(PipelineConfigure, ReconfigureResetsARunningPipeline, ())
{
    const pipeline_params_t p = *tgen::valid_params();
    auto pl = make_pipeline(p);
    for (uint32_t i = 0; i < 3000; i++) pipeline_push(pl.get(), pipeline_mic_quantise((int32_t)(i * 2654435761u)));
    pipeline_configure(pl.get(), &p);
    auto fresh = make_pipeline(p);
    RC_ASSERT(pl->frame_count == 0u);
    RC_ASSERT(std::memcmp(&pl->cap, &fresh->cap, sizeof(pl->cap)) == 0);
    RC_ASSERT(std::memcmp(pl->hpss.hist, fresh->hpss.hist, sizeof(pl->hpss.hist)) == 0);
    RC_ASSERT(pl->agc.peak_q16 == fresh->agc.peak_q16);
}
