// dsp_thread.h - runs the fixed-point pipeline on samples from the ring and
// publishes snapshots of every stage output for the GUI.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "pipeline.h"
#include "spsc_ring.h"

struct DspSnapshot {
    pipeline_params_t params{};
    uint32_t hop = 0;
    uint32_t k_eff = 0;
    uint64_t frames = 0;
    uint64_t generation = 0;   // bumps on every reconfigure

    // Band centre frequencies (Hz) for the plot axis.
    std::vector<float> band_hz;
    std::vector<float> band_lo_hz, band_hi_hz;

    // Stage outputs (converted to float for plotting only).
    std::vector<float> harm, perc;       // biDirectionalMedianFiltering (linear)
    std::vector<led_rgb_t> leds;

    // Stats.
    double frames_per_s = 0.0;
    double dsp_us_per_frame = 0.0;
    uint64_t overruns = 0;
    uint32_t ring_fill = 0;
};

class DspThread {
public:
    explicit DspThread(SpscRing &ring);
    ~DspThread();

    void start(const pipeline_params_t &p);
    void stop();

    // Applied at the next frame boundary. flush drops queued samples (used
    // when the sample rate changes).
    void request_config(const pipeline_params_t &p, bool flush);

    // Copy the latest published snapshot.
    void snapshot(DspSnapshot &out);

private:
    friend struct DspThreadAccess;   // white-box unit tests (tests/support/access.h)

    void run();
    void apply_config();
    void publish(double fps, double us);

    SpscRing &ring_;
    std::unique_ptr<pipeline_t> pl_;
    std::thread thread_;
    std::atomic<bool> running_{false};

    std::mutex cfg_mtx_;
    pipeline_params_t pending_{};
    bool pending_valid_ = false;
    bool pending_flush_ = false;

    std::mutex snap_mtx_;
    DspSnapshot snap_;
    uint64_t generation_ = 0;
};
