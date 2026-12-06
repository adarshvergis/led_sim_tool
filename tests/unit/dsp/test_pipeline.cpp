// test_pipeline.cpp - src/dsp/pipeline.{h,c}: the per-sample/per-frame chain.
#include "test_util.h"

namespace {

// Run every stage by hand on a twin pipeline: what pipeline_process_frame()
// must be equivalent to.
struct ManualChain {
    PipelinePtr pl;
    std::vector<q31_t> frame;
    std::vector<uint32_t> mag, bands, harm, perc;
    std::vector<q12_t> hn, pn;
    std::vector<led_rgb_t> leds;

    explicit ManualChain(const pipeline_params_t &p) : pl(make_pipeline(p))
    {
        frame.resize(pl->params.n);
        mag.resize(pl->bins);
        bands.resize(pl->k_eff);
        harm.resize(pl->k_eff);
        perc.resize(pl->k_eff);
        hn.resize(pl->k_eff);
        pn.resize(pl->k_eff);
        leds.resize(pl->params.n_leds);
    }

    bool push(q31_t s)
    {
        if (!audio_capture_push(&pl->cap, s)) return false;
        audio_capture_frame(&pl->cap, frame.data());
        spectrum_process(&pl->spec, frame.data(), mag.data());
        if (pl->params.log_stage_on) log_bands_process(&pl->lb, mag.data(), bands.data());
        else bands.assign(mag.begin(), mag.end());
        hpss_process(&pl->hpss, bands.data(), harm.data(), perc.data());
        agc_process(&pl->agc, pl->k_eff, harm.data(), perc.data(), hn.data(), pn.data());
        led_render_process(&pl->lr, hn.data(), pn.data(), leds.data());
        return true;
    }
};

template <class T>
bool same(const std::vector<T> &v, const T *arr)
{
    return std::equal(v.begin(), v.end(), arr);
}

q31_t tone_sample(uint32_t i, uint32_t fs, double hz, double amp)
{
    return pipeline_mic_quantise(
        (int32_t)std::lround(amp * 2147483647.0 * std::sin(2.0 * ref::kPi * hz * i / fs)));
}

} // namespace

// ================================================================ pipeline_params_default

TEST(PipelineParamsDefault, RequirementDefaults)
{
    pipeline_params_t p;
    std::memset(&p, 0xEE, sizeof(p));
    pipeline_params_default(&p);
    EXPECT_EQ(p.sample_rate, 16000u);
    EXPECT_EQ(p.n, 512u);
    EXPECT_EQ(p.overlap_pct, 50u);
    EXPECT_EQ(p.k, 24u);
    EXPECT_EQ(p.lt, 9u);
    EXPECT_EQ(p.lf, 5u);
    EXPECT_EQ(p.a_tenths, 0);
    EXPECT_EQ(p.b_tenths, 10);
    EXPECT_EQ(p.n_leds, 60u);
    EXPECT_EQ(p.policy, 0u);
    EXPECT_EQ(p.log_stage_on, 1u);
    EXPECT_EQ(p.agc_on, 1u);
}

TEST(PipelineParamsDefault, AlreadyValid)
{
    // Configuring the defaults must not change any of them.
    const pipeline_params_t p = default_params();
    auto pl = make_pipeline(p);
    EXPECT_EQ(pl->params, p);
}

// ================================================================ pipeline_mic_quantise

TEST(PipelineMicQuantise, KeepsTop24Bits)
{
    EXPECT_EQ(pipeline_mic_quantise(0), 0);
    EXPECT_EQ(pipeline_mic_quantise(0xFF), 0);
    EXPECT_EQ(pipeline_mic_quantise(0x100), 0x100);
    EXPECT_EQ(pipeline_mic_quantise(0x7FFFFFFF), 0x7FFFFF00);
    EXPECT_EQ(pipeline_mic_quantise(-1), (q31_t)0xFFFFFF00u);    // truncates towards -inf
    EXPECT_EQ(pipeline_mic_quantise(INT32_MIN), INT32_MIN);
}

