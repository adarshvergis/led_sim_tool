// test_agc.cpp - src/dsp/agc.c (stage automaticGainControl).
#include "test_util.h"
#include "wb.h"

namespace {

// An AGC with the real configure-time constants.
agc_t make_agc(int32_t a_tenths, int32_t b_tenths, bool enabled, uint32_t fs = 16000,
               uint32_t hop = 256)
{
    pipeline_params_t p = default_params();
    p.a_tenths = a_tenths;
    p.b_tenths = b_tenths;
    p.agc_on = enabled ? 1 : 0;
    p.sample_rate = fs;
    agc_t agc;
    std::memset(&agc, 0x11, sizeof(agc));
    wb_cfg_design_agc(&agc, &p, hop);
    return agc;
}

rc::Gen<std::pair<int32_t, int32_t>> range_tenths()
{
    return rc::gen::apply([](int32_t a, int32_t b) { return std::make_pair(a, b); },
                          rc::gen::inRange<int32_t>(-50, 1), rc::gen::inRange<int32_t>(1, 51));
}

// Reference for one enabled frame: returns the new peak.
int32_t ref_peak(const agc_t &agc, int32_t peak, const std::vector<uint32_t> &h,
                 const std::vector<uint32_t> &p)
{
    uint32_t vmax = 0;
    for (uint32_t v : h) vmax = std::max(vmax, v);
    for (uint32_t v : p) vmax = std::max(vmax, v);
    const int32_t l = fx_log2_q16(vmax);
    peak = (l > peak) ? l : peak - agc.peak_decay_q16;
    return std::max(peak, agc.gate_q16);
}

} // namespace

// ================================================================ agc_reset

TEST(AgcReset, PeakStartsAtTheGate)
{
    agc_t agc = make_agc(0, 10, true);
    agc.peak_q16 = 12345678;
    agc_reset(&agc);
    EXPECT_EQ(agc.peak_q16, agc.gate_q16);
}

RC_GTEST_PROP(AgcReset, AlwaysTheGate, (int32_t gate, int32_t peak))
{
    agc_t agc{};
    agc.gate_q16 = gate;
    agc.peak_q16 = peak;
    agc_reset(&agc);
    RC_ASSERT(agc.peak_q16 == gate);
}

// ================================================================ map_linear

TEST(AgcMapLinear, EndpointsAndClamp)
{
    const agc_t agc = make_agc(-10, 30, false);
    EXPECT_EQ(wb_agc_map_linear(&agc, 0), agc.out_a);
    EXPECT_EQ(wb_agc_map_linear(&agc, agc.full_scale), agc.out_b);
    EXPECT_EQ(wb_agc_map_linear(&agc, agc.full_scale + 1u), agc.out_b);     // clamp branch
    EXPECT_EQ(wb_agc_map_linear(&agc, 0xFFFFFFFFu), agc.out_b);
    EXPECT_EQ(wb_agc_map_linear(&agc, agc.full_scale / 2u), (agc.out_a + agc.out_b) / 2);
}

RC_GTEST_PROP(AgcMapLinear, MatchesFormulaWithinOneLsb, ())
{
    const auto ab = *range_tenths();
    const agc_t agc = make_agc(ab.first, ab.second, false);
    const uint32_t x = *tgen::u32();
    const double v = std::min<double>(x, agc.full_scale) / agc.full_scale;
    const double want = agc.out_a + (agc.out_b - agc.out_a) * v;
    const q12_t got = wb_agc_map_linear(&agc, x);
    RC_ASSERT(got >= agc.out_a && got <= agc.out_b);
    RC_ASSERT(std::fabs(got - want) < 1.0);
}

// ================================================================ map_log

TEST(AgcMapLog, BelowFloorIsAAndAboveWindowIsB)
{
    const agc_t agc = make_agc(0, 10, true);
    const int32_t floor_q16 = 20 << 16;                    // log2 = 20
    EXPECT_EQ(wb_agc_map_log(&agc, 1u << 19, floor_q16), agc.out_a);   // below: clamp to 0
    EXPECT_EQ(wb_agc_map_log(&agc, 0u, floor_q16), agc.out_a);
    EXPECT_EQ(wb_agc_map_log(&agc, 0xFFFFFFFFu, floor_q16), agc.out_b); // above: clamp to range
    EXPECT_EQ(wb_agc_map_log(&agc, 1u << 20, floor_q16), agc.out_a);   // exactly at the floor
}

