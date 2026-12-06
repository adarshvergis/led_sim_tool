// access.h - white-box access to the private state of the app classes.
// Each class names its accessor as a friend; nothing here is compiled into
// the app itself.
#pragma once

#include <string>
#include <vector>

#include "audio_io.h"
#include "dsp_thread.h"
#include "spsc_ring.h"

class App;

struct SpscRingAccess {
    static std::atomic<uint32_t> &head(SpscRing &r) { return r.head_; }
    static std::atomic<uint32_t> &tail(SpscRing &r) { return r.tail_; }
    static uint32_t mask(const SpscRing &r) { return r.mask_; }
};

struct AudioEngineAccess {
    // Swap the context for miniaudio's null backend: a silent device driven
    // by a timer, so start() works headless and nothing reaches the speakers.
    static bool use_null_backend(AudioEngine &e)
    {
        e.stop();
        if (e.ctx_ok_) {
            ma_context_uninit(&e.ctx_);
            e.ctx_ok_ = false;
        }
        ma_backend b = ma_backend_null;
        if (ma_context_init(&b, 1, nullptr, &e.ctx_) != MA_SUCCESS) return false;
        e.ctx_ok_ = true;
        return true;
    }
    static bool ctx_ok(const AudioEngine &e) { return e.ctx_ok_; }
    static bool dec_ok(const AudioEngine &e) { return e.dec_ok_; }
    static uint32_t &fs(AudioEngine &e) { return e.fs_; }
    static std::wstring &path(AudioEngine &e) { return e.path_; }
    static AudioEngine::Source &src(AudioEngine &e) { return e.src_; }
    static std::atomic<uint64_t> &cursor(AudioEngine &e) { return e.cursor_; }
    static std::atomic<int64_t> &seek_req(AudioEngine &e) { return e.seek_req_; }
    static uint64_t &length(AudioEngine &e) { return e.length_; }
    static ma_decoder &decoder(AudioEngine &e) { return e.dec_; }
    static ma_device &device(AudioEngine &e) { return e.dev_; }
    static size_t capture_id_count(const AudioEngine &e) { return e.capture_ids_.size(); }
    static std::vector<ma_device_id> &capture_ids(AudioEngine &e) { return e.capture_ids_; }

    static void data_cb(ma_device *d, void *out, const void *in, ma_uint32 n)
    {
        AudioEngine::data_cb(d, out, in, n);
    }
    static void on_playback(AudioEngine &e, int32_t *out, uint32_t n) { e.on_playback(out, n); }
    static void on_capture(AudioEngine &e, const int32_t *in, uint32_t n) { e.on_capture(in, n); }
    static void push_quantised(AudioEngine &e, const int32_t *src, uint32_t n)
    {
        e.push_quantised(src, n);
    }
};

struct DspThreadAccess {
    static pipeline_t &pipeline(DspThread &d) { return *d.pl_; }
    static bool running(const DspThread &d) { return d.running_; }
    static bool joinable(const DspThread &d) { return d.thread_.joinable(); }
    static bool pending_valid(DspThread &d)
    {
        std::lock_guard<std::mutex> lk(d.cfg_mtx_);
        return d.pending_valid_;
    }
    static bool pending_flush(DspThread &d)
    {
        std::lock_guard<std::mutex> lk(d.cfg_mtx_);
        return d.pending_flush_;
    }
    static pipeline_params_t pending(DspThread &d)
    {
        std::lock_guard<std::mutex> lk(d.cfg_mtx_);
        return d.pending_;
    }
    static uint64_t generation(const DspThread &d) { return d.generation_; }
    static void apply_config(DspThread &d) { d.apply_config(); }
    static void publish(DspThread &d, double fps, double us) { d.publish(fps, us); }
    static void run(DspThread &d) { d.run(); }
    static void set_running(DspThread &d, bool v) { d.running_ = v; }
};

// Defined in test_gui.cpp, where App's implementation (gui.cpp) is compiled.
struct AppAccess;
