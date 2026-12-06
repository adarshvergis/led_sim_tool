// test_fixmath.cpp - src/dsp/fixmath.{h,c}: white-box and property tests.
#include "test_util.h"

// ================================================================ fx_clz32

TEST(FxClz32, ZeroIs32) { EXPECT_EQ(fx_clz32(0u), 32); }

TEST(FxClz32, KnownValues)
{
    EXPECT_EQ(fx_clz32(1u), 31);
    EXPECT_EQ(fx_clz32(0xFFFFu), 16);
    EXPECT_EQ(fx_clz32(0x10000u), 15);
    EXPECT_EQ(fx_clz32(0x80000000u), 0);
    EXPECT_EQ(fx_clz32(0xFFFFFFFFu), 0);
}

RC_GTEST_PROP(FxClz32, TopBitLandsAtBit31, ())
{
    const uint32_t x = *tgen::u32();
    RC_PRE(x != 0u);
    const int32_t z = fx_clz32(x);
    RC_ASSERT(z >= 0 && z <= 31);
    RC_ASSERT(((x << z) & 0x80000000u) != 0u);           // shifted top bit is set
    RC_ASSERT(z == 0 || (x >> (32 - z)) == 0u);          // nothing above it
}

// ================================================================ fx_sat16

TEST(FxSat16, Boundaries)
{
    EXPECT_EQ(fx_sat16(0), 0);
    EXPECT_EQ(fx_sat16(32767), 32767);
    EXPECT_EQ(fx_sat16(32768), 32767);          // upper branch
    EXPECT_EQ(fx_sat16(-32768), -32768);
    EXPECT_EQ(fx_sat16(-32769), -32768);        // lower branch
    EXPECT_EQ(fx_sat16(INT32_MAX), 32767);
    EXPECT_EQ(fx_sat16(INT32_MIN), -32768);
}

RC_GTEST_PROP(FxSat16, EqualsClampToInt16, ())
{
    const int32_t x = *tgen::i32();
    const int32_t want = std::min<int32_t>(32767, std::max<int32_t>(-32768, x));
    RC_ASSERT(fx_sat16(x) == want);
    RC_ASSERT(fx_sat16(fx_sat16(x)) == fx_sat16(x));    // idempotent
}

RC_GTEST_PROP(FxSat16, Monotone, ())
{
    int32_t a = *tgen::i32(), b = *tgen::i32();
    if (a > b) std::swap(a, b);
    RC_ASSERT(fx_sat16(a) <= fx_sat16(b));
}

// ================================================================ fx_clamp32

TEST(FxClamp32, Branches)
{
    EXPECT_EQ(fx_clamp32(-5, 0, 10), 0);    // below
    EXPECT_EQ(fx_clamp32(15, 0, 10), 10);   // above
    EXPECT_EQ(fx_clamp32(7, 0, 10), 7);     // inside
    EXPECT_EQ(fx_clamp32(0, 0, 10), 0);
    EXPECT_EQ(fx_clamp32(10, 0, 10), 10);
    EXPECT_EQ(fx_clamp32(INT32_MIN, INT32_MIN, INT32_MAX), INT32_MIN);
}

RC_GTEST_PROP(FxClamp32, ResultInRangeAndIdentityInside, ())
{
    const int32_t x = *tgen::i32();
    int32_t lo = *tgen::i32(), hi = *tgen::i32();
    if (lo > hi) std::swap(lo, hi);
    const int32_t r = fx_clamp32(x, lo, hi);
    RC_ASSERT(r >= lo && r <= hi);
    if (x >= lo && x <= hi) RC_ASSERT(r == x);
    if (x < lo) RC_ASSERT(r == lo);
    if (x > hi) RC_ASSERT(r == hi);
}

// ================================================================ fx_abs32

