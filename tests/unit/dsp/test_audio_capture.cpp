// test_audio_capture.cpp - src/dsp/audio_capture.c (stage audioCapture).
#include <deque>

#include "test_util.h"

namespace {

std::unique_ptr<audio_capture_t> make_capture(uint32_t n, uint32_t hop)
{
    auto ac = std::make_unique<audio_capture_t>();
    std::memset(ac.get(), 0x5A, sizeof(*ac));   // garbage: init must clear it
    audio_capture_init(ac.get(), n, hop);
    return ac;
}

} // namespace

// ================================================================ audio_capture_hop

TEST(AudioCaptureHop, TableFromReadme)
{
    EXPECT_EQ(audio_capture_hop(512, 0), 512u);
    EXPECT_EQ(audio_capture_hop(512, 50), 256u);
    EXPECT_EQ(audio_capture_hop(512, 75), 128u);
    EXPECT_EQ(audio_capture_hop(512, 100), 1u);    // M = 0 is clamped to 1
    EXPECT_EQ(audio_capture_hop(64, 99), 1u);      // round(0.64) = 1
    EXPECT_EQ(audio_capture_hop(64, 33), 43u);     // round(42.88)
}

TEST(AudioCaptureHop, OverlapAbove100IsClamped)
{
    EXPECT_EQ(audio_capture_hop(512, 101), 1u);
    EXPECT_EQ(audio_capture_hop(512, 0xFFFFFFFFu), 1u);
}

TEST(AudioCaptureHop, ZeroLengthFrameGivesZero)
{
    // n = 0: m rounds to 0, is raised to 1, then capped at n (the m > n branch).
    EXPECT_EQ(audio_capture_hop(0, 50), 0u);
}

RC_GTEST_PROP(AudioCaptureHop, MatchesRoundedFormula, ())
{
    const uint32_t n = *rc::gen::inRange<uint32_t>(1, 1u << 20);
    const uint32_t ov = *rc::gen::inRange<uint32_t>(0, 101);
    const double exact = n * (100.0 - ov) / 100.0;
    const uint32_t want = std::min(n, std::max(1u, (uint32_t)std::floor(exact + 0.5)));
    RC_ASSERT(audio_capture_hop(n, ov) == want);
}

RC_GTEST_PROP(AudioCaptureHop, InRangeAndNonIncreasingInOverlap, ())
{
    const uint32_t n = *tgen::pow2(0, 11);
    uint32_t a = *tgen::u32(), b = *tgen::u32();
    if (a > b) std::swap(a, b);
    const uint32_t ma = audio_capture_hop(n, a), mb = audio_capture_hop(n, b);
    RC_ASSERT(ma >= 1u && ma <= n);
    RC_ASSERT(mb <= ma);
}

// ================================================================ audio_capture_init

TEST(AudioCaptureInit, SetsFieldsAndClearsRing)
{
    auto ac = make_capture(256, 64);
    EXPECT_EQ(ac->n, 256u);
    EXPECT_EQ(ac->hop, 64u);
    EXPECT_EQ(ac->wr, 0u);
    EXPECT_EQ(ac->filled, 0u);
    EXPECT_EQ(ac->since, 0u);
    for (uint32_t i = 0; i < AC_MAX_N; i++) ASSERT_EQ(ac->ring[i], 0) << i;
}

TEST(AudioCaptureInit, ClampsNAndHop)
{
    auto ac = make_capture(AC_MAX_N + 1u, 0);
    EXPECT_EQ(ac->n, AC_MAX_N);
    EXPECT_EQ(ac->hop, 1u);
}

RC_GTEST_PROP(AudioCaptureInit, AnyArgumentsGiveUsableState, ())
{
    const uint32_t n = *tgen::u32(), hop = *tgen::u32();
    auto ac = make_capture(n, hop);
    RC_ASSERT(ac->n == std::min(n, AC_MAX_N));
    RC_ASSERT(ac->hop == std::max(hop, 1u));
    RC_ASSERT(ac->wr == 0u && ac->filled == 0u && ac->since == 0u);
}

// ================================================================ audio_capture_push

