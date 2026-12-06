// test_main_window.cpp - src/app/main.cpp: window, GL context, theme,
// message handling and WinMain.
//
// main.cpp is #included so its file-local functions and globals (g_app,
// g_ready, render_frame, create_gl, ...) are reachable. Windows are created
// hidden, except by the WinMain smoke test, which opens the real window for a
// moment and closes it.
#include "../../../src/app/main.cpp"

#include <shlobj.h>   // DROPFILES

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <thread>

#include "app_access.h"
#include "imgui_harness.h"
#include "test_util.h"
#include "wav_file.h"

using AA = AppAccess;

namespace {

// A hidden top-level window with its own class.
struct TestWindow {
    HWND hwnd = nullptr;
    explicit TestWindow(WNDPROC proc = &DefWindowProcW)
    {
        static int n = 0;
        cls_ = L"LedSimToolTest" + std::to_wstring(n++);
        WNDCLASSEXW wc{ sizeof(wc), CS_OWNDC, proc, 0, 0, GetModuleHandleW(nullptr), nullptr,
                        nullptr, nullptr, nullptr, cls_.c_str(), nullptr };
        RegisterClassExW(&wc);
        hwnd = CreateWindowW(cls_.c_str(), L"test", WS_OVERLAPPEDWINDOW, 0, 0, 640, 480, nullptr,
                             nullptr, GetModuleHandleW(nullptr), nullptr);
    }
    ~TestWindow()
    {
        if (hwnd) DestroyWindow(hwnd);
        UnregisterClassW(cls_.c_str(), GetModuleHandleW(nullptr));
        MSG m;   // swallow the WM_QUIT a WM_DESTROY through wnd_proc may post
        while (PeekMessageW(&m, nullptr, WM_QUIT, WM_QUIT, PM_REMOVE)) {}
    }

private:
    std::wstring cls_;
};

// Reset main.cpp's globals around every test.
struct Globals {
    Globals() { reset(); }
    ~Globals() { reset(); }
    static void reset()
    {
        g_rc = nullptr;
        g_dc = nullptr;
        g_width = 1400;
        g_height = 860;
        g_app = nullptr;
        g_ready = false;
        g_in_frame = false;
    }
};

// A DROPFILES block naming one file, as Explorer would send.
HDROP make_hdrop(const std::wstring &path)
{
    const size_t bytes = sizeof(DROPFILES) + (path.size() + 2) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GHND, bytes);
    auto *df = static_cast<DROPFILES *>(GlobalLock(mem));
    df->pFiles = sizeof(DROPFILES);
    df->fWide = TRUE;
    auto *names = reinterpret_cast<wchar_t *>(reinterpret_cast<char *>(df) + sizeof(DROPFILES));
    std::copy(path.begin(), path.end(), names);   // GHND zeroed the double terminator
    GlobalUnlock(mem);
    return static_cast<HDROP>(mem);
}

// Drain this thread's queue; true if a WM_QUIT was in it. (WM_QUIT is only
// generated once no other message is waiting, so a filtered peek can miss it.)
bool quit_posted()
{
    MSG m;
    bool quit = false;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) quit = true;
    }
    return quit;
}

// The current context's OpenGL major version (from GL_VERSION, which a 1.x
// context also reports). 0 if no context is current.
int current_gl_major()
{
    const char *v = (const char *)glGetString(GL_VERSION);
    return v ? std::atoi(v) : 0;
}

// Whether a window here gets an OpenGL 3 context from create_gl(). Not
// cached: a machine's renderer can change under a running process (a remote
// desktop session gets Microsoft's 1.1 software renderer).
bool gl3_available()
{
    Globals globals;
    TestWindow w;
    if (!w.hwnd || !create_gl(w.hwnd)) return false;
    const bool ok = current_gl_major() >= 3;
    destroy_gl(w.hwnd);
    return ok;
}

// Everything render_frame() needs: GL, ImGui + ImPlot, both backends, an App.
struct RenderRig {
    Globals globals;
    TestWindow win{ &wnd_proc };
    ImGuiContext *ctx = nullptr;
    ImPlotContext *plot = nullptr;
    App app;
    bool ok = false;

