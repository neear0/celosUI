#include "ui/ui.h"
#include <functional>

// reproduces the findings of audit/AUDIT.md that don't need a window. each line says what should happen and what does.
// run it with audit/repro/run.sh

using namespace celosia;
using t_ui = std::function<void()>;

static int broken = 0;

static void report(const char* finding, bool ok, const std::string& what) {
    printf("%-4s %-8s %s\n", finding, ok ? "ok" : "BROKEN", what.c_str());
    broken += !ok;
}

static void frame(const t_ui& items) {
    ui::begin();
    window::begin("checks", ImVec2(0, 0), ui::size);
    items();
    window::end();
    ui::end();
}

static void press_mouse(const t_ui& items) {
    input::add_mouse_button(input::left, true);
    frame(items);
    input::add_mouse_button(input::left, false);
    frame(items);
}

static void click(ImVec2 pos, const t_ui& items) {
    input::add_mouse_pos(pos);
    frame(items);
    frame(items); // what the mouse is over comes from where things were last frame
    press_mouse(items);
}

static void press_key(int key, const t_ui& items) {
    input::add_key(key, true);
    frame(items);
    input::add_key(key, false);
    frame(items);
}

static void click_after_refocus() {
    int clicks = 0;
    const t_ui items = [&] { clicks += widgets::button("Save"); };
    click(ImVec2(20, 10), items);
    const int before = clicks;
    input::add_focus(false);
    frame(items);
    input::add_focus(true);
    frame(items);
    press_mouse(items);
    report("A2", before == 1 && clicks == 2, "a click after the window got the focus back, without moving the mouse, presses the button: " + std::to_string(clicks - before) + " of 1");
}

static void wheel_backlog() {
    float sent = 0.f, got = 0.f;
    const t_ui items = [&] { got += input::wheel(); };
    for (int i = 0; i < 300; i++) {
        input::add_mouse_pos(ImVec2(100.f + i * 0.1f, 100.f));
        input::add_wheel(0.1f);
        sent += 0.1f;
        frame(items);
    }
    int late = 0;
    for (; got < sent - 0.05f && late < 10000; late++)
        frame(items);
    report("A3", late < 5, "300 frames of moving and scrolling at once are handled in time: " + std::to_string(late) + " frames behind at the end");
}

static void same_label() {
    int first = 0, second = 0;
    const t_ui items = [&] {
        first += widgets::button("Save");
        second += widgets::button("Save");
    };
    click(ImVec2(20, 55), items);
    report("A5", second == 1, "the second of two buttons with the same label can be clicked: " + std::to_string(second) + " of 1");
}

static void same_title() {
    const t_ui items = [] {
        render::groupbox::index = 0;
        render::groupbox::begin("Box");
        widgets::text("a long line in the first groupbox");
        render::groupbox::end();
        render::groupbox::begin("Box");
        widgets::text("b");
        render::groupbox::end();
    };
    frame(items);
    frame(items);
    const ImVector<ImDrawList*>& lists = core::draw_data()->CmdLists;
    report("A5", lists.Size == 3 && lists[1] != lists[2], "two groupboxes with the same title on a tab each keep their content");
}

static void slider_out_of_range() {
    float value = 150.f;
    bool changed = false;
    frame([&] { changed = widgets::slider_float("Slider", &value, 0.f, 100.f); });
    report("A6", value == 150.f && !changed, "a slider only changes its value when it's used: 150 became " + std::to_string((int)value));
}

static void picker_keyboard() {
    float color[4] = { 0.5f, 0.2f, 0.9f, 1.f };
    bool changed = false;
    const t_ui items = [&] { changed |= widgets::color_edit("Color", color); };
    frame(items);
    press_key(keys::tab, items);
    press_key(keys::enter, items);
    for (int key : { keys::tab, keys::right, keys::down, keys::left, keys::up })
        press_key(key, items);
    report("A9", changed, "the color picker can be used with the keyboard");
    press_key(keys::escape, items);
}

static void scale_round_trip() {
    const float margin = style::general::popup_margin;
    const int padding = style::titlebar::padding;
    for (float scale : { 1.25f, 1.5f, 1.75f, 1.f })
        style::set_scale(scale);
    report("A12", style::general::popup_margin == margin && style::titlebar::padding == padding, "scaling up and back to 1 restores the sizes: popup margin " +
        std::to_string((int)margin) + " became " + std::to_string((int)style::general::popup_margin) + ", titlebar padding " + std::to_string(padding) + " became " + std::to_string(style::titlebar::padding));
}

static void picked_row_contrast() {
    float worst = 21.f;
    for (const ImColor& accent : style::presets::accents)
        worst = ImMin(worst, style::themes::contrast(style::themes::dark.text, style::themes::readable(accent, style::themes::dark.background, style::limits::accent_contrast_min)));
    char text[128];
    ImFormatString(text, IM_ARRAYSIZE(text), "text on a combo's picked row has a contrast of 4.5 with every preset accent: %.1f at worst", worst);
    report("A10", worst >= 4.5f, text);
}

int main() {
    ImGui::CreateContext();
    style::themes::initialize();
    style::themes::set(style::themes::dark, true);
    style::window::background = style::window::shader;
    initialize::fonts();
    input::add_focus(true);
    frame([] {});

    click_after_refocus();
    wheel_backlog();
    same_label();
    same_title();
    slider_out_of_range();
    picker_keyboard();
    scale_round_trip();
    picked_row_contrast();

    printf("%d broken\n", broken);
    ImGui::DestroyContext();
    return broken ? 1 : 0;
}
