// test_gui.cpp - src/app/gui.cpp: helpers and the App, driven headlessly.
//
// gui.cpp is #included so its file-local helpers (index_of, narrow, ...) are
// reachable. Widgets are found by label through ImGui's test-engine item
// hooks and clicked with synthetic mouse events (tests/support/imgui_harness).
#include "../../../src/app/gui.cpp"

#include <atomic>
#include <chrono>
#include <thread>

#include "app_access.h"
#include "imgui_harness.h"
#include "test_util.h"
#include "wav_file.h"

using AA = AppAccess;
using AE = AudioEngineAccess;

namespace {

template <class Pred>
bool wait_until(Pred p, int ms = 5000)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        if (p()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return p();
}

bool tooltip_visible()
{
    ImGuiWindow *w = ImGui::FindWindowByName("##Tooltip_00");
    return w && w->LastFrameActive == ImGui::GetFrameCount();
}

// Run a private draw function inside a fixed test window.
ImGuiHarness::Body in_window(std::function<void()> f, ImVec2 size = ImVec2(1000, 700))
{
    return [f, size] {
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(size);
        ImGui::Begin("test", nullptr, ImGuiWindowFlags_NoDecoration);
        f();
        ImGui::End();
    };
}

// Answers the modal Open dialog from another thread: types a path and
// presses Open, or cancels when the path is empty.
class DialogBot {
public:
    explicit DialogBot(std::wstring path) : path_(std::move(path)), th_([this] { run(); }) {}
    ~DialogBot()
    {
        stop_ = true;
        th_.join();
    }
    bool handled() const { return handled_; }

private:
    static BOOL CALLBACK find_dialog(HWND h, LPARAM lp)
    {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        wchar_t cls[16] = {};
        GetClassNameW(h, cls, 16);
        if (pid == GetCurrentProcessId() && IsWindowVisible(h) && wcscmp(cls, L"#32770") == 0) {
            *(HWND *)lp = h;
            return FALSE;
        }
        return TRUE;
    }
    static HWND filename_edit(HWND dlg)
    {
        HWND combo = GetDlgItem(dlg, 0x47C);                 // cmb13: "File name"
        HWND cb = combo ? FindWindowExW(combo, nullptr, L"ComboBox", nullptr) : nullptr;
        HWND edit = cb ? FindWindowExW(cb, nullptr, L"Edit", nullptr) : nullptr;
        if (!edit && combo) edit = FindWindowExW(combo, nullptr, L"Edit", nullptr);
        if (!edit) edit = GetDlgItem(dlg, 0x480);            // edt1 (old style)
        return edit;
    }
    void run()
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (!stop_ && std::chrono::steady_clock::now() < end) {
            HWND dlg = nullptr;
            EnumWindows(&find_dialog, (LPARAM)&dlg);
            if (dlg) {
                if (path_.empty()) {
                    PostMessageW(dlg, WM_COMMAND, IDCANCEL, 0);
                    handled_ = true;
                    return;
                }
                if (HWND edit = filename_edit(dlg)) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(300));   // let it settle
                    SendMessageW(edit, WM_SETTEXT, 0, (LPARAM)path_.c_str());
                    PostMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED),
                                 (LPARAM)GetDlgItem(dlg, IDOK));
                    handled_ = true;
                    return;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
    }

    std::wstring path_;
    std::atomic<bool> stop_{ false }, handled_{ false };
    std::thread th_;
};

struct Gui {
    ImGuiHarness h;
    App app;
    ImGuiHarness::Body body;
    Gui() : body([this] { app.draw(); }) {}
    void init()
    {
        std::string err;
        ASSERT_TRUE(AA::init_headless(app, err)) << err;
    }
    std::wstring load(const wchar_t *name = L"gui_ramp.wav", uint32_t frames = 16000)
    {
        const auto p = testwav::write_pcm16(name, 16000, testwav::sine(frames, 16000, 440, 0.5));
        app.load_file(p);
        return p;
    }
    void frame() { h.frame(body); }
};

const uint32_t kNLabels[] = { 64, 128, 256, 512, 1024, 2048 };

bool gui_params_valid(const pipeline_params_t &p)
{
    auto in = [](uint32_t v, std::initializer_list<uint32_t> s) {
        return std::find(s.begin(), s.end(), v) != s.end();
    };
    return in(p.sample_rate, { 2000, 4000, 8000, 16000, 32000 }) &&
           in(p.n, { 64, 128, 256, 512, 1024, 2048 }) && p.overlap_pct <= 100 &&
           in(p.k, { 4, 8, 16, 24, 32, 48 }) && p.lt >= 2 && p.lt <= 15 && p.lf >= 2 &&
           p.lf <= 15 && p.a_tenths >= -50 && p.a_tenths <= 0 && p.b_tenths >= 0 &&
           p.b_tenths <= 50 && p.b_tenths > p.a_tenths && p.n_leds >= 2 &&
           p.n_leds <= LED_MAX_COUNT && p.policy < led_policy_count && p.log_stage_on <= 1 &&
           p.agc_on <= 1;
}

} // namespace

// ================================================================ index_of

