/*
 * test_dsp.c - headless unit tests for the DSP core.
 *
 * Test code may use double precision to build references; the code under
 * test (src/dsp) is integer only.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pipeline.h"

static int g_checks, g_fail;

#define CHECK(cond, ...)                                               \
    do {                                                               \
        g_checks++;                                                    \
        if (!(cond)) {                                                 \
            g_fail++;                                                  \
            printf("  FAIL %s:%d: ", __FILE__, __LINE__);              \
            printf(__VA_ARGS__);                                       \
            printf("\n");                                              \
        }                                                              \
    } while (0)

#define PI_D 3.14159265358979323846

static uint32_t rng_state = 12345u;
static uint32_t rng(void)
{
    rng_state = rng_state * 1664525u + 1013904223u;
    return rng_state;
}

static pipeline_t *new_pipeline(const pipeline_params_t *p)
{
    pipeline_t *pl = (pipeline_t *)malloc(sizeof(pipeline_t));
    pipeline_configure(pl, p);
    return pl;
}

/* ------------------------------------------------------------------ */

static void test_fixmath(void)
{
    printf("fixmath\n");
    for (uint32_t i = 0; i < 2000; i++) {
        uint32_t x = rng();
        uint32_t r = fx_isqrt32(x);
        CHECK((uint64_t)r * r <= x && (uint64_t)(r + 1) * (r + 1) > x, "isqrt32(%u)=%u", x, r);
        uint64_t y = ((uint64_t)rng() << 32) | rng();
        uint64_t r2 = fx_isqrt64(y);
        CHECK(r2 * r2 <= y, "isqrt64 low");
    }
    for (uint32_t i = 0; i < 2000; i++) {
        uint32_t x = (rng() >> (rng() % 31)) | 2u;
        double ref = log2((double)x) * 65536.0;
        int32_t got = fx_log2_q16(x);
        CHECK(fabs(got - ref) <= 2.0, "log2_q16(%u)=%d ref=%.1f", x, got, ref);
    }
    CHECK(fx_log2_q16(0) == 0 && fx_log2_q16(1) == 0, "log2 of 0/1");
}

static void test_median(void)
{
    printf("median\n");
    uint32_t a[] = { 5, 1, 9, 3, 7 };
    CHECK(fx_median_u32(a, 5) == 5, "odd median");
    uint32_t b[] = { 8, 2, 6, 4 };
    CHECK(fx_median_u32(b, 4) == 5, "even median (4+6)/2");
    uint32_t c[] = { 0xFFFFFFFFu, 0xFFFFFFFFu };
    CHECK(fx_median_u32(c, 2) == 0xFFFFFFFFu, "even median no overflow");
    uint32_t d[] = { 42 };
    CHECK(fx_median_u32(d, 1) == 42, "single");

    /* HPSS warm-up: with fewer than Lt frames, H is the median of what has
     * arrived. */
    static hpss_t h;
    hpss_init(&h, 3, 5, 3);
    uint32_t in[3], H[3], P[3];
    uint32_t seq[] = { 10, 30, 20, 50, 40, 0, 0 };
    uint32_t expect[] = { 10, 20, 20, 25, 30, 30, 20 };
    for (int t = 0; t < 7; t++) {
        in[0] = in[1] = in[2] = seq[t];
        hpss_process(&h, in, H, P);
        CHECK(H[1] == expect[t], "harmonic warm-up t=%d got %u want %u", t, H[1], expect[t]);
    }
    /* Vertical window shrinks at edges: bands {1, 100, 2}, Lf=3. */
    hpss_init(&h, 3, 2, 3);
    in[0] = 1; in[1] = 100; in[2] = 2;
    hpss_process(&h, in, H, P);
    CHECK(P[0] == 50 && P[1] == 2 && P[2] == 51, "percussive edges %u %u %u", P[0], P[1], P[2]);
}

