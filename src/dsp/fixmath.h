/*
 * fixmath.h - fixed-point types and integer helpers.
 *
 * Every file in src/dsp is compiled with -mgeneral-regs-only, so any use of
 * float or double fails to compile. That mirrors the ESP32-C3 (RV32IMC, no
 * FPU). Only fixed-width integer types are used; 64-bit types are limited to
 * accumulators, which RV32 handles in two registers.
 */
#ifndef FIXMATH_H
#define FIXMATH_H

#include <stdint.h>

/* Per-frame DSP builds (src/dsp, -DDSP_NO_FLOAT) make the float keywords a
 * hard error. Float literals without the keyword (x * 0.5) are caught by the
 * Makefile's symbol check, which rejects any soft-float or libm reference. */
#if defined(DSP_NO_FLOAT) && !defined(__cplusplus)
#pragma GCC poison float double
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ILP32-style sizes, as on the C3. Windows x64 is LLP64, so int and long are
 * both 4 bytes. Pointers differ (8 vs 4) but DSP state never stores them as
 * data. */
#ifdef __cplusplus
#define FX_STATIC_ASSERT static_assert
#else
#define FX_STATIC_ASSERT _Static_assert
#endif
FX_STATIC_ASSERT(sizeof(int) == 4, "int must be 32-bit");
FX_STATIC_ASSERT(sizeof(long) == 4, "long must be 32-bit (as on RV32)");

typedef int16_t q15_t;   /* 1.15 signed fraction */
typedef int32_t q31_t;   /* 1.31 signed fraction */
typedef int16_t q12_t;   /* 4.12 signed, range +-8 */

typedef struct {
    int16_t re;
    int16_t im;
} cq15_t;

#define Q15_ONE   32767
#define Q12_ONE   4096
#define Q16_ONE   65536

/* Count leading zeros; 32 for 0. */
static inline int32_t fx_clz32(uint32_t x)
{
    return x ? (int32_t)__builtin_clz(x) : 32;
}

static inline int16_t fx_sat16(int32_t x)
{
    if (x > 32767) return 32767;
    if (x < -32768) return -32768;
    return (int16_t)x;
}

static inline int32_t fx_clamp32(int32_t x, int32_t lo, int32_t hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

/* |x| for q31 without overflow on INT32_MIN. */
static inline uint32_t fx_abs32(int32_t x)
{
    return x < 0 ? (uint32_t)0 - (uint32_t)x : (uint32_t)x;
}

/* Integer square roots (floor). */
uint32_t fx_isqrt32(uint32_t x);
uint32_t fx_isqrt64(uint64_t x);

/* log2(x) in Q16 (16 fractional bits). Returns 0 for x <= 1. */
int32_t fx_log2_q16(uint32_t x);

/* Median of n values (n >= 1). Sorts buf in place (insertion sort, intended
 * for the small windows used here: n <= 15). For even n the result is the
 * floor mean of the two middle values. */
uint32_t fx_median_u32(uint32_t *buf, uint32_t n);

#ifdef __cplusplus
}
#endif

#endif /* FIXMATH_H */
