// test_spsc_ring.cpp - src/app/spsc_ring.h: lock-free SPSC ring.
#include <deque>
#include <thread>

#include "access.h"
#include "test_util.h"

// ================================================================ constructor / capacity

TEST(SpscRing, ConstructorSetsCapacityAndMask)
{
    SpscRing r(1u << 10);
    EXPECT_EQ(r.capacity(), 1024u);
    EXPECT_EQ(SpscRingAccess::mask(r), 1023u);
    EXPECT_EQ(r.fill(), 0u);
    EXPECT_EQ(r.overruns(), 0u);
}

TEST(SpscRing, DefaultCapacity)
{
    SpscRing r;
    EXPECT_EQ(r.capacity(), 1u << 17);
}

// ================================================================ push / pop

TEST(SpscRing, PushPopInOrder)
{
    SpscRing r(8);
    const int32_t in[] = { 1, 2, 3, 4, 5 };
    EXPECT_EQ(r.push(in, 5), 5u);
    EXPECT_EQ(r.fill(), 5u);
    int32_t out[8] = {};
    EXPECT_EQ(r.pop(out, 3), 3u);            // max < avail
    EXPECT_EQ(out[0], 1);
    EXPECT_EQ(out[2], 3);
    EXPECT_EQ(r.pop(out, 8), 2u);            // avail < max
    EXPECT_EQ(out[0], 4);
    EXPECT_EQ(out[1], 5);
    EXPECT_EQ(r.pop(out, 8), 0u);            // empty
}

TEST(SpscRing, FullRingDropsAndCountsOverruns)
{
    SpscRing r(4);
    const int32_t in[] = { 1, 2, 3, 4, 5, 6 };
    EXPECT_EQ(r.push(in, 6), 4u);
    EXPECT_EQ(r.overruns(), 2u);
    EXPECT_EQ(r.push(in, 1), 0u);            // no space at all
    EXPECT_EQ(r.overruns(), 3u);
    int32_t out[4];
    EXPECT_EQ(r.pop(out, 4), 4u);
    EXPECT_EQ(out[3], 4);                    // the oldest are kept
}

TEST(SpscRing, WrapsAroundTheBuffer)
{
    SpscRing r(4);
    int32_t out[4];
    for (int32_t round = 0; round < 10; round++) {
        const int32_t in[] = { round * 3, round * 3 + 1, round * 3 + 2 };
        ASSERT_EQ(r.push(in, 3), 3u);
        ASSERT_EQ(r.pop(out, 4), 3u);
        EXPECT_EQ(out[0], round * 3);
        EXPECT_EQ(out[2], round * 3 + 2);
    }
}

TEST(SpscRing, IndicesWrapAt32Bits)
{
    // Head and tail are free-running counters; fill and space use modular
    // arithmetic, so the 2^32 wrap must be invisible.
    SpscRing r(8);
    SpscRingAccess::head(r) = 0xFFFFFFFCu;
    SpscRingAccess::tail(r) = 0xFFFFFFFCu;
    const int32_t in[] = { 10, 11, 12, 13, 14, 15 };
    EXPECT_EQ(r.push(in, 6), 6u);
    EXPECT_EQ(SpscRingAccess::head(r).load(), 2u);   // wrapped
    EXPECT_EQ(r.fill(), 6u);
    int32_t out[6];
    EXPECT_EQ(r.pop(out, 6), 6u);
    for (int i = 0; i < 6; i++) EXPECT_EQ(out[i], 10 + i);
}

// ================================================================ drain / fill / overruns

TEST(SpscRing, DrainDiscardsEverything)
{
    SpscRing r(16);
    const int32_t in[] = { 1, 2, 3 };
    r.push(in, 3);
    r.drain();
    EXPECT_EQ(r.fill(), 0u);
    int32_t out[4];
    EXPECT_EQ(r.pop(out, 4), 0u);
    r.push(in, 3);                           // usable again
    EXPECT_EQ(r.pop(out, 4), 3u);
}