TEST(AudioCapturePush, FirstFrameNeedsFullWindow)
{
    auto ac = make_capture(8, 2);
    for (int i = 0; i < 7; i++) EXPECT_EQ(audio_capture_push(ac.get(), i), 0) << i;
    EXPECT_EQ(ac->filled, 7u);
    EXPECT_EQ(audio_capture_push(ac.get(), 7), 1);   // 8th sample: full
    EXPECT_EQ(ac->since, 0u);                        // counter restarted
    EXPECT_EQ(audio_capture_push(ac.get(), 8), 0);
    EXPECT_EQ(audio_capture_push(ac.get(), 9), 1);   // then one per hop
    EXPECT_EQ(ac->filled, 8u);                       // saturates at n
}

TEST(AudioCapturePush, WriteIndexWraps)
{
    auto ac = make_capture(4, 1);
    for (int i = 0; i < 3; i++) audio_capture_push(ac.get(), i);
    EXPECT_EQ(ac->wr, 3u);
    audio_capture_push(ac.get(), 3);
    EXPECT_EQ(ac->wr, 0u);
}

TEST(AudioCapturePush, HopLargerThanFrame)
{
    // hop > n is not produced by audio_capture_hop, but push must still emit
    // every hop samples.
    auto ac = make_capture(4, 10);
    int frames = 0;
    for (int i = 0; i < 40; i++) frames += audio_capture_push(ac.get(), i);
    EXPECT_EQ(frames, 4);
}

// ================================================================ audio_capture_frame

TEST(AudioCaptureFrame, OldestFirst)
{
    auto ac = make_capture(4, 1);
    for (int i = 1; i <= 6; i++) audio_capture_push(ac.get(), i * 10);
    q31_t out[4];
    audio_capture_frame(ac.get(), out);
    EXPECT_EQ(out[0], 30);
    EXPECT_EQ(out[1], 40);
    EXPECT_EQ(out[2], 50);
    EXPECT_EQ(out[3], 60);
}

TEST(AudioCaptureFrame, CopiesExactlyN)
{
    auto ac = make_capture(4, 4);
    for (int i = 0; i < 4; i++) audio_capture_push(ac.get(), i);
    q31_t out[6] = { -1, -1, -1, -1, -1, -1 };
    audio_capture_frame(ac.get(), out);
    EXPECT_EQ(out[4], -1);
    EXPECT_EQ(out[5], -1);
}

// Model-based: a deque of the last n samples and a sample counter.
RC_GTEST_PROP(AudioCapture, MatchesSlidingWindowModel, ())
{
    const uint32_t n = *rc::gen::oneOf(rc::gen::inRange<uint32_t>(1, 33), tgen::pow2(6, 11));
    const uint32_t hop = *rc::gen::oneOf(rc::gen::inRange<uint32_t>(1, n + 1),
                                         rc::gen::just(audio_capture_hop(n, 50)));
    const uint32_t total = *rc::gen::inRange<uint32_t>(0, 3 * n + 4 * hop);
    auto ac = make_capture(n, hop);

    uint32_t lcg = *tgen::u32();   // sample values: cheap LCG from a random seed

    std::deque<q31_t> model;
    uint64_t pushed = 0, frames = 0;
    std::vector<q31_t> out(n);
    for (uint32_t i = 0; i < total; i++) {
        lcg = lcg * 1664525u + 1013904223u;
        const q31_t s = pipeline_mic_quantise((int32_t)lcg);
        model.push_back(s);
        if (model.size() > n) model.pop_front();
        pushed++;
        // Frames at sample n, n + hop, n + 2*hop, ...
        const bool want = pushed >= n && (pushed - n) % hop == 0;
        const int got = audio_capture_push(ac.get(), s);
        RC_ASSERT(got == (want ? 1 : 0));
        if (got) {
            frames++;
            audio_capture_frame(ac.get(), out.data());
            RC_ASSERT(std::equal(out.begin(), out.end(), model.begin()));
        }
    }
    const uint64_t want_frames = total < n ? 0 : 1 + (total - n) / hop;
    RC_ASSERT(frames == want_frames);
}
