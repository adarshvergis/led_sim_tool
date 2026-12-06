// spsc_ring.h - lock-free single-producer / single-consumer ring of int32.
//
// Producer: the audio callback (stands in for the I2S DMA on hardware).
// Consumer: the DSP thread.
#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

class SpscRing {
public:
    explicit SpscRing(uint32_t capacity_pow2 = 1u << 17)
        : buf_(capacity_pow2), mask_(capacity_pow2 - 1u) {}

    // Producer side. Samples that do not fit are dropped and counted.
    uint32_t push(const int32_t *src, uint32_t n)
    {
        const uint32_t head = head_.load(std::memory_order_relaxed);
        const uint32_t tail = tail_.load(std::memory_order_acquire);
        const uint32_t space = (uint32_t)buf_.size() - (head - tail);
        const uint32_t todo = n < space ? n : space;
        for (uint32_t i = 0; i < todo; i++) buf_[(head + i) & mask_] = src[i];
        head_.store(head + todo, std::memory_order_release);
        if (todo < n) overruns_.fetch_add(n - todo, std::memory_order_relaxed);
        return todo;
    }

    // Consumer side.
    uint32_t pop(int32_t *dst, uint32_t max)
    {
        const uint32_t tail = tail_.load(std::memory_order_relaxed);
        const uint32_t head = head_.load(std::memory_order_acquire);
        const uint32_t avail = head - tail;
        const uint32_t todo = max < avail ? max : avail;
        for (uint32_t i = 0; i < todo; i++) dst[i] = buf_[(tail + i) & mask_];
        tail_.store(tail + todo, std::memory_order_release);
        return todo;
    }

    // Consumer side: discard everything currently queued.
    void drain()
    {
        tail_.store(head_.load(std::memory_order_acquire), std::memory_order_release);
    }

    uint32_t fill() const
    {
        return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire);
    }
    uint32_t capacity() const { return (uint32_t)buf_.size(); }
    uint64_t overruns() const { return overruns_.load(std::memory_order_relaxed); }

private:
    friend struct SpscRingAccess;   // white-box unit tests (tests/support/access.h)

    std::vector<int32_t> buf_;
    const uint32_t mask_;
    std::atomic<uint32_t> head_{0};
    std::atomic<uint32_t> tail_{0};
    std::atomic<uint64_t> overruns_{0};
};
