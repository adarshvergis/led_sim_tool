// gui.cpp - controls, live plots and the LED strip widget.
#include "gui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commdlg.h>

#include "imgui.h"
#include "implot.h"

namespace {

const ImVec4 kColH = ImVec4(0.40f, 0.70f, 1.00f, 1.0f);   // harmonic
const ImVec4 kColP = ImVec4(1.00f, 0.62f, 0.25f, 1.0f);   // percussive
const ImVec4 kColDim = ImVec4(0.55f, 0.57f, 0.62f, 1.0f);

const uint32_t kRates[] = { 2000, 4000, 8000, 16000, 32000 };
const char *kRateNames[] = { "2 kHz", "4 kHz", "8 kHz", "16 kHz", "32 kHz" };
const uint32_t kSizes[] = { 64, 128, 256, 512, 1024, 2048 };
const char *kSizeNames[] = { "64", "128", "256", "512", "1024", "2048" };
const uint32_t kBands[] = { 4, 8, 16, 24, 32, 48 };
const char *kBandNames[] = { "4", "8", "16", "24", "32", "48" };

template <size_t N>
int index_of(const uint32_t (&arr)[N], uint32_t v)
{
    for (size_t i = 0; i < N; i++)
        if (arr[i] == v) return (int)i;
    return 0;
}

bool params_equal(const pipeline_params_t &a, const pipeline_params_t &b)
{
    return a.sample_rate == b.sample_rate && a.n == b.n && a.overlap_pct == b.overlap_pct &&
           a.k == b.k && a.lt == b.lt && a.lf == b.lf && a.a_tenths == b.a_tenths &&
           a.b_tenths == b.b_tenths && a.n_leds == b.n_leds && a.policy == b.policy &&
           a.log_stage_on == b.log_stage_on && a.agc_on == b.agc_on;
}

std::string narrow(const std::wstring &w)
{
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

std::string fmt_time(double s)
{
    char buf[32];
    int t = (int)s;
    std::snprintf(buf, sizeof(buf), "%d:%02d", t / 60, t % 60);
    return buf;
}

void section(const char *title)
{
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, kColDim);
    ImGui::SeparatorText(title);
    ImGui::PopStyleColor();
}

// A WS2812B at PWM duty v/255 emits linear light; the monitor expects sRGB.
// Encoding the duty as sRGB makes dim LEDs look as bright as they would on
// the real strip.
uint8_t led_to_display(uint8_t v)
{
    static uint8_t lut[256];
    static bool init = false;
    if (!init) {
        for (int i = 0; i < 256; i++) {
            double l = i / 255.0;
            double s = (l <= 0.0031308) ? 12.92 * l : 1.055 * std::pow(l, 1.0 / 2.4) - 0.055;
            lut[i] = (uint8_t)std::lround(std::min(1.0, s) * 255.0);
        }
        init = true;
    }
    return lut[v];
}

} // namespace

// --------------------------------------------------------------------------

App::App() : ring_(1u << 17), audio_(ring_), dsp_(ring_)
{
    pipeline_params_default(&params_);
    applied_ = params_;
}

App::~App() { shutdown(); }

bool App::init(std::string &err)
{
    if (!audio_.init(err)) return false;
    mics_ = audio_.capture_devices();
    dsp_.start(params_);
    started_ = true;
    set_status("Open an audio file (wav, mp3, flac) or switch to the microphone.");
    return true;
}

void App::shutdown()
{
    if (!started_) return;
    audio_.shutdown();
    dsp_.stop();
    started_ = false;
}

void App::set_status(const std::string &s) { status_ = s; }

void App::load_file(const std::wstring &path)
{
    std::string err;
    audio_.stop();
    if (!audio_.open_file(path, params_.sample_rate, err)) {
        set_status(err);
        return;
    }
    mode_ = AudioEngine::Source::File;
    std::wstring name = path.substr(path.find_last_of(L"\\/") + 1);
    file_label_ = narrow(name);
    dsp_.request_config(params_, true);
    if (!audio_.start(AudioEngine::Source::File, params_.sample_rate, -1, err)) {
        set_status(err);
        return;
    }
    set_status("Playing " + file_label_);
}

void App::apply_params()
{
    if (params_.b_tenths <= params_.a_tenths) params_.b_tenths = params_.a_tenths + 1;
    if (params_equal(params_, applied_)) return;

    bool fs_changed = params_.sample_rate != applied_.sample_rate;
    if (fs_changed) {
        std::string err;
        int mic = (mode_ == AudioEngine::Source::Mic) ? mic_index_ : -1;
        if (!audio_.set_sample_rate(params_.sample_rate, mic, err)) set_status(err);
    }
    dsp_.request_config(params_, fs_changed);
    applied_ = params_;
}

