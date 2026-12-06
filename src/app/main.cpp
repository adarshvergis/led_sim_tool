// main.cpp - Win32 + OpenGL3 window hosting Dear ImGui / ImPlot.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#include <GL/gl.h>

#include <cstdio>
#include <string>

#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_win32.h"
#include "implot.h"

#include "gui.h"

namespace {

HGLRC g_rc = nullptr;
HDC g_dc = nullptr;
int g_width = 1400;
int g_height = 860;
App *g_app = nullptr;
bool g_ready = false;      // ImGui and GL are set up, frames may be rendered
bool g_in_frame = false;   // guards against re-entry from WM_SIZE

// Render and present one frame at the current client size.
void render_frame()
{
    if (!g_ready || g_in_frame || !g_app) return;
    g_in_frame = true;
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    g_app->draw();
    ImGui::Render();

    glViewport(0, 0, g_width, g_height);
    glClearColor(0.075f, 0.078f, 0.086f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    ::SwapBuffers(g_dc);
    g_in_frame = false;
}

bool create_gl(HWND hwnd)
{
    g_dc = ::GetDC(hwnd);
    PIXELFORMATDESCRIPTOR pfd{};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    int pf = ::ChoosePixelFormat(g_dc, &pfd);
    if (pf == 0 || !::SetPixelFormat(g_dc, pf, &pfd)) return false;

    HGLRC temp = wglCreateContext(g_dc);
    if (!temp || !wglMakeCurrent(g_dc, temp)) return false;
    g_rc = temp;

    // Prefer a 3.0 context when the driver only gave a legacy one.
    GLint major = 0;
    glGetIntegerv(0x821B, &major);   // GL_MAJOR_VERSION
    if (major < 3) {
        typedef HGLRC(WINAPI * CreateCtxAttribs)(HDC, HGLRC, const int *);
        auto create = (CreateCtxAttribs)(void *)wglGetProcAddress("wglCreateContextAttribsARB");
        const int attribs[] = { 0x2091, 3, 0x2092, 0, 0 };
        HGLRC rc = create ? create(g_dc, nullptr, attribs) : nullptr;
        if (rc) {
            wglMakeCurrent(nullptr, nullptr);
            wglDeleteContext(temp);
            g_rc = rc;
            wglMakeCurrent(g_dc, g_rc);
        }
    }

    // VSync, so the GUI does not spin.
    typedef BOOL(WINAPI * SwapIntervalFn)(int);
    auto swap = (SwapIntervalFn)(void *)wglGetProcAddress("wglSwapIntervalEXT");
    if (swap) swap(1);
    return true;
}

void destroy_gl(HWND hwnd)
{
    wglMakeCurrent(nullptr, nullptr);
    if (g_rc) wglDeleteContext(g_rc);
    if (g_dc) ::ReleaseDC(hwnd, g_dc);
}

void apply_dark_theme(float scale)
{
    ImGui::StyleColorsDark();
    ImGuiStyle &s = ImGui::GetStyle();
    s.WindowRounding = 0.0f;
    s.ChildRounding = 6.0f;
    s.FrameRounding = 4.0f;
    s.GrabRounding = 4.0f;
    s.PopupRounding = 4.0f;
    s.WindowPadding = ImVec2(10, 10);
    s.FramePadding = ImVec2(8, 4);
    s.ItemSpacing = ImVec2(8, 6);
    s.WindowBorderSize = 0.0f;
    s.ChildBorderSize = 1.0f;

    ImVec4 *c = s.Colors;
    const ImVec4 bg(0.075f, 0.078f, 0.086f, 1.0f);
    const ImVec4 panel(0.105f, 0.110f, 0.122f, 1.0f);
    const ImVec4 frame(0.155f, 0.162f, 0.180f, 1.0f);
    const ImVec4 accent(0.32f, 0.56f, 0.96f, 1.0f);
    c[ImGuiCol_WindowBg] = bg;
    c[ImGuiCol_ChildBg] = panel;
    c[ImGuiCol_PopupBg] = panel;
    c[ImGuiCol_Border] = ImVec4(0.20f, 0.21f, 0.24f, 1.0f);
    c[ImGuiCol_FrameBg] = frame;
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.20f, 0.21f, 0.24f, 1.0f);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.24f, 0.25f, 0.29f, 1.0f);
    c[ImGuiCol_Button] = frame;
    c[ImGuiCol_ButtonHovered] = ImVec4(0.22f, 0.24f, 0.29f, 1.0f);
    c[ImGuiCol_ButtonActive] = accent;
    c[ImGuiCol_Header] = frame;
    c[ImGuiCol_HeaderHovered] = ImVec4(0.22f, 0.24f, 0.29f, 1.0f);
    c[ImGuiCol_HeaderActive] = accent;
    c[ImGuiCol_CheckMark] = accent;
    c[ImGuiCol_SliderGrab] = accent;
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.45f, 0.66f, 1.0f, 1.0f);
    c[ImGuiCol_PlotHistogram] = accent;
    c[ImGuiCol_Separator] = ImVec4(0.20f, 0.21f, 0.24f, 1.0f);
    c[ImGuiCol_Text] = ImVec4(0.90f, 0.91f, 0.93f, 1.0f);

    s.ScaleAllSizes(scale);
    s.FontScaleDpi = scale;

    ImPlot::StyleColorsDark();
    ImPlotStyle &ps = ImPlot::GetStyle();
    ps.Colors[ImPlotCol_FrameBg] = panel;
    ps.Colors[ImPlotCol_PlotBg] = bg;
    ps.Colors[ImPlotCol_PlotBorder] = ImVec4(0.20f, 0.21f, 0.24f, 1.0f);
    ps.Colors[ImPlotCol_LegendBg] = ImVec4(0.10f, 0.11f, 0.12f, 0.85f);
}

} // namespace

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

