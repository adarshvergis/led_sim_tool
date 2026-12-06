// test_fft_q15.cpp - src/dsp/fft_q15.c: white-box and property tests.
#include <complex>

#include "test_util.h"
#include "wb.h"

namespace {

// Twiddles for N = 2^log2n, made by the real design code.
std::vector<cq15_t> twiddles(uint32_t log2n)
{
    auto sp = std::make_unique<spectrum_t>();
    wb_cfg_design_spectrum(sp.get(), 1u << log2n);
    return std::vector<cq15_t>(sp->twiddle, sp->twiddle + (1u << log2n) / 2u);
}

std::vector<std::complex<double>> dft(const std::vector<cq15_t> &x)
{
    const size_t n = x.size();
    std::vector<std::complex<double>> out(n);
    for (size_t k = 0; k < n; k++) {
        std::complex<double> acc = 0;
        for (size_t i = 0; i < n; i++) {
            const double a = -2.0 * ref::kPi * (double)((k * i) % n) / (double)n;
            acc += std::complex<double>(x[i].re, x[i].im) * std::polar(1.0, a);
        }
        out[k] = acc;
    }
    return out;
}

// SNR of the FFT result (scaled back by 2^shift) against the exact DFT.
double fft_snr_db(std::vector<cq15_t> x, uint32_t log2n, int32_t *shift_out = nullptr)
{
    const auto want = dft(x);
    const auto tw = twiddles(log2n);
    const int32_t shift = fft_q15(x.data(), log2n, tw.data());
    if (shift_out) *shift_out = shift;
    double sig = 0, err = 0;
    for (size_t k = 0; k < x.size(); k++) {
        const std::complex<double> got(std::ldexp(x[k].re, shift), std::ldexp(x[k].im, shift));
        sig += std::norm(want[k]);
        err += std::norm(got - want[k]);
    }
    return 10.0 * std::log10(sig / (err + 1e-30));
}

} // namespace

// ================================================================ bit_reverse

TEST(FftBitReverse, KnownValues)
{
    EXPECT_EQ(wb_fft_bit_reverse(0, 0), 0u);      // no bits: loop body never runs
    EXPECT_EQ(wb_fft_bit_reverse(1, 3), 4u);
    EXPECT_EQ(wb_fft_bit_reverse(6, 3), 3u);
    EXPECT_EQ(wb_fft_bit_reverse(1, 11), 1024u);
    EXPECT_EQ(wb_fft_bit_reverse(0x7FF, 11), 0x7FFu);
}

RC_GTEST_PROP(FftBitReverse, InvolutionWithinRange, ())
{
    const uint32_t bits = *rc::gen::inRange<uint32_t>(1, 32);
    const uint32_t v = *tgen::u32() & ((1u << bits) - 1u);
    const uint32_t r = wb_fft_bit_reverse(v, bits);
    RC_ASSERT(r < (1ull << bits));
    RC_ASSERT(wb_fft_bit_reverse(r, bits) == v);
    for (uint32_t b = 0; b < bits; b++)
        RC_ASSERT(((v >> b) & 1u) == ((r >> (bits - 1u - b)) & 1u));
}

// ================================================================ max_abs

TEST(FftMaxAbs, ConsidersBothPartsAndIntMin)
{
    EXPECT_EQ(wb_fft_max_abs(nullptr, 0), 0u);
    cq15_t x[] = { { 3, -4 }, { -2, 1 } };
    EXPECT_EQ(wb_fft_max_abs(x, 2), 4u);                 // from an imaginary part
    cq15_t y[] = { { 5, 1 }, { -32768, 0 } };
    EXPECT_EQ(wb_fft_max_abs(y, 2), 32768u);             // |INT16_MIN|
}

