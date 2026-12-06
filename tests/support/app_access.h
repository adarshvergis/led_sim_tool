// app_access.h - white-box access to App (src/app/gui.h). App's methods are
// compiled into the test binary by test_gui.cpp, which #includes gui.cpp.
#pragma once

#include "access.h"
#include "gui.h"

struct AppAccess {
    static pipeline_params_t &params(App &a) { return a.params_; }
    static pipeline_params_t &applied(App &a) { return a.applied_; }
    static DspSnapshot &snap(App &a) { return a.snap_; }
    static AudioEngine::Source &mode(App &a) { return a.mode_; }
    static std::vector<std::string> &mics(App &a) { return a.mics_; }
    static int &mic_index(App &a) { return a.mic_index_; }
    static std::string &status(App &a) { return a.status_; }
    static std::string &file_label(App &a) { return a.file_label_; }
    static bool &started(App &a) { return a.started_; }
    static bool &seeking(App &a) { return a.seeking_; }
    static float &seek_pos(App &a) { return a.seek_pos_; }
    static bool &hpss_separate(App &a) { return a.hpss_separate_; }
    static SpscRing &ring(App &a) { return a.ring_; }
    static AudioEngine &audio(App &a) { return a.audio_; }
    static DspThread &dsp(App &a) { return a.dsp_; }

    static void draw_controls(App &a) { a.draw_controls(); }
    static void draw_source(App &a) { a.draw_source(); }
    static void draw_params(App &a) { a.draw_params(); }
    static void draw_main(App &a) { a.draw_main(); }
    static void draw_led_strip(App &a, float h) { a.draw_led_strip(h); }
    static void draw_hpss_plots(App &a, float h) { a.draw_hpss_plots(h); }
    static void draw_seek_bar(App &a) { a.draw_seek_bar(); }
    static void draw_status(App &a) { a.draw_status(); }
    static void apply_params(App &a) { a.apply_params(); }
    static void set_status(App &a, const std::string &s) { a.set_status(s); }

    // init() with the real audio context, then swap to the null backend so
    // that Play/Start in tests are silent and need no hardware.
    static bool init_headless(App &a, std::string &err)
    {
        if (!a.init(err)) return false;
        if (!AudioEngineAccess::use_null_backend(a.audio_)) return false;
        a.mics_ = a.audio_.capture_devices();
        return true;
    }
};
