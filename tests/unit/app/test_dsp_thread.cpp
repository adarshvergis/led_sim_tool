// test_dsp_thread.cpp - src/app/dsp_thread.cpp: the pipeline worker.
#include <chrono>
#include <thread>

#include "access.h"
#include "test_util.h"

using D = DspThreadAccess;

namespace {

template <class Pred>
bool wait_until(Pred p, int ms = 10000)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        if (p()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return p();
}

DspSnapshot snap_of(DspThread &d)
{
    DspSnapshot s;
    d.snapshot(s);
    return s;
}

std::vector<int32_t> samples(uint32_t n, uint32_t seed)
{
    std::vector<int32_t> v(n);
    for (auto &s : v) {
        seed = seed * 1664525u + 1013904223u;
        s = pipeline_mic_quantise((int32_t)seed >> 2);
    }
    return v;
}

pipeline_params_t small_params()
{
    pipeline_params_t p = default_params();
    p.n = 128;
    return p;
}

} // namespace

// ================================================================ construction

TEST(DspThread, ConstructedIdleWithEmptySnapshot)
{
    SpscRing ring(1024);
    DspThread d(ring);
    EXPECT_FALSE(D::running(d));
    EXPECT_FALSE(D::joinable(d));
    const DspSnapshot s = snap_of(d);
    EXPECT_EQ(s.generation, 0u);
    EXPECT_EQ(s.frames, 0u);
    EXPECT_TRUE(s.harm.empty());
    EXPECT_TRUE(s.leds.empty());
}

// ================================================================ request_config

TEST(DspThreadRequestConfig, StoresParamsAndAccumulatesFlush)
{
    SpscRing ring(64);
    DspThread d(ring);
    pipeline_params_t p = default_params();
    p.k = 8;
    d.request_config(p, true);
    EXPECT_TRUE(D::pending_valid(d));
    EXPECT_TRUE(D::pending_flush(d));
    p.k = 16;
    d.request_config(p, false);                 // a later non-flush keeps the flush
    EXPECT_TRUE(D::pending_flush(d));
    EXPECT_EQ(D::pending(d).k, 16u);            // the latest params win
}

RC_GTEST_PROP(DspThreadRequestConfig, FlushIsTheOrOfAllPendingRequests, ())
{
    SpscRing ring(64);
    DspThread d(ring);
    const auto flags = *rc::gen::nonEmpty(rc::gen::arbitrary<std::vector<bool>>());
    bool any = false;
    for (bool f : flags) {
        d.request_config(default_params(), f);
        any = any || f;
        RC_ASSERT(D::pending_flush(d) == any);
    }
    D::apply_config(d);
    RC_ASSERT(!D::pending_valid(d));
    RC_ASSERT(!D::pending_flush(d));
}

// ================================================================ apply_config

TEST(DspThreadApplyConfig, NothingPendingIsANoOp)
{
    SpscRing ring(64);
    DspThread d(ring);
    D::apply_config(d);
    EXPECT_EQ(D::generation(d), 0u);
}

TEST(DspThreadApplyConfig, FlushDrainsTheRingOtherwiseKeepsIt)
{
    SpscRing ring(64);
    DspThread d(ring);
    const int32_t in[10] = {};
    ring.push(in, 10);
    d.request_config(default_params(), false);
    D::apply_config(d);
    EXPECT_EQ(ring.fill(), 10u);
    d.request_config(default_params(), true);
    D::apply_config(d);
    EXPECT_EQ(ring.fill(), 0u);
    EXPECT_EQ(D::generation(d), 2u);
}

TEST(DspThreadApplyConfig, LogBandAxis)
{
    SpscRing ring(64);
    DspThread d(ring);
    const pipeline_params_t p = default_params();   // 16 kHz, N 512: 31.25 Hz/bin
    d.request_config(p, false);
    D::apply_config(d);
    const DspSnapshot s = snap_of(d);
    const pipeline_t &pl = D::pipeline(d);
    ASSERT_EQ(s.k_eff, 24u);
    ASSERT_EQ(s.band_hz.size(), 24u);
    for (uint32_t b = 0; b < 24; b++) {
        EXPECT_FLOAT_EQ(s.band_lo_hz[b], pl.lb.lo[b] * 31.25f);
        EXPECT_FLOAT_EQ(s.band_hi_hz[b], pl.lb.hi[b] * 31.25f);
        EXPECT_FLOAT_EQ(s.band_hz[b], 0.5f * (s.band_lo_hz[b] + s.band_hi_hz[b]));
    }
    EXPECT_EQ(s.hop, 256u);
    EXPECT_EQ(s.generation, 1u);
    EXPECT_EQ(s.frames, 0u);
    EXPECT_EQ(s.leds.size(), 60u);
    EXPECT_EQ(s.harm, std::vector<float>(24, 0.0f));
}

