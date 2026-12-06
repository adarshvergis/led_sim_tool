// test_spectrum.cpp - src/dsp/spectrum.c (stage compute1DSpectrum).
#include <complex>

#include "test_util.h"
#include "wb.h"

namespace {

// A spectrum_t with real configure-time tables for N = 2^log2n.
std::unique_ptr<spectrum_t> make_spectrum(uint32_t log2n)
{
    auto sp = std::make_unique<spectrum_t>();
    std::memset(sp.get(), 0x3C, sizeof(*sp));
    wb_cfg_design_spectrum(sp.get(), 1u << log2n);
    spectrum_init(sp.get(), log2n);
    return sp;
}

// |X[k]| / N in q31 units, with the same Q15 window, in double precision.
std::vector<double> ref_mag(const spectrum_t &sp, const std::vector<q31_t> &x)
{
    const uint32_t n = sp.n;
    std::vector<double> out(n / 2 + 1);
    for (uint32_t k = 0; k <= n / 2; k++) {
        std::complex<double> acc = 0;
        for (uint32_t i = 0; i < n; i++) {
            const double a = -2.0 * ref::kPi * (double)((uint64_t)k * i % n) / n;
            acc += (double)x[i] * (sp.window[i] / 32768.0) * std::polar(1.0, a);
        }
        out[k] = std::abs(acc) / n;
    }
    return out;
}

std::vector<uint32_t> run(spectrum_t &sp, const std::vector<q31_t> &x)
{
    std::vector<uint32_t> mag(sp.n / 2 + 1 + 4, 0xDEADBEEFu);   // + canaries
    spectrum_process(&sp, x.data(), mag.data());
    for (size_t i = sp.n / 2 + 1; i < mag.size(); i++) EXPECT_EQ(mag[i], 0xDEADBEEFu);
    mag.resize(sp.n / 2 + 1);
    return mag;
}

std::vector<q31_t> sine(uint32_t n, double bin, double amp)
{
    std::vector<q31_t> x(n);
    for (uint32_t i = 0; i < n; i++)
        x[i] = pipeline_mic_quantise((int32_t)std::lround(amp * 2147483647.0 *
                                                          std::sin(2.0 * ref::kPi * bin * i / n)));
    return x;
}

// The output is an integer in q31 units, made by two floors (isqrt, then a
// right shift), so each bin may legitimately read up to 2 units low. Quiet
// signals have bins of only a few hundred units, where that resolution
// dominates. snr_db() measures the error left after that allowance.
constexpr double kOutputQuantum = 2.0;

double snr_db(const std::vector<uint32_t> &got, const std::vector<double> &want)
{
    double sig = 0, err = 0;
    for (size_t k = 0; k < got.size(); k++) {
        const double e = std::max(0.0, std::fabs(got[k] - want[k]) - kOutputQuantum);
        sig += want[k] * want[k];
        err += e * e;
    }
    return 10.0 * std::log10(sig / (err + 1e-30));
}

} // namespace

// ================================================================ spectrum_init

TEST(SpectrumInit, SetsSizeAndClearsDiagnostics)
{
    auto sp = std::make_unique<spectrum_t>();
    std::memset(sp.get(), 0x7F, sizeof(*sp));
    spectrum_init(sp.get(), 9);
    EXPECT_EQ(sp->log2n, 9u);
    EXPECT_EQ(sp->n, 512u);
    EXPECT_EQ(sp->last_norm_shift, 0);
    EXPECT_EQ(sp->last_fft_shift, 0);
}

RC_GTEST_PROP(SpectrumInit, NIsTwoToTheLog2n, ())
{
    const uint32_t log2n = *rc::gen::inRange<uint32_t>(0, FFT_MAX_LOG2N + 1);
    spectrum_t sp;
    spectrum_init(&sp, log2n);
    RC_ASSERT(sp.n == (1u << log2n));
    RC_ASSERT(sp.log2n == log2n);
}

// ================================================================ spectrum_process

TEST(SpectrumProcess, FullScaleSineReadsTwoToThe29)
{
    for (uint32_t log2n = 6; log2n <= 11; log2n++) {
        auto sp = make_spectrum(log2n);
        const uint32_t bin = sp->n / 8u;
        const auto mag = run(*sp, sine(sp->n, bin, 0.9));
        const double ratio = mag[bin] / (0.9 * 0.25 * 2147483648.0);
        EXPECT_NEAR(ratio, 1.0, 0.05) << "N=" << sp->n;
        EXPECT_LT(mag[bin + 4], mag[bin] / 100u) << "leakage, N=" << sp->n;
    }
}

TEST(SpectrumProcess, SilenceIsZeroAndNormShiftClampsAt23)
{
    auto sp = make_spectrum(9);
    const auto mag = run(*sp, std::vector<q31_t>(512, 0));
    for (uint32_t m : mag) EXPECT_EQ(m, 0u);
    EXPECT_EQ(sp->last_norm_shift, 23);      // clz(0) - 1 = 31, clamped
    EXPECT_EQ(sp->last_fft_shift, 0);
}

TEST(SpectrumProcess, IntMinSampleGivesShiftZero)
{
    auto sp = make_spectrum(6);
    std::vector<q31_t> x(64, 0);
    x[10] = INT32_MIN;                       // |x| = 2^31: clz - 1 = -1, raised to 0
    run(*sp, x);
    EXPECT_EQ(sp->last_norm_shift, 0);
}

