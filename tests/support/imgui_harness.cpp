// imgui_harness.cpp - see imgui_harness.h.
#include "imgui_harness.h"

#include <cstdarg>

#include "implot.h"

namespace {
ImGuiHarness *g_harness = nullptr;
}

// ---------------------------------------------------------------- test-engine hooks
// Called by ImGui for every item (only while g.TestEngineHookItems is set).

void ImGuiTestEngineHook_ItemAdd(ImGuiContext *ctx, ImGuiID id, const ImRect &bb,
                                 const ImGuiLastItemData *)
{
    if (g_harness && g_harness->context() == ctx) {
        ImGuiWindow *w = ctx->CurrentWindow;
        const ImGuiID seed = (w && !w->IDStack.empty()) ? w->IDStack.back() : 0;
        g_harness->on_item_add(id, seed, bb);
    }
}

void ImGuiTestEngineHook_ItemInfo(ImGuiContext *ctx, ImGuiID id, const char *label,
                                  ImGuiItemStatusFlags flags)
{
    if (g_harness && g_harness->context() == ctx) g_harness->on_item_info(id, label, flags);
}

void ImGuiTestEngineHook_Log(ImGuiContext *, const char *, ...) {}

const char *ImGuiTestEngine_FindItemDebugLabel(ImGuiContext *, ImGuiID) { return nullptr; }

// ---------------------------------------------------------------- harness

ImGuiHarness::ImGuiHarness(ImVec2 display)
{
    ctx_ = ImGui::CreateContext();
    ImGui::SetCurrentContext(ctx_);
    plot_ctx_ = ImPlot::CreateContext();
    ImPlot::SetCurrentContext(plot_ctx_);   // CreateContext keeps an older one current
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.DisplaySize = display;
    io.DeltaTime = 1.0f / 60.0f;
    // Headless renderer: textures are "created" by marking them ready.
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    ctx_->TestEngineHookItems = true;
    g_harness = this;
}

ImGuiHarness::~ImGuiHarness()
{
    if (g_harness == this) g_harness = nullptr;
    ImGui::SetCurrentContext(ctx_);
    ImPlot::DestroyContext(plot_ctx_);
    ImGui::DestroyContext(ctx_);
}

void ImGuiHarness::on_item_add(ImGuiID id, ImGuiID seed, const ImRect &bb)
{
    for (auto &it : pending_)
        if (it.id == id) {
            it.bb = bb;
            return;
        }
    Item it;
    it.id = id;
    it.seed = seed;
    it.bb = bb;
    pending_.push_back(it);
}

void ImGuiHarness::on_item_info(ImGuiID id, const char *label, ImGuiItemStatusFlags flags)
{
    for (auto it = pending_.rbegin(); it != pending_.rend(); ++it)
        if (it->id == id) {
            it->label = label ? label : "";
            it->flags = flags;
            return;
        }
}

void ImGuiHarness::make_current()
{
    ImGui::SetCurrentContext(ctx_);
    ImPlot::SetCurrentContext(plot_ctx_);   // ImPlot has its own current context
    g_harness = this;
}

void ImGuiHarness::frame(const Body &body)
{
    make_current();
    pending_.clear();
    ImGui::NewFrame();
    body();
    ImGui::Render();
    for (ImTextureData *tex : ImGui::GetPlatformIO().Textures) {
        if (tex->Status == ImTextureStatus_WantCreate || tex->Status == ImTextureStatus_WantUpdates) {
            tex->SetTexID((ImTextureID)(intptr_t)1);
            tex->SetStatus(ImTextureStatus_OK);
        } else if (tex->Status == ImTextureStatus_WantDestroy) {
            tex->SetTexID(ImTextureID_Invalid);
            tex->SetStatus(ImTextureStatus_Destroyed);
        }
    }
    items_.swap(pending_);
}

void ImGuiHarness::frames(int n, const Body &body)
{
    for (int i = 0; i < n; i++) frame(body);
}

static bool matches(const ImGuiHarness::Item &it, const std::string &label)
{
    if (it.label == label) return true;
    return it.label.empty() && it.id == ImHashStr(label.c_str(), label.size(), it.seed);
}

const ImGuiHarness::Item *ImGuiHarness::find(const std::string &label) const
{
    for (const auto &it : items_)
        if (matches(it, label)) return &it;
    return nullptr;
}

std::vector<const ImGuiHarness::Item *> ImGuiHarness::find_all(const std::string &label) const
{
    std::vector<const Item *> out;
    for (const auto &it : items_)
        if (matches(it, label)) out.push_back(&it);
    return out;
}

ImVec2 ImGuiHarness::point_in(const Item &it, float fx, float fy) const
{
    // Stay one pixel inside the box at the extremes.
    const float x = it.bb.Min.x + 1.0f + (it.bb.GetWidth() - 2.0f) * fx;
    const float y = it.bb.Min.y + 1.0f + (it.bb.GetHeight() - 2.0f) * fy;
    return ImVec2(x, y);
}

bool ImGuiHarness::click(const std::string &label, const Body &body, float fx, float fy)
{
    const Item *it = find(label);
    if (!it) return false;
    const ImVec2 p = point_in(*it, fx, fy);
    ImGui::SetCurrentContext(ctx_);
    ImGuiIO &io = ImGui::GetIO();
    io.AddMousePosEvent(p.x, p.y);
    frame(body);
    io.AddMouseButtonEvent(0, true);
    frame(body);
    io.AddMouseButtonEvent(0, false);
    frame(body);
    frame(body);   // let state set on release (popups, flags) settle
    return true;
}

bool ImGuiHarness::press(const std::string &label, const Body &body, float fx)
{
    const Item *it = find(label);
    if (!it) return false;
    const ImVec2 p = point_in(*it, fx, 0.5f);
    ImGui::SetCurrentContext(ctx_);
    ImGuiIO &io = ImGui::GetIO();
    io.AddMousePosEvent(p.x, p.y);
    frame(body);
    io.AddMouseButtonEvent(0, true);
    frame(body);
    return true;
}

void ImGuiHarness::release(const Body &body)
{
    ImGui::SetCurrentContext(ctx_);
    ImGui::GetIO().AddMouseButtonEvent(0, false);
    frame(body);
    frame(body);
}

bool ImGuiHarness::drag(const std::string &label, float fx_from, float fx_to, const Body &body)
{
    const Item *it = find(label);
    if (!it) return false;
    const Item copy = *it;   // items_ changes every frame
    if (!press(label, body, fx_from)) return false;
    const ImVec2 to = point_in(copy, fx_to, 0.5f);
    ImGui::SetCurrentContext(ctx_);
    ImGui::GetIO().AddMousePosEvent(to.x, to.y);
    frame(body);
    release(body);
    return true;
}

void ImGuiHarness::hover(ImVec2 pos, const Body &body)
{
    ImGui::SetCurrentContext(ctx_);
    ImGui::GetIO().AddMousePosEvent(pos.x, pos.y);
    // Frame 1 sees the move, frame 2 the hovered window, and by frame 3 an
    // item overlapping another (an ImPlot plot area) has the hovered ID.
    frames(3, body);
}
