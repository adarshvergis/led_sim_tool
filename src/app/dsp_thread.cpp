// dsp_thread.cpp - pipeline worker.
#include "dsp_thread.h"

#include <chrono>

using Clock = std::chrono::steady_clock;

// Publish at most this often; the GUI redraws at the display rate anyway.
static constexpr double kPublishInterval = 1.0 / 240.0;

DspThread::DspThread(SpscRing &ring) : ring_(ring), pl_(new pipeline_t) {}

DspThread::~DspThread() { stop(); }

void DspThread::start(const pipeline_params_t &p)
{
    stop();
    request_config(p, true);
    apply_config();
    running_ = true;
    thread_ = std::thread(&DspThread::run, this);
}

void DspThread::stop()
{
    running_ = false;
    if (thread_.joinable()) thread_.join();
}

void DspThread::request_config(const pipeline_params_t &p, bool flush)
{
    std::lock_guard<std::mutex> lk(cfg_mtx_);
    pending_ = p;
    pending_valid_ = true;
    pending_flush_ = pending_flush_ || flush;
}

void DspThread::apply_config()
{
    pipeline_params_t p;
    bool flush;
    {
        std::lock_guard<std::mutex> lk(cfg_mtx_);
        if (!pending_valid_) return;
        p = pending_;
        flush = pending_flush_;
        pending_valid_ = false;
        pending_flush_ = false;
    }
    if (flush) ring_.drain();
    pipeline_configure(pl_.get(), &p);
    generation_++;

    // Axis data for the plots.
    const pipeline_t &pl = *pl_;
    const double hz_per_bin = (double)pl.params.sample_rate / (double)pl.params.n;
    std::vector<float> c(pl.k_eff), lo(pl.k_eff), hi(pl.k_eff);
    for (uint32_t b = 0; b < pl.k_eff; b++) {
        double l, h;
        if (pl.params.log_stage_on) {
            l = pl.lb.lo[b] * hz_per_bin;
            h = pl.lb.hi[b] * hz_per_bin;
        } else {
            l = h = b * hz_per_bin;
        }
        lo[b] = (float)l;
        hi[b] = (float)h;
        c[b] = (float)(0.5 * (l + h));
    }

    std::lock_guard<std::mutex> lk(snap_mtx_);
    snap_.params = pl.params;
    snap_.hop = pl.hop;
    snap_.k_eff = pl.k_eff;
    snap_.frames = 0;
    snap_.generation = generation_;
    snap_.band_hz = std::move(c);
    snap_.band_lo_hz = std::move(lo);
    snap_.band_hi_hz = std::move(hi);
    snap_.harm.assign(pl.k_eff, 0.0f);
    snap_.perc.assign(pl.k_eff, 0.0f);
    snap_.harm_n.assign(pl.k_eff, (float)pl.agc.out_a / 4096.0f);
    snap_.perc_n.assign(pl.k_eff, (float)pl.agc.out_a / 4096.0f);
    snap_.leds.assign(pl.params.n_leds, led_rgb_t{0, 0, 0});
}

void DspThread::publish(double fps, double us)
{
    const pipeline_t &pl = *pl_;
    std::lock_guard<std::mutex> lk(snap_mtx_);
    const uint32_t k = pl.k_eff;
    snap_.harm.resize(k);
    snap_.perc.resize(k);
    snap_.harm_n.resize(k);
    snap_.perc_n.resize(k);
    for (uint32_t b = 0; b < k; b++) {
        snap_.harm[b] = (float)pl.harm[b];
        snap_.perc[b] = (float)pl.perc[b];
        snap_.harm_n[b] = (float)pl.harm_n[b] / 4096.0f;
        snap_.perc_n[b] = (float)pl.perc_n[b] / 4096.0f;
    }
    snap_.leds.assign(pl.leds, pl.leds + pl.params.n_leds);
    snap_.frames = pl.frame_count;
    snap_.frames_per_s = fps;
    snap_.dsp_us_per_frame = us;
    snap_.overruns = ring_.overruns();
    snap_.ring_fill = ring_.fill();
}

void DspThread::snapshot(DspSnapshot &out)
{
    std::lock_guard<std::mutex> lk(snap_mtx_);
    out = snap_;
}

void DspThread::run()
{
    std::vector<int32_t> buf(4096);
    auto last_publish = Clock::now();
    auto rate_t0 = Clock::now();
    uint64_t rate_frames0 = pl_->frame_count;
    double fps = 0.0, us_avg = 0.0;
    double busy_s = 0.0;
    uint64_t busy_frames = 0;
    bool dirty = false;

    while (running_) {
        apply_config();
        if (pl_->frame_count < rate_frames0) {      // reconfigured
            rate_frames0 = 0;
            rate_t0 = Clock::now();
        }

        uint32_t n = ring_.pop(buf.data(), (uint32_t)buf.size());
        if (n == 0) {
            if (dirty) {
                publish(fps, us_avg);
                dirty = false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }

        for (uint32_t i = 0; i < n; i++) {
            auto t0 = Clock::now();
            if (pipeline_push(pl_.get(), buf[i])) {
                busy_s += std::chrono::duration<double>(Clock::now() - t0).count();
                busy_frames++;
                dirty = true;
                auto now = Clock::now();
                if (std::chrono::duration<double>(now - last_publish).count() >= kPublishInterval) {
                    publish(fps, us_avg);
                    last_publish = now;
                    dirty = false;
                }
            }
        }

        auto now = Clock::now();
        double dt = std::chrono::duration<double>(now - rate_t0).count();
        if (dt >= 0.5) {
            fps = (double)(pl_->frame_count - rate_frames0) / dt;
            us_avg = busy_frames ? 1e6 * busy_s / (double)busy_frames : 0.0;
            rate_t0 = now;
            rate_frames0 = pl_->frame_count;
            busy_s = 0.0;
            busy_frames = 0;
        }
    }
}