TEST(SpectrumProcess, TinySignalUsesLeftShiftPath)
{
    // One 24-bit LSB (256 in q31): s = 22 > 16, so the sample is scaled up.
    auto sp = make_spectrum(7);
    const auto x = sine(128, 4, 256.0 / 2147483647.0 * 1.0001);
    const auto mag = run(*sp, x);
    EXPECT_GT(sp->last_norm_shift, 16);
    EXPECT_GT(snr_db(mag, ref_mag(*sp, x)), 30.0);
}

TEST(SpectrumProcess, SaturatesWhenOutputShiftExceeds16)
{
    // N = 2 and full scale: window {0, 1}, FFT shift 2, out_shift = 2+16-0-1 = 17.
    auto sp = make_spectrum(1);
    const std::vector<q31_t> x = { 0, 0x7FFFFF00 };
    const auto mag = run(*sp, x);
    EXPECT_EQ(sp->last_norm_shift, 0);
    EXPECT_EQ(sp->last_fft_shift, 2);
    EXPECT_EQ(mag[0], 0xFFFFFFFFu);
    EXPECT_EQ(mag[1], 0xFFFFFFFFu);
}

RC_GTEST_PROP(SpectrumProcess, MatchesWindowedDft, ())
{
    const uint32_t log2n = *rc::gen::inRange<uint32_t>(6, FFT_MAX_LOG2N + 1);
    auto sp = make_spectrum(log2n);
    // Random amplitude from 1 LSB to full scale, noise plus a tone.
    const double amp = std::ldexp(1.0, -*rc::gen::inRange<int>(0, 23));
    const double bin = *rc::gen::inRange<int>(1, (int)sp->n / 2);
    uint32_t lcg = *tgen::u32();
    std::vector<q31_t> x(sp->n);
    for (uint32_t i = 0; i < sp->n; i++) {
        lcg = lcg * 1664525u + 1013904223u;
        const double v = 0.5 * std::sin(2.0 * ref::kPi * bin * i / sp->n) +
                         0.4 * ((double)(int32_t)lcg / 2147483648.0);
        x[i] = pipeline_mic_quantise((int32_t)std::lround(amp * v * 2147483647.0));
    }
    RC_PRE(std::any_of(x.begin(), x.end(), [](q31_t s) { return s != 0; }));
    const auto mag = run(*sp, x);
    RC_ASSERT(snr_db(mag, ref_mag(*sp, x)) > 40.0);
    RC_ASSERT(sp->last_norm_shift >= 0 && sp->last_norm_shift <= 23);
}

// Doubling the input leaves the Q15 work buffer unchanged (the block
// exponent drops by one), so every bin exactly doubles, give or take the
// bit a right shift would have dropped.
RC_GTEST_PROP(SpectrumProcess, DoublingInputDoublesEveryBin, ())
{
    const uint32_t log2n = *rc::gen::inRange<uint32_t>(6, FFT_MAX_LOG2N + 1);
    auto sp = make_spectrum(log2n);
    const int shift = *rc::gen::inRange<int>(1, 23);   // x peak below 2^30
    uint32_t lcg = *tgen::u32();
    std::vector<q31_t> x(sp->n), x2(sp->n);
    for (uint32_t i = 0; i < sp->n; i++) {
        lcg = lcg * 1664525u + 1013904223u;
        x[i] = pipeline_mic_quantise((int32_t)lcg >> shift);
        x2[i] = x[i] * 2;
    }
    RC_PRE(std::any_of(x.begin(), x.end(), [](q31_t s) { return s != 0; }));
    const auto m1 = run(*sp, x);
    const int32_t s1 = sp->last_norm_shift, e1 = sp->last_fft_shift;
    const auto m2 = run(*sp, x2);
    RC_PRE(s1 >= 1);
    RC_ASSERT(sp->last_norm_shift == s1 - 1);
    RC_ASSERT(sp->last_fft_shift == e1);
    RC_PRE(e1 + 16 - (s1 - 1) - (int32_t)log2n <= 16);  // no saturation
    for (size_t k = 0; k < m1.size(); k++) {
        RC_ASSERT((uint64_t)m2[k] >= 2ull * m1[k]);
        RC_ASSERT((uint64_t)m2[k] <= 2ull * m1[k] + 1u);
    }
}

RC_GTEST_PROP(SpectrumProcess, NegatingInputGivesSameMagnitude, ())
{
    const uint32_t log2n = *rc::gen::inRange<uint32_t>(6, FFT_MAX_LOG2N + 1);
    auto sp = make_spectrum(log2n);
    uint32_t lcg = *tgen::u32();
    std::vector<q31_t> x(sp->n), neg(sp->n);
    for (uint32_t i = 0; i < sp->n; i++) {
        lcg = lcg * 1664525u + 1013904223u;
        x[i] = pipeline_mic_quantise((int32_t)lcg >> 1);   // no INT32_MIN
        neg[i] = -x[i];
    }
    const auto a = run(*sp, x);
    const auto b = run(*sp, neg);
    // The shifts truncate towards -inf, so -x is not bit-exact; allow 1%.
    for (size_t k = 0; k < a.size(); k++)
        RC_ASSERT(std::fabs((double)a[k] - (double)b[k]) <= 0.01 * *std::max_element(a.begin(), a.end()) + 4.0);
}
