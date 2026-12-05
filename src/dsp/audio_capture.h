/*
 * audio_capture.h - stage "audioCapture": continuous capture and hop framing.
 *
 * Input:  a continuous stream of q31 samples (INMP441: 24 data bits,
 *         left-aligned in a 32-bit slot, low 8 bits zero).
 * Output: a frame of the latest N samples, emitted every M (hop) new samples.
 *
 * On hardware the stream arrives by I2S DMA; here each sample is pushed one
 * by one from the audio thread's ring buffer.
 */
#ifndef AUDIO_CAPTURE_H
#define AUDIO_CAPTURE_H

#include "fixmath.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AC_MAX_N 2048u

typedef struct {
    q31_t    ring[AC_MAX_N];
    uint32_t n;          /* frame length N */
    uint32_t hop;        /* hop size M */
    uint32_t wr;         /* next write index */
    uint32_t filled;     /* samples stored, saturates at n */
    uint32_t since;      /* samples since the last emitted frame */
} audio_capture_t;

/* Hop size from N and overlap in percent: M = max(1, round(N*(100-ov)/100)). */
uint32_t audio_capture_hop(uint32_t n, uint32_t overlap_pct);

void audio_capture_init(audio_capture_t *ac, uint32_t n, uint32_t hop);

/* Push one sample. Returns 1 when a new frame is ready. */
int audio_capture_push(audio_capture_t *ac, q31_t s);

/* Copy the latest N samples, oldest first. */
void audio_capture_frame(const audio_capture_t *ac, q31_t *out);

#ifdef __cplusplus
}
#endif

#endif