RC_GTEST_PROP(PipelineMicQuantise, LowByteZeroIdempotentAndFloor, ())
{
    const int32_t s = *tgen::i32();
    const q31_t q = pipeline_mic_quantise(s);
    RC_ASSERT((q & 0xFF) == 0);
    RC_ASSERT(pipeline_mic_quantise(q) == q);
    RC_ASSERT((int64_t)s - q >= 0 && (int64_t)s - q < 256);
}

// ================================================================ pipeline_push

TEST(PipelinePush, ReturnsOneExactlyAtFrameBoundaries)
{
    pipeline_params_t p = default_params();          // N 512, hop 256
    auto pl = make_pipeline(p);
    for (uint32_t i = 0; i < 511; i++) ASSERT_EQ(pipeline_push(pl.get(), 0), 0) << i;
    EXPECT_EQ(pipeline_push(pl.get(), 0), 1);
    EXPECT_EQ(pl->frame_count, 1u);
    for (uint32_t i = 0; i < 255; i++) ASSERT_EQ(pipeline_push(pl.get(), 0), 0);
    EXPECT_EQ(pipeline_push(pl.get(), 0), 1);
    EXPECT_EQ(pl->frame_count, 2u);
}

RC_GTEST_PROP(PipelinePush, FrameCountFollowsHopFraming, ())
{
    pipeline_params_t p = *tgen::valid_params();
    p.n = *tgen::pow2(6, 8);                          // keep the run short
    auto pl = make_pipeline(p);
    const uint32_t total = *rc::gen::inRange<uint32_t>(0, 4 * p.n);
    uint32_t returned = 0;
    for (uint32_t i = 0; i < total; i++) returned += (uint32_t)pipeline_push(pl.get(), 0);
    const uint32_t want = total < p.n ? 0 : 1 + (total - p.n) / pl->hop;
    RC_ASSERT(returned == want);
    RC_ASSERT(pl->frame_count == want);
}

// ================================================================ pipeline_process_frame

TEST(PipelineProcessFrame, LogStageOffPassesBinsThrough)
{
    pipeline_params_t p = default_params();
    p.log_stage_on = 0;
    auto pl = make_pipeline(p);
    for (uint32_t i = 0; i < p.n; i++) pipeline_push(pl.get(), tone_sample(i, 16000, 1000, 0.5));
    ASSERT_EQ(pl->frame_count, 1u);
    EXPECT_EQ(pl->k_eff, 257u);
    for (uint32_t i = 0; i < pl->bins; i++) EXPECT_EQ(pl->bands[i], pl->mag[i]);
}

TEST(PipelineProcessFrame, CanBeCalledDirectly)
{
    // Called on an empty capture window it processes silence.
    auto pl = make_pipeline(default_params());
    pipeline_process_frame(pl.get());
    EXPECT_EQ(pl->frame_count, 1u);
    for (uint32_t b = 0; b < pl->k_eff; b++) {
        EXPECT_EQ(pl->harm[b], 0u);
        EXPECT_EQ(pl->harm_n[b], pl->agc.out_a);
    }
    for (uint32_t j = 0; j < pl->params.n_leds; j++) EXPECT_EQ(pl->leds[j], (led_rgb_t{ 0, 0, 0 }));
}

TEST(PipelineProcessFrame, ToneLightsHarmonicHalfOnly)
{
    pipeline_params_t p = default_params();
    auto pl = make_pipeline(p);
    for (uint32_t i = 0; i < p.sample_rate; i++) pipeline_push(pl.get(), tone_sample(i, 16000, 1000, 0.5));
    uint32_t bmax = 0;
    for (uint32_t b = 0; b < pl->k_eff; b++) if (pl->bands[b] > pl->bands[bmax]) bmax = b;
    EXPECT_GT(pl->harm[bmax], 4u * pl->perc[bmax]);
    EXPECT_EQ(pl->harm_n[bmax], pl->agc.out_b);       // the loudest value maps to b
}