RC_GTEST_PROP(AgcMapLog, InRangeAndMonotone, ())
{
    const auto ab = *range_tenths();
    const agc_t agc = make_agc(ab.first, ab.second, true);
    const int32_t floor_q16 = *rc::gen::inRange<int32_t>(-(40 << 16), 32 << 16);
    uint32_t x = *tgen::u32_log(), y = *tgen::u32_log();
    if (x > y) std::swap(x, y);
    const q12_t ox = wb_agc_map_log(&agc, x, floor_q16), oy = wb_agc_map_log(&agc, y, floor_q16);
    RC_ASSERT(ox >= agc.out_a && oy <= agc.out_b);
    RC_ASSERT(ox <= oy);
}

RC_GTEST_PROP(AgcMapLog, LinearInTheLogDomain, ())
{
    const auto ab = *range_tenths();
    const agc_t agc = make_agc(ab.first, ab.second, true);
    const uint32_t x = *rc::gen::inRange<uint32_t>(2, 0xFFFFFFFFu);
    const int32_t floor_q16 = *rc::gen::inRange<int32_t>(-(8 << 16), 31 << 16);
    const double frac = std::clamp((fx_log2_q16(x) - floor_q16) / (double)agc.range_q16, 0.0, 1.0);
    const double want = agc.out_a + (agc.out_b - agc.out_a) * frac;
    RC_ASSERT(std::fabs(wb_agc_map_log(&agc, x, floor_q16) - want) < 1.0);
}

// ================================================================ agc_process

TEST(AgcProcess, DisabledIsLinearPassThrough)
{
    agc_t agc = make_agc(0, 10, false);
    const uint32_t h[] = { 0, agc.full_scale, agc.full_scale / 4u };
    const uint32_t p[] = { agc.full_scale * 2u, 1u, agc.full_scale / 2u };
    q12_t hn[3], pn[3];
    const int32_t peak_before = agc.peak_q16;
    agc_process(&agc, 3, h, p, hn, pn);
    EXPECT_EQ(hn[0], 0);
    EXPECT_EQ(hn[1], Q12_ONE);
    EXPECT_EQ(hn[2], Q12_ONE / 4);
    EXPECT_EQ(pn[0], Q12_ONE);
    EXPECT_EQ(pn[1], 0);
    EXPECT_EQ(pn[2], Q12_ONE / 2);
    EXPECT_EQ(agc.peak_q16, peak_before);   // the tracker does not run
}

TEST(AgcProcess, AttackIsInstantAndLoudestBandMapsToB)
{
    agc_t agc = make_agc(0, 10, true);
    const uint32_t h[] = { 1u << 28, 1u << 20 };
    const uint32_t p[] = { 1u << 10, 1u << 26 };
    q12_t hn[2], pn[2];
    agc_process(&agc, 2, h, p, hn, pn);
    EXPECT_EQ(agc.peak_q16, 28 << 16);
    EXPECT_EQ(hn[0], agc.out_b);
    EXPECT_EQ(pn[0], agc.out_a);             // 18 octaves down: below the 36 dB window
    EXPECT_LT(pn[1], hn[0]);
    EXPECT_GT(pn[1], agc.out_a);
}

TEST(AgcProcess, ReleaseDecaysLinearlyThenStopsAtGate)
{
    agc_t agc = make_agc(0, 10, true);
    const uint32_t loud[] = { 1u << 28 };
    const uint32_t quiet[] = { 0u };
    q12_t hn[1], pn[1];
    agc_process(&agc, 1, loud, loud, hn, pn);
    const int32_t p0 = agc.peak_q16;
    agc_process(&agc, 1, quiet, quiet, hn, pn);
    EXPECT_EQ(agc.peak_q16, p0 - agc.peak_decay_q16);
    for (int i = 0; i < 100000 && agc.peak_q16 > agc.gate_q16; i++)
        agc_process(&agc, 1, quiet, quiet, hn, pn);
    EXPECT_EQ(agc.peak_q16, agc.gate_q16);
    agc_process(&agc, 1, quiet, quiet, hn, pn);
    EXPECT_EQ(agc.peak_q16, agc.gate_q16);   // gate branch
}

TEST(AgcProcess, ReleaseRateIsSixDbPerSecond)
{
    // fs 16 kHz, hop 256: 62.5 frames/s. One second of silence after a
    // loud frame must lower the peak by 6 dB = 0.9966 octaves.
    agc_t agc = make_agc(0, 10, true, 16000, 256);
    const uint32_t loud[] = { 1u << 29 };
    const uint32_t quiet[] = { 1u };
    q12_t hn[1], pn[1];
    agc_process(&agc, 1, loud, loud, hn, pn);
    const int32_t p0 = agc.peak_q16;
    for (int i = 0; i < 62; i++) agc_process(&agc, 1, quiet, quiet, hn, pn);
    const double db = (p0 - agc.peak_q16) / 65536.0 * 20.0 * std::log10(2.0);
    EXPECT_NEAR(db, 6.0 * 62 / 62.5, 0.05);
}

