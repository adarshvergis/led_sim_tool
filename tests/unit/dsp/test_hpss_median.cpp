// test_hpss_median.cpp - src/dsp/hpss_median.c (stage biDirectionalMedianFiltering).
#include <deque>

#include "test_util.h"
#include "wb.h"

namespace {

std::unique_ptr<hpss_t> make_hpss(uint32_t k, uint32_t lt, uint32_t lf)
{
    auto h = std::make_unique<hpss_t>();
    std::memset(h.get(), 0x6B, sizeof(*h));
    hpss_init(h.get(), k, lt, lf);
    return h;
}

// Reference percussive median for band b (window centred on b, shrunk at edges).
uint32_t ref_perc(const std::vector<uint32_t> &bands, uint32_t b, uint32_t lf)
{
    const int64_t lo = std::max<int64_t>(0, (int64_t)b - lf / 2);
    const int64_t hi = std::min<int64_t>((int64_t)bands.size() - 1, (int64_t)b - lf / 2 + lf - 1);
    return ref::median(std::vector<uint32_t>(bands.begin() + lo, bands.begin() + hi + 1));
}

} // namespace

// ================================================================ clamp_len

TEST(HpssClampLen, Branches)
{
    EXPECT_EQ(wb_hpss_clamp_len(0, 15), HPSS_MIN_L);     // below the minimum
    EXPECT_EQ(wb_hpss_clamp_len(1, 15), HPSS_MIN_L);
    EXPECT_EQ(wb_hpss_clamp_len(16, 15), 15u);           // above the maximum
    EXPECT_EQ(wb_hpss_clamp_len(9, 15), 9u);             // inside
}

RC_GTEST_PROP(HpssClampLen, InRange, ())
{
    const uint32_t v = *tgen::u32();
    const uint32_t max = *rc::gen::inRange<uint32_t>(HPSS_MIN_L, 64);
    const uint32_t r = wb_hpss_clamp_len(v, max);
    RC_ASSERT(r >= HPSS_MIN_L && r <= max);
    if (v >= HPSS_MIN_L && v <= max) RC_ASSERT(r == v);
}

// ================================================================ hpss_init

TEST(HpssInit, StoresAndResets)
{
    auto h = make_hpss(24, 9, 5);
    EXPECT_EQ(h->k, 24u);
    EXPECT_EQ(h->lt, 9u);
    EXPECT_EQ(h->lf, 5u);
    EXPECT_EQ(h->head, 0u);
    EXPECT_EQ(h->count, 0u);
}

TEST(HpssInit, ClampsEveryArgument)
{
    auto h = make_hpss(HPSS_MAX_K + 10u, 1, 99);
    EXPECT_EQ(h->k, HPSS_MAX_K);
    EXPECT_EQ(h->lt, HPSS_MIN_L);
    EXPECT_EQ(h->lf, HPSS_MAX_LF);
}

RC_GTEST_PROP(HpssInit, AnyArgumentsGiveValidState, ())
{
    const uint32_t k = *tgen::u32(), lt = *tgen::u32(), lf = *tgen::u32();
    auto h = make_hpss(k, lt, lf);
    RC_ASSERT(h->k == std::min(k, HPSS_MAX_K));
    RC_ASSERT(h->lt >= HPSS_MIN_L && h->lt <= HPSS_MAX_LT);
    RC_ASSERT(h->lf >= HPSS_MIN_L && h->lf <= HPSS_MAX_LF);
    RC_ASSERT(h->head == 0u && h->count == 0u);
}

// ================================================================ hpss_process

TEST(HpssProcess, HarmonicWarmUpUsesFramesSoFar)
{
    auto h = make_hpss(3, 5, 3);
    const uint32_t seq[] = { 10, 30, 20, 50, 40, 0, 0 };
    const uint32_t want[] = { 10, 20, 20, 25, 30, 30, 20 };
    uint32_t in[3], H[3], P[3];
    for (int t = 0; t < 7; t++) {
        in[0] = in[1] = in[2] = seq[t];
        hpss_process(h.get(), in, H, P);
        EXPECT_EQ(H[1], want[t]) << "t=" << t;
        EXPECT_EQ(h->count, std::min<uint32_t>(t + 1, 5));
    }
    EXPECT_EQ(h->head, 2u);   // 7 frames into a ring of 5
}

