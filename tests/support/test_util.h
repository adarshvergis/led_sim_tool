// test_util.h - shared helpers for the GoogleTest/RapidCheck suites:
// printers for the C structs (so failures show the counter-example),
// RapidCheck generators and double-precision reference models.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <ostream>
#include <vector>

#include <gtest/gtest.h>
#include <rapidcheck.h>
#include <rapidcheck/gtest.h>

#include "pipeline.h"

// ---------------------------------------------------------------- printers

inline std::ostream &operator<<(std::ostream &os, const pipeline_params_t &p)
{
    return os << "{fs=" << p.sample_rate << " n=" << p.n << " ov=" << p.overlap_pct
              << " k=" << p.k << " lt=" << p.lt << " lf=" << p.lf << " a=" << p.a_tenths
              << " b=" << p.b_tenths << " leds=" << p.n_leds << " policy=" << p.policy
              << " log=" << (int)p.log_stage_on << " agc=" << (int)p.agc_on << "}";
}

inline std::ostream &operator<<(std::ostream &os, const led_rgb_t &c)
{
    return os << "rgb(" << (int)c.r << "," << (int)c.g << "," << (int)c.b << ")";
}

inline std::ostream &operator<<(std::ostream &os, const cq15_t &c)
{
    return os << "(" << c.re << "," << c.im << ")";
}

inline bool operator==(const led_rgb_t &a, const led_rgb_t &b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b;
}

inline bool operator==(const pipeline_params_t &a, const pipeline_params_t &b)
{
    return a.sample_rate == b.sample_rate && a.n == b.n && a.overlap_pct == b.overlap_pct &&
           a.k == b.k && a.lt == b.lt && a.lf == b.lf && a.a_tenths == b.a_tenths &&
           a.b_tenths == b.b_tenths && a.n_leds == b.n_leds && a.policy == b.policy &&
           a.log_stage_on == b.log_stage_on && a.agc_on == b.agc_on;
}

// ---------------------------------------------------------------- pipeline

struct PipelineDeleter {
    void operator()(pipeline_t *p) const { std::free(p); }
};
using PipelinePtr = std::unique_ptr<pipeline_t, PipelineDeleter>;

// pipeline_t is ~116 KB, so it lives on the heap. The memory is filled with
// garbage first, to prove pipeline_configure() resets every field.
inline PipelinePtr make_pipeline(const pipeline_params_t &p)
{
    auto *pl = static_cast<pipeline_t *>(std::malloc(sizeof(pipeline_t)));
    std::memset(pl, 0xA5, sizeof(*pl));
    pipeline_configure(pl, &p);
    return PipelinePtr(pl);
}

inline pipeline_params_t default_params()
{
    pipeline_params_t p;
    pipeline_params_default(&p);
    return p;
}

// ---------------------------------------------------------------- generators

