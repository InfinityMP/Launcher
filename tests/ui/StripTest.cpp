// The kit's strip (kit.h BeginStrip): a page's tabs, wider than their place.
#include <doctest/doctest.h>

#include <memory>
#include <string>

#include "imgui.h"
#include "imgui_internal.h"
#include "ui/kit/widgets/kit.h"

namespace {

// Ten tabs of 200 in a line 1000 wide, over a page that scrolls too.
struct Tabs {
    ImGuiContext *context = ImGui::CreateContext();
    std::unique_ptr<ImDrawList> list = std::make_unique<ImDrawList>(ImGui::GetDrawListSharedData()); // goes before its context
    kit::Ui ui;
    kit::Input in;
    int shown = 0;
    float strip = 0, page = 0;
    std::string clicked;

    Tabs() { context->DrawListSharedData.SetCircleTessellationMaxError(0.3f); } // as ImGui's own frame does
    ~Tabs() {
        list.reset();
        ImGui::DestroyContext(context);
    }

    void Frame() {
        in.now_ms += 16, in.dt = 0.016f;
        list->_ResetForNewFrame();
        ui.BeginFrame(list.get(), 1920, 1080, in);
        page = ui.BeginScroll("page", kit::Rect{0, 0, 1920, 1000});
        const float y = 100 - page;
        strip = ui.BeginStrip("tabs", kit::Rect{400, y, 1400, y + 60});
        kit::Rect at;
        for (int i = 0; i < 10; ++i) {
            const float x = 400 - strip + static_cast<float>(i) * 200;
            const kit::Rect r{x, y, x + 200, y + 60};
            if (i == shown) at = r;
            if (ui.Stop(std::to_string(i), r).activated) clicked = std::to_string(i);
        }
        ui.EndStrip(2000, std::to_string(shown), at);
        ui.EndScroll(3000);
        ui.EndFrame();
        in.wheel = 0, in.pressed = 0, in.pointer_pressed = in.pointer_released = false;
    }
    void Settle() {
        for (int i = 0; i < 90; ++i) Frame();
    }
    void Point(float x, float y) { in.pointer_valid = true, in.pointer_x = x, in.pointer_y = y; }
    void Click(float x, float y) {
        clicked.clear();
        Point(x, y), in.pointer_down = in.pointer_pressed = true;
        Frame();
        in.pointer_down = false, in.pointer_released = true;
        Frame();
    }
};

} // namespace

TEST_CASE("strip: the tab shown comes into view, with some of the next one") {
    Tabs t;
    t.Settle();
    CHECK(t.strip == 0);
    t.shown = 6; // 1200..1400 of the line
    t.Settle();
    CHECK(t.strip == doctest::Approx(1400 - 1000 + 120));
    t.shown = 9;
    t.Settle();
    CHECK(t.strip == doctest::Approx(1000)); // the end
    t.shown = 0;
    t.Settle();
    CHECK(t.strip == doctest::Approx(0));
}

TEST_CASE("strip: one opened on a tab that is out of view is there from the start") {
    Tabs t;
    t.shown = 9;
    t.Frame(), t.Frame();
    CHECK(t.strip == doctest::Approx(1000));
}

TEST_CASE("strip: the wheel over it moves it, and the page only once it has been at its end for a moment") {
    Tabs t;
    t.Settle();
    t.Point(900, 130);
    t.Settle();
    t.in.wheel = -2;
    t.Settle();
    CHECK(t.strip == doctest::Approx(160));
    CHECK(t.page == 0);
    for (int i = 0; i < 30; ++i) t.in.wheel = -2, t.Frame(); // one long turn
    t.Settle();
    CHECK(t.strip == doctest::Approx(1000));
    CHECK(t.page == 0);
    t.in.wheel = -1;
    t.Settle();
    CHECK(t.strip == doctest::Approx(1000));
    CHECK(t.page == doctest::Approx(80));
    t.Point(900, 600); // beside it: the page's
    t.in.wheel = 1;
    t.Settle();
    CHECK(t.strip == doctest::Approx(1000));
    CHECK(t.page == doctest::Approx(0));
}

TEST_CASE("strip: a sideways drag moves it and presses nothing; what is out of its place can't be pressed") {
    Tabs t;
    t.Settle();
    t.Point(1200, 130), t.in.pointer_down = t.in.pointer_pressed = true;
    t.Frame();
    t.Point(900, 135);
    t.Frame();
    t.in.pointer_down = false, t.in.pointer_released = true;
    t.Settle();
    CHECK(t.strip == doctest::Approx(300));
    CHECK(t.page == 0);
    CHECK(t.clicked.empty());
    t.Click(500, 130); // 400 of the line
    CHECK(t.clicked == "2");
    t.Click(1500, 130); // a tab is there, past the line's end
    CHECK(t.clicked.empty());
}