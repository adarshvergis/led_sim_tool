// test_log_bands.cpp - src/dsp/log_bands.c (stage logStage).
#include "test_util.h"
#include "wb.h"

namespace {

// Any table of K bands within N/2+1 bins (not only the designed ones).
log_bands_t random_table(uint32_t k, uint32_t bins)
{
    log_bands_t lb{};
    lb.k = k;
    for (uint32_t b = 0; b < k; b++) {
        uint32_t lo = *rc::gen::inRange<uint32_t>(0, bins);
        uint32_t hi = *rc::gen::inRange<uint32_t>(0, bins);
        if (lo > hi) std::swap(lo, hi);
        lb.lo[b] = (uint16_t)lo;
        lb.hi[b] = (uint16_t)hi;
    }
    return lb;
}

} // namespace

TEST(LogBandsProcess, MeanOfEachBandRoundsDown)
{
    log_bands_t lb{};
    lb.k = 3;
    lb.lo[0] = 1; lb.hi[0] = 1;     // one bin
    lb.lo[1] = 2; lb.hi[1] = 3;     // (5 + 6) / 2 = 5
    lb.lo[2] = 1; lb.hi[2] = 4;     // overlapping: (10+5+6+7)/4 = 7
    const uint32_t mag[] = { 999, 10, 5, 6, 7 };
    uint32_t out[4] = { 0, 0, 0, 0xABCDu };
    log_bands_process(&lb, mag, out);
    EXPECT_EQ(out[0], 10u);
    EXPECT_EQ(out[1], 5u);
    EXPECT_EQ(out[2], 7u);
    EXPECT_EQ(out[3], 0xABCDu);     // only K outputs written
}

TEST(LogBandsProcess, WideBandOfMaxValuesDoesNotOverflow)
{
    log_bands_t lb{};
    lb.k = 1;
    lb.lo[0] = 0;
    lb.hi[0] = 1024;
    std::vector<uint32_t> mag(1025, 0xFFFFFFFFu);
    uint32_t out = 0;
    log_bands_process(&lb, mag.data(), &out);
    EXPECT_EQ(out, 0xFFFFFFFFu);    // 64-bit sum
}

TEST(LogBandsProcess, ZeroBandsWritesNothing)
{
    log_bands_t lb{};
    lb.k = 0;
    uint32_t out = 77;
    log_bands_process(&lb, nullptr, &out);
    EXPECT_EQ(out, 77u);
}

RC_GTEST_PROP(LogBandsProcess, EqualsFloorMeanOfBins, ())
{
    const uint32_t bins = *rc::gen::inRange<uint32_t>(1, SPEC_MAX_BINS + 1);
    const uint32_t k = *rc::gen::inRange<uint32_t>(1, LB_MAX_K + 1);
    const log_bands_t lb = random_table(k, bins);
    const auto mag = *rc::gen::container<std::vector<uint32_t>>(bins, tgen::u32());
    std::vector<uint32_t> out(k);
    log_bands_process(&lb, mag.data(), out.data());
    for (uint32_t b = 0; b < k; b++) {
        uint64_t sum = 0;
        for (uint32_t i = lb.lo[b]; i <= lb.hi[b]; i++) sum += mag[i];
        RC_ASSERT(out[b] == sum / (lb.hi[b] - lb.lo[b] + 1u));
    }
}

RC_GTEST_PROP(LogBandsProcess, ConstantSpectrumGivesConstantBands, ())
{
    const uint32_t n = *tgen::pow2(6, 11), k = *rc::gen::element<uint32_t>(4u, 8u, 16u, 24u, 32u, 48u);
    log_bands_t lb;
    wb_cfg_design_bands(&lb, k, n);
    const uint32_t c = *tgen::u32();
    std::vector<uint32_t> mag(n / 2 + 1, c), out(k);
    log_bands_process(&lb, mag.data(), out.data());
    for (uint32_t v : out) RC_ASSERT(v == c);
}

RC_GTEST_PROP(LogBandsProcess, MonotoneInTheSpectrum, ())
{
    const uint32_t n = *tgen::pow2(6, 11), k = *rc::gen::element<uint32_t>(4u, 8u, 16u, 24u, 32u, 48u);
    log_bands_t lb;
    wb_cfg_design_bands(&lb, k, n);
    const uint32_t bins = n / 2 + 1;
    auto lo = *rc::gen::container<std::vector<uint32_t>>(bins, tgen::u32_log());
    auto hi = lo;
    for (auto &v : hi) v += std::min<uint32_t>(*tgen::u32_log(), 0xFFFFFFFFu - v);
    std::vector<uint32_t> out_lo(k), out_hi(k);
    log_bands_process(&lb, lo.data(), out_lo.data());
    log_bands_process(&lb, hi.data(), out_hi.data());
    for (uint32_t b = 0; b < k; b++) RC_ASSERT(out_lo[b] <= out_hi[b]);
}

RC_GTEST_PROP(LogBandsProcess, DcBinNeverContributes, ())
{
    const uint32_t n = *tgen::pow2(6, 11), k = *rc::gen::element<uint32_t>(4u, 8u, 16u, 24u, 32u, 48u);
    log_bands_t lb;
    wb_cfg_design_bands(&lb, k, n);
    auto mag = *rc::gen::container<std::vector<uint32_t>>(n / 2 + 1, tgen::u32());
    std::vector<uint32_t> a(k), b(k);
    log_bands_process(&lb, mag.data(), a.data());
    mag[0] = ~mag[0];
    log_bands_process(&lb, mag.data(), b.data());
    RC_ASSERT(a == b);
}
