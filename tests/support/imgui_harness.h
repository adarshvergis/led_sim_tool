// imgui_harness.h - drive real ImGui/ImPlot code headlessly in tests.
//
// ImGui is built for the app tests with IMGUI_ENABLE_TEST_ENGINE. Its item
// hooks report every widget's bounding box and label while a frame is drawn;
// the harness records them, so a test can find a widget by label and click,
// drag or hover it with synthetic mouse events on the following frames.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"

struct ImPlotContext;

class ImGuiHarness {
public:
    struct Item {
        ImGuiID id = 0;
        ImGuiID seed = 0;   // top of the ID stack when the item was added
        ImRect bb;
        std::string label;
        ImGuiItemStatusFlags flags = 0;
    };
    using Body = std::function<void()>;

    explicit ImGuiHarness(ImVec2 display = ImVec2(1600, 1400));
    ~ImGuiHarness();
    ImGuiHarness(const ImGuiHarness &) = delete;
    ImGuiHarness &operator=(const ImGuiHarness &) = delete;

    // One frame: NewFrame, body, Render. Items seen in it replace the last set.
    void frame(const Body &body);
    void frames(int n, const Body &body);

    // Items with an exact label (as passed to the widget) in the last frame:
    // the label the widget reported, or else an ID equal to the label hashed
    // on the item's ID stack (widgets such as BeginCombo report no label).
    const Item *find(const std::string &label) const;
    std::vector<const Item *> find_all(const std::string &label) const;
    const std::vector<Item> &items() const { return items_; }

    // Click the item at (fx, fy) within its box, (0.5, 0.5) = centre. Draws
    // the frames needed for ImGui to see move, press and release. Returns
    // false if the label was not drawn in the last frame.
    bool click(const std::string &label, const Body &body, float fx = 0.5f, float fy = 0.5f);
    // Press on the item, move to fx_to while held, release.
    bool drag(const std::string &label, float fx_from, float fx_to, const Body &body);
    // Hold the mouse button down on an item for one frame and return without
    // releasing (release() finishes it).
    bool press(const std::string &label, const Body &body, float fx = 0.5f);
    void release(const Body &body);
    // Move the mouse somewhere and draw a frame.
    void hover(ImVec2 pos, const Body &body);

    ImGuiContext *context() const { return ctx_; }
    // Make this harness's ImGui and ImPlot contexts current.
    void make_current();

    // Called by the test-engine hooks.
    void on_item_add(ImGuiID id, ImGuiID seed, const ImRect &bb);
    void on_item_info(ImGuiID id, const char *label, ImGuiItemStatusFlags flags);

private:
    ImVec2 point_in(const Item &it, float fx, float fy) const;

    ImGuiContext *ctx_ = nullptr;
    ImPlotContext *plot_ctx_ = nullptr;
    std::vector<Item> items_;     // last completed frame
    std::vector<Item> pending_;   // frame being drawn
};