TEST(FxAbs32, IncludesIntMin)
{
    EXPECT_EQ(fx_abs32(0), 0u);
    EXPECT_EQ(fx_abs32(-1), 1u);
    EXPECT_EQ(fx_abs32(INT32_MAX), 2147483647u);
    EXPECT_EQ(fx_abs32(INT32_MIN), 2147483648u);   // no overflow
}

RC_GTEST_PROP(FxAbs32, EqualsWideAbs, ())
{
    const int32_t x = *tgen::i32();
    RC_ASSERT((uint64_t)fx_abs32(x) == (uint64_t)std::llabs((long long)x));
}

// ================================================================ fx_isqrt32

TEST(FxIsqrt32, SmallValuesAndExtremes)
{
    const uint32_t want[] = { 0, 1, 1, 1, 2, 2, 2, 2, 2, 3 };
    for (uint32_t x = 0; x < 10; x++) EXPECT_EQ(fx_isqrt32(x), want[x]) << x;
    EXPECT_EQ(fx_isqrt32(0xFFFFFFFFu), 65535u);
    EXPECT_EQ(fx_isqrt32(65535u * 65535u), 65535u);
    EXPECT_EQ(fx_isqrt32(65535u * 65535u - 1u), 65534u);
    EXPECT_EQ(fx_isqrt32(1u << 30), 1u << 15);       // first "bit" needs no reduction
}

RC_GTEST_PROP(FxIsqrt32, IsFloorSqrt, ())
{
    const uint32_t x = *tgen::u32();
    const uint64_t r = fx_isqrt32(x);
    RC_ASSERT(r * r <= x);
    RC_ASSERT((r + 1) * (r + 1) > x);
}

RC_GTEST_PROP(FxIsqrt32, PerfectSquaresExact, ())
{
    const uint32_t r = *rc::gen::inRange<uint32_t>(0, 65536);
    RC_ASSERT(fx_isqrt32(r * r) == r);
}

// ================================================================ fx_isqrt64

TEST(FxIsqrt64, Extremes)
{
    EXPECT_EQ(fx_isqrt64(0), 0u);
    EXPECT_EQ(fx_isqrt64(1), 1u);
    EXPECT_EQ(fx_isqrt64(UINT64_MAX), 0xFFFFFFFFu);
    EXPECT_EQ(fx_isqrt64(1ull << 62), 1u << 31);
    EXPECT_EQ(fx_isqrt64(0xFFFFFFFFull * 0xFFFFFFFFull), 0xFFFFFFFFu);
}

RC_GTEST_PROP(FxIsqrt64, IsFloorSqrt, ())
{
    const uint64_t x = ((uint64_t)*tgen::u32() << 32) | *tgen::u32();
    const unsigned __int128 r = fx_isqrt64(x);
    RC_ASSERT(r * r <= x);
    RC_ASSERT((r + 1) * (r + 1) > x);
}

RC_GTEST_PROP(FxIsqrt64, AgreesWithIsqrt32On32BitInputs, ())
{
    const uint32_t x = *tgen::u32();
    RC_ASSERT(fx_isqrt64(x) == fx_isqrt32(x));
}

// ================================================================ fx_log2_q16

TEST(FxLog2Q16, ZeroAndOneAreZero)
{
    EXPECT_EQ(fx_log2_q16(0), 0);
    EXPECT_EQ(fx_log2_q16(1), 0);
}

TEST(FxLog2Q16, PowersOfTwoExact)
{
    for (int32_t e = 1; e < 32; e++) EXPECT_EQ(fx_log2_q16(1u << e), e << 16) << e;
}

TEST(FxLog2Q16, BothMantissaBranches)
{
    // ipart < 30: mantissa built by a left shift.
    EXPECT_NEAR(fx_log2_q16(3u), ref::log2_q16(3u), 1.0);
    // ipart >= 30: mantissa built by a right shift (low bits dropped).
    EXPECT_NEAR(fx_log2_q16(0xC0000000u), ref::log2_q16(0xC0000000u), 1.0);
    EXPECT_NEAR(fx_log2_q16(0xFFFFFFFFu), ref::log2_q16(0xFFFFFFFFu), 1.0);
}