// The chain must be exactly the stages run in order on shared state.
RC_GTEST_PROP(PipelineProcessFrame, EqualsStagesRunByHand, ())
{
    pipeline_params_t p = *tgen::valid_params();
    p.n = *tgen::pow2(6, 9);
    auto pl = make_pipeline(p);
    ManualChain manual(p);
    uint32_t lcg = *tgen::u32();
    const double amp = std::ldexp(1.0, -*rc::gen::inRange<int>(0, 20));
    const uint32_t total = *rc::gen::inRange<uint32_t>(p.n, 6 * p.n);
    for (uint32_t i = 0; i < total; i++) {
        lcg = lcg * 1664525u + 1013904223u;
        const q31_t s = pipeline_mic_quantise((int32_t)((int32_t)lcg * amp));
        const bool a = pipeline_push(pl.get(), s) != 0;
        const bool b = manual.push(s);
        RC_ASSERT(a == b);
        if (!a) continue;
        RC_ASSERT(same(manual.frame, pl->frame));
        RC_ASSERT(same(manual.mag, pl->mag));
        RC_ASSERT(same(manual.bands, pl->bands));
        RC_ASSERT(same(manual.harm, pl->harm));
        RC_ASSERT(same(manual.perc, pl->perc));
        RC_ASSERT(same(manual.hn, pl->harm_n));
        RC_ASSERT(same(manual.pn, pl->perc_n));
        RC_ASSERT(same(manual.leds, pl->leds));
    }
}

RC_GTEST_PROP(PipelineProcessFrame, DeterministicFromTheSameState, ())
{
    pipeline_params_t p = *tgen::valid_params();
    p.n = *tgen::pow2(6, 8);
    auto a = make_pipeline(p), b = make_pipeline(p);
    uint32_t lcg = *tgen::u32();
    for (uint32_t i = 0; i < 3 * p.n; i++) {
        lcg = lcg * 1664525u + 1013904223u;
        pipeline_push(a.get(), pipeline_mic_quantise((int32_t)lcg));
        pipeline_push(b.get(), pipeline_mic_quantise((int32_t)lcg));
    }
    // Every stage output and every piece of state (arrays only: struct
    // padding is not guaranteed to match).
    RC_ASSERT(a->frame_count == b->frame_count);
    RC_ASSERT(a->agc.peak_q16 == b->agc.peak_q16);
    RC_ASSERT(std::memcmp(a->frame, b->frame, sizeof(a->frame)) == 0);
    RC_ASSERT(std::memcmp(a->mag, b->mag, sizeof(a->mag)) == 0);
    RC_ASSERT(std::memcmp(a->bands, b->bands, sizeof(a->bands)) == 0);
    RC_ASSERT(std::memcmp(a->harm, b->harm, sizeof(a->harm)) == 0);
    RC_ASSERT(std::memcmp(a->perc, b->perc, sizeof(a->perc)) == 0);
    RC_ASSERT(std::memcmp(a->harm_n, b->harm_n, sizeof(a->harm_n)) == 0);
    RC_ASSERT(std::memcmp(a->perc_n, b->perc_n, sizeof(a->perc_n)) == 0);
    RC_ASSERT(std::memcmp(a->leds, b->leds, sizeof(a->leds)) == 0);
    RC_ASSERT(std::memcmp(a->hpss.hist, b->hpss.hist, sizeof(a->hpss.hist)) == 0);
}

RC_GTEST_PROP(PipelineProcessFrame, OutputsStayInRange, ())
{
    pipeline_params_t p = *tgen::valid_params();
    p.n = *tgen::pow2(6, 9);
    auto pl = make_pipeline(p);
    uint32_t lcg = *tgen::u32();
    const int sh = *rc::gen::inRange<int>(0, 24);
    for (uint32_t i = 0; i < 4 * p.n; i++) {
        lcg = lcg * 1664525u + 1013904223u;
        if (!pipeline_push(pl.get(), pipeline_mic_quantise((int32_t)lcg >> sh))) continue;
        for (uint32_t b = 0; b < pl->k_eff; b++) {
            RC_ASSERT(pl->harm_n[b] >= pl->agc.out_a && pl->harm_n[b] <= pl->agc.out_b);
            RC_ASSERT(pl->perc_n[b] >= pl->agc.out_a && pl->perc_n[b] <= pl->agc.out_b);
        }
    }
}