TEST(DspThreadApplyConfig, LinearBinAxisWhenLogStageIsOff)
{
    SpscRing ring(64);
    DspThread d(ring);
    pipeline_params_t p = default_params();
    p.log_stage_on = 0;
    d.request_config(p, false);
    D::apply_config(d);
    const DspSnapshot s = snap_of(d);
    ASSERT_EQ(s.k_eff, 257u);
    for (uint32_t b = 0; b < 257; b++) {
        EXPECT_FLOAT_EQ(s.band_lo_hz[b], b * 31.25f);
        EXPECT_FLOAT_EQ(s.band_hi_hz[b], b * 31.25f);
        EXPECT_FLOAT_EQ(s.band_hz[b], b * 31.25f);
    }
}

RC_GTEST_PROP(DspThreadApplyConfig, SnapshotDescribesThePipeline, ())
{
    SpscRing ring(64);
    DspThread d(ring);
    const pipeline_params_t p = *tgen::any_params();
    d.request_config(p, *rc::gen::arbitrary<bool>());
    D::apply_config(d);
    const DspSnapshot s = snap_of(d);
    const pipeline_t &pl = D::pipeline(d);
    RC_ASSERT(s.params == pl.params);
    RC_ASSERT(s.k_eff == pl.k_eff && s.hop == pl.hop);
    RC_ASSERT(s.band_hz.size() == pl.k_eff && s.band_lo_hz.size() == pl.k_eff &&
              s.band_hi_hz.size() == pl.k_eff);
    RC_ASSERT(s.harm.size() == pl.k_eff && s.perc.size() == pl.k_eff);
    RC_ASSERT(s.leds.size() == pl.params.n_leds);
    const float nyquist = pl.params.sample_rate / 2.0f;
    for (uint32_t b = 0; b < pl.k_eff; b++) {
        RC_ASSERT(s.band_lo_hz[b] <= s.band_hz[b] && s.band_hz[b] <= s.band_hi_hz[b]);
        RC_ASSERT(s.band_hi_hz[b] <= nyquist * 1.0001f);
        if (b > 0) RC_ASSERT(s.band_hz[b - 1] <= s.band_hz[b]);
    }
}

// ================================================================ publish / snapshot

TEST(DspThreadPublish, CopiesTheLatestOutputs)
{
    SpscRing ring(1024);
    DspThread d(ring);
    d.request_config(small_params(), false);
    D::apply_config(d);
    pipeline_t &pl = D::pipeline(d);
    for (int32_t s : samples(400, 7)) pipeline_push(&pl, s);
    const int32_t junk[5] = {};
    ring.push(junk, 5);
    D::publish(d, 12.5, 34.0);
    const DspSnapshot s = snap_of(d);
    EXPECT_EQ(s.frames, pl.frame_count);
    EXPECT_DOUBLE_EQ(s.frames_per_s, 12.5);
    EXPECT_DOUBLE_EQ(s.dsp_us_per_frame, 34.0);
    EXPECT_EQ(s.ring_fill, 5u);
    EXPECT_EQ(s.overruns, 0u);
    for (uint32_t b = 0; b < pl.k_eff; b++) {
        EXPECT_EQ(s.harm[b], (float)pl.harm[b]);
        EXPECT_EQ(s.perc[b], (float)pl.perc[b]);
    }
    for (uint32_t j = 0; j < pl.params.n_leds; j++) EXPECT_EQ(s.leds[j], pl.leds[j]);
}

TEST(DspThreadSnapshot, IsACopy)
{
    SpscRing ring(64);
    DspThread d(ring);
    d.request_config(default_params(), false);
    D::apply_config(d);
    DspSnapshot a = snap_of(d);
    a.harm[0] = 99.0f;
    EXPECT_EQ(snap_of(d).harm[0], 0.0f);
}

// ================================================================ start / stop / run

TEST(DspThreadStart, ConfiguresFlushesAndRuns)
{
    SpscRing ring(1u << 16);
    const int32_t stale[100] = {};
    ring.push(stale, 100);
    DspThread d(ring);
    d.start(small_params());
    EXPECT_TRUE(D::running(d));
    EXPECT_TRUE(D::joinable(d));
    EXPECT_EQ(snap_of(d).generation, 1u);
    EXPECT_EQ(snap_of(d).frames, 0u);           // the stale samples were dropped
    d.stop();
    EXPECT_FALSE(D::running(d));
    EXPECT_FALSE(D::joinable(d));
    d.stop();                                   // idempotent
}

TEST(DspThreadStart, RestartStopsThePreviousThread)
{
    SpscRing ring(1u << 16);
    DspThread d(ring);
    d.start(small_params());
    d.start(default_params());
    EXPECT_EQ(snap_of(d).generation, 2u);
    EXPECT_EQ(snap_of(d).params.n, 512u);
}

TEST(DspThreadRun, ProcessesSamplesAndPublishesWhenIdle)
{
    SpscRing ring(1u << 16);
    DspThread d(ring);
    d.start(small_params());                    // N 128, hop 64
    const auto in = samples(128 + 64 * 9, 3);   // exactly 10 frames
    ring.push(in.data(), (uint32_t)in.size());
    ASSERT_TRUE(wait_until([&] { return snap_of(d).frames == 10u; }));
    EXPECT_EQ(snap_of(d).ring_fill, 0u);
    d.stop();
}

