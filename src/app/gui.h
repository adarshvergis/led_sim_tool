// gui.h - the sim tool application: controls, live plots and LED strip.
#pragma once

#include <string>
#include <vector>

#include "audio_io.h"
#include "dsp_thread.h"
#include "pipeline.h"
#include "spsc_ring.h"

class App {
public:
    App();
    ~App();

    bool init(std::string &err);
    void shutdown();

    // Draw one GUI frame (between ImGui::NewFrame and ImGui::Render).
    void draw();

    // Load a file (from the Open dialog or a drag-and-drop) and start playing.
    void load_file(const std::wstring &path);

    void *hwnd = nullptr;   // owner window for the file dialog

private:
    friend struct AppAccess;   // white-box unit tests (tests/support/access.h)

    void draw_controls();
    void draw_source();
    void draw_params();
    void draw_main();
    void draw_led_strip(float height);
    void draw_hpss_plots(float height);
    void draw_seek_bar();
    void draw_status();
    void apply_params();
    void set_status(const std::string &s);

    SpscRing ring_;
    AudioEngine audio_;
    DspThread dsp_;

    pipeline_params_t params_{};
    pipeline_params_t applied_{};
    DspSnapshot snap_;

    AudioEngine::Source mode_ = AudioEngine::Source::File;
    std::vector<std::string> mics_;
    int mic_index_ = -1;       // -1: default device
    std::string status_;
    std::string file_label_;
    bool started_ = false;

    // Seek bar drag state.
    bool seeking_ = false;
    float seek_pos_ = 0.0f;

    // biDirectionalMedianFiltering plot: H and P overlaid, or in two plots.
    bool hpss_separate_ = false;
    double hpss_ymin_ = 1e2, hpss_ymax_ = 4.3e9;   // linked y range (separate mode)
};