static void test_hop(void)
{
    printf("audioCapture hop framing\n");
    CHECK(audio_capture_hop(512, 0) == 512, "ov 0");
    CHECK(audio_capture_hop(512, 50) == 256, "ov 50");
    CHECK(audio_capture_hop(512, 75) == 128, "ov 75");
    CHECK(audio_capture_hop(512, 100) == 1, "ov 100 clamps to 1");
    CHECK(audio_capture_hop(64, 99) == 1, "ov 99 small N");

    static audio_capture_t ac;
    uint32_t ovs[] = { 0, 50, 75, 100 };
    for (uint32_t o = 0; o < 4; o++) {
        uint32_t hop = audio_capture_hop(256, ovs[o]);
        audio_capture_init(&ac, 256, hop);
        uint32_t frames = 0, total = 256 + hop * 10;
        for (uint32_t i = 0; i < total; i++) frames += (uint32_t)audio_capture_push(&ac, (q31_t)i);
        CHECK(frames == 11, "ov %u: frames %u", ovs[o], frames);
        q31_t f[256];
        audio_capture_frame(&ac, f);
        CHECK(f[255] == (q31_t)(total - 1) && f[0] == (q31_t)(total - 256), "frame order ov %u", ovs[o]);
    }
}

static void test_fft(void)
{
    printf("FFT accuracy vs double DFT\n");
    pipeline_params_t p;
    pipeline_params_default(&p);
    for (uint32_t log2n = 6; log2n <= 11; log2n++) {
        p.n = 1u << log2n;
        pipeline_t *pl = new_pipeline(&p);
        const uint32_t n = p.n;
        cq15_t *x = (cq15_t *)malloc(n * sizeof(cq15_t));
        double *ref_re = (double *)malloc(n * sizeof(double));
        double *ref_im = (double *)malloc(n * sizeof(double));
        for (uint32_t i = 0; i < n; i++) {
            x[i].re = (int16_t)((int32_t)(rng() % 16001u) - 8000);
            x[i].im = 0;
        }
        for (uint32_t k = 0; k < n; k++) {
            double re = 0, im = 0;
            for (uint32_t i = 0; i < n; i++) {
                double a = -2.0 * PI_D * (double)((uint64_t)k * i % n) / n;
                re += x[i].re * cos(a);
                im += x[i].re * sin(a);
            }
            ref_re[k] = re;
            ref_im[k] = im;
        }
        int32_t sh = fft_q15(x, log2n, pl->spec.twiddle);
        double sig = 0, err = 0;
        for (uint32_t k = 0; k < n; k++) {
            double gr = ldexp(x[k].re, sh), gi = ldexp(x[k].im, sh);
            sig += ref_re[k] * ref_re[k] + ref_im[k] * ref_im[k];
            err += (gr - ref_re[k]) * (gr - ref_re[k]) + (gi - ref_im[k]) * (gi - ref_im[k]);
        }
        double snr = 10.0 * log10(sig / (err + 1e-30));
        printf("  N=%4u shift=%2d SNR=%.1f dB\n", n, sh, snr);
        CHECK(snr > 40.0, "FFT N=%u SNR %.1f dB", n, snr);
        free(x); free(ref_re); free(ref_im); free(pl);
    }
}

static void test_spectrum_scale(void)
{
    printf("spectrum scale\n");
    pipeline_params_t p;
    pipeline_params_default(&p);
    uint32_t ns[] = { 64, 512, 2048 };
    for (int t = 0; t < 3; t++) {
        p.n = ns[t];
        pipeline_t *pl = new_pipeline(&p);
        uint32_t bin = p.n / 8u;
        for (uint32_t i = 0; i < p.n; i++) {
            double v = 0.9 * sin(2.0 * PI_D * bin * i / p.n) * 2147483647.0;
            pl->frame[i] = pipeline_mic_quantise((int32_t)lround(v));
        }
        spectrum_process(&pl->spec, pl->frame, pl->mag);
        double expect = 0.9 * 0.25 * 2147483648.0;     /* A * 0.5 (Hann) * 0.5 (one-sided) */
        double ratio = pl->mag[bin] / expect;
        printf("  N=%4u mag[bin]=%u ratio=%.3f\n", p.n, pl->mag[bin], ratio);
        CHECK(ratio > 0.95 && ratio < 1.05, "full-scale sine N=%u ratio %.3f", p.n, ratio);
        CHECK(pl->mag[bin + 4] < pl->mag[bin] / 100u, "leakage N=%u", p.n);
        free(pl);
    }
}