// Model-based: random push/pop/drain sequences against a bounded deque.
RC_GTEST_PROP(SpscRing, MatchesBoundedQueueModel, ())
{
    const uint32_t cap = *tgen::pow2(0, 8);
    SpscRing r(cap);
    if (*rc::gen::arbitrary<bool>()) {       // start anywhere on the 32-bit counter
        const uint32_t start = *tgen::u32();
        SpscRingAccess::head(r) = start;
        SpscRingAccess::tail(r) = start;
    }
    std::deque<int32_t> model;
    uint64_t overruns = 0;
    int32_t next = 0;
    const int ops = *rc::gen::inRange(1, 60);
    for (int op = 0; op < ops; op++) {
        switch (*rc::gen::inRange(0, 3)) {
        case 0: {                            // push
            const uint32_t n = *rc::gen::inRange<uint32_t>(0, 2 * cap + 2);
            std::vector<int32_t> in(n);
            for (auto &v : in) v = next++;
            const uint32_t space = cap - (uint32_t)model.size();
            const uint32_t want = std::min(n, space);
            RC_ASSERT(r.push(in.data(), n) == want);
            for (uint32_t i = 0; i < want; i++) model.push_back(in[i]);
            overruns += n - want;
            break;
        }
        case 1: {                            // pop
            const uint32_t n = *rc::gen::inRange<uint32_t>(0, 2 * cap + 2);
            std::vector<int32_t> out(n + 1, -1);
            const uint32_t want = std::min<uint32_t>(n, (uint32_t)model.size());
            RC_ASSERT(r.pop(out.data(), n) == want);
            for (uint32_t i = 0; i < want; i++) {
                RC_ASSERT(out[i] == model.front());
                model.pop_front();
            }
            RC_ASSERT(out[want] == -1);      // nothing written past the count
            break;
        }
        default:                             // drain
            r.drain();
            model.clear();
            break;
        }
        RC_ASSERT(r.fill() == model.size());
        RC_ASSERT(r.overruns() == overruns);
        RC_ASSERT(r.capacity() == cap);
    }
}

// Two real threads, random chunk sizes: everything accepted arrives once, in
// order, and accepted + overruns = offered.
RC_GTEST_PROP(SpscRing, ConcurrentTransferIsLosslessAndOrdered, ())
{
    const uint32_t cap = *tgen::pow2(4, 12);
    const uint32_t total = *rc::gen::inRange<uint32_t>(1, 200000);
    const uint32_t pchunk = *rc::gen::inRange<uint32_t>(1, 700);
    const uint32_t cchunk = *rc::gen::inRange<uint32_t>(1, 700);
    SpscRing r(cap);
    std::vector<int32_t> accepted;
    accepted.reserve(total);
    std::atomic<bool> done{ false };

    std::thread producer([&] {
        std::vector<int32_t> buf(pchunk);
        uint32_t sent = 0;
        while (sent < total) {
            const uint32_t n = std::min(pchunk, total - sent);
            for (uint32_t i = 0; i < n; i++) buf[i] = (int32_t)(sent + i);
            const uint32_t got = r.push(buf.data(), n);
            for (uint32_t i = 0; i < got; i++) accepted.push_back(buf[i]);
            sent += n;
            if (got < n) std::this_thread::yield();
        }
        done = true;
    });
    std::vector<int32_t> received;
    std::vector<int32_t> buf(cchunk);
    for (;;) {
        const bool finished = done.load();
        const uint32_t n = r.pop(buf.data(), cchunk);
        received.insert(received.end(), buf.begin(), buf.begin() + n);
        if (finished && n == 0 && r.fill() == 0) break;
    }
    producer.join();
    RC_ASSERT(received == accepted);
    RC_ASSERT(accepted.size() + r.overruns() == total);
    RC_ASSERT(std::is_sorted(received.begin(), received.end()));
}