    RenderRig()
    {
        if (!win.hwnd || !create_gl(win.hwnd)) return;
        // The OpenGL3 backend must not be initialised on a 1.x context: its
        // loader fails once, then a second Init() gets past it and calls GL 3
        // entry points that are null.
        if (current_gl_major() < 3) return;
        // CreateContext() keeps an earlier current context current.
        ctx = ImGui::CreateContext();
        ImGui::SetCurrentContext(ctx);
        plot = ImPlot::CreateContext();
        ImPlot::SetCurrentContext(plot);
        ImGui::GetIO().IniFilename = nullptr;
        apply_dark_theme(1.0f);
        ImGui_ImplWin32_InitForOpenGL(win.hwnd);
        if (!ImGui_ImplOpenGL3_Init()) {     // needs OpenGL 3
            ImGui_ImplWin32_Shutdown();
            return;
        }
        std::string err;
        if (!AA::init_headless(app, err)) return;
        g_app = &app;
        g_ready = true;
        ok = true;
    }
    ~RenderRig()
    {
        g_ready = false;
        g_app = nullptr;
        app.shutdown();
        if (ctx) {
            if (ok) {
                ImGui_ImplOpenGL3_Shutdown();
                ImGui_ImplWin32_Shutdown();
            }
            ImPlot::DestroyContext(plot);
            ImGui::DestroyContext(ctx);
        }
        if (g_rc || g_dc) destroy_gl(win.hwnd);
    }
};

} // namespace

// ================================================================ create_gl / destroy_gl

TEST(MainCreateGl, MakesACurrentContextAndDestroyGlReleasesIt)
{
    Globals globals;
    TestWindow w;
    ASSERT_NE(w.hwnd, nullptr);
    ASSERT_TRUE(create_gl(w.hwnd));
    EXPECT_NE(g_dc, nullptr);
    EXPECT_NE(g_rc, nullptr);
    EXPECT_EQ(wglGetCurrentContext(), g_rc);
    // 3.x when the driver offers it; Microsoft's software renderer (remote
    // desktop, no GPU driver) stays at 1.1 and create_gl() still succeeds.
    if (current_gl_major() < 3) {
        std::printf("    note: OpenGL %s only (no 3.x driver here)\n", (const char *)glGetString(GL_VERSION));
    }
    EXPECT_GE(current_gl_major(), 1);
    PIXELFORMATDESCRIPTOR pfd{};
    DescribePixelFormat(g_dc, GetPixelFormat(g_dc), sizeof(pfd), &pfd);
    EXPECT_TRUE(pfd.dwFlags & PFD_DOUBLEBUFFER);
    EXPECT_TRUE(pfd.dwFlags & PFD_SUPPORT_OPENGL);
    destroy_gl(w.hwnd);
    EXPECT_EQ(wglGetCurrentContext(), nullptr);
}

TEST(MainCreateGl, FailsWhenThePixelFormatCannotBeSet)
{
    Globals globals;
    TestWindow w;
    ASSERT_NE(w.hwnd, nullptr);
    // A window's pixel format can be set only once: give it one that differs
    // from what create_gl() will choose.
    HDC dc = GetDC(w.hwnd);
    PIXELFORMATDESCRIPTOR want{};
    want.nSize = sizeof(want);
    want.nVersion = 1;
    want.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    want.iPixelType = PFD_TYPE_RGBA;
    want.cColorBits = 32;
    const int chosen = ChoosePixelFormat(dc, &want);
    const int count = DescribePixelFormat(dc, 1, sizeof(want), nullptr);
    int other = 0;
    for (int i = 1; i <= count && !other; i++) {
        PIXELFORMATDESCRIPTOR d{};
        DescribePixelFormat(dc, i, sizeof(d), &d);
        if (i != chosen && (d.dwFlags & PFD_DRAW_TO_WINDOW)) other = i;
    }
    ASSERT_NE(other, 0);
    PIXELFORMATDESCRIPTOR d{};
    DescribePixelFormat(dc, other, sizeof(d), &d);
    ASSERT_TRUE(SetPixelFormat(dc, other, &d));
    ReleaseDC(w.hwnd, dc);

    EXPECT_FALSE(create_gl(w.hwnd));
    EXPECT_EQ(g_rc, nullptr);
    destroy_gl(w.hwnd);          // safe after a failure (releases the DC only)
}