TEST(HpssProcess, PercussiveWindowShrinksAtEdges)
{
    auto h = make_hpss(3, 2, 3);
    const uint32_t in[] = { 1, 100, 2 };
    uint32_t H[3], P[3];
    hpss_process(h.get(), in, H, P);
    EXPECT_EQ(P[0], 50u);    // {1, 100}
    EXPECT_EQ(P[1], 2u);     // {1, 100, 2}
    EXPECT_EQ(P[2], 51u);    // {100, 2}
}

TEST(HpssProcess, EvenLfWindowLeansLeft)
{
    // Lf = 4: window b-2 .. b+1.
    auto h = make_hpss(6, 2, 4);
    const uint32_t in[] = { 0, 10, 20, 30, 40, 50 };
    uint32_t H[6], P[6];
    hpss_process(h.get(), in, H, P);
    EXPECT_EQ(P[3], 25u);    // {10, 20, 30, 40}
    EXPECT_EQ(P[0], 5u);     // {0, 10}
    EXPECT_EQ(P[5], 40u);    // {30, 40, 50}
}

TEST(HpssProcess, SingleBand)
{
    auto h = make_hpss(1, 3, 15);
    const uint32_t in[] = { 7 };
    uint32_t H[1], P[1];
    hpss_process(h.get(), in, H, P);
    EXPECT_EQ(H[0], 7u);
    EXPECT_EQ(P[0], 7u);
}

// Model-based: keep the last Lt frames in a deque and recompute both medians.
RC_GTEST_PROP(HpssProcess, MatchesReferenceModel, ())
{
    const uint32_t k = *rc::gen::oneOf(rc::gen::inRange<uint32_t>(1, 50),
                                       rc::gen::just(HPSS_MAX_K));
    const uint32_t lt = *rc::gen::inRange<uint32_t>(HPSS_MIN_L, HPSS_MAX_LT + 1);
    const uint32_t lf = *rc::gen::inRange<uint32_t>(HPSS_MIN_L, HPSS_MAX_LF + 1);
    const uint32_t frames = *rc::gen::inRange<uint32_t>(1, 3 * lt);
    auto h = make_hpss(k, lt, lf);

    std::deque<std::vector<uint32_t>> hist;
    std::vector<uint32_t> H(k), P(k);
    for (uint32_t t = 0; t < frames; t++) {
        const auto bands = *rc::gen::container<std::vector<uint32_t>>(k, tgen::u32_log());
        hist.push_back(bands);
        if (hist.size() > lt) hist.pop_front();
        hpss_process(h.get(), bands.data(), H.data(), P.data());
        for (uint32_t b = 0; b < k; b++) {
            std::vector<uint32_t> col;
            for (const auto &f : hist) col.push_back(f[b]);
            RC_ASSERT(H[b] == ref::median(col));
            RC_ASSERT(P[b] == ref_perc(bands, b, lf));
        }
    }
}

RC_GTEST_PROP(HpssProcess, SteadyInputIsPurelyHarmonicAfterWarmUp, ())
{
    // A constant spectrum: H equals it, and P is the spectral median.
    const uint32_t k = *rc::gen::inRange<uint32_t>(1, 64);
    const uint32_t lt = *rc::gen::inRange<uint32_t>(HPSS_MIN_L, HPSS_MAX_LT + 1);
    auto h = make_hpss(k, lt, 5);
    const auto bands = *rc::gen::container<std::vector<uint32_t>>(k, tgen::u32());
    std::vector<uint32_t> H(k), P(k);
    for (uint32_t t = 0; t < lt + 2; t++) hpss_process(h.get(), bands.data(), H.data(), P.data());
    RC_ASSERT(H == bands);
}