RC_GTEST_PROP(AgcProcess, OutputsAlwaysInsideAB, ())
{
    const auto ab = *range_tenths();
    const bool on = *rc::gen::arbitrary<bool>();
    agc_t agc = make_agc(ab.first, ab.second, on);
    const uint32_t k = *rc::gen::inRange<uint32_t>(1, 64);
    const uint32_t frames = *rc::gen::inRange<uint32_t>(1, 20);
    std::vector<q12_t> hn(k), pn(k);
    for (uint32_t f = 0; f < frames; f++) {
        const auto h = *rc::gen::container<std::vector<uint32_t>>(k, tgen::u32_log());
        const auto p = *rc::gen::container<std::vector<uint32_t>>(k, tgen::u32_log());
        agc_process(&agc, k, h.data(), p.data(), hn.data(), pn.data());
        for (uint32_t b = 0; b < k; b++) {
            RC_ASSERT(hn[b] >= agc.out_a && hn[b] <= agc.out_b);
            RC_ASSERT(pn[b] >= agc.out_a && pn[b] <= agc.out_b);
        }
    }
}

RC_GTEST_PROP(AgcProcess, PeakTrackerMatchesModel, ())
{
    agc_t agc = make_agc(0, 10, true, *rc::gen::element<uint32_t>(2000u, 16000u, 32000u),
                         *rc::gen::inRange<uint32_t>(1, 2049));
    const uint32_t k = *rc::gen::inRange<uint32_t>(1, 8);
    const uint32_t frames = *rc::gen::inRange<uint32_t>(1, 40);
    int32_t peak = agc.peak_q16;
    std::vector<q12_t> hn(k), pn(k);
    for (uint32_t f = 0; f < frames; f++) {
        // Mostly quiet frames with occasional loud ones.
        const auto h = *rc::gen::container<std::vector<uint32_t>>(k, tgen::u32_log());
        const auto p = *rc::gen::container<std::vector<uint32_t>>(k, tgen::u32_log());
        peak = ref_peak(agc, peak, h, p);
        agc_process(&agc, k, h.data(), p.data(), hn.data(), pn.data());
        RC_ASSERT(agc.peak_q16 == peak);
        RC_ASSERT(agc.peak_q16 >= agc.gate_q16);
    }
}

RC_GTEST_PROP(AgcProcess, PreservesOrderAcrossHAndP, ())
{
    // H and P share one gain, so a louder value never maps lower.
    const auto ab = *range_tenths();
    agc_t agc = make_agc(ab.first, ab.second, *rc::gen::arbitrary<bool>());
    const uint32_t k = *rc::gen::inRange<uint32_t>(1, 32);
    const auto h = *rc::gen::container<std::vector<uint32_t>>(k, tgen::u32_log());
    const auto p = *rc::gen::container<std::vector<uint32_t>>(k, tgen::u32_log());
    std::vector<q12_t> hn(k), pn(k);
    agc_process(&agc, k, h.data(), p.data(), hn.data(), pn.data());
    for (uint32_t i = 0; i < k; i++)
        for (uint32_t j = 0; j < k; j++) {
            if (h[i] <= p[j]) RC_ASSERT(hn[i] <= pn[j]);
            if (p[j] <= h[i]) RC_ASSERT(pn[j] <= hn[i]);
        }
}

RC_GTEST_PROP(AgcProcess, LoudestValueOfAnAttackFrameMapsToB, ())
{
    const auto ab = *range_tenths();
    agc_t agc = make_agc(ab.first, ab.second, true);
    const uint32_t k = *rc::gen::inRange<uint32_t>(1, 16);
    const auto h = *rc::gen::container<std::vector<uint32_t>>(k, tgen::u32_log());
    const auto p = *rc::gen::container<std::vector<uint32_t>>(k, tgen::u32_log());
    uint32_t vmax = 0;
    for (uint32_t b = 0; b < k; b++) vmax = std::max({ vmax, h[b], p[b] });
    RC_PRE(fx_log2_q16(vmax) > agc.gate_q16);   // above the gate: an attack
    std::vector<q12_t> hn(k), pn(k);
    agc_process(&agc, k, h.data(), p.data(), hn.data(), pn.data());
    for (uint32_t b = 0; b < k; b++) {
        if (h[b] == vmax) RC_ASSERT(hn[b] == agc.out_b);
        if (p[b] == vmax) RC_ASSERT(pn[b] == agc.out_b);
    }
}