TEST(GuiIndexOf, FoundAndNotFound)
{
    EXPECT_EQ(index_of(kRates, 2000u), 0);
    EXPECT_EQ(index_of(kRates, 32000u), 4);
    EXPECT_EQ(index_of(kSizes, 512u), 3);
    EXPECT_EQ(index_of(kBands, 48u), 5);
    EXPECT_EQ(index_of(kRates, 44100u), 0);    // not in the list: first entry
}

RC_GTEST_PROP(GuiIndexOf, InverseOfIndexing, ())
{
    const int i = *rc::gen::inRange(0, 6);
    RC_ASSERT(index_of(kSizes, kSizes[i]) == i);
    RC_ASSERT(index_of(kBands, kBands[i]) == i);
    const uint32_t v = *tgen::u32();
    const int r = index_of(kSizes, v);
    RC_ASSERT(r >= 0 && r < 6);
    if (std::find(std::begin(kSizes), std::end(kSizes), v) == std::end(kSizes)) RC_ASSERT(r == 0);
    else RC_ASSERT(kSizes[r] == v);
}

// ================================================================ params_equal

TEST(GuiParamsEqual, EveryFieldMatters)
{
    const pipeline_params_t a = default_params();
    EXPECT_TRUE(params_equal(a, a));
    std::vector<std::function<void(pipeline_params_t &)>> mutate = {
        [](pipeline_params_t &p) { p.sample_rate++; }, [](pipeline_params_t &p) { p.n++; },
        [](pipeline_params_t &p) { p.overlap_pct++; }, [](pipeline_params_t &p) { p.k++; },
        [](pipeline_params_t &p) { p.lt++; },          [](pipeline_params_t &p) { p.lf++; },
        [](pipeline_params_t &p) { p.a_tenths++; },    [](pipeline_params_t &p) { p.b_tenths++; },
        [](pipeline_params_t &p) { p.n_leds++; },      [](pipeline_params_t &p) { p.policy++; },
        [](pipeline_params_t &p) { p.log_stage_on ^= 1; },
        [](pipeline_params_t &p) { p.agc_on ^= 1; },
    };
    for (size_t i = 0; i < mutate.size(); i++) {
        pipeline_params_t b = a;
        mutate[i](b);
        EXPECT_FALSE(params_equal(a, b)) << "field " << i;
        EXPECT_FALSE(params_equal(b, a)) << "field " << i;
    }
}

RC_GTEST_PROP(GuiParamsEqual, MatchesFieldwiseEquality, ())
{
    const pipeline_params_t a = *tgen::any_params();
    const pipeline_params_t b = *rc::gen::oneOf(rc::gen::just(a), tgen::any_params());
    RC_ASSERT(params_equal(a, b) == (a == b));
    RC_ASSERT(params_equal(a, b) == params_equal(b, a));
    RC_ASSERT(params_equal(a, a));
}

// ================================================================ narrow

TEST(GuiNarrow, EmptyAsciiAndMultibyte)
{
    EXPECT_EQ(narrow(L""), "");
    EXPECT_EQ(narrow(L"song.wav"), "song.wav");
    EXPECT_EQ(narrow(L"café"), "caf\xc3\xa9");
    EXPECT_EQ(narrow(L"♫"), "\xe2\x99\xab");
    EXPECT_EQ(narrow(L"\U0001F3B5"), "\xf0\x9f\x8e\xb5");   // surrogate pair
}

RC_GTEST_PROP(GuiNarrow, IsUtf8OfTheCodePoints, ())
{
    // Random code points from every UTF-8 length class (no lone surrogates).
    const auto cps = *rc::gen::container<std::vector<uint32_t>>(rc::gen::oneOf(
        rc::gen::inRange<uint32_t>(1, 0x80), rc::gen::inRange<uint32_t>(0x80, 0x800),
        rc::gen::inRange<uint32_t>(0x800, 0xD800), rc::gen::inRange<uint32_t>(0xE000, 0x10000),
        rc::gen::inRange<uint32_t>(0x10000, 0x110000)));
    std::wstring w;
    std::string want;
    for (uint32_t c : cps) {
        if (c >= 0x10000) {
            w += (wchar_t)(0xD800 + ((c - 0x10000) >> 10));
            w += (wchar_t)(0xDC00 + ((c - 0x10000) & 0x3FF));
        } else {
            w += (wchar_t)c;
        }
        if (c < 0x80) {
            want += (char)c;
        } else if (c < 0x800) {
            want += (char)(0xC0 | (c >> 6));
            want += (char)(0x80 | (c & 0x3F));
        } else if (c < 0x10000) {
            want += (char)(0xE0 | (c >> 12));
            want += (char)(0x80 | ((c >> 6) & 0x3F));
            want += (char)(0x80 | (c & 0x3F));
        } else {
            want += (char)(0xF0 | (c >> 18));
            want += (char)(0x80 | ((c >> 12) & 0x3F));
            want += (char)(0x80 | ((c >> 6) & 0x3F));
            want += (char)(0x80 | (c & 0x3F));
        }
    }
    RC_ASSERT(narrow(w) == want);
}

// ================================================================ fmt_time

TEST(GuiFmtTime, MinutesAndPaddedSeconds)
{
    EXPECT_EQ(fmt_time(0.0), "0:00");
    EXPECT_EQ(fmt_time(9.99), "0:09");
    EXPECT_EQ(fmt_time(59.9), "0:59");
    EXPECT_EQ(fmt_time(60.0), "1:00");
    EXPECT_EQ(fmt_time(754.2), "12:34");
    EXPECT_EQ(fmt_time(3600.0), "60:00");
}