TEST(MainDestroyGl, NothingCreatedIsSafe)
{
    Globals globals;
    TestWindow w;
    destroy_gl(w.hwnd);
    EXPECT_EQ(wglGetCurrentContext(), nullptr);
}

// ================================================================ apply_dark_theme

TEST(MainApplyDarkTheme, ColoursRoundingAndScale)
{
    ImGuiHarness h;
    apply_dark_theme(2.0f);
    const ImGuiStyle &s = ImGui::GetStyle();
    EXPECT_EQ(s.WindowRounding, 0.0f);
    EXPECT_EQ(s.ChildRounding, 12.0f);
    EXPECT_EQ(s.FrameRounding, 8.0f);
    EXPECT_EQ(s.FramePadding.x, 16.0f);
    EXPECT_EQ(s.ItemSpacing.y, 12.0f);
    EXPECT_EQ(s.FontScaleDpi, 2.0f);
    EXPECT_EQ(s.WindowBorderSize, 0.0f);
    const ImVec4 bg = s.Colors[ImGuiCol_WindowBg];
    EXPECT_FLOAT_EQ(bg.x, 0.075f);
    EXPECT_FLOAT_EQ(bg.z, 0.086f);
    EXPECT_FLOAT_EQ(s.Colors[ImGuiCol_CheckMark].z, 0.96f);   // accent
    EXPECT_FLOAT_EQ(ImPlot::GetStyle().Colors[ImPlotCol_PlotBg].x, 0.075f);
    EXPECT_FLOAT_EQ(ImPlot::GetStyle().Colors[ImPlotCol_LegendBg].w, 0.85f);
}

RC_GTEST_PROP(MainApplyDarkTheme, SizesScaleAndColoursDoNot, ())
{
    static ImGuiHarness h;
    h.make_current();
    const float scale = *rc::gen::inRange(50, 400) / 100.0f;
    apply_dark_theme(1.0f);
    const ImGuiStyle base = ImGui::GetStyle();
    apply_dark_theme(scale);
    const ImGuiStyle &s = ImGui::GetStyle();
    RC_ASSERT(s.FontScaleDpi == scale);
    // ScaleAllSizes truncates to whole pixels.
    RC_ASSERT(s.FramePadding.x == ImTrunc(base.FramePadding.x * scale));
    RC_ASSERT(s.ItemSpacing.x == ImTrunc(base.ItemSpacing.x * scale));
    RC_ASSERT(s.WindowPadding.y == ImTrunc(base.WindowPadding.y * scale));
    RC_ASSERT(s.ChildRounding == ImTrunc(base.ChildRounding * scale));
    for (int c = 0; c < ImGuiCol_COUNT; c++) {
        RC_ASSERT(s.Colors[c].x == base.Colors[c].x && s.Colors[c].w == base.Colors[c].w);
    }
}

// ================================================================ render_frame

TEST(MainRenderFrame, GuardsAgainstEarlyAndReentrantCalls)
{
    Globals globals;
    ImGuiHarness h;
    const int frame = ImGui::GetFrameCount();
    render_frame();                          // not ready
    App app;
    g_app = &app;
    g_in_frame = true;
    g_ready = true;
    render_frame();                          // re-entered from WM_SIZE
    EXPECT_TRUE(g_in_frame);
    g_in_frame = false;
    g_app = nullptr;
    render_frame();                          // no app
    EXPECT_EQ(ImGui::GetFrameCount(), frame);
    EXPECT_FALSE(g_in_frame);
}

TEST(MainRenderFrame, DrawsAndPresentsOneFrame)
{
    RenderRig rig;
    if (!rig.ok) GTEST_SKIP() << "no OpenGL 3 context here";
    const int before = ImGui::GetFrameCount();
    render_frame();
    render_frame();
    EXPECT_EQ(ImGui::GetFrameCount(), before + 2);
    EXPECT_FALSE(g_in_frame);
    EXPECT_GT(ImGui::GetDrawData()->TotalVtxCount, 0);
    GLint vp[4] = {};
    glGetIntegerv(GL_VIEWPORT, vp);
    EXPECT_EQ(vp[2], g_width);
    EXPECT_EQ(vp[3], g_height);
}