// --------------------------------------------------------------------------

void App::draw()
{
    dsp_.snapshot(snap_);

    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("##root", nullptr, flags);

    const float panel_w = 340.0f * ImGui::GetStyle().FontScaleDpi;
    ImGui::BeginChild("##controls", ImVec2(panel_w, 0), ImGuiChildFlags_Borders);
    draw_controls();
    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild("##main", ImVec2(0, 0), ImGuiChildFlags_None);
    draw_main();
    ImGui::EndChild();

    ImGui::End();

    apply_params();
}

void App::draw_controls()
{
    ImGui::TextUnformatted("LED SIM TOOL");
    ImGui::PushStyleColor(ImGuiCol_Text, kColDim);
    ImGui::TextUnformatted("HPSS music-reactive strip simulator");
    ImGui::PopStyleColor();

    draw_source();
    draw_params();

    ImGui::Spacing();
    ImGui::Separator();
    if (ImGui::Button("Reset defaults", ImVec2(-1, 0))) {
        uint32_t fs = params_.sample_rate;
        pipeline_params_default(&params_);
        params_.sample_rate = fs;   // keep the stream running at its rate
    }
}

void App::draw_source()
{
    section("Audio input");
    int mode = (mode_ == AudioEngine::Source::File) ? 0 : 1;
    bool changed = ImGui::RadioButton("File", &mode, 0);
    ImGui::SameLine();
    changed |= ImGui::RadioButton("Microphone", &mode, 1);
    if (changed) {
        audio_.stop();
        mode_ = mode == 0 ? AudioEngine::Source::File : AudioEngine::Source::Mic;
        dsp_.request_config(params_, true);
        set_status(mode == 0 ? "File source selected." : "Microphone selected: press Start.");
    }

    if (mode_ == AudioEngine::Source::File) {
        if (ImGui::Button("Open...")) {
            wchar_t buf[MAX_PATH] = L"";
            OPENFILENAMEW ofn{};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = (HWND)hwnd;
            ofn.lpstrFilter = L"Audio (*.wav;*.mp3;*.flac)\0*.wav;*.mp3;*.flac\0All files\0*.*\0";
            ofn.lpstrFile = buf;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
            if (GetOpenFileNameW(&ofn)) load_file(buf);
        }
        ImGui::SameLine();
        ImGui::TextUnformatted(file_label_.empty() ? "(no file)" : file_label_.c_str());

        ImGui::BeginDisabled(!audio_.has_file());
        bool playing = audio_.running();
        if (ImGui::Button(playing ? "Pause" : "Play", ImVec2(80, 0))) {
            std::string err;
            if (playing) {
                audio_.stop();
            } else if (!audio_.start(AudioEngine::Source::File, params_.sample_rate, -1, err)) {
                set_status(err);
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Stop", ImVec2(80, 0))) {
            audio_.stop();
            audio_.rewind();
        }
        ImGui::SameLine();
        bool loop = audio_.loop;
        if (ImGui::Checkbox("Loop", &loop)) audio_.loop = loop;

        draw_seek_bar();
        ImGui::EndDisabled();

        // Speaker volume (playback only; the DSP input is not affected).
        bool muted = !audio_.monitor;
        if (ImGui::Button(muted ? "Unmute" : "Mute", ImVec2(80, 0))) audio_.monitor = muted;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Speaker output only; the LEDs still react");
        ImGui::SameLine();
        int vol = (int)std::lround(audio_.volume.load() * 100.0f);
        ImGui::SetNextItemWidth(-1);
        ImGui::BeginDisabled(muted);
        if (ImGui::SliderInt("##vol", &vol, 0, 100, "Volume %d %%")) audio_.volume = (float)vol / 100.0f;
        ImGui::EndDisabled();
    } else {
        std::string preview = (mic_index_ < 0 || mic_index_ >= (int)mics_.size())
                                  ? std::string("Default device") : mics_[(size_t)mic_index_];
        ImGui::SetNextItemWidth(-70);
        if (ImGui::BeginCombo("##mic", preview.c_str())) {
            if (ImGui::Selectable("Default device", mic_index_ < 0)) mic_index_ = -1;
            for (int i = 0; i < (int)mics_.size(); i++)
                if (ImGui::Selectable(mics_[(size_t)i].c_str(), mic_index_ == i)) mic_index_ = i;
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button("Refresh")) mics_ = audio_.capture_devices();

        bool running = audio_.running();
        if (ImGui::Button(running ? "Stop" : "Start", ImVec2(80, 0))) {
            std::string err;
            if (running) {
                audio_.stop();
                set_status("Microphone stopped.");
            } else if (!audio_.start(AudioEngine::Source::Mic, params_.sample_rate, mic_index_, err)) {
                set_status(err);
            } else {
                set_status("Listening on " + preview + ".");
            }
        }
    }
}

// Progress bar that can be clicked or dragged to seek through the file.
void App::draw_seek_bar()
{
    const double len = audio_.length_s();
    float pos = seeking_ ? seek_pos_ : (float)audio_.position_s();
    const float max = (float)std::max(len, 0.001);
    std::string lbl = fmt_time(pos) + " / " + fmt_time(len) + (audio_.at_end ? "  (end)" : "");

    ImGui::SetNextItemWidth(-1);
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, ImVec4(0.90f, 0.91f, 0.93f, 1.0f));
    bool changed = ImGui::SliderFloat("##seek", &pos, 0.0f, max, lbl.c_str(), ImGuiSliderFlags_NoInput);
    ImGui::PopStyleColor();

    // Filled part, drawn over the frame like a progress bar.
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const float frac = std::min(1.0f, std::max(0.0f, pos / max));
    ImGui::GetWindowDrawList()->AddRectFilled(a, ImVec2(a.x + (b.x - a.x) * frac, b.y),
                                              IM_COL32(82, 143, 245, 70), ImGui::GetStyle().FrameRounding);

    if (ImGui::IsItemActive()) {
        seeking_ = true;
        seek_pos_ = pos;
        if (changed) audio_.seek(pos);
    } else {
        seeking_ = false;
    }
}