static void test_bands(void)
{
    printf("logStage band coverage\n");
    static const uint32_t ks[] = { 4, 8, 16, 24, 32, 48 };
    pipeline_params_t p;
    pipeline_params_default(&p);
    for (uint32_t log2n = 6; log2n <= 11; log2n++) {
        for (int ki = 0; ki < 6; ki++) {
            p.n = 1u << log2n;
            p.k = ks[ki];
            pipeline_t *pl = new_pipeline(&p);
            const log_bands_t *lb = &pl->lb;
            int ok = lb->lo[0] == 1 && lb->hi[lb->k - 1] == p.n / 2u;
            for (uint32_t b = 0; b < lb->k; b++) {
                ok &= lb->hi[b] >= lb->lo[b];
                if (b > 0) {
                    /* contiguous: either the next bin, or the same bin shared */
                    ok &= (lb->lo[b] == lb->hi[b - 1] + 1u) ||
                          (lb->lo[b] == lb->lo[b - 1] && lb->hi[b - 1] == lb->lo[b - 1]);
                }
            }
            CHECK(ok, "bands N=%u K=%u", p.n, p.k);
            free(pl);
        }
    }
}

/* Feed n samples from a generator through the pipeline. */
typedef double (*gen_fn)(uint32_t i, uint32_t fs);

static double gen_tone(uint32_t i, uint32_t fs)
{
    return 0.5 * sin(2.0 * PI_D * 1000.0 * i / fs);
}

static double gen_clicks(uint32_t i, uint32_t fs)
{
    return (i % (fs / 5u)) < 2u ? 0.8 : 0.0;   /* 5 clicks per second */
}

static void test_hpss_sanity(void)
{
    printf("HPSS sanity\n");
    pipeline_params_t p;
    pipeline_params_default(&p);
    p.agc_on = 0;

    /* Steady tone: energy goes to H, not P, in the tone's band. */
    pipeline_t *pl = new_pipeline(&p);
    for (uint32_t i = 0; i < p.sample_rate; i++)
        pipeline_push(pl, pipeline_mic_quantise((int32_t)lround(gen_tone(i, p.sample_rate) * 2147483647.0)));
    uint32_t bmax = 0;
    for (uint32_t b = 0; b < pl->k_eff; b++) if (pl->bands[b] > pl->bands[bmax]) bmax = b;
    printf("  tone band %u: H=%u P=%u\n", bmax, pl->harm[bmax], pl->perc[bmax]);
    CHECK(pl->harm[bmax] > 4u * pl->perc[bmax], "tone should be harmonic");
    free(pl);

    /* Click train: on the click frame, P dominates H across most bands. */
    pl = new_pipeline(&p);
    uint32_t p_wins = 0, checked = 0;
    for (uint32_t i = 0; i < p.sample_rate; i++) {
        int got = pipeline_push(pl, pipeline_mic_quantise((int32_t)lround(gen_clicks(i, p.sample_rate) * 2147483647.0)));
        uint32_t last_click = i - (i % (p.sample_rate / 5u));
        /* frames whose window contains a click within the newest hop */
        if (got && i > p.sample_rate / 2u && (i - last_click) < pl->hop) {
            for (uint32_t b = 0; b < pl->k_eff; b++) {
                checked++;
                if (pl->perc[b] > pl->harm[b]) p_wins++;
            }
        }
    }
    printf("  clicks: P>H in %u of %u band-frames\n", p_wins, checked);
    CHECK(checked > 0 && p_wins * 10u >= checked * 8u, "clicks should be percussive");
    free(pl);
}