// ================================================================ wnd_proc

TEST(MainWndProc, EraseBackgroundIsSuppressed)
{
    Globals globals;
    TestWindow w(&wnd_proc);
    EXPECT_EQ(wnd_proc(w.hwnd, WM_ERASEBKGND, 0, 0), 1);
}

TEST(MainWndProc, AltMenuIsDisabledOtherSysCommandsPassThrough)
{
    Globals globals;
    TestWindow w(&wnd_proc);
    EXPECT_EQ(wnd_proc(w.hwnd, WM_SYSCOMMAND, SC_KEYMENU, 0), 0);
    EXPECT_EQ(wnd_proc(w.hwnd, WM_SYSCOMMAND, SC_KEYMENU | 0x3, 'f'), 0);   // low bits ignored
    EXPECT_EQ(wnd_proc(w.hwnd, WM_SYSCOMMAND, 0x0010, 0), 0);  // unknown: DefWindowProc
    EXPECT_EQ(wnd_proc(w.hwnd, WM_USER + 7, 1, 2), 0);           // unhandled message
}

TEST(MainWndProc, SizeUpdatesTheViewportUnlessMinimised)
{
    Globals globals;
    TestWindow w(&wnd_proc);
    EXPECT_EQ(wnd_proc(w.hwnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(800, 600)), 0);
    EXPECT_EQ(g_width, 800);
    EXPECT_EQ(g_height, 600);
    EXPECT_EQ(wnd_proc(w.hwnd, WM_SIZE, SIZE_MINIMIZED, MAKELPARAM(0, 0)), 0);
    EXPECT_EQ(g_width, 800);                 // minimised: kept
    EXPECT_EQ(g_height, 600);
}

TEST(MainWndProc, SizeRedrawsWhenReady)
{
    RenderRig rig;
    if (!rig.ok) GTEST_SKIP() << "no OpenGL 3 context here";
    const int before = ImGui::GetFrameCount();
    EXPECT_EQ(wnd_proc(rig.win.hwnd, WM_SIZE, SIZE_MAXIMIZED, MAKELPARAM(1024, 700)), 0);
    EXPECT_EQ(ImGui::GetFrameCount(), before + 1);
    EXPECT_EQ(g_width, 1024);
}

TEST(MainWndProc, ImGuiConsumesMessagesItHandles)
{
    RenderRig rig;
    if (!rig.ok) GTEST_SKIP() << "no OpenGL 3 context here";
    // WM_SETCURSOR over the client area: the backend sets the cursor and
    // reports the message handled, so wnd_proc returns at once.
    EXPECT_EQ(wnd_proc(rig.win.hwnd, WM_SETCURSOR, (WPARAM)rig.win.hwnd, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE)), 1);
}

TEST(MainWndProc, DroppedFileIsLoaded)
{
    Globals globals;
    TestWindow w(&wnd_proc);
    App app;
    std::string err;
    ASSERT_TRUE(AA::init_headless(app, err)) << err;   // silent null backend
    g_app = &app;
    const auto p = testwav::write_pcm16(L"dropped.wav", 16000, testwav::ramp(160));
    EXPECT_EQ(wnd_proc(w.hwnd, WM_DROPFILES, (WPARAM)make_hdrop(p), 0), 0);
    EXPECT_EQ(AA::file_label(app), "dropped.wav");
    EXPECT_TRUE(AA::audio(app).has_file());
    EXPECT_EQ(AA::status(app), "Playing dropped.wav");
    g_app = nullptr;
    app.shutdown();
}

TEST(MainWndProc, DropWithoutAppIsIgnored)
{
    Globals globals;
    TestWindow w(&wnd_proc);
    const auto p = testwav::write_pcm16(L"dropped2.wav", 16000, testwav::ramp(16));
    EXPECT_EQ(wnd_proc(w.hwnd, WM_DROPFILES, (WPARAM)make_hdrop(p), 0), 0);
}