namespace tgen {

// Uniform over the full 32-bit range (rc::gen::arbitrary scales with size and
// favours small values; both are useful).
inline rc::Gen<uint32_t> u32_full()
{
    return rc::gen::map(rc::gen::inRange<uint64_t>(0, 1ull << 32),
                        [](uint64_t v) { return (uint32_t)v; });
}

inline rc::Gen<uint32_t> u32()
{
    return rc::gen::oneOf(rc::gen::arbitrary<uint32_t>(), u32_full(),
                          rc::gen::element<uint32_t>(0u, 1u, 2u, 0x7FFFFFFFu, 0x80000000u,
                                                     0xFFFFFFFFu));
}

inline rc::Gen<int32_t> i32()
{
    return rc::gen::map(u32(), [](uint32_t v) { return (int32_t)v; });
}

// A magnitude spread over all octaves: x >> random shift.
inline rc::Gen<uint32_t> u32_log()
{
    return rc::gen::apply([](uint32_t v, uint32_t s) { return v >> s; }, u32_full(),
                          rc::gen::inRange<uint32_t>(0, 32));
}

// A sample as the INMP441 delivers it: 24 bits, left-aligned.
inline rc::Gen<q31_t> mic_sample()
{
    return rc::gen::map(i32(), [](int32_t v) { return pipeline_mic_quantise(v); });
}

inline rc::Gen<uint32_t> pow2(uint32_t lo_log2, uint32_t hi_log2)
{
    return rc::gen::map(rc::gen::inRange<uint32_t>(lo_log2, hi_log2 + 1),
                        [](uint32_t e) { return 1u << e; });
}

// Parameters from the GUI's choices (all valid).
inline rc::Gen<pipeline_params_t> valid_params()
{
    return rc::gen::build<pipeline_params_t>(
        rc::gen::set(&pipeline_params_t::sample_rate,
                     rc::gen::element<uint32_t>(2000u, 4000u, 8000u, 16000u, 32000u)),
        rc::gen::set(&pipeline_params_t::n, pow2(6, 11)),
        rc::gen::set(&pipeline_params_t::overlap_pct, rc::gen::inRange<uint32_t>(0, 101)),
        rc::gen::set(&pipeline_params_t::k, rc::gen::element<uint32_t>(4u, 8u, 16u, 24u, 32u, 48u)),
        rc::gen::set(&pipeline_params_t::lt, rc::gen::inRange<uint32_t>(2, 16)),
        rc::gen::set(&pipeline_params_t::lf, rc::gen::inRange<uint32_t>(2, 16)),
        rc::gen::set(&pipeline_params_t::a_tenths, rc::gen::inRange<int32_t>(-50, 1)),
        rc::gen::set(&pipeline_params_t::b_tenths, rc::gen::inRange<int32_t>(1, 51)),
        rc::gen::set(&pipeline_params_t::n_leds, rc::gen::inRange<uint32_t>(2, LED_MAX_COUNT + 1)),
        rc::gen::set(&pipeline_params_t::policy, rc::gen::inRange<uint32_t>(0, led_policy_count)),
        rc::gen::set(&pipeline_params_t::log_stage_on, rc::gen::element<uint8_t>(uint8_t{0}, uint8_t{1})),
        rc::gen::set(&pipeline_params_t::agc_on, rc::gen::element<uint8_t>(uint8_t{0}, uint8_t{1})));
}

// Anything at all, including out-of-range values validate() must repair.
inline rc::Gen<pipeline_params_t> any_params()
{
    return rc::gen::build<pipeline_params_t>(
        rc::gen::set(&pipeline_params_t::sample_rate, u32()),
        rc::gen::set(&pipeline_params_t::n, u32()),
        rc::gen::set(&pipeline_params_t::overlap_pct, u32()),
        rc::gen::set(&pipeline_params_t::k, u32()),
        rc::gen::set(&pipeline_params_t::lt, u32()),
        rc::gen::set(&pipeline_params_t::lf, u32()),
        rc::gen::set(&pipeline_params_t::a_tenths, i32()),
        rc::gen::set(&pipeline_params_t::b_tenths, i32()),
        rc::gen::set(&pipeline_params_t::n_leds, u32()),
        rc::gen::set(&pipeline_params_t::policy, u32()),
        rc::gen::set(&pipeline_params_t::log_stage_on, rc::gen::arbitrary<uint8_t>()),
        rc::gen::set(&pipeline_params_t::agc_on, rc::gen::arbitrary<uint8_t>()));
}

} // namespace tgen

// ---------------------------------------------------------------- references

namespace ref {

constexpr double kPi = 3.14159265358979323846;

// Median as specified: middle value, or floor mean of the two middle values.
inline uint32_t median(std::vector<uint32_t> v)
{
    std::sort(v.begin(), v.end());
    const size_t n = v.size();
    if (n & 1u) return v[n / 2];
    return (uint32_t)(((uint64_t)v[n / 2 - 1] + v[n / 2]) / 2u);
}

inline double log2_q16(uint32_t x) { return x <= 1 ? 0.0 : std::log2((double)x) * 65536.0; }

// Is the ring of valid band tables well formed for N (see design_bands)?
inline bool bands_well_formed(const log_bands_t &lb, uint32_t n)
{
    if (lb.k == 0 || lb.lo[0] != 1 || lb.hi[lb.k - 1] != n / 2u) return false;
    for (uint32_t b = 0; b < lb.k; b++) {
        if (lb.hi[b] < lb.lo[b] || lb.hi[b] > n / 2u) return false;
        if (b > 0) {
            const bool next = lb.lo[b] == lb.hi[b - 1] + 1u;
            const bool shared = lb.lo[b] == lb.lo[b - 1] && lb.hi[b - 1] == lb.lo[b - 1];
            if (!next && !shared) return false;
        }
    }
    return true;
}

} // namespace ref