RC_GTEST_PROP(FftMaxAbs, EqualsReference, (std::vector<int16_t> re, std::vector<int16_t> im))
{
    const size_t n = std::min(re.size(), im.size());
    std::vector<cq15_t> x(n);
    uint32_t want = 0;
    for (size_t i = 0; i < n; i++) {
        x[i] = { re[i], im[i] };
        want = std::max<uint32_t>(want, (uint32_t)std::abs((int)re[i]));
        want = std::max<uint32_t>(want, (uint32_t)std::abs((int)im[i]));
    }
    RC_ASSERT(wb_fft_max_abs(x.data(), (uint32_t)n) == want);
}

// ================================================================ fft_q15

TEST(FftQ15, ZeroInputStaysZeroWithoutShift)
{
    std::vector<cq15_t> x(64, cq15_t{ 0, 0 });
    const auto tw = twiddles(6);
    EXPECT_EQ(fft_q15(x.data(), 6, tw.data()), 0);
    for (const auto &c : x) EXPECT_TRUE(c.re == 0 && c.im == 0);
}

TEST(FftQ15, SizeTwoButterflyIsExact)
{
    cq15_t x[] = { { 1000, 0 }, { 200, 0 } };    // below the safe bound: no scaling
    const auto tw = twiddles(1);
    EXPECT_EQ(fft_q15(x, 1, tw.data()), 0);
    EXPECT_EQ(x[0].re, 1200);
    EXPECT_EQ(x[1].re, 800);
    EXPECT_EQ(x[0].im, 0);
    EXPECT_EQ(x[1].im, 0);
}

TEST(FftQ15, ImpulseGivesFlatSpectrum)
{
    std::vector<cq15_t> x(256, cq15_t{ 0, 0 });
    x[0].re = 8000;
    const auto tw = twiddles(8);
    const int32_t shift = fft_q15(x.data(), 8, tw.data());
    for (const auto &c : x) {
        EXPECT_NEAR(std::ldexp(c.re, shift), 8000.0, std::ldexp(2.0, shift));
        EXPECT_NEAR(std::ldexp(c.im, shift), 0.0, std::ldexp(2.0, shift));
    }
}

TEST(FftQ15, DcGoesToBinZeroOnly)
{
    std::vector<cq15_t> x(128, cq15_t{ 100, 0 });
    const auto tw = twiddles(7);
    const int32_t shift = fft_q15(x.data(), 7, tw.data());
    EXPECT_NEAR(std::ldexp(x[0].re, shift), 12800.0, std::ldexp(1.0, shift));
    for (size_t k = 1; k < x.size(); k++) {
        EXPECT_LE(std::abs(x[k].re), 1);
        EXPECT_LE(std::abs(x[k].im), 1);
    }
}

TEST(FftQ15, LargeInputIsScaledFirst)
{
    // Peak 32767 > FFT_SAFE_MAX: the first stage must shift before the
    // butterflies, and the result is still accurate.
    std::vector<cq15_t> x(64);
    for (size_t i = 0; i < x.size(); i++) x[i] = { (int16_t)((i & 1) ? 32767 : -32768), 0 };
    int32_t shift = 0;
    EXPECT_GT(fft_snr_db(x, 6, &shift), 60.0);
    EXPECT_GE(shift, 2);
}

TEST(FftQ15, SnrAboveSixtyDbForEverySize)
{
    for (uint32_t log2n = 1; log2n <= FFT_MAX_LOG2N; log2n++) {
        std::vector<cq15_t> x(1u << log2n);
        uint32_t s = 12345u;
        for (auto &c : x) {
            s = s * 1664525u + 1013904223u;
            c = { (int16_t)((int32_t)(s >> 16) % 16000 - 8000), 0 };
        }
        EXPECT_GT(fft_snr_db(x, log2n), 60.0) << "N=" << (1u << log2n);
    }
}