static LRESULT WINAPI wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wp, lp)) return true;
    switch (msg) {
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) {
            g_width = LOWORD(lp);
            g_height = HIWORD(lp);
            // Redraw right away: during a resize drag or maximise the main
            // loop is not running, and the window would show stale content.
            render_frame();
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;   // GL paints the whole client area; avoid flicker
    case WM_DROPFILES: {
        HDROP drop = (HDROP)wp;
        wchar_t path[MAX_PATH];
        if (DragQueryFileW(drop, 0, path, MAX_PATH) && g_app) g_app->load_file(path);
        DragFinish(drop);
        return 0;
    }
    case WM_SYSCOMMAND:
        if ((wp & 0xfff0) == SC_KEYMENU) return 0;   // no ALT menu
        break;
    case WM_DESTROY:
        ::PostQuitMessage(0);
        return 0;
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE, LPSTR, int)
{
    ImGui_ImplWin32_EnableDpiAwareness();
    const float scale = ImGui_ImplWin32_GetDpiScaleForMonitor(
        ::MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY));

    WNDCLASSEXW wc{ sizeof(wc), CS_OWNDC, wnd_proc, 0, 0, inst, nullptr,
                    ::LoadCursor(nullptr, IDC_ARROW), nullptr, nullptr, L"LedSimTool", nullptr };
    ::RegisterClassExW(&wc);
    HWND hwnd = ::CreateWindowW(wc.lpszClassName, L"LED Sim Tool", WS_OVERLAPPEDWINDOW, 80, 60,
                                (int)(1400 * scale), (int)(860 * scale), nullptr, nullptr, inst, nullptr);
    if (!create_gl(hwnd)) {
        ::MessageBoxW(hwnd, L"Could not create an OpenGL context.", L"LED Sim Tool", MB_ICONERROR);
        destroy_gl(hwnd);
        ::DestroyWindow(hwnd);
        return 1;
    }
    ::DragAcceptFiles(hwnd, TRUE);
    ::ShowWindow(hwnd, SW_SHOWDEFAULT);
    ::UpdateWindow(hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    if (::GetFileAttributesW(L"C:\\Windows\\Fonts\\segoeui.ttf") != INVALID_FILE_ATTRIBUTES)
        io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 16.0f);
    apply_dark_theme(scale);

    ImGui_ImplWin32_InitForOpenGL(hwnd);
    if (!ImGui_ImplOpenGL3_Init()) {
        // A 1.x context (no GPU driver, or a Remote Desktop session).
        ::MessageBoxW(hwnd, L"The GUI needs OpenGL 3.0 or later.", L"LED Sim Tool", MB_ICONERROR);
        ImGui_ImplWin32_Shutdown();
        ImPlot::DestroyContext();
        ImGui::DestroyContext();
        destroy_gl(hwnd);
        ::DestroyWindow(hwnd);
        ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return 1;
    }

    App app;
    app.hwnd = hwnd;
    g_app = &app;
    std::string err;
    if (!app.init(err)) {
        std::wstring w(err.begin(), err.end());
        ::MessageBoxW(hwnd, w.c_str(), L"LED Sim Tool - audio", MB_ICONWARNING);
    }
    g_ready = true;

    bool done = false;
    while (!done) {
        MSG msg;
        while (::PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            ::TranslateMessage(&msg);
            ::DispatchMessage(&msg);
            if (msg.message == WM_QUIT) done = true;
        }
        if (done) break;
        if (::IsIconic(hwnd)) {
            ::Sleep(10);
            continue;
        }

        render_frame();
    }

    g_ready = false;
    g_app = nullptr;
    app.shutdown();

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    destroy_gl(hwnd);
    ::DestroyWindow(hwnd);
    ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
    return 0;
}