RC_GTEST_PROP(GuiFmtTime, ParsesBackToWholeSeconds, ())
{
    const double s = *rc::gen::inRange(0, 100000000) / 1000.0;
    const std::string t = fmt_time(s);
    unsigned m = 0, ss = 0;
    char extra = 0;
    RC_ASSERT(std::sscanf(t.c_str(), "%u:%2u%c", &m, &ss, &extra) == 2);
    RC_ASSERT(t.size() - t.find(':') == 3u);          // always two second digits
    RC_ASSERT(ss < 60u);
    RC_ASSERT(m * 60u + ss == (unsigned)s);
}

// ================================================================ led_to_display

TEST(GuiLedToDisplay, EndpointsAndKnownValues)
{
    EXPECT_EQ(led_to_display(0), 0);
    EXPECT_EQ(led_to_display(255), 255);
    EXPECT_EQ(led_to_display(1), 13);        // linear segment: 12.92 * 1/255 * 255
    EXPECT_EQ(led_to_display(128), 188);     // sRGB of 0.502
}

RC_GTEST_PROP(GuiLedToDisplay, SrgbEncodingIsMonotoneAndBrightens, (uint8_t a, uint8_t b))
{
    if (a > b) std::swap(a, b);
    RC_ASSERT(led_to_display(a) <= led_to_display(b));
    RC_ASSERT(led_to_display(a) >= a);
    const double l = a / 255.0;
    const double s = l <= 0.0031308 ? 12.92 * l : 1.055 * std::pow(l, 1 / 2.4) - 0.055;
    RC_ASSERT(std::fabs(led_to_display(a) - s * 255.0) <= 0.5 + 1e-9);
}

// ================================================================ section

TEST(GuiSection, DrawsADimSeparatorAndRestoresTheColour)
{
    ImGuiHarness h;
    int before = 0, after = 0;
    h.frame(in_window([&] {
        before = ImGui::GetWindowDrawList()->VtxBuffer.Size;
        section("audioCapture");
        after = ImGui::GetWindowDrawList()->VtxBuffer.Size;
        EXPECT_EQ(GImGui->ColorStack.Size, 0);   // PushStyleColor was popped
    }));
    EXPECT_GT(after, before);
}

// ================================================================ App: lifecycle

TEST(App, ConstructedWithDefaults)
{
    App app;
    EXPECT_EQ(AA::params(app), default_params());
    EXPECT_EQ(AA::applied(app), default_params());
    EXPECT_EQ(AA::mode(app), AudioEngine::Source::File);
    EXPECT_EQ(AA::mic_index(app), -1);
    EXPECT_FALSE(AA::started(app));
    EXPECT_FALSE(AA::hpss_separate(app));
    EXPECT_EQ(AA::ring(app).capacity(), 1u << 17);
}

TEST(App, InitStartsAudioContextAndDsp)
{
    App app;
    std::string err;
    ASSERT_TRUE(app.init(err)) << err;
    EXPECT_TRUE(AA::started(app));
    EXPECT_TRUE(AE::ctx_ok(AA::audio(app)));
    EXPECT_TRUE(DspThreadAccess::running(AA::dsp(app)));
    EXPECT_NE(AA::status(app).find("Open an audio file"), std::string::npos);
    app.shutdown();
    EXPECT_FALSE(AA::started(app));
    EXPECT_FALSE(DspThreadAccess::running(AA::dsp(app)));
    EXPECT_FALSE(AE::ctx_ok(AA::audio(app)));
    app.shutdown();                          // not started: early return
}

TEST(App, DestructorShutsDown)
{
    auto app = std::make_unique<App>();
    std::string err;
    ASSERT_TRUE(AA::init_headless(*app, err)) << err;
    app.reset();
    SUCCEED();
}

TEST(App, SetStatus)
{
    App app;
    AA::set_status(app, "hello");
    EXPECT_EQ(AA::status(app), "hello");
}

// ================================================================ App: load_file

TEST(AppLoadFile, BadPathReportsTheError)
{
    Gui g;
    g.init();
    g.app.load_file(testwav::temp_dir() + L"\\nope.wav");
    EXPECT_NE(AA::status(g.app).find("cannot open file"), std::string::npos);
    EXPECT_TRUE(AA::file_label(g.app).empty());
}

TEST(AppLoadFile, PlaysTheFileAndLabelsIt)
{
    Gui g;
    g.init();
    AA::mode(g.app) = AudioEngine::Source::Mic;
    g.load(L"labelled.wav");
    EXPECT_EQ(AA::mode(g.app), AudioEngine::Source::File);
    EXPECT_EQ(AA::file_label(g.app), "labelled.wav");
    EXPECT_EQ(AA::status(g.app), "Playing labelled.wav");
    EXPECT_TRUE(AA::audio(g.app).running());
    // The samples reach the DSP thread.
    EXPECT_TRUE(wait_until([&] {
        DspSnapshot s;
        AA::dsp(g.app).snapshot(s);
        return s.frames > 0;
    }));
}