RC_GTEST_PROP(FftQ15, MatchesDoubleDftWithin40dB, ())
{
    const uint32_t log2n = *rc::gen::inRange<uint32_t>(1, FFT_MAX_LOG2N + 1);
    const uint32_t n = 1u << log2n;
    // Random amplitude from small to full scale, complex input.
    const int32_t amp = *rc::gen::inRange<int32_t>(256, 32768);
    const auto re = *rc::gen::container<std::vector<int32_t>>(n, rc::gen::inRange<int32_t>(-amp, amp));
    const auto im = *rc::gen::container<std::vector<int32_t>>(n, rc::gen::inRange<int32_t>(-amp, amp));
    std::vector<cq15_t> x(n);
    for (uint32_t i = 0; i < n; i++) x[i] = { (int16_t)re[i], (int16_t)im[i] };
    RC_ASSERT(fft_snr_db(x, log2n) > 40.0);
}

RC_GTEST_PROP(FftQ15, ShiftIsBoundedAndOutputNeverSaturates, ())
{
    const uint32_t log2n = *rc::gen::inRange<uint32_t>(1, FFT_MAX_LOG2N + 1);
    const uint32_t n = 1u << log2n;
    auto x = *rc::gen::container<std::vector<cq15_t>>(
        n, rc::gen::build<cq15_t>(rc::gen::set(&cq15_t::re, rc::gen::arbitrary<int16_t>()),
                                  rc::gen::set(&cq15_t::im, rc::gen::arbitrary<int16_t>())));
    const auto tw = twiddles(log2n);
    const int32_t shift = fft_q15(x.data(), log2n, tw.data());
    // At most 2 bits per stage (peak 32768 -> <= 13500 needs 2; a butterfly
    // grows by < 2.42x, which also needs <= 2).
    RC_ASSERT(shift >= 0);
    RC_ASSERT(shift <= 2 * (int32_t)log2n);
    // The conditional scaling must keep every butterfly inside int16, so the
    // saturating store never clips (no value pinned at the rails).
    for (const auto &c : x) {
        RC_ASSERT(c.re > -32768 && c.re < 32767);
        RC_ASSERT(c.im > -32768 && c.im < 32767);
    }
}

// For real input, X[N-k] = conj(X[k]). The mirrored bins come out of
// different butterflies, so they carry independent rounding errors, and an
// early rounding is amplified by later unscaled stages: no fixed LSB bound
// holds. The asymmetry is instead bounded like the accuracy itself: its
// energy is at least 40 dB below the spectrum's. The input is block
// normalised (peak 2^13..2^15), as spectrum_process() feeds it; dense or
// sparse.
RC_GTEST_PROP(FftQ15, RealInputIsConjugateSymmetric, ())
{
    const uint32_t log2n = *rc::gen::inRange<uint32_t>(2, FFT_MAX_LOG2N + 1);
    const uint32_t n = 1u << log2n;
    const int32_t peak = *rc::gen::inRange<int32_t>(1 << 13, 1 << 15);
    const uint32_t density = *rc::gen::element<uint32_t>(1u, 4u, 64u, 256u);   // in 256ths
    uint32_t lcg = *tgen::u32();
    std::vector<cq15_t> x(n, cq15_t{ 0, 0 });
    for (uint32_t i = 0; i < n; i++) {
        lcg = lcg * 1664525u + 1013904223u;
        // Signed, zero-mean values in (-peak, peak).
        if ((lcg >> 24) < density) x[i].re = (int16_t)((int32_t)((lcg >> 8) & 0xFFFFu) - 32768) * peak / 32768;
    }
    x[*rc::gen::inRange<uint32_t>(0, n)].re = (int16_t)(*rc::gen::element(1, -1) * (peak - 1));
    const auto tw = twiddles(log2n);
    fft_q15(x.data(), log2n, tw.data());
    double sig = 0, asym = 0;
    for (uint32_t k = 1; k < n; k++) {
        sig += (double)x[k].re * x[k].re + (double)x[k].im * x[k].im;
        const double dr = x[n - k].re - x[k].re, di = x[n - k].im + x[k].im;
        asym += dr * dr + di * di;
    }
    RC_ASSERT(10.0 * std::log10(sig / (asym + 1e-30)) > 40.0);
}
