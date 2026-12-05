/*
 * audio_capture.c - stage "audioCapture".
 */
#include "audio_capture.h"

uint32_t audio_capture_hop(uint32_t n, uint32_t overlap_pct)
{
    if (overlap_pct > 100u) overlap_pct = 100u;
    uint32_t m = (n * (100u - overlap_pct) + 50u) / 100u;
    if (m < 1u) m = 1u;
    if (m > n) m = n;
    return m;
}

void audio_capture_init(audio_capture_t *ac, uint32_t n, uint32_t hop)
{
    if (n > AC_MAX_N) n = AC_MAX_N;
    if (hop < 1u) hop = 1u;
    ac->n = n;
    ac->hop = hop;
    ac->wr = 0;
    ac->filled = 0;
    ac->since = 0;
    for (uint32_t i = 0; i < AC_MAX_N; i++) ac->ring[i] = 0;
}

int audio_capture_push(audio_capture_t *ac, q31_t s)
{
    ac->ring[ac->wr] = s;
    ac->wr = (ac->wr + 1u == ac->n) ? 0u : ac->wr + 1u;
    if (ac->filled < ac->n) ac->filled++;
    ac->since++;

    /* The first frame needs a full window; after that, one frame per hop. */
    if (ac->filled == ac->n && ac->since >= ac->hop) {
        ac->since = 0;
        return 1;
    }
    return 0;
}

void audio_capture_frame(const audio_capture_t *ac, q31_t *out)
{
    /* wr points at the oldest sample once the ring is full. */
    uint32_t idx = ac->wr;
    for (uint32_t i = 0; i < ac->n; i++) {
        out[i] = ac->ring[idx];
        idx = (idx + 1u == ac->n) ? 0u : idx + 1u;
    }
}