void App::draw_params()
{
    pipeline_params_t &p = params_;
    const float lw = 130.0f * ImGui::GetStyle().FontScaleDpi;   // label column

    auto label = [&](const char *t) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(t);
        ImGui::SameLine(lw);
        ImGui::SetNextItemWidth(-1);
    };

    section("audioCapture");
    int ri = index_of(kRates, p.sample_rate);
    label("Sample rate");
    if (ImGui::Combo("##fs", &ri, kRateNames, IM_ARRAYSIZE(kRateNames))) p.sample_rate = kRates[ri];
    int ni = index_of(kSizes, p.n);
    label("N (frame)");
    if (ImGui::Combo("##n", &ni, kSizeNames, IM_ARRAYSIZE(kSizeNames))) p.n = kSizes[ni];
    int ov = (int)p.overlap_pct;
    label("Overlap");
    if (ImGui::SliderInt("##ov", &ov, 0, 100, "%d %%")) p.overlap_pct = (uint32_t)ov;
    {
        uint32_t m = audio_capture_hop(p.n, p.overlap_pct);
        ImGui::PushStyleColor(ImGuiCol_Text, kColDim);
        ImGui::Text("M = %u samples, %.1f frames/s, frame %.1f ms", m,
                    (double)p.sample_rate / m, 1000.0 * p.n / p.sample_rate);
        ImGui::PopStyleColor();
    }

    section("compute1DSpectrum");
    ImGui::PushStyleColor(ImGuiCol_Text, kColDim);
    ImGui::Text("Hann + Q15 FFT, %u bins, %.2f Hz/bin", p.n / 2 + 1, (double)p.sample_rate / p.n);
    ImGui::PopStyleColor();

    section("logStage");
    bool ls = p.log_stage_on != 0;
    if (ImGui::Checkbox("Enabled##log", &ls)) p.log_stage_on = ls ? 1 : 0;
    ImGui::BeginDisabled(!ls);
    int ki = index_of(kBands, p.k);
    label("K (bands)");
    if (ImGui::Combo("##k", &ki, kBandNames, IM_ARRAYSIZE(kBandNames))) p.k = kBands[ki];
    ImGui::EndDisabled();
    if (!ls) {
        ImGui::PushStyleColor(ImGuiCol_Text, kColDim);
        ImGui::Text("Off: K = N/2+1 = %u linear bins", p.n / 2 + 1);
        ImGui::PopStyleColor();
    }

    section("biDirectionalMedianFiltering");
    int lt = (int)p.lt, lf = (int)p.lf;
    label("Lt (frames)");
    if (ImGui::SliderInt("##lt", &lt, 2, 15)) p.lt = (uint32_t)lt;
    label("Lf (bands)");
    if (ImGui::SliderInt("##lf", &lf, 2, 15)) p.lf = (uint32_t)lf;

    section("automaticGainControl");
    bool agc = p.agc_on != 0;
    if (ImGui::Checkbox("Enabled##agc", &agc)) p.agc_on = agc ? 1 : 0;
    float a = p.a_tenths / 10.0f, b = p.b_tenths / 10.0f;
    label("a (min)");
    if (ImGui::SliderFloat("##a", &a, -5.0f, 0.0f, "%.1f")) p.a_tenths = (int32_t)std::lround(a * 10.0f);
    label("b (max)");
    if (ImGui::SliderFloat("##b", &b, 0.0f, 5.0f, "%.1f")) p.b_tenths = (int32_t)std::lround(b * 10.0f);
    if (!agc) {
        ImGui::PushStyleColor(ImGuiCol_Text, kColDim);
        ImGui::TextWrapped("Off: linear pass-through, full-scale sine = b");
        ImGui::PopStyleColor();
    }

    section("LED rendering");
    int pol = (int)p.policy;
    label("Policy");
    if (ImGui::BeginCombo("##pol", led_policies[pol].name)) {
        for (uint32_t i = 0; i < led_policy_count; i++)
            if (ImGui::Selectable(led_policies[i].name, pol == (int)i)) p.policy = i;
        ImGui::EndCombo();
    }
    ImGui::PushStyleColor(ImGuiCol_Text, kColDim);
    ImGui::TextWrapped("%s", led_policies[p.policy].description);
    ImGui::PopStyleColor();
    int nl = (int)p.n_leds;
    label("LED count");
    if (ImGui::SliderInt("##nl", &nl, 2, (int)LED_MAX_COUNT)) p.n_leds = (uint32_t)nl;
}