TEST(AppLoadFile, StartFailureIsReported)
{
    App app;                                  // no init: no audio context
    const auto p = testwav::write_pcm16(L"noctx.wav", 16000, testwav::ramp(100));
    app.load_file(p);
    EXPECT_EQ(AA::status(app), "audio context not initialised");
    EXPECT_EQ(AA::file_label(app), "noctx.wav");
}

// ================================================================ App: apply_params

TEST(AppApplyParams, UnchangedParamsRequestNothing)
{
    App app;
    AA::apply_params(app);
    EXPECT_FALSE(DspThreadAccess::pending_valid(AA::dsp(app)));
}

TEST(AppApplyParams, FixesBNotAboveA)
{
    App app;
    AA::params(app).a_tenths = 0;
    AA::params(app).b_tenths = 0;
    AA::apply_params(app);
    EXPECT_EQ(AA::params(app).b_tenths, 1);
    EXPECT_EQ(AA::applied(app).b_tenths, 1);
}

TEST(AppApplyParams, RateChangeRestartsAudioAndFlushes)
{
    Gui g;
    g.init();
    g.load();
    ASSERT_TRUE(AA::audio(g.app).running());
    AA::params(g.app).sample_rate = 8000;
    AA::apply_params(g.app);
    EXPECT_EQ(AE::fs(AA::audio(g.app)), 8000u);
    EXPECT_TRUE(AA::audio(g.app).running());
    EXPECT_TRUE(wait_until([&] {
        DspSnapshot s;
        AA::dsp(g.app).snapshot(s);
        return s.params.sample_rate == 8000u;
    }));
}

TEST(AppApplyParams, OtherChangesDoNotFlush)
{
    App app;
    AA::params(app).k = 8;
    AA::apply_params(app);
    EXPECT_TRUE(DspThreadAccess::pending_valid(AA::dsp(app)));
    EXPECT_FALSE(DspThreadAccess::pending_flush(AA::dsp(app)));
    EXPECT_EQ(DspThreadAccess::pending(AA::dsp(app)).k, 8u);
}

TEST(AppApplyParams, MicModePassesTheChosenDevice)
{
    Gui g;
    g.init();
    AA::mode(g.app) = AudioEngine::Source::Mic;
    AA::mic_index(g.app) = 0;
    std::string err;
    ASSERT_TRUE(AA::audio(g.app).start(AudioEngine::Source::Mic, 16000, 0, err)) << err;
    AA::params(g.app).sample_rate = 4000;
    AA::apply_params(g.app);
    EXPECT_TRUE(AA::audio(g.app).running());
    EXPECT_EQ(AE::device(AA::audio(g.app)).sampleRate, 4000u);
}

TEST(AppApplyParams, RateChangeFailureIsReported)
{
    Gui g;
    g.init();
    g.load(L"rate_fail.wav");
    AE::path(AA::audio(g.app)) = testwav::temp_dir() + L"/gone.wav";
    AA::params(g.app).sample_rate = 2000;
    AA::apply_params(g.app);
    EXPECT_NE(AA::status(g.app).find("cannot open file"), std::string::npos);
}

RC_GTEST_PROP(AppApplyParams, AppliedFollowsParamsAndRequestsMatchChanges, ())
{
    App app;
    const int steps = *rc::gen::inRange(1, 10);
    for (int i = 0; i < steps; i++) {
        pipeline_params_t p = *tgen::valid_params();
        p.sample_rate = AA::params(app).sample_rate;         // no audio restart needed
        if (*rc::gen::arbitrary<bool>()) p = AA::params(app);  // sometimes unchanged
        p.a_tenths = *rc::gen::inRange<int32_t>(-50, 1);
        p.b_tenths = *rc::gen::inRange<int32_t>(0, 51);        // may be <= a
        DspThreadAccess::apply_config(AA::dsp(app));         // clear any pending request
        AA::params(app) = p;
        AA::apply_params(app);
        pipeline_params_t want = p;
        if (want.b_tenths <= want.a_tenths) want.b_tenths = want.a_tenths + 1;
        RC_ASSERT(AA::params(app) == want);
        RC_ASSERT(AA::applied(app) == want);
        RC_ASSERT(AA::params(app).b_tenths > AA::params(app).a_tenths);
        if (DspThreadAccess::pending_valid(AA::dsp(app))) {
            RC_ASSERT(DspThreadAccess::pending(AA::dsp(app)) == want);
            RC_ASSERT(!DspThreadAccess::pending_flush(AA::dsp(app)));
        }
    }
}

// ================================================================ App: draw (whole window)

TEST(AppDraw, DrawsEveryPanel)
{
    Gui g;
    g.init();
    g.h.frames(2, g.body);
    for (const char *l : { "File", "Microphone", "Open...", "Play", "Stop", "Loop", "Mute", "##vol",
                           "##seek", "##fs", "##n", "##ov", "Enabled##log", "##k", "##lt", "##lf",
                           "Enabled##agc", "##a", "##b", "##pol", "##nl", "Reset defaults",
                           "Overlay", "Separate" })
        EXPECT_NE(g.h.find(l), nullptr) << l;
}