TEST(DspThreadRun, AppliesAConfigRequestWhileRunning)
{
    SpscRing ring(1u << 16);
    DspThread d(ring);
    d.start(small_params());
    const auto in = samples(1000, 5);
    ring.push(in.data(), (uint32_t)in.size());
    ASSERT_TRUE(wait_until([&] { return snap_of(d).frames > 0; }));
    pipeline_params_t p = small_params();
    p.k = 8;
    d.request_config(p, false);
    ASSERT_TRUE(wait_until([&] { return snap_of(d).generation == 2u; }));
    EXPECT_EQ(snap_of(d).k_eff, 8u);
    EXPECT_EQ(snap_of(d).frames, 0u);           // pipeline reset
    ring.push(in.data(), 128);
    ASSERT_TRUE(wait_until([&] { return snap_of(d).frames == 1u; }));
    d.stop();
}

TEST(DspThreadRun, MeasuresFrameRateAndDspTime)
{
    // Feed audio at roughly real time for > 0.5 s so the rate window closes.
    SpscRing ring(1u << 16);
    DspThread d(ring);
    d.start(small_params());                    // 16 kHz, hop 64: 250 frames/s
    const auto chunk = samples(160, 9);         // 10 ms
    const auto t0 = std::chrono::steady_clock::now();
    bool reconfigured = false;
    while (std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(1500)) {
        ring.push(chunk.data(), (uint32_t)chunk.size());
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        // After the first 0.5 s window has closed, reconfigure: the frame
        // count falls below the window's start, so the rate window restarts.
        if (!reconfigured && std::chrono::steady_clock::now() - t0 > std::chrono::milliseconds(750)) {
            d.request_config(small_params(), false);
            reconfigured = true;
        }
    }
    ASSERT_TRUE(wait_until([&] { return snap_of(d).frames_per_s > 0.0; }));
    const DspSnapshot s = snap_of(d);
    EXPECT_GT(s.frames_per_s, 50.0);
    EXPECT_LT(s.frames_per_s, 2000.0);
    EXPECT_GT(s.dsp_us_per_frame, 0.0);
    d.stop();
}

TEST(DspThreadRun, ReportsRingOverruns)
{
    SpscRing ring(16);
    DspThread d(ring);
    const auto in = samples(100, 1);
    ring.push(in.data(), 100);                  // 84 dropped
    d.start(small_params());
    // Then feed it slowly enough to keep up, so frames complete and the
    // stats (which carry the overrun count) get published.
    const auto more = samples(300, 2);
    for (int i = 0; i < 30; i++) {
        ring.push(more.data() + i * 10, 10);
        ASSERT_TRUE(wait_until([&] { return ring.fill() == 0; }));
    }
    ASSERT_TRUE(wait_until([&] { return snap_of(d).overruns == 84u; }));
    d.stop();
}

TEST(DspThreadRun, DirectCallReturnsWhenNotRunning)
{
    SpscRing ring(64);
    DspThread d(ring);
    d.request_config(small_params(), false);
    D::apply_config(d);
    D::set_running(d, false);
    D::run(d);                                  // loop condition false: returns at once
    SUCCEED();
}

TEST(DspThread, DestructorStopsTheThread)
{
    SpscRing ring(1u << 12);
    {
        DspThread d(ring);
        d.start(small_params());
    }
    SUCCEED();
}

// The threaded worker produces exactly what an offline pipeline produces.
RC_GTEST_PROP(DspThreadRun, OutputEqualsOfflinePipeline, ())
{
    pipeline_params_t p = *tgen::valid_params();
    p.n = *tgen::pow2(6, 9);
    const uint32_t count = *rc::gen::inRange<uint32_t>(0, 4000);
    const auto in = samples(count, *tgen::u32());
    // Pushed in random chunks while the thread runs.
    SpscRing ring(1u << 16);
    DspThread d(ring);
    d.start(p);
    uint32_t sent = 0;
    while (sent < count) {
        const uint32_t n = std::min(count - sent, *rc::gen::inRange<uint32_t>(1, 1500));
        ring.push(in.data() + sent, n);
        sent += n;
    }
    auto ref = make_pipeline(p);
    for (int32_t s : in) pipeline_push(ref.get(), s);
    RC_ASSERT(wait_until([&] { return snap_of(d).frames == ref->frame_count && ring.fill() == 0; }));
    d.stop();
    const DspSnapshot s = snap_of(d);
    RC_ASSERT(s.frames == ref->frame_count);
    RC_ASSERT(s.harm.size() == ref->k_eff);
    for (uint32_t b = 0; b < ref->k_eff; b++) {
        RC_ASSERT(s.harm[b] == (float)ref->harm[b]);
        RC_ASSERT(s.perc[b] == (float)ref->perc[b]);
    }
    RC_ASSERT(s.leds.size() == ref->params.n_leds);
    for (uint32_t j = 0; j < ref->params.n_leds; j++) RC_ASSERT(s.leds[j] == ref->leds[j]);
}