// --------------------------------------------------------------------------

void App::draw_main()
{
    const float s = ImGui::GetStyle().FontScaleDpi;
    const float strip_h = 64.0f * s;
    const float status_h = ImGui::GetFrameHeightWithSpacing() * 2.0f;

    ImGui::Text("LED strip  -  %u LEDs  -  %s", snap_.params.n_leds,
                led_policies[snap_.params.policy < led_policy_count ? snap_.params.policy : 0].name);
    draw_led_strip(strip_h);
    ImGui::Spacing();

    // Plot view selector.
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("biDirectionalMedianFiltering");
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, kColDim);
    ImGui::TextUnformatted(" view:");
    ImGui::PopStyleColor();
    ImGui::SameLine();
    int view = hpss_separate_ ? 1 : 0;
    if (ImGui::RadioButton("Overlay", &view, 0)) hpss_separate_ = false;
    ImGui::SameLine();
    if (ImGui::RadioButton("Separate", &view, 1)) hpss_separate_ = true;

    float avail = ImGui::GetContentRegionAvail().y - status_h;
    draw_hpss_plots(std::max(160.0f, avail));
    draw_status();
}

void App::draw_led_strip(float height)
{
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    ImGui::Dummy(ImVec2(w, height));

    dl->AddRectFilled(p0, ImVec2(p0.x + w, p0.y + height), IM_COL32(12, 12, 14, 255), 6.0f);
    const size_t n = snap_.leds.size();
    if (n == 0) return;

    // Square LEDs, like the 5050 WS2812B package.
    const float pitch = w / (float)n;
    const float half = std::max(1.0f, std::min(pitch * 0.36f, height * 0.28f));
    const float round = std::min(2.0f, half * 0.2f);
    const float cy = p0.y + height * 0.5f;

    auto square = [&](float cx, float h, ImU32 col, float r) {
        dl->AddRectFilled(ImVec2(cx - h, cy - h), ImVec2(cx + h, cy + h), col, r);
    };

    for (size_t i = 0; i < n; i++) {
        const led_rgb_t c = snap_.leds[i];
        const float cx = p0.x + pitch * ((float)i + 0.5f);
        const uint8_t dr = led_to_display(c.r), dg = led_to_display(c.g), db = led_to_display(c.b);
        const int peak = std::max(dr, std::max(dg, db));
        if (peak > 0) {
            square(cx, half * 1.9f, IM_COL32(dr, dg, db, peak / 7), half);         // soft glow
            square(cx, half * 1.35f, IM_COL32(dr, dg, db, peak / 3), half * 0.5f);
        }
        square(cx, half, peak > 0 ? IM_COL32(dr, dg, db, 255) : IM_COL32(32, 32, 36, 255), round);
        dl->AddRect(ImVec2(cx - half, cy - half), ImVec2(cx + half, cy + half),
                    IM_COL32(60, 60, 66, 255), round);
    }
}