TEST(MainWndProc, DestroyPostsQuit)
{
    Globals globals;
    TestWindow w(&wnd_proc);
    EXPECT_FALSE(quit_posted());
    EXPECT_EQ(wnd_proc(w.hwnd, WM_DESTROY, 0, 0), 0);
    EXPECT_TRUE(quit_posted());
}

RC_GTEST_PROP(MainWndProc, SizeTracksAnyRestoredOrMaximisedSize, ())
{
    Globals globals;
    static TestWindow w(&wnd_proc);
    const int cw = *rc::gen::inRange(0, 65536), ch = *rc::gen::inRange(0, 65536);
    const WPARAM kind = *rc::gen::element<WPARAM>(WPARAM{ SIZE_RESTORED }, WPARAM{ SIZE_MAXIMIZED }, WPARAM{ SIZE_MINIMIZED });
    const int w0 = g_width, h0 = g_height;
    RC_ASSERT(wnd_proc(w.hwnd, WM_SIZE, kind, MAKELPARAM(cw, ch)) == 0);
    if (kind == SIZE_MINIMIZED) {
        RC_ASSERT(g_width == w0 && g_height == h0);
    } else {
        RC_ASSERT(g_width == cw && g_height == ch);
    }
}

// ================================================================ WinMain

// Runs the real WinMain. With OpenGL 3 it opens the window, which is then
// minimised and restored (the IsIconic branch) and closed the way the user
// would: WinMain returns 0. Without OpenGL 3 (Microsoft's 1.1 software
// renderer) it reports the error in a message box, which is dismissed, and
// returns 1. Either way it must leave main.cpp's globals reset and no window
// or ImGui context behind.
TEST(MainWinMain, RunsUntilTheWindowIsClosedOrReportsMissingOpenGL3)
{
    const bool gl3 = gl3_available();
    Globals globals;
    std::atomic<bool> window_seen{ false }, error_box_seen{ false };
    std::thread user([&] {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        auto wait_for = [&](const wchar_t *cls, const wchar_t *title) {
            HWND h = nullptr;
            while (!h && std::chrono::steady_clock::now() < end) {
                h = FindWindowW(cls, title);
                if (!h) std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            return h;
        };
        HWND hwnd = wait_for(L"LedSimTool", L"LED Sim Tool");
        if (!hwnd) return;
        window_seen = true;
        if (!gl3) {
            // The error box (a dialog with the app's title) blocks WinMain.
            HWND box = wait_for(L"#32770", L"LED Sim Tool");
            if (!box) return;
            error_box_seen = true;
            // Press OK until the box goes: a message posted while it is
            // still being created can be lost.
            while (IsWindow(box) && std::chrono::steady_clock::now() < end) {
                PostMessageW(box, WM_COMMAND, IDOK, 0);
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(300));   // some frames
        ShowWindow(hwnd, SW_MINIMIZE);
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        ShowWindow(hwnd, SW_RESTORE);
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        error_box_seen = FindWindowW(L"#32770", L"LED Sim Tool") != nullptr;
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    });
    // WinMain's CreateContext() calls must make their contexts current.
    ImGui::SetCurrentContext(nullptr);
    ImPlot::SetCurrentContext(nullptr);
    const int rc = WinMain(GetModuleHandleW(nullptr), nullptr, const_cast<char *>(""), SW_SHOWNOACTIVATE);
    user.join();
    quit_posted();   // the error path's DestroyWindow leaves a WM_QUIT behind
    std::printf("    note: WinMain ran the %s path\n", gl3 ? "OpenGL 3" : "no-OpenGL-3 error");
    EXPECT_TRUE(window_seen);
    EXPECT_EQ(error_box_seen, !gl3);
    EXPECT_EQ(rc, gl3 ? 0 : 1);
    EXPECT_FALSE(g_ready);
    EXPECT_EQ(g_app, nullptr);
    EXPECT_EQ(FindWindowW(L"LedSimTool", nullptr), nullptr);
    EXPECT_EQ(ImGui::GetCurrentContext(), nullptr);
}