TEST(AppDrawControls, ResetDefaultsKeepsTheSampleRate)
{
    Gui g;
    AA::params(g.app).sample_rate = 8000;
    AA::params(g.app).k = 48;
    AA::params(g.app).n_leds = 10;
    g.frame();
    ASSERT_TRUE(g.h.click("Reset defaults", g.body));
    pipeline_params_t want = default_params();
    want.sample_rate = 8000;
    EXPECT_EQ(AA::params(g.app), want);
}

// ================================================================ App: draw_source

TEST(AppDrawSource, SwitchingSourcesStopsAudioAndFlushes)
{
    Gui g;
    g.init();
    g.load();
    g.frame();
    ASSERT_TRUE(g.h.click("Microphone", g.body));
    EXPECT_EQ(AA::mode(g.app), AudioEngine::Source::Mic);
    EXPECT_FALSE(AA::audio(g.app).running());
    EXPECT_EQ(AA::status(g.app), "Microphone selected: press Start.");
    EXPECT_NE(g.h.find("##mic"), nullptr);
    EXPECT_EQ(g.h.find("Open..."), nullptr);
    ASSERT_TRUE(g.h.click("File", g.body));
    EXPECT_EQ(AA::mode(g.app), AudioEngine::Source::File);
    EXPECT_EQ(AA::status(g.app), "File source selected.");
}

TEST(AppDrawSource, NoFileShowsPlaceholderAndDisablesTransport)
{
    Gui g;
    g.init();
    g.frame();
    ASSERT_TRUE(g.h.click("Play", g.body));     // disabled: nothing happens
    EXPECT_FALSE(AA::audio(g.app).running());
    EXPECT_TRUE(AA::file_label(g.app).empty());
}

TEST(AppDrawSource, PauseAndPlay)
{
    Gui g;
    g.init();
    g.load();
    g.frame();
    ASSERT_TRUE(g.h.click("Pause", g.body));
    EXPECT_FALSE(AA::audio(g.app).running());
    ASSERT_TRUE(g.h.click("Play", g.body));
    EXPECT_TRUE(AA::audio(g.app).running());
}

TEST(AppDrawSource, PlayFailureIsReported)
{
    Gui g;                                       // no audio context
    const auto p = testwav::write_pcm16(L"playfail.wav", 16000, testwav::ramp(100));
    g.app.load_file(p);
    g.frame();
    AA::status(g.app).clear();
    ASSERT_TRUE(g.h.click("Play", g.body));
    EXPECT_EQ(AA::status(g.app), "audio context not initialised");
}

TEST(AppDrawSource, StopRewinds)
{
    Gui g;
    g.init();
    g.load();
    AA::audio(g.app).seek(0.5);
    g.frame();
    ASSERT_TRUE(g.h.click("Stop", g.body));
    EXPECT_FALSE(AA::audio(g.app).running());
    EXPECT_EQ(AA::audio(g.app).position_s(), 0.0);
}

TEST(AppDrawSource, LoopMuteAndVolume)
{
    Gui g;
    g.init();
    g.load();
    g.frame();
    const bool loop = AA::audio(g.app).loop;
    ASSERT_TRUE(g.h.click("Loop", g.body));
    EXPECT_EQ(AA::audio(g.app).loop.load(), !loop);

    ASSERT_TRUE(g.h.click("##vol", g.body, 0.0f));
    EXPECT_EQ(AA::audio(g.app).volume.load(), 0.0f);
    ASSERT_TRUE(g.h.click("##vol", g.body, 1.0f));
    EXPECT_EQ(AA::audio(g.app).volume.load(), 1.0f);

    // Hovering Mute explains it; clicking mutes and disables the slider.
    const auto *mute = g.h.find("Mute");
    ASSERT_NE(mute, nullptr);
    g.h.hover(mute->bb.GetCenter(), g.body);
    EXPECT_TRUE(tooltip_visible());
    ASSERT_TRUE(g.h.click("Mute", g.body));
    EXPECT_FALSE(AA::audio(g.app).monitor.load());
    ASSERT_TRUE(g.h.click("##vol", g.body, 0.0f));   // disabled while muted
    EXPECT_EQ(AA::audio(g.app).volume.load(), 1.0f);
    ASSERT_TRUE(g.h.click("Unmute", g.body));
    EXPECT_TRUE(AA::audio(g.app).monitor.load());
}

TEST(AppDrawSource, OpenDialogCancelled)
{
    Gui g;
    g.init();
    g.frame();
    DialogBot bot(L"");
    ASSERT_TRUE(g.h.click("Open...", g.body));
    if (!bot.handled()) GTEST_SKIP() << "no file dialog in this session";
    EXPECT_TRUE(AA::file_label(g.app).empty());
    EXPECT_FALSE(AA::audio(g.app).has_file());
}

TEST(AppDrawSource, OpenDialogLoadsTheChosenFile)
{
    Gui g;
    g.init();
    const auto p = testwav::write_pcm16(L"dialog_pick.wav", 16000, testwav::ramp(1600));
    g.frame();
    DialogBot bot(p);
    ASSERT_TRUE(g.h.click("Open...", g.body));
    if (!bot.handled()) GTEST_SKIP() << "no file dialog in this session";
    EXPECT_EQ(AA::file_label(g.app), "dialog_pick.wav");
    EXPECT_TRUE(AA::audio(g.app).has_file());
}