// Band tooltip: frequency range plus H and P at the hovered band.
static void band_tooltip(const DspSnapshot &s)
{
    if (!ImPlot::IsPlotHovered() || s.k_eff == 0) return;
    ImPlotPoint mp = ImPlot::GetPlotMousePos();
    int i = (int)std::lround(mp.x);
    if (i < 0 || (size_t)i >= s.harm.size() || (size_t)i >= s.band_lo_hz.size()) return;
    ImGui::BeginTooltip();
    if (s.params.log_stage_on)
        ImGui::Text("band %d: %.0f - %.0f Hz", i, s.band_lo_hz[(size_t)i],
                    s.band_hi_hz[(size_t)i] + (float)s.params.sample_rate / (float)s.params.n);
    else
        ImGui::Text("bin %d: %.1f Hz", i, s.band_hz[(size_t)i]);
    ImGui::TextColored(kColH, "H = %.4g", s.harm[(size_t)i]);
    ImGui::TextColored(kColP, "P = %.4g", s.perc[(size_t)i]);
    ImGui::EndTooltip();
}

void App::draw_hpss_plots(float height)
{
    const int k = (int)snap_.harm.size();
    // Log axis: offset by 1 so silent bands stay drawable.
    static std::vector<float> h, p;
    h.resize((size_t)k);
    p.resize((size_t)k);
    for (int i = 0; i < k; i++) {
        h[(size_t)i] = snap_.harm[(size_t)i] + 1.0f;
        p[(size_t)i] = snap_.perc[(size_t)i] + 1.0f;
    }

    ImPlotSpec sh(ImPlotProp_LineColor, kColH, ImPlotProp_LineWeight, 2.0f);
    ImPlotSpec sp(ImPlotProp_LineColor, kColP, ImPlotProp_LineWeight, 2.0f);
    if (k <= 64) {
        sh.Marker = ImPlotMarker_Circle; sh.MarkerSize = 3;
        sp.Marker = ImPlotMarker_Circle; sp.MarkerSize = 3;
    }
    const char *xlabel = snap_.params.log_stage_on ? "band" : "bin";

    // One plot with axes set up like the others. In separate mode the y axes
    // are linked, so H and P stay on the same scale.
    auto plot = [&](const char *title, float ph, bool draw_h, bool draw_p) {
        if (!ImPlot::BeginPlot(title, ImVec2(-1, ph), ImPlotFlags_NoMenus)) return;
        ImPlot::SetupAxes(xlabel, "linear magnitude");
        ImPlot::SetupAxisScale(ImAxis_Y1, ImPlotScale_Log10);
        ImPlot::SetupAxisLimits(ImAxis_X1, -0.5, std::max(1, k) - 0.5, ImPlotCond_Always);
        ImPlot::SetupAxisLimits(ImAxis_Y1, 1e2, 4.3e9, ImPlotCond_Once);
        if (hpss_separate_) ImPlot::SetupAxisLinks(ImAxis_Y1, &hpss_ymin_, &hpss_ymax_);
        ImPlot::SetupLegend(ImPlotLocation_NorthEast);
        if (k > 0 && draw_h) ImPlot::PlotLine("H (harmonic)", h.data(), k, 1.0, 0.0, sh);
        if (k > 0 && draw_p) ImPlot::PlotLine("P (percussive)", p.data(), k, 1.0, 0.0, sp);
        band_tooltip(snap_);
        ImPlot::EndPlot();
    };

    if (hpss_separate_) {
        const float ph = std::max(80.0f, height * 0.5f - ImGui::GetStyle().ItemSpacing.y * 0.5f);
        plot("H(b,t)  -  harmonic", ph, true, false);
        plot("P(b,t)  -  percussive", ph, false, true);
    } else {
        plot("H(b,t), P(b,t)", height, true, true);
    }
}

void App::draw_status()
{
    const pipeline_params_t &p = snap_.params;
    ImGui::PushStyleColor(ImGuiCol_Text, kColDim);
    ImGui::Text("fs %u Hz | N %u | M %u | %.1f frames/s | frames %llu | DSP %.1f us/frame (host) | "
                "ring %u/%u | overruns %llu | GUI %.0f fps",
                p.sample_rate, p.n, snap_.hop, snap_.frames_per_s,
                (unsigned long long)snap_.frames, snap_.dsp_us_per_frame, snap_.ring_fill,
                ring_.capacity(), (unsigned long long)snap_.overruns, ImGui::GetIO().Framerate);
    ImGui::PopStyleColor();
    ImGui::TextUnformatted(status_.c_str());
}