RC_GTEST_PROP(FxLog2Q16, WithinOneLsbOfLog2, ())
{
    const uint32_t x = *tgen::u32_log();
    const double err = fx_log2_q16(x) - ref::log2_q16(x);
    // Each squaring step truncates, so the result is never above the true
    // value. The truncations add up to just over one Q16 step at worst (a
    // dense scan of all x found -1.0001), so allow 1.01.
    RC_ASSERT(err <= 0.0 + 1e-9);
    RC_ASSERT(err > -1.01);
}

RC_GTEST_PROP(FxLog2Q16, Monotone, ())
{
    uint32_t a = *tgen::u32_log(), b = *tgen::u32_log();
    if (a > b) std::swap(a, b);
    RC_ASSERT(fx_log2_q16(a) <= fx_log2_q16(b));
}

RC_GTEST_PROP(FxLog2Q16, DoublingAddsExactlyOne, ())
{
    const uint32_t x = *rc::gen::inRange<uint32_t>(2, 0x80000000u);
    RC_ASSERT(fx_log2_q16(2u * x) == fx_log2_q16(x) + 65536);
}

// ================================================================ fx_median_u32

TEST(FxMedianU32, OddEvenSingle)
{
    uint32_t a[] = { 5, 1, 9, 3, 7 };
    EXPECT_EQ(fx_median_u32(a, 5), 5u);
    uint32_t b[] = { 8, 2, 6, 4 };
    EXPECT_EQ(fx_median_u32(b, 4), 5u);
    uint32_t c[] = { 42 };
    EXPECT_EQ(fx_median_u32(c, 1), 42u);
}

TEST(FxMedianU32, EvenMeanRoundsDownWithoutOverflow)
{
    uint32_t a[] = { 0xFFFFFFFFu, 0xFFFFFFFFu };
    EXPECT_EQ(fx_median_u32(a, 2), 0xFFFFFFFFu);
    uint32_t b[] = { 0xFFFFFFFFu, 0xFFFFFFFEu };
    EXPECT_EQ(fx_median_u32(b, 2), 0xFFFFFFFEu);   // floor
    uint32_t c[] = { 3, 4 };
    EXPECT_EQ(fx_median_u32(c, 2), 3u);
    uint32_t d[] = { 3, 5 };
    EXPECT_EQ(fx_median_u32(d, 2), 4u);           // both odd: the carry term
}

TEST(FxMedianU32, SortsInPlace)
{
    uint32_t a[] = { 9, 8, 7, 6, 5, 4, 3, 2, 1 };   // worst case for insertion sort
    fx_median_u32(a, 9);
    for (uint32_t i = 0; i < 9; i++) EXPECT_EQ(a[i], i + 1u);
}

RC_GTEST_PROP(FxMedianU32, MatchesReferenceAndSortsPermutation, ())
{
    const uint32_t n = *rc::gen::inRange<uint32_t>(1, 40);
    auto v = *rc::gen::container<std::vector<uint32_t>>(n, tgen::u32());
    auto buf = v;
    const uint32_t m = fx_median_u32(buf.data(), n);
    RC_ASSERT(m == ref::median(v));
    RC_ASSERT(std::is_sorted(buf.begin(), buf.end()));
    RC_ASSERT(std::is_permutation(buf.begin(), buf.end(), v.begin()));
}

RC_GTEST_PROP(FxMedianU32, BoundedByMinAndMax, ())
{
    const uint32_t n = *rc::gen::inRange<uint32_t>(1, 16);
    auto v = *rc::gen::container<std::vector<uint32_t>>(n, tgen::u32());
    auto buf = v;
    const uint32_t m = fx_median_u32(buf.data(), n);
    RC_ASSERT(m >= *std::min_element(v.begin(), v.end()));
    RC_ASSERT(m <= *std::max_element(v.begin(), v.end()));
}