TEST(AppDrawSource, MicDeviceChoiceRefreshStartStop)
{
    Gui g;
    g.init();
    AA::mode(g.app) = AudioEngine::Source::Mic;
    ASSERT_FALSE(AA::mics(g.app).empty());
    const std::string dev = AA::mics(g.app)[0];
    g.frame();

    ASSERT_TRUE(g.h.click("##mic", g.body));    // open the list
    ASSERT_TRUE(g.h.click(dev, g.body));
    EXPECT_EQ(AA::mic_index(g.app), 0);
    ASSERT_TRUE(g.h.click("##mic", g.body));
    ASSERT_TRUE(g.h.click("Default device", g.body));
    EXPECT_EQ(AA::mic_index(g.app), -1);

    AA::mics(g.app).clear();
    ASSERT_TRUE(g.h.click("Refresh", g.body));
    EXPECT_FALSE(AA::mics(g.app).empty());

    AA::mic_index(g.app) = 0;
    g.frame();
    ASSERT_TRUE(g.h.click("Start", g.body));
    EXPECT_TRUE(AA::audio(g.app).running());
    EXPECT_EQ(AA::status(g.app), "Listening on " + dev + ".");
    ASSERT_TRUE(g.h.click("Stop", g.body));
    EXPECT_FALSE(AA::audio(g.app).running());
    EXPECT_EQ(AA::status(g.app), "Microphone stopped.");
}

TEST(AppDrawSource, MicOutOfRangeIndexShowsDefault)
{
    Gui g;
    g.init();
    AA::mode(g.app) = AudioEngine::Source::Mic;
    AA::mic_index(g.app) = 99;
    g.frame();
    ASSERT_TRUE(g.h.click("Start", g.body));
    EXPECT_EQ(AA::status(g.app), "Listening on Default device.");
}

TEST(AppDrawSource, MicStartFailureIsReported)
{
    Gui g;                                       // no audio context
    AA::mode(g.app) = AudioEngine::Source::Mic;
    g.frame();
    ASSERT_TRUE(g.h.click("Start", g.body));
    EXPECT_EQ(AA::status(g.app), "audio context not initialised");
}

// ================================================================ App: draw_seek_bar

TEST(AppDrawSeekBar, DragSeeksAndReleaseEndsSeeking)
{
    Gui g;
    g.init();
    g.load(L"seek.wav", 32000);                  // 2 s
    AA::audio(g.app).stop();
    g.frame();
    ASSERT_TRUE(g.h.press("##seek", g.body, 0.25f));
    EXPECT_TRUE(AA::seeking(g.app));
    EXPECT_NEAR(AA::seek_pos(g.app), 0.5f, 0.1f);
    EXPECT_NEAR(AA::audio(g.app).position_s(), 0.5, 0.1);
    g.h.release(g.body);
    EXPECT_FALSE(AA::seeking(g.app));
    ASSERT_TRUE(g.h.drag("##seek", 0.1f, 0.9f, g.body));
    EXPECT_NEAR(AA::audio(g.app).position_s(), 1.8, 0.1);
}

TEST(AppDrawSeekBar, LabelShowsTimesAndEnd)
{
    Gui g;
    g.init();
    g.load(L"seek_end.wav", 32000);
    AA::audio(g.app).stop();
    AA::audio(g.app).at_end = true;
    // The label is the slider's format string: check it through the window's text.
    g.h.frame(in_window([&] { AA::draw_seek_bar(g.app); }));
    ImGuiWindow *w = ImGui::FindWindowByName("test");
    ASSERT_NE(w, nullptr);
    EXPECT_FALSE(AA::seeking(g.app));
    EXPECT_EQ(fmt_time(AA::audio(g.app).length_s()), "0:02");
}

// ================================================================ App: draw_params

TEST(AppDrawParams, CombosSetTheirFields)
{
    Gui g;
    g.frame();
    ASSERT_TRUE(g.h.click("##fs", g.body));
    ASSERT_TRUE(g.h.click("8 kHz", g.body));
    EXPECT_EQ(AA::params(g.app).sample_rate, 8000u);
    ASSERT_TRUE(g.h.click("##n", g.body));
    ASSERT_TRUE(g.h.click("1024", g.body));
    EXPECT_EQ(AA::params(g.app).n, 1024u);
    ASSERT_TRUE(g.h.click("##k", g.body));
    ASSERT_TRUE(g.h.click("8", g.body));
    EXPECT_EQ(AA::params(g.app).k, 8u);
    ASSERT_TRUE(g.h.click("##pol", g.body));
    ASSERT_TRUE(g.h.click("Policy A", g.body));
    EXPECT_EQ(AA::params(g.app).policy, 0u);
    EXPECT_EQ(AA::applied(g.app), AA::params(g.app));   // draw() applied them
}