static void test_agc_range(void)
{
    printf("AGC output range\n");
    int32_t as[] = { 0, -50, -10 }, bs[] = { 10, 50, 3 };
    for (int t = 0; t < 3; t++) {
        for (int on = 0; on <= 1; on++) {
            pipeline_params_t p;
            pipeline_params_default(&p);
            p.a_tenths = as[t];
            p.b_tenths = bs[t];
            p.agc_on = (uint8_t)on;
            pipeline_t *pl = new_pipeline(&p);
            int ok = 1;
            for (int f = 0; f < 500; f++) {
                for (uint32_t b = 0; b < pl->k_eff; b++) {
                    pl->harm[b] = rng() >> (rng() % 32);
                    pl->perc[b] = rng() >> (rng() % 32);
                }
                agc_process(&pl->agc, pl->k_eff, pl->harm, pl->perc, pl->harm_n, pl->perc_n);
                for (uint32_t b = 0; b < pl->k_eff; b++) {
                    ok &= pl->harm_n[b] >= pl->agc.out_a && pl->harm_n[b] <= pl->agc.out_b;
                    ok &= pl->perc_n[b] >= pl->agc.out_a && pl->perc_n[b] <= pl->agc.out_b;
                }
            }
            CHECK(ok, "AGC range a=%d b=%d on=%d", as[t], bs[t], on);
            free(pl);
        }
    }
}

static int lit(led_rgb_t c) { return c.r + c.g + c.b > 0; }

static void test_policy_a(void)
{
    printf("Policy A layout\n");
    uint32_t counts[] = { 7, 60, 2 };
    for (int t = 0; t < 3; t++) {
        pipeline_params_t p;
        pipeline_params_default(&p);
        p.n_leds = counts[t];
        pipeline_t *pl = new_pipeline(&p);
        const uint32_t n = p.n_leds, k = pl->k_eff, nl = n / 2u;
        const q12_t lo = pl->agc.out_a, hi = pl->agc.out_b;

        /* Only the highest harmonic band is on: leftmost LED lit, centre dark,
         * right half dark. */
        for (uint32_t b = 0; b < k; b++) { pl->harm_n[b] = lo; pl->perc_n[b] = lo; }
        pl->harm_n[k - 1] = hi;
        led_render_process(&pl->lr, pl->harm_n, pl->perc_n, pl->leds);
        /* (A one-LED half sits at the centre, so it shows the bass band.) */
        int ok = 1;
        if (nl > 1) ok &= lit(pl->leds[0]) && !lit(pl->leds[nl - 1]);
        for (uint32_t j = nl; j < n; j++) ok &= !lit(pl->leds[j]);
        CHECK(ok, "harmonic high band at left edge, n=%u", n);

        /* Only the lowest percussive band is on: right-half centre LED lit,
         * right edge dark, left half dark. */
        for (uint32_t b = 0; b < k; b++) { pl->harm_n[b] = lo; pl->perc_n[b] = lo; }
        pl->perc_n[0] = hi;
        led_render_process(&pl->lr, pl->harm_n, pl->perc_n, pl->leds);
        ok = lit(pl->leds[nl]);
        if (n - nl > 1) ok &= !lit(pl->leds[n - 1]);
        for (uint32_t j = 0; j < nl; j++) ok &= !lit(pl->leds[j]);
        CHECK(ok, "percussive bass at centre, n=%u", n);
        free(pl);
    }
}

int main(void)
{
    printf("sizeof(pipeline_t) = %u bytes (worst case, N=2048, logStage off)\n",
           (unsigned)sizeof(pipeline_t));
    test_fixmath();
    test_median();
    test_hop();
    test_fft();
    test_spectrum_scale();
    test_bands();
    test_hpss_sanity();
    test_agc_range();
    test_policy_a();
    printf("\n%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