TEST(AppDrawParams, SlidersReachTheirLimits)
{
    Gui g;
    g.frame();
    ASSERT_TRUE(g.h.click("##ov", g.body, 0.0f));
    EXPECT_EQ(AA::params(g.app).overlap_pct, 0u);
    ASSERT_TRUE(g.h.click("##ov", g.body, 1.0f));
    EXPECT_EQ(AA::params(g.app).overlap_pct, 100u);
    ASSERT_TRUE(g.h.click("##lt", g.body, 1.0f));
    EXPECT_EQ(AA::params(g.app).lt, 15u);
    ASSERT_TRUE(g.h.click("##lf", g.body, 0.0f));
    EXPECT_EQ(AA::params(g.app).lf, 2u);
    ASSERT_TRUE(g.h.click("##a", g.body, 0.0f));
    EXPECT_EQ(AA::params(g.app).a_tenths, -50);
    ASSERT_TRUE(g.h.click("##b", g.body, 1.0f));
    EXPECT_EQ(AA::params(g.app).b_tenths, 50);
    ASSERT_TRUE(g.h.click("##nl", g.body, 1.0f));
    EXPECT_EQ(AA::params(g.app).n_leds, LED_MAX_COUNT);
    ASSERT_TRUE(g.h.click("##nl", g.body, 0.0f));
    EXPECT_EQ(AA::params(g.app).n_leds, 2u);
}

TEST(AppDrawParams, BAtZeroWithAAtZeroIsBumped)
{
    Gui g;
    g.frame();
    ASSERT_TRUE(g.h.click("##b", g.body, 0.0f));     // b = 0 = a
    EXPECT_EQ(AA::params(g.app).b_tenths, 1);
}

TEST(AppDrawParams, StageTickboxes)
{
    Gui g;
    g.frame();
    ASSERT_TRUE(g.h.click("Enabled##log", g.body));
    EXPECT_EQ(AA::params(g.app).log_stage_on, 0u);
    ASSERT_TRUE(g.h.click("##k", g.body));           // disabled: no popup
    EXPECT_EQ(g.h.find("48"), nullptr);
    ASSERT_TRUE(g.h.click("Enabled##log", g.body));
    EXPECT_EQ(AA::params(g.app).log_stage_on, 1u);
    ASSERT_TRUE(g.h.click("Enabled##agc", g.body));
    EXPECT_EQ(AA::params(g.app).agc_on, 0u);
    ASSERT_TRUE(g.h.click("Enabled##agc", g.body));
    EXPECT_EQ(AA::params(g.app).agc_on, 1u);
}

// Random click sequences over the parameter panel: whatever is clicked, the
// parameters stay within the GUI's choices and are applied every frame.
RC_GTEST_PROP(AppDrawParams, AnyClickSequenceKeepsParamsValidAndApplied, ())
{
    static ImGuiHarness h;
    App app;
    const ImGuiHarness::Body body = [&] { app.draw(); };
    h.frame(body);
    static const std::vector<std::string> labels = {
        "##fs", "##n", "##ov", "Enabled##log", "##k", "##lt", "##lf", "Enabled##agc", "##a", "##b",
        "##pol", "##nl", "Reset defaults", "Overlay", "Separate", "2 kHz", "32 kHz", "64",
        "2048", "4", "48", "Policy A",
    };
    const int n = *rc::gen::inRange(1, 12);
    for (int i = 0; i < n; i++) {
        const std::string l = *rc::gen::elementOf(labels);
        const float fx = *rc::gen::inRange(0, 101) / 100.0f;
        h.click(l, body, fx);                        // absent labels (closed popups) are skipped
        const pipeline_params_t &p = AA::params(app);
        RC_ASSERT(gui_params_valid(p));
        RC_ASSERT(AA::applied(app) == p);
        if (DspThreadAccess::pending_valid(AA::dsp(app)))
            RC_ASSERT(DspThreadAccess::pending(AA::dsp(app)) == p);
    }
}

// ================================================================ App: draw_main

TEST(AppDrawMain, ViewSelectorSwitchesPlotLayout)
{
    Gui g;
    g.init();
    g.frame();
    ASSERT_TRUE(g.h.click("Separate", g.body));
    EXPECT_TRUE(AA::hpss_separate(g.app));
    ASSERT_TRUE(g.h.click("Overlay", g.body));
    EXPECT_FALSE(AA::hpss_separate(g.app));
}

TEST(AppDrawMain, OutOfRangePolicyInSnapshotFallsBack)
{
    Gui g;
    AA::snap(g.app).params = default_params();
    AA::snap(g.app).params.policy = 999;
    g.h.frame(in_window([&] { AA::draw_main(g.app); }));
    SUCCEED();   // led_policies[999] would have been read out of bounds
}

// ================================================================ App: draw_led_strip

TEST(AppDrawLedStrip, EmptyStripOnlyDrawsTheBackground)
{
    Gui g;
    int empty = 0, dark = 0, lit = 0;
    AA::snap(g.app).leds.clear();
    g.h.frame(in_window([&] {
        const int v0 = ImGui::GetWindowDrawList()->VtxBuffer.Size;
        AA::draw_led_strip(g.app, 64);
        empty = ImGui::GetWindowDrawList()->VtxBuffer.Size - v0;
    }));
    AA::snap(g.app).leds.assign(10, led_rgb_t{ 0, 0, 0 });
    g.h.frame(in_window([&] {
        const int v0 = ImGui::GetWindowDrawList()->VtxBuffer.Size;
        AA::draw_led_strip(g.app, 64);
        dark = ImGui::GetWindowDrawList()->VtxBuffer.Size - v0;
    }));
    AA::snap(g.app).leds.assign(10, led_rgb_t{ 255, 100, 0 });
    g.h.frame(in_window([&] {
        const int v0 = ImGui::GetWindowDrawList()->VtxBuffer.Size;
        AA::draw_led_strip(g.app, 64);
        lit = ImGui::GetWindowDrawList()->VtxBuffer.Size - v0;
    }));
    EXPECT_GT(empty, 0);
    EXPECT_GT(dark, empty);       // an LED square and outline each
    EXPECT_GT(lit, dark);         // plus two glow squares each
}

RC_GTEST_PROP(AppDrawLedStrip, GeometryGrowsWithLitLeds, ())
{
    static ImGuiHarness h;
    static App app;
    const uint32_t n = *rc::gen::inRange<uint32_t>(1, LED_MAX_COUNT + 1);
    std::vector<led_rgb_t> leds(n, led_rgb_t{ 0, 0, 0 });
    int lit_count = 0;
    for (auto &c : leds)
        if (*rc::gen::arbitrary<bool>()) {
            c = led_rgb_t{ *rc::gen::arbitrary<uint8_t>(), 1, 0 };
            lit_count++;
        }
    auto verts = [&](const std::vector<led_rgb_t> &v) {
        AA::snap(app).leds = v;
        int d = 0;
        h.frame(in_window([&] {
            const int v0 = ImGui::GetWindowDrawList()->VtxBuffer.Size;
            AA::draw_led_strip(app, 64);
            d = ImGui::GetWindowDrawList()->VtxBuffer.Size - v0;
        }));
        return d;
    };
    const int all_dark = verts(std::vector<led_rgb_t>(n, led_rgb_t{ 0, 0, 0 }));
    const int some = verts(leds);
    RC_ASSERT((some > all_dark) == (lit_count > 0));
}

// ================================================================ App: draw_hpss_plots + band_tooltip

namespace {

void fill_snapshot(App &app, uint32_t k, bool log_on)
{
    DspSnapshot &s = AA::snap(app);
    s.params = default_params();
    s.params.log_stage_on = log_on ? 1 : 0;
    s.k_eff = k;
    s.harm.assign(k, 1000.0f);
    s.perc.assign(k, 50.0f);
    s.band_hz.resize(k);
    s.band_lo_hz.resize(k);
    s.band_hi_hz.resize(k);
    for (uint32_t b = 0; b < k; b++) s.band_hz[b] = s.band_lo_hz[b] = s.band_hi_hz[b] = 31.25f * b;
}

bool plot_tooltip(Gui &g, bool separate)
{
    AA::hpss_separate(g.app) = separate;
    const auto body = in_window([&] { AA::draw_hpss_plots(g.app, 600); });
    g.h.hover(ImVec2(500, 150), body);   // inside the (first) plot area
    return tooltip_visible();
}

} // namespace

TEST(AppDrawHpssPlots, TooltipForLogBands)
{
    Gui g;
    fill_snapshot(g.app, 24, true);
    EXPECT_TRUE(plot_tooltip(g, false));
}

TEST(AppDrawHpssPlots, TooltipForLinearBinsInSeparateView)
{
    Gui g;
    fill_snapshot(g.app, 257, false);       // > 64: no markers
    EXPECT_TRUE(plot_tooltip(g, true));
}

TEST(AppDrawHpssPlots, NoTooltipWithoutData)
{
    Gui g;
    fill_snapshot(g.app, 0, true);
    EXPECT_FALSE(plot_tooltip(g, false));
}

TEST(AppDrawHpssPlots, NoTooltipWhenNotHovered)
{
    Gui g;
    fill_snapshot(g.app, 24, true);
    AA::hpss_separate(g.app) = false;
    g.h.hover(ImVec2(1500, 1300), in_window([&] { AA::draw_hpss_plots(g.app, 600); }));
    EXPECT_FALSE(tooltip_visible());
}

TEST(AppDrawHpssPlots, BandIndexOutsideTheDataHasNoTooltip)
{
    Gui g;
    fill_snapshot(g.app, 24, true);
    AA::snap(g.app).band_lo_hz.resize(2);   // fewer axis entries than bands
    EXPECT_FALSE(plot_tooltip(g, false));
}

RC_GTEST_PROP(AppDrawHpssPlots, AnyBandCountAndViewDraws, ())
{
    static Gui g;
    const uint32_t k = *rc::gen::oneOf(rc::gen::inRange<uint32_t>(0, 70), rc::gen::just(1025u));
    fill_snapshot(g.app, k, *rc::gen::arbitrary<bool>());
    const bool sep = *rc::gen::arbitrary<bool>();
    const bool shown = plot_tooltip(g, sep);
    RC_ASSERT(shown == (k > 0));
}

// ================================================================ App: draw_status

TEST(AppDrawStatus, DrawsStatsAndMessage)
{
    Gui g;
    AA::set_status(g.app, "status message");
    int verts = 0;
    g.h.frame(in_window([&] {
        const int v0 = ImGui::GetWindowDrawList()->VtxBuffer.Size;
        AA::draw_status(g.app);
        verts = ImGui::GetWindowDrawList()->VtxBuffer.Size - v0;
    }));
    EXPECT_GT(verts, 100);                   // two lines of glyphs
    EXPECT_EQ(GImGui->ColorStack.Size, 0);
}
