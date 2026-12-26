#include "../ui/testing/testing.h"
#include "../ui/effects/source.h"
#include "../ui/resources/breaks.h"
#include "../ui/resources/shaping.h"
#include "../ui/system/given.h"

#include <algorithm>
#include <filesystem>
#include <celosui_fonts/emoji.h>
#include <celosui_fonts/poppins_light.h>
#include <shaders/around.h>
#include <shaders/edited.h>
#include <shaders/halves.h>
#include <shaders/moving.h>
#include <shaders/multiplied.h>
#include <shaders/own.h>
#include <shaders/plain.h>
#include <shaders/probe.h>
#include <shaders/shared.h>
#include <shaders/slow.h>
#include <shaders/swapped.h>

#ifndef _WIN32
#include "../ui/glfw/dbus.h"
#endif
#include <atomic>
#include <fstream>
#include <functional>
#include <regex>
#include <sstream>
#include <thread>

// checks the ui off-screen, with input fed in and a fixed time step. each line says what should happen and what does, the
// ones with a letter and a number are mistakes that were there once. run them with ctest, or celosui_checks <file.png> to
// also save the last picture drawn. with --from-the-right it's all in a ui that's laid out from there, the same has to work

using namespace celosia;
using t_ui = std::function<void()>;

static int broken = 0;
#ifdef CELOSUI_DEBUG
static const int logged = 1; // repeated ids are only looked for in debug builds
#else
static const int logged = 0;
#endif

static void report(const char* finding, bool ok, const std::string& what) {
    printf("%-4s %-8s %s\n", finding, ok ? "ok" : "BROKEN", what.c_str());
    broken += !ok;
}

static void frame(const t_ui& items) {
    ui::begin();
    window::begin("checks", t_vec2(0, 0), ui::size);
    items();
    window::end();
    core::end_frame(); // not shown, drawing() is about that
}

static void mouse_to(t_vec2 pos) { input::add_mouse_pos(core::in_window(pos)); } // where something is in the ui, that can be from the right

static t_vec2 in_text(const t_rect& frame, t_vec2 pos) { return ui::right_to_left ? t_vec2(frame.min.x + frame.max.x - pos.x, pos.y) : pos; } // the same for something in a text box, whose text stays from the left

static void press_mouse(const t_ui& items) {
    input::add_mouse_button(input::left, true);
    frame(items);
    input::add_mouse_button(input::left, false);
    frame(items);
}

static void click(t_vec2 pos, const t_ui& items) {
    mouse_to(pos);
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

static void wheel_backlog() {
    float sent = 0.f, got = 0.f;
    const t_ui items = [&] { got += input::wheel(); };
    for (int i = 0; i < 300; i++) {
        mouse_to(t_vec2(100.f + i * 0.1f, 100.f));
        input::add_wheel(0.1f);
        sent += 0.1f;
        frame(items);
    }
    int late = 0;
    for (; got < sent - 0.05f && late < 10000; late++)
        frame(items);
    report("A3", late < 5, "300 frames of moving and scrolling at once are handled in time: " + std::to_string(late) + " frames behind at the end");
}

static void wheel_to_side() {
    float down = 0.f, side = 0.f;
    const t_ui items = [&] { down = input::wheel(), side = input::wheel_to_side(); };
    input::add_wheel(0.5f, 2.f);
    frame(items);
    const bool tilted = down == 0.5f && side == (ui::right_to_left ? -2.f : 2.f);
    input::add_key(keys::shift, true);
    input::add_wheel(1.f);
    frame(items);
    const bool with_shift = side == 1.f;
    input::add_key(keys::shift, false);
    frame(items);
    report("", tilted && with_shift && side == 0.f, "a wheel that tilts goes to the side, like any while shift is held");
}

static void pointing() { // at what's in the window, what tools::point() does
    bool on = false, hovered = false;
    float scrolled = 0.f;
    t_rect box, area;
    const t_ui items = [&] {
        widgets::checkbox("Not used", &on);
        box = core::last.rect;
        hovered = core::over_last();
        scroll_area::begin("rows", t_vec2(200.f, 100.f));
        area = core::surface()->hover_rect;
        for (int i = 0; i < 20; i++)
            widgets::text("a row");
        scrolled = core::surface()->scroll_target;
        scroll_area::end();
    };
    frame(items);
    mouse_to(box.center());
    frame(items);
    frame(items);
    const bool usual = hovered;
    input::pointing.on = true;
    frame(items);
    const bool passes = !hovered && !input::pointing.clicked && input::pointing.pos.x == core::in_window(box.center()).x;
    press_mouse(items);
    report("", usual && passes && input::pointing.clicked && !on, "while the mouse points at things a click says so, and nothing is hovered or used");
    mouse_to(area.center());
    input::add_wheel(-1.f);
    frame(items);
    frame(items);
    report("", !input::pointing.clicked && scrolled > 0.f, "the wheel still scrolls what's under it");
    input::add_mouse_button(input::right, true);
    input::add_mouse_button(input::right, false);
    frame(items);
    frame(items);
    const bool by_mouse = input::pointing.ended;
    frame(items);
    const bool once = !input::pointing.ended;
    input::add_key(keys::escape, true);
    frame(items);
    report("", by_mouse && once && input::pointing.ended && !input::key_pressed(keys::escape), "the right button and escape end it");
    input::add_key(keys::escape, false);
    input::pointing = {};
    click(box.center(), items);
    report("", on, "then things are used again");
}

static void same_label() {
    int second = 0;
    click(t_vec2(20, 55), [&] {
        widgets::button("Save");
        second += widgets::button("Save##2");
    });
    report("A5", second == 1 && core::repeated_ids() == 0, "two buttons with the same text and an id of their own both work, without a warning");
    frame([] {
        widgets::button("Save");
        widgets::button("Save");
    });
    report("A5", core::repeated_ids() == logged, "two buttons with the same id are logged, in debug builds");
}

static void same_title() {
    const int before = core::repeated_ids();
    const t_ui items = [] {
        render::groupbox::area(t_rect(t_vec2(0.f, 0.f), ui::size));
        render::groupbox::begin("Box");
        widgets::text("a long line in the first groupbox");
        render::groupbox::end();
        render::groupbox::begin("Box");
        widgets::text("b");
        render::groupbox::end();
    };
    frame(items);
    frame(items);
    report("A5", core::repeated_ids() == before + logged, "two groupboxes with the same title on a tab are logged, once");
}

static void slider_out_of_range() {
    float value = 150.f;
    bool changed = false;
    frame([&] { changed = widgets::slider_float("Slider", &value, 0.f, 100.f); });
    report("A6", value == 150.f && !changed, "a slider only changes its value when it's used: 150 became " + std::to_string((int)value));
}

static void late_font() {
    using namespace resources::font_data;
    report("A7", resources::fonts::add("late", { poppins_light, poppins_light_size, 30.f }) != nullptr, "a font added after the first frame works");
}

static void titles() {
    const auto letters = [](const char* title) {
        frame([title] {
            render::groupbox::begin(title);
            render::groupbox::end();
        });
        return core::draw_data()->vertices;
    };
    const int shown = letters("A title");
    report("", letters("A title##and more") == shown && letters("A title and more") > shown, "what's after ## in a groupbox's title doesn't show");
}

static void picker_keyboard() {
    float color[4] = { 0.5f, 0.2f, 0.9f, 1.f };
    const t_ui items = [&] { widgets::color_edit("Color", color); };
    const auto hsv = [&] {
        t_vec4 out;
        to_hsv(color[0], color[1], color[2], out.x, out.y, out.z);
        return out;
    };
    const t_vec4 start = hsv();
    frame(items);
    press_key(keys::tab, items);
    press_key(keys::enter, items);
    frame(items);
    press_key(core::arrow(keys::right), items);
    press_key(keys::down, items);
    const t_vec4 square = hsv();
    press_key(keys::tab, items);
    press_key(keys::down, items);
    const t_vec4 hue = hsv();
    press_key(keys::tab, items);
    press_key(keys::down, items);
    const auto near = [](float a, float b) { return fabsf(a - b) < 0.002f; };
    report("A9", near(square.y, start.y + 0.01f) && near(square.z, start.z - 0.01f) && near(hue.x, start.x + 0.01f) && near(color[3], 0.99f), "the arrows change the color picker's square, hue and alpha");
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

static void scrolled_at_another_scale() { // a window that's moved to another monitor shows the same part of it
    int top = -1;
    bool with_list = false;
    const t_ui items = [&] {
        scroll_area::begin("rows", t_vec2(400.f * style::scale, 300.f * style::scale));
        const auto row = [&](int i) {
            if (core::cursor().y <= core::surface()->clip.min.y + 1.f)
                top = i;
            core::layout(t_vec2(50.f * style::scale, (20.f + i % 5) * style::scale));
        };
        if (with_list)
            widgets::list("list", 5000, row);
        else
            for (int i = 0; i < 200; i++)
                row(i);
        scroll_area::end();
    };
    for (const bool list : { false, true }) {
        with_list = list;
        frame(items);
        mouse_to(t_vec2(100.f, 100.f));
        frame(items);
        for (int i = 0; i < 12; i++) {
            input::add_wheel(-1.f);
            frame(items);
        }
        for (int i = 0; i < 60; i++)
            frame(items);
        const int before = top;
        int off = 0;
        for (const float scale : { 2.f, 1.25f, 3.f, 1.f }) {
            style::set_scale(scale);
            for (int i = 0; i < 30; i++) {
                frame(items);
                off = larger(off, abs(top - before));
            }
        }
        report("", before > 20 && off <= 1, std::string(list ? "a list" : "what's scrolled") + " stays where it is when the scale changes, row " + std::to_string(before) + " on top, off by " + std::to_string(off) + " at most");
    }
    mouse_to(t_vec2(-FLT_MAX, -FLT_MAX));
    frame(items);
}

static void picked_row_contrast() {
    float worst = 21.f;
    const style::themes::t_theme before = style::themes::active;
    for (const style::themes::t_theme* theme : { &style::themes::dark, &style::themes::light, &style::themes::graphite })
        for (const t_color& preset : style::presets::accents) {
            const style::scoped picked(style::general::main_color, preset);
            style::themes::set(*theme, true);
            style::apply();
            const t_vec4 behind = style::themes::active.popup.tint.get(), row = style::themes::active.combo.row_picked.get();
            const t_color fill = lerp(behind, row, row.w);
            worst = smaller(worst, larger(style::themes::contrast(style::themes::text_on(fill), fill), style::themes::contrast(theme->text, fill))); // selectable() in combo.cpp takes the better one
        }
    style::themes::set(before, true);
    style::apply();
    char text[128];
    snprintf(text, count(text), "text on a combo's picked row has a contrast of 4.5 with every preset accent: %.1f at worst", worst);
    report("A10", worst >= 4.5f, text);
}

static void layout_rules() {
    t_vec2 first, second, right, wrapped;
    frame([&] {
        core::set_cursor(t_vec2(10.f, 20.f));
        first = core::cursor();
        core::layout(t_vec2(50.f, 30.f));
        second = core::cursor();
        core::layout(t_vec2(40.f, 10.f));
        core::same_line(7.f);
        right = core::cursor();
        core::layout(t_vec2(5.f, 25.f));
        wrapped = core::cursor();
    });
    const float spacing = style::general::spacing.y;
    report("", first.x == 10.f && first.y == 20.f, "the first item goes where the cursor was set");
    report("", second.y == first.y + 30.f + spacing, "the next one goes under it, a spacing further");
    report("", right.x == second.x + 40.f + 7.f && right.y == second.y, "same_line() puts one to the right");
    report("", wrapped.y == second.y + 25.f + spacing, "the tallest item on a line sets where the next line starts");
}

static void keyboard() {
    int pressed[3] = {};
    const t_ui items = [&] {
        pressed[0] += widgets::button("One");
        pressed[1] += widgets::button("Two");
        pressed[2] += widgets::button("Three");
    };
    frame(items);
    press_key(keys::tab, items);
    press_key(keys::tab, items);
    press_key(keys::enter, items);
    report("", pressed[0] == 0 && pressed[1] == 1, "tab twice and enter press the second button");
    press_key(keys::down, items);
    press_key(keys::space, items);
    report("", pressed[2] == 1, "down and space press the one under it");
    input::add_key(keys::shift, true);
    press_key(keys::tab, items);
    input::add_key(keys::shift, false);
    press_key(keys::enter, items);
    report("", pressed[1] == 2, "shift+tab goes back");
}

static void paging() { // page up, page down, home and end. long_lists() has them too
    const auto settle = [](const t_ui& items) { for (int i = 0; i < 90; i++) frame(items); };
    core::t_surface* outer = nullptr;
    t_rect inside;
    int pressed = -1;
    const t_ui page = [&] { // a text with a button before it, and further down an area of its own that doesn't scroll
        scroll_area::begin("page", t_vec2(300.f, 200.f));
        outer = core::surface();
        if (widgets::button("Top"))
            pressed = 0;
        for (int i = 0; i < 60; i++)
            widgets::text(("line " + std::to_string(i)).c_str());
        scroll_area::begin("inner", t_vec2(200.f, 100.f));
        if (widgets::button("In there"))
            pressed = 1;
        inside = core::last.rect;
        scroll_area::end();
        for (int i = 0; i < 20; i++)
            widgets::text(("end " + std::to_string(i)).c_str());
        scroll_area::end();
    };
    settle(page);
    press_key(keys::page_down, page);
    settle(page);
    const float height = outer->inner.height(), once = outer->scroll;
    press_key(keys::page_down, page);
    press_key(keys::page_down, page);
    settle(page);
    const float three = outer->scroll;
    press_key(keys::page_up, page);
    settle(page);
    const float back = outer->scroll;
    press_key(keys::end, page);
    settle(page);
    const bool end = outer->scroll == outer->scroll_max;
    press_key(keys::home, page);
    settle(page);
    report("", once > height * 0.5f && once < height && three == once * 3.f && back == once * 2.f && end && outer->scroll == 0.f, "page up, page down, home and end scroll a page nothing in is used");

    press_key(keys::tab, page);
    press_key(keys::page_down, page);
    settle(page);
    const float down = outer->scroll;
    press_key(keys::enter, page);
    settle(page);
    report("", down == once && pressed == 0 && outer->scroll == 0.f, "with the keyboard on a button that has nothing after it as well, it stays there. enter presses it and scrolls back");
    press_key(keys::tab, page);
    settle(page);
    press_key(keys::enter, page);
    report("", pressed == 1 && inside.min.y >= outer->inner.min.y && inside.max.y <= outer->inner.max.y, "tab goes on to one in an area of its own, and that scrolls into view");

    float value = 50.f, own = 50.f, number = 50.f;
    const t_ui values = [&] {
        widgets::slider_float("Slider", &value, 0.f, 100.f);
        widgets::t_custom w = widgets::custom("Own", { .size = { 50.f, 50.f }, .about = { .min = 0.f, .max = 100.f } });
        w.slide(&own, widgets::slide_up);
        widgets::number("Number", &number, 0.f, 100.f, 1.f);
    };
    frame(values);
    std::string went;
    for (float* v : { &value, &own, &number }) {
        press_key(keys::tab, values);
        for (const int key : { keys::page_up, keys::page_up, keys::page_down, keys::end, keys::home }) {
            press_key(key, values);
            went += std::to_string((int)*v) + " ";
        }
    }
    report("", went == "60 70 60 100 0 60 70 60 100 0 60 70 60 60 60 ", "they move a slider, a knob of an app's own and a number, whose text has home and end: " + went);
}

static void very_long_lists() { // so far down that a float only has every fourth pixel
    constexpr int count = 2000000;
    const float height = 29.f, gap = style::general::spacing.y;
    std::vector<std::pair<int, t_rect>> drawn;
    t_id area = 0;
    const t_ui items = [&] {
        drawn.clear();
        scroll_area::begin("area", t_vec2(200.f, 300.f));
        area = core::surface()->id;
        core::layout(t_vec2(10.f, 13.f)); // the list isn't the first thing in there
        widgets::list("rows", count, [&](int i) {
            const t_rect rect(core::cursor(), core::cursor() + t_vec2(150.f, height - gap));
            core::layout(rect);
            if (core::add(rect, core::id("row")))
                drawn.push_back({ i, rect });
        });
        scroll_area::end();
    };
    frame(items);
    frame(items);
    core::t_surface* const s = core::find(area);
    int wrong = 0;
    for (int i = 0; i < 60; i++) {
        s->scroll_target = s->scroll_eased = 48000000.0 + i;
        frame(items);
        for (const auto& [row, rect] : drawn)
            wrong += rect.min.y != (float)(s->pos.y + 13.0 + gap + (double)row * height - 48000000.0 - i);
    }
    report("", drawn.size() > 9 && wrong == 0, "a list of 2,000,000 rows is exact however far down it is");
    s->scroll_target = 1e12;
    for (int i = 0; i < 90; i++)
        frame(items);
    const double end = 13.0 + gap + (double)count * height - gap;
    report("", drawn.back().first == count - 1 && drawn.back().second.max.y == s->clip.max.y && s->content_height == end && s->scroll == s->scroll_max, "and ends where the area does");
}

static void long_lists() {
    std::vector<float> heights(100000);
    for (size_t i = 0; i < heights.size(); i++)
        heights[i] = 10.f + (float)(i * 7919 % 50);
    int count = (int)heights.size(), built = 0, pressed = -1;
    std::vector<t_rect> shown(heights.size());
    std::vector<int> drawn;
    t_id area = 0;
    bool follow = false;
    const t_ui items = [&] {
        built = 0;
        drawn.clear();
        scroll_area::begin("area", t_vec2(200.f, 300.f));
        area = core::surface()->id;
        widgets::list("rows", count, [&](int i) {
            built++;
            const t_rect rect(core::cursor(), core::cursor() + t_vec2(150.f, heights[i]));
            const t_id id = core::id("row");
            core::layout(rect);
            shown[i] = rect;
            if (core::add(rect, id))
                drawn.push_back(i);
            if (core::button(rect, id))
                pressed = i;
        }, { .follow = follow });
        scroll_area::end();
    };
    const auto settle = [&] { for (int i = 0; i < 90; i++) frame(items); };
    const auto gapless = [&] { // what shows fills the area, one after the other
        const core::t_surface* s = core::find(area);
        bool ok = !drawn.empty() && shown[drawn.front()].min.y <= s->clip.min.y + style::general::spacing.y && (shown[drawn.back()].max.y >= s->clip.max.y - style::general::spacing.y || drawn.back() == count - 1);
        for (size_t k = 1; k < drawn.size(); k++)
            ok &= drawn[k] == drawn[k - 1] + 1 && shown[drawn[k]].min.y == shown[drawn[k - 1]].max.y + style::general::spacing.y;
        return ok;
    };
    settle();
    core::t_surface* s = core::find(area);
    report("", built < 40 && gapless() && drawn[0] == 0, "a list of 100,000 builds only what shows, it built " + std::to_string(built));

    bool ok = true, still = true;
    for (int i = 0; i < 200; i++) { // up through rows it hasn't seen, their heights are only estimated before
        if (i == 0) {
            s->scroll_target = s->scroll_eased = 1000000.f;
            settle();
        }
        const std::vector<int> before = drawn;
        const std::vector<float> tops = [&] { std::vector<float> y; for (int r : before) y.push_back(shown[r].min.y); return y; }();
        s->scroll_target = s->scroll_eased = s->scroll - 7.f;
        frame(items);
        ok &= gapless() && built < 40;
        for (size_t k = 0; k < before.size(); k++)
            if (std::find(drawn.begin(), drawn.end(), before[k]) != drawn.end())
                still &= shown[before[k]].min.y == tops[k] + 7.f;
    }
    report("", ok, "it does that anywhere in the list, without gaps");
    report("", still, "rows don't jump when the ones above them turn out taller");

    s->scroll_target = 1e9f;
    settle();
    settle();
    report("", gapless() && drawn.back() == count - 1 && s->scroll == s->scroll_max, "it scrolls to its last row");
    const float end = shown[count - 1].max.y;
    report("", end <= s->clip.max.y && end > s->clip.max.y - 2.f, "which ends where the area does");

    s->scroll_target = 0.f;
    settle();
    press_key(keys::tab, items);
    for (int i = 0; i < 30; i++) {
        press_key(keys::down, items);
        settle();
    }
    press_key(keys::enter, items);
    report("", pressed == 30, "the arrows go through its rows and scroll it, to row " + std::to_string(pressed));
    s->scroll_target = 1000000.f;
    settle();
    press_key(keys::down, items);
    settle();
    press_key(keys::enter, items);
    report("", pressed == 31 && drawn.front() <= 31 && drawn.back() >= 31, "the keyboard keeps its row when that's scrolled away");
    const auto hold = [&](int key, int frames) { // it repeats in every one of them
        frame(items);
        for (int i = 0; i < frames; i++) {
            input::add_key(key, true);
            frame(items);
        }
        input::add_key(key, false);
        settle();
        press_key(keys::enter, items);
        return pressed;
    };
    const int down = hold(keys::down, 40), up = hold(keys::up, 60);
    input::add_key(keys::shift, true);
    const int around = hold(keys::tab, 14);
    input::add_key(keys::shift, false);
    report("", down == 71 && up == 11 && around == count - 3, "a key that comes with every frame goes from row to row as well, to " + std::to_string(down) + ", " + std::to_string(up) + " and " + std::to_string(around));
    const auto go = [&](int key) { // enter comes right after it, before it scrolled there
        press_key(key, items);
        press_key(keys::enter, items);
        const int there = pressed;
        settle();
        return core::find(area)->clip.overlaps(shown[there]) && !drawn.empty() && there >= drawn.front() && there <= drawn.back() ? there : -1;
    };
    const int first = go(keys::home), page = go(keys::page_down), pages = go(keys::page_down), back = go(keys::page_up), last = go(keys::end), still_last = go(keys::page_down), before_last = go(keys::page_up);
    report("", first == 0 && page > 3 && pages > page + 3 && abs(back - page) <= 1 && last == count - 1 && still_last == last && before_last < last - 3 && before_last > last - 12,
        "page down, page up, home and end take the keyboard along: to " + std::to_string(first) + ", " + std::to_string(page) + ", " + std::to_string(pages) + ", " + std::to_string(back) + ", " + std::to_string(last) + " and " + std::to_string(before_last));

    follow = true;
    s->scroll_target = 1e9f;
    settle();
    count = 50000; // fewer rows, then more
    settle();
    report("", gapless() && drawn.back() == count - 1, "a list that got shorter ends at its new last row");
    count += 3;
    settle();
    report("", gapless() && drawn.back() == count - 1, "one that follows stays at the end when rows are added");
    mouse_to(shown[drawn.front()].center() + t_vec2(0.f, 50.f));
    frame(items);
    input::add_wheel(3.f);
    settle();
    report("", gapless() && drawn.back() < count - 1, "the wheel still scrolls it up");
    const int top = drawn.front();
    count += 3;
    settle();
    report("", drawn.front() == top, "scrolled up it stays where it is");
    count = 0;
    settle();
    report("", built == 0, "an empty list builds nothing");
    core::edit(0);
}

static void names() {
    variables::config::ints["a name that is too long to fit into a std::string by itself"] = 3;
    const std::string made = "a name that is too long to fit into a std::string by itself";
    const std::string_view part = std::string_view("demo_combo, and more").substr(0, 10);
    variables::config::ints[part]++;
    report("", variables::config::ints[made] == 3 && variables::config::ints["demo_combo"] == 1, "a value is found by its name, whatever text that's in");
    variables::config::ints.clear();
}

static void many_effects() {
    static int gradients;
    const auto picture = [](int count, bool alone) { // alone: every effect with its own shader
        gradients = count;
        for (const char* name : { "gradient", "glow", "noise" })
            effects::find(name)->reloaded = alone;
        ui::render([] {
            window::begin("checks", t_vec2(0, 0), ui::size);
            for (int i = 0; i < gradients; i++) {
                const t_vec2 pos((float)(i % 40) * 15.f, (float)(i / 40) * 15.f);
                effects::gradient(core::drawlist(), pos, pos + t_vec2(13.f, 13.f), t_color(255, i % 200, 0), t_color(0, 0, 255, 100), 4.f, i * 0.1f);
            }
            effects::glow(core::drawlist(), t_vec2(150, 50), t_vec2(200, 80), t_color(0, 255, 0), 5.f, 10.f);
            effects::noise(core::drawlist(), t_vec2(0, 0), ui::size, 0.2f, 20.f);
            effects::noise(core::drawlist(), t_vec2(0, 0), t_vec2(200, 200), 0.2f, 20.f, 3.f);
            window::end();
        });
        return std::pair(platform::capture(), effects::commands.size());
    };
    const auto [few, few_alone] = picture(100, false);
    const auto [many, many_alone] = picture(1000, false);
    report("", few_alone == 0 && many_alone == 1003 - effects::max_batched, "gradients, glows and grain don't interrupt a draw until there are more than fit");
    report("", !few.empty() && few == picture(100, true).first && many == picture(1000, true).first, "they look the same with their own shaders");
    picture(0, false);
}

static void text() {
    using namespace render::text;
    const t_vec2 one = size("a"), two = size("aa");
    report("", one.x > 0.f && two.x > one.x && one.y == two.y, "longer text is wider and as tall");
    const char* label = "Save##2";
    report("", size(label, label_end(label)).x == size("Save").x, "what's after ## takes no room");
}

static void find_shader() {
    const effects::t_shader* blur = effects::find("blur");
    report("", blur && (blur->uses & effects::uses_backdrop) && effects::find("gradient") && !effects::find("nothing"), "shaders are found by their file's name");
}

static void draw_changed(void (*items)()) { // only when the frame isn't the same as the last one
    static void (*drawn)();
    drawn = items;
    ui::render([] {
        window::begin("checks", t_vec2(0, 0), ui::size);
        core::drawlist()->fill_rect(t_vec2(0, 0), ui::size, rgba(20, 20, 20, 255));
        drawn();
        window::end();
    });
}

static void picture_later(void (*items)()) { // it's still being drawn when this returns
    ui::redraw();
    draw_changed(items);
}

static std::vector<unsigned char> picture(void (*items)()) {
    picture_later(items);
    return platform::capture();
}

static bool is(const std::vector<unsigned char>& pixels, int x, int y, t_vec4 color) { // about, the renderer rounds and dithers
    if (pixels.empty())
        return false;
    if (ui::right_to_left) // where it is in the ui
        x = (int)ui::size.x - 1 - x;
    const unsigned char* at = &pixels[((size_t)y * (int)ui::size.x + x) * 4];
    return abs(at[0] - color.x * 255.f) < 2.5f && abs(at[1] - color.y * 255.f) < 2.5f && abs(at[2] - color.z * 255.f) < 2.5f;
}

static void shader_parameters() {
    const std::vector<unsigned char> first = picture([] {
        effects::draw(core::drawlist(), t_vec2(100, 100), t_vec2(200, 200), shaders::probe{}, { 0.f, 0.4f, 0.6f });
        effects::draw(core::drawlist(), t_vec2(300, 100), t_vec2(400, 200), shaders::probe{ .one = 0.9f, .two = t_vec2(0.8f, 0.7f), .yes = false, .count = 5, .tint = t_color(0, 255, 0) }, { 50.f });
    });
    report("", is(first, 150, 105, t_vec4(0.25f, 0.5f, 0.75f, 1.f)) && is(first, 150, 115, t_vec4(1.f, 0.3f, 0.1f, 1.f)) && is(first, 150, 125, t_vec4(0.1f, 0.2f, 0.3f, 1.f)),
        "a shader's parameters have the defaults its file gives them");
    report("", is(first, 150, 135, style::general::accent.value), "a color can default to one of the theme's");
    report("", is(first, 150, 160, t_vec4(0.5f, 0.4f, 0.6f, 1.f)), "it knows where on the shape it is, and how far it's hovered and held");
    report("", is(first, 350, 105, t_vec4(0.9f, 0.8f, 0.7f, 1.f)) && is(first, 350, 115, t_vec4(0.f, 0.5f, 0.1f, 1.f)) && is(first, 350, 135, t_vec4(0.f, 1.f, 0.f, 1.f)),
        "and the ones the app sets");
    report("", is(first, 303, 103, t_vec4(20 / 255.f, 20 / 255.f, 20 / 255.f, 1.f)), "its corners are cut off for it");

    const effects::t_shader* probe = effects::find("probe");
    report("", probe && probe->uses == 0 && shaders::moving::uses == (effects::uses_time | effects::uses_mouse) && shaders::swapped::uses == effects::uses_backdrop,
        "what a shader uses is found in its code, comments aside");
    const std::vector<unsigned char> shared = picture([] { effects::draw(core::drawlist(), t_vec2(100, 100), t_vec2(200, 200), shaders::shared{ .most = 1.f }); });
    report("", shaders::shared::uses == effects::uses_time && is(shared, 150, 150, t_vec4(0.5f, 0.25f, 1.f, 1.f)), "and in what it includes, with the parameters in there");

    const std::vector<unsigned char> behind = picture([] {
        core::drawlist()->fill_rect(t_vec2(100, 100), t_vec2(200, 200), rgba(255, 128, 0, 255));
        report("", effects::draw(core::drawlist(), t_vec2(120, 120), t_vec2(180, 180), shaders::swapped{ .reach = 0.f }) && !effects::draw(core::drawlist(), t_vec2(0, 0), t_vec2(9, 9), {}),
            "drawing says whether there was a shader to draw");
    });
    report("", is(behind, 150, 150, t_vec4(0.5f, 0.f, 1.f, 1.f)) && is(behind, 110, 110, t_vec4(1.f, 0.5f, 0.f, 1.f)), "a shader can change what's behind it");
}

static const t_vec4 background_color(20 / 255.f, 20 / 255.f, 20 / 255.f, 1.f); // of picture()

static void shader_outside() { // tests/shaders/around.hlsl, blue inside its shape and green for 20 pixels around it
    const t_vec4 blue(0.f, 0.f, 1.f, 1.f), green(0.f, 1.f, 0.f, 1.f);
    const std::vector<unsigned char> alone = picture([] { effects::draw(core::drawlist(), t_vec2(100, 100), t_vec2(200, 200), shaders::around{}, { 10.f }); });
    report("", is(alone, 102, 150, blue) && is(alone, 98, 150, green) && is(alone, 150, 218, green) && is(alone, 101, 101, green), "a shader can go on around its shape");
    report("", is(alone, 150, 222, background_color) && is(alone, 78, 150, background_color) && is(alone, 84, 84, background_color), "as far as its parameter says, which goes around the corners");
    const std::vector<unsigned char> wider = picture([] { effects::draw(core::drawlist(), t_vec2(100, 100), t_vec2(200, 200), shaders::around{ .outside = 50.f }); });
    report("", is(wider, 150, 248, green) && is(wider, 150, 252, background_color), "or the app");

    const std::vector<unsigned char> panel = picture([] {
        core::drawlist()->push_clip(t_vec2(95, 100), t_vec2(300, 180)); // cuts off its lower part, and has 5 pixels left of it
        effects::draw(core::drawlist(), t_vec2(100, 100), t_vec2(200, 200), shaders::around{});
        core::drawlist()->fill_rect(t_vec2(0, 0), t_vec2(95, 400), rgba(255, 0, 0, 255));
        core::drawlist()->pop_clip();
    });
    report("", is(panel, 82, 150, green) && is(panel, 150, 82, green), "it can leave the panel it's in");
    report("", is(panel, 150, 178, blue) && is(panel, 150, 182, background_color) && is(panel, 82, 182, background_color), "but not where that cuts off the shape itself");

    static const auto bare = [] { // a button and its frame, hovered
        mouse_to(t_vec2(150, 120));
        core::set_cursor(t_vec2(100, 100));
        widgets::button("##bare", t_vec2(100, 40));
    };
    static const t_color clear(0, 0, 0, 0);
    const auto drawn = [](void (*items)()) { // how many pixels aren't the background, once nothing eases anymore
        for (int i = 0; i < 60; i++)
            picture_later(items);
        const std::vector<unsigned char> pixels = picture(items);
        int out = 0;
        for (size_t i = 0; i < pixels.size(); i += 4)
            out += pixels[i] != 20 || pixels[i + 1] != 20 || pixels[i + 2] != 20;
        return out;
    };
    report("", drawn([] { style::scoped look(style::fills::button, shaders::around{ .inner = clear, .outer = clear }); bare(); }) == 0 &&
        drawn([] { style::scoped look(style::fills::button, shaders::plain{ .tint = clear }); bare(); }) > 200, "a widget leaves its border and glow to one like that");
    mouse_to(t_vec2(-FLT_MAX, -FLT_MAX));
}

static t_texture one_color(t_rgba color) {
    return platform::create_texture((const unsigned char*)&color, 1, 1);
}

static void shader_pictures() {
    static t_texture red, blue;
    red = one_color(rgba(255, 0, 0, 255));
    blue = one_color(rgba(0, 0, 255, 255));
    static const auto halves = [] {
        effects::draw(core::drawlist(), t_vec2(100, 100), t_vec2(200, 200), shaders::halves{ .left = red, .middle = 0.3f, .right = blue });
        effects::draw(core::drawlist(), t_vec2(300, 100), t_vec2(400, 200), shaders::halves{ .left = blue, .right = red });
    };
    const std::vector<unsigned char> two = picture(halves);
    const t_vec4 red_color(1.f, 0.f, 0.f, 1.f), blue_color(0.f, 0.f, 1.f, 1.f);
    report("", is(two, 125, 150, red_color) && is(two, 135, 150, blue_color) && is(two, 345, 150, blue_color) && is(two, 355, 150, red_color), "a shader can have two pictures");

    const std::vector<unsigned char> both = picture([] {
        core::drawlist()->fill_rect(t_vec2(100, 100), t_vec2(200, 200), rgba(128, 255, 64, 255));
        report("", effects::draw(core::drawlist(), t_vec2(120, 120), t_vec2(180, 180), shaders::multiplied{ .image = red, .reach = 0.f }) &&
            !effects::draw(core::drawlist(), t_vec2(120, 120), t_vec2(180, 180), shaders::multiplied{}) &&
            !effects::draw(core::drawlist(), t_vec2(120, 120), t_vec2(180, 180), shaders::halves{ .right = blue }), "one without all of its pictures isn't drawn");
    });
    report("", is(both, 150, 150, t_vec4(0.5f, 0.f, 0.f, 1.f)) && is(both, 110, 150, t_vec4(0.5f, 1.f, 0.25f, 1.f)), "or one and what's behind it");

    const t_rgba green = rgba(0, 255, 0, 255);
    picture(halves);
    platform::update_texture(red, (const unsigned char*)&green, 1, 0, 0, 1, 1);
    draw_changed(halves);
    report("", is(platform::capture(), 125, 150, t_vec4(0.f, 1.f, 0.f, 1.f)), "a frame where only a shader's picture changed is drawn");

    platform::destroy_texture(red);
    red = platform::create_texture(1, 1, [] { std::this_thread::sleep_for(std::chrono::milliseconds(20)); return std::vector<unsigned char>{ 255, 255, 0, 255 }; });
    report("", is(picture(halves), 355, 150, t_vec4(1.f, 1.f, 0.f, 1.f)), "and one with a picture that's still being made waits for it");
    platform::destroy_texture(red);
    platform::destroy_texture(blue);
}

static int different(const std::vector<unsigned char>& a, const std::vector<unsigned char>& b, int by) { // pixels
    int out = 0;
    for (size_t i = 0; i + 3 < a.size() && a.size() == b.size(); i += 4)
        out += abs(a[i] - b[i]) > by || abs(a[i + 1] - b[i + 1]) > by || abs(a[i + 2] - b[i + 2]) > by;
    return a.size() == b.size() ? out : INT_MAX;
}

static void shader_on_text() {
    static const char* const words = "Filled by a shader\nin two lines";
    static const t_vec2 pos(100.5f, 100.f);
    const std::vector<unsigned char> filled = picture([] { render::text::draw(core::drawlist(), pos, shaders::plain{}, words); });
    const std::vector<unsigned char> colored = picture([] { render::text::draw(core::drawlist(), pos, rgba(255, 128, 0, 255), words); });
    const std::vector<unsigned char> nothing = picture([] {});
    report("", different(filled, colored, 3) == 0 && different(filled, nothing, 3) > 200, "text takes a shader in place of a color");
    static t_texture red, blue;
    red = one_color(rgba(255, 0, 0, 255));
    blue = one_color(rgba(0, 0, 255, 255));
    const std::vector<unsigned char> across = picture([] { render::text::draw(core::drawlist(), pos, shaders::halves{ .left = red, .right = blue }, words); });
    const int width = (int)render::text::size(words).x;
    int wrong = 0, first = 0, last = 0;
    for (int i = 0; i < (int)across.size(); i += 4) {
        const int x = i / 4 % (int)ui::size.x - 100;
        wrong += x < width / 2 - 1 ? across[i + 2] > 22 : x > width / 2 + 1 && across[i] > 22;
        first += across[i] > 200;
        last += across[i + 2] > 200;
    }
    platform::destroy_texture(red);
    platform::destroy_texture(blue);
    report("", wrong == 0 && first > 20 && last > 20, "it's spread over the text");
    report("", different(picture([] { render::text::draw(core::drawlist(), pos, shaders::multiplied{}, words); }), picture([] { render::text::draw(core::drawlist(), pos, style::themes::active.text, words); }), 0) == 0,
        "one that can't be drawn leaves the text in the theme's color");

    const std::vector<unsigned char> shapes = picture([] {
        t_drawlist* const list = core::drawlist();
        effects::begin(list, t_vec2(100, 100), t_vec2(400, 200), shaders::plain{});
        list->fill_circle(t_vec2(150, 150), 40.f, white);
        effects::gradient(list, t_vec2(200, 100), t_vec2(300, 200), t_color(0, 0, 255), t_color(0, 0, 255)); // with a look of its own
        list->fill_rect(t_vec2(310, 110), t_vec2(390, 190), rgba(255, 255, 255, 128));
        effects::end(list);
        list->fill_rect(t_vec2(410, 110), t_vec2(490, 190), rgba(255, 0, 0, 255));
    });
    const t_vec4 orange(1.f, 0.5f, 0.f, 1.f);
    report("", is(shapes, 150, 150, orange) && is(shapes, 115, 115, background_color) && is(shapes, 350, 150, t_vec4((255 + 20) / 510.f, (128 + 20) / 510.f, 10 / 255.f, 1.f)),
        "whatever is drawn between begin() and end() has its colors and keeps its shape");
    report("", is(shapes, 250, 150, t_vec4(0.f, 0.f, 1.f, 1.f)) && is(shapes, 450, 150, t_vec4(1.f, 0.f, 0.f, 1.f)), "apart from other effects, and what comes after it");

    const std::vector<unsigned char> over = picture([] {
        t_drawlist* const list = core::drawlist();
        list->fill_rect(t_vec2(100, 100), t_vec2(400, 200), rgba(255, 128, 0, 255));
        effects::begin(list, t_vec2(100, 100), t_vec2(400, 200), shaders::swapped{ .reach = 0.f }); // copies what's behind it for each part
        list->fill_circle(t_vec2(150, 150), 40.f, white);
        effects::blur(list, t_vec2(210, 110), t_vec2(290, 190), t_color(0, 0, 255), 0.f);
        list->fill_circle(t_vec2(350, 150), 40.f, white);
        effects::end(list);
    });
    const t_vec4 swapped(0.5f, 0.f, 1.f, 1.f);
    report("", is(over, 150, 150, swapped) && is(over, 350, 150, swapped) && is(over, 105, 105, orange) && is(over, 250, 150, t_vec4(0.f, 0.f, 1.f, 1.f)), "they can also change what's behind them");
}

static void shader_fills() {
    const auto buttons = [] {
        core::set_cursor(t_vec2(100, 100));
        widgets::button("##plain", t_vec2(100, 40));
        {
            style::scoped look(style::fills::button, shaders::edited{ .tint = t_color(0, 0, 255) });
            core::set_cursor(t_vec2(100, 200));
            widgets::button("##filled", t_vec2(100, 40));
        }
        core::set_cursor(t_vec2(100, 300));
        widgets::button("##after", t_vec2(100, 40));
    };
    const std::vector<unsigned char> pixels = picture(buttons);
    const t_vec4 blue(0.f, 0.f, 1.f, 1.f);
    report("", is(pixels, 150, 220, blue) && !is(pixels, 150, 120, blue) && !is(pixels, 150, 320, blue), "a button takes a shader as its fill, only inside the scope");
}

static void customizing() {
    using style::t_tone, style::scoped;
    namespace themes = style::themes;
    namespace tones = style::tones;
    namespace drawing = style::drawing;
    const auto near = [](const t_vec4& a, const t_vec4& b) { return fabsf(a.x - b.x) + fabsf(a.y - b.y) + fabsf(a.z - b.z) + fabsf(a.w - b.w) < 0.002f; };
    const t_vec4 text = themes::active.text.value, idle = themes::active.idle.value;
    t_vec4 mixed = lerp(idle, text, 0.25f);
    mixed.w = 0.5f;
    report("", near(t_tone(tones::idle).mix(tones::text, 0.25f).alpha(0.5f).get(), mixed) && near(t_tone(t_color(255, 0, 0)).brightness(0.5f).get(), t_vec4(0.5f, 0.f, 0.f, 1.f)), "a tone mixes the theme's colors");
    const std::vector<unsigned char> as_it_is = picture([] { core::drawlist()->fill_rect(t_vec2(100, 100), t_vec2(200, 200), style::tones::accent); });
    report("", is(as_it_is, 150, 150, style::general::accent.value), "a draw list takes one of them as it is");

    // a theme of the app's own: everything eases over, a tone made of the theme's colors follows them
    const themes::t_theme before = themes::active;
    themes::t_theme mine = themes::light;
    mine.name = "mine";
    mine.button.glow_size = 20.f;
    mine.button.fill.idle = t_color(255, 0, 0);
    themes::set(mine);
    frame([] {});
    const float part = themes::active.button.glow_size;
    for (int i = 0; i < 300; i++)
        frame([] {});
    report("", part > 8.f && part < 20.f && themes::active.button.glow_size == 20.f && near(themes::active.button.fill.idle.get(), t_vec4(1.f, 0.f, 0.f, 1.f)), "a theme eases over with its sizes and tones");
    report("", near(themes::active.slider.text.get(), themes::light.text.value), "what it leaves alone follows its palette");
    themes::set(before, true);
    frame([] {});

    // one widget, by scope, and drawn by the app
    static int drawn;
    static float amount;
    static bool on;
    static int clicks, toggled;
    const std::vector<unsigned char> pixels = picture([] {
        core::set_cursor(t_vec2(100, 100));
        {
            scoped red(themes::active.button.fill.idle, t_tone(t_color(255, 0, 0)));
            widgets::button("##red", t_vec2(100, 40));
        }
        core::set_cursor(t_vec2(100, 200));
        widgets::button("##plain", t_vec2(100, 40));
    });
    report("", is(pixels, 150, 120, t_vec4(1.f, 0.f, 0.f, 1.f)) && !is(pixels, 150, 220, t_vec4(1.f, 0.f, 0.f, 1.f)), "a scope changes one widget");
    const t_ui items = [] {
        core::set_cursor(t_vec2(10, 10));
        scoped custom(drawing::toggle, [](const widgets::t_item& item) {
            drawn++;
            amount = item.amount;
            item.drawlist->fill_rect(item.frame.min, item.frame.max, t_tone(tones::accent));
        });
        toggled += widgets::toggle("Mine", &on);
    };
    click(t_vec2(20, 30), items);
    for (int i = 0; i < 120; i++)
        frame(items);
    report("", drawn > 100 && toggled == 1 && on && amount == 1.f, "a toggle the app draws still works as one");

    // disabled
    static bool off;
    const t_ui buttons = [] {
        core::set_cursor(t_vec2(10, 10));
        widgets::disabled disabled(off);
        clicks += widgets::button("Button");
    };
    off = true;
    click(t_vec2(20, 30), buttons);
    press_key(keys::tab, buttons);
    press_key(keys::enter, buttons);
    const int while_off = clicks;
    off = false;
    click(t_vec2(20, 30), buttons);
    report("", while_off == 0 && clicks == 1 && style::opacity == 1.f, "a disabled button can't be pressed with the mouse or the keyboard");
}

static int picked_part = 0;
static bool switched_on = true;
static void with_everything() { // a window with each of the effects in it, a popup too once the combo is open
    window::begin("effects", t_vec2(0, 0), ui::size);
    render::background();
    render::titlebar();
    render::groupbox::area(t_rect(t_vec2(0, style::titlebar::height), ui::size));
    render::groupbox::begin("Title", "", render::groupbox::e_group_layout::fullscreen);
    static const char* const parts[] = { "one", "two", "three" };
    widgets::combo("Parts", &picked_part, parts, 3);
    widgets::toggle("On", &switched_on);
    render::groupbox::end();
    window::end();
}

static void strengths() { // of the effects in a theme, see t_look::effects
    namespace themes = style::themes;
    const themes::t_theme before = themes::active;
    const auto set = [](themes::t_theme theme, std::array<float, 5> strengths) { // glow, glass, gradient, grain and background
        theme.effects = { strengths[0], strengths[1], strengths[2], strengths[3], strengths[4] };
        themes::set(theme, true);
        ui::render(with_everything);
    };
    static const char* const shaders[] = { "glow", "blur", "gradient", "noise", "background" };
    const auto counts = [] { // how many of each there are in the frame
        std::array<int, 5> counts = {};
        for (const effects::t_command& command : effects::commands)
            for (int i = 0; i < 5; i++)
                counts[i] += !strcmp(command.shader->name, shaders[i]);
        return counts;
    };
    mouse_to(t_vec2(60, 120));
    for (int i = 0; i < 2; i++)
        ui::render(with_everything);
    input::add_mouse_button(input::left, true);
    ui::render(with_everything);
    input::add_mouse_button(input::left, false);
    for (int i = 0; i < 100; i++)
        ui::render(with_everything);

    for (const char* batched : { "gradient", "glow", "noise" }) // each as a command of its own, or they're all in one draw
        effects::find(batched)->reloaded = true;
    set(themes::dark, { 1.f, 1.f, 1.f, 1.f, 1.f });
    const std::array<int, 5> all = counts();
    std::string wrong;
    for (int i = 0; i < 5; i++) {
        std::array<float, 5> strengths = { 1.f, 1.f, 1.f, 1.f, 1.f };
        std::array<int, 5> goal = all;
        strengths[i] = 0.f;
        goal[i] = 0;
        set(themes::dark, strengths);
        if (counts() != goal || all[i] == 0)
            wrong += std::string(" ") + shaders[i];
    }
    set(themes::graphite, { 0.f, 0.f, 0.f, 0.f, 0.f });
    const bool none = effects::commands.empty();
    for (const char* batched : { "gradient", "glow", "noise" })
        effects::find(batched)->reloaded = false;
    ui::render(with_everything);
    report("", core::popup_count() == 1 && wrong.empty() && none && effects::batch.empty(), "each of the effects can be left out by the theme, the rest stays: " + std::to_string(all[0]) + " glows, " + std::to_string(all[1]) + " glasses, " + std::to_string(all[2]) + " gradients, " + std::to_string(all[3]) + " with grain" + wrong);

    core::close_popups(0);
    std::string parts;
    bool halves = true;
    const double time = effects::time;
    for (int i = 0; i < 5; i++) { // how far the picture is from without to with it, at half of its strength
        std::vector<unsigned char> pixels[3];
        for (int k = 0; k < 3; k++) {
            std::array<float, 5> strengths = { 0.f, 0.f, 0.f, 0.f, 0.f };
            strengths[i] = k * 0.5f;
            effects::time = time;
            set(themes::dark, strengths);
            pixels[k] = platform::capture();
        }
        double share = 0.0, all = 0.0;
        for (size_t at = 0; at < pixels[0].size(); at++) {
            const double whole = (double)pixels[2][at] - pixels[0][at];
            share += ((double)pixels[1][at] - pixels[0][at]) * whole;
            all += whole * whole;
        }
        halves &= all > 0.0 && fabs(share / all - 0.5) < 0.05;
        parts += std::string(" ") + shaders[i] + " " + (all > 0.0 ? std::to_string(share / all).substr(0, 5) : "none");
    }
    report("", halves, "half as strong is half of it:" + parts);

    // graphite
    mouse_to(t_vec2(-FLT_MAX, -FLT_MAX));
    themes::set(themes::dark, true);
    ui::render(with_everything);
    themes::set(themes::graphite);
    ui::render(with_everything);
    const float eases = themes::active.effects.glow;
    int frames = 1;
    for (; frames < 600 && !ui::idle(); frames++)
        ui::render(with_everything);
    report("", eases > 0.f && eases < 1.f && ui::idle() && memcmp((const style::t_look*)&themes::active, (const style::t_look*)&themes::graphite, sizeof(style::t_look)) == 0, "a theme without effects eases in, and the window rests once it's there: after " + std::to_string(frames) + " frames");
    const style::window::e_background background = style::window::background;
    style::window::background = style::window::blur; // the desktop shows through where it's less than opaque
    const auto opaque = [] {
        ui::redraw();
        ui::render(with_everything);
        const std::vector<unsigned char> pixels = platform::capture();
        for (size_t i = 3; i < pixels.size(); i += 4)
            if (pixels[i] != 255)
                return false;
        return !pixels.empty();
    };
    const bool flat = opaque();
    float worst = 21.f;
    for (const t_color& fill : { themes::graphite.background, themes::graphite.background_darker, themes::graphite.idle, themes::graphite.hovered, themes::graphite.frame_fill })
        worst = smaller(worst, themes::contrast(themes::graphite.text, fill));
    themes::set(themes::dark, true);
    report("", flat && !opaque() && worst >= 7.f, "graphite hides the desktop, its text has a contrast of " + std::to_string(worst).substr(0, 4) + " at worst");
    style::window::background = background;

    // lines around groupboxes and popups
    themes::t_theme lines = themes::graphite;
    lines.groupbox.border = t_color(255, 0, 0);
    lines.groupbox.border_size = 3.f;
    lines.popup.border = t_color(0, 255, 0);
    themes::set(lines, true);
    mouse_to(t_vec2(60, 120));
    for (const bool down : { false, true, false }) {
        input::add_mouse_button(input::left, down);
        ui::render(with_everything);
    }
    for (int i = 0; i < 3; i++)
        ui::render(with_everything);
    const std::vector<unsigned char> pixels = platform::capture();
    const t_vec4 red(1.f, 0.f, 0.f, 1.f), green(0.f, 1.f, 0.f, 1.f);
    int below = 150; // the combo, where its popup ends
    while (below < 400 && !is(pixels, 100, below, green))
        below++;
    report("", is(pixels, 400, 55, red) && is(pixels, 10, 300, red) && !is(pixels, 14, 300, red) && below < 400 && is(pixels, 400, below, green) && is(pixels, 20, below - 10, green), "a theme can put a line around the groupboxes and the popups");
    core::close_popups(0);
    mouse_to(t_vec2(-FLT_MAX, -FLT_MAX));
    themes::set(before, true);
    ui::render(with_everything);
    frame([] {});
}

static void theme_files() {
    namespace themes = style::themes;
    namespace tones = style::tones;
    using style::t_tone;
    const auto same = [](const themes::t_theme& a, const themes::t_theme& b) {
        return memcmp((const style::t_look*)&a, (const style::t_look*)&b, sizeof(style::t_look)) == 0 && memcmp(&a.sizes, &b.sizes, sizeof(a.sizes)) == 0 && memcmp(&a.background, &b.background, sizeof(t_color)) == 0 && a.name == b.name && a.fonts.text.name == b.fonts.text.name && a.fonts.text.size == b.fonts.text.size && a.icons.check == b.icons.check;
    };
    std::string error;
    themes::t_theme read = themes::dark;
    const bool good = themes::read(read, "\xEF\xBB\xBF# a comment\r\nname = mine\r\nbase = light\r\n\r\nbackground = #102030\r\nbutton.fill = 0.5 accent + 0.5 text alpha 0.25 idle + 0.1\r\nbutton.fill.held = #FF000080\r\n"
        "button.glow = accent mix text 0.25 brightness 0.5\r\nslider.track_height=8\r\nsize.rounding = 9\r\nsize.frame_padding = 12 6\r\nsize.spacing = 7\r\nfont.text = mono 18\r\nicon.check = \xE2\x9C\x93\r\ntoast.error = accent", &error);
    themes::t_theme same_in_code = themes::light;
    same_in_code.name = "mine";
    same_in_code.background = t_color(0x10, 0x20, 0x30);
    t_tone fill = t_tone(tones::accent).mix(tones::text, 0.5f).alpha(0.1f);
    fill.opacity[tones::idle] = 0.25f;
    same_in_code.button.fill = { fill, fill, t_color(255, 0, 0, 128) };
    same_in_code.button.glow = t_tone(tones::accent).mix(tones::text, 0.25f).brightness(0.5f);
    same_in_code.slider.track_height = 8.f;
    same_in_code.sizes.rounding = 9.f;
    same_in_code.sizes.frame_padding_x = 12.f;
    same_in_code.sizes.frame_padding_y = 6.f;
    same_in_code.sizes.spacing_x = same_in_code.sizes.spacing_y = 7.f;
    same_in_code.fonts.text = { "mono", 18.f };
    same_in_code.icons.check = "\xE2\x9C\x93";
    same_in_code.toast.kinds[3] = tones::accent;
    report("", good && same(read, same_in_code), "a theme read from text is the one made in code " + error);

    bool round = true;
    for (const themes::t_theme* base : { &themes::dark, &themes::light, &themes::graphite }) {
        themes::t_theme again = *base;
        again.name = "";
        const std::string text = themes::write(same_in_code, *base);
        round &= themes::read(again, text, &error) && same(again, same_in_code);
    }
    themes::t_theme odd = themes::dark, again = themes::dark; // every value of a look as something a file has to spell out
    float* values = (float*)static_cast<style::t_look*>(&odd);
    for (size_t i = 0; i < sizeof(style::t_look) / sizeof(float); i++)
        values[i] = (float)((i * 7919) % 1000) / 777.f - (i % 3 == 0 ? 0.5f : 0.f);
    round &= themes::read(again, themes::write(odd), &error) && same(again, odd);
    size_t one_by_one = 0;
    for (const themes::t_theme* theme : { &themes::dark, &themes::light, &themes::graphite, &same_in_code, &odd })
        for (const themes::t_value& value : themes::values()) {
            again = themes::dark;
            const std::string text = themes::value(*theme, value.name);
            if (themes::set_value(again, value.name, text) && themes::value(again, value.name) == text)
                one_by_one++;
            else
                printf("     %s is \"%s\"\n", value.name.c_str(), text.c_str());
        }
    report("", one_by_one == themes::values().size() * 5 && one_by_one > 1000 && !themes::set_value(again, "button.fill.hovered", "blue") && !themes::set_value(again, "button.fil", "accent") && themes::value(again, "button.fil").empty(), "each of its values can be read and written on its own");
    const auto written = [](const t_tone& tone) { return style::tones::write(tone); };
    report("", written(t_tone(tones::idle).mix(tones::text, 0.12f)) == "idle mix text 0.12" && written(t_tone(t_color(60, 170, 170)).mix(tones::text, 0.35f)) == "#3CAAAA mix text 0.35"
        && written(t_tone(tones::accent).mix(tones::text, 0.2f).alpha(0.5f)) == "accent mix text 0.2 alpha 0.5" && written(t_tone(tones::accent).brightness(0.5f)) == "0.5 accent", "colors are written like they are in code");
    report("", round && themes::write(themes::dark) == "name = dark\nbase = dark\n" && themes::write(themes::graphite, themes::graphite) == "name = graphite\nbase = graphite\n", "written and read again it's the same, only what's different is written");

    const std::pair<const char*, const char*> mistakes[] = {
        { "text = #FFFFFF\nbuton.fill = accent", "line 2: there's no \"buton.fill\"" }, { "text = white", "line 1: \"white\" isn't something text can be" }, { "\n\nbutton", "line 3: there's no = in it" },
        { "text = #FFFFFF\nbase = light", "line 2: base has to come before the rest" }, { "button.glow_size = 5px", "line 1: \"5px\" isn't something button.glow_size can be" },
        { "button.glow = accent alpha", "line 1: \"accent alpha\" isn't something button.glow can be" }, { "size.rounding = -4", "line 1: \"-4\" isn't something size.rounding can be" },
        { "size.gap = nan", "line 1: \"nan\" isn't something size.gap can be" }, { "button.fill.pressed = accent", "line 1: there's no \"button.fill.pressed\"" }, { "text =", "line 1: \"\" isn't something text can be" },
    };
    std::string wrong;
    for (const auto& [text, says] : mistakes) {
        themes::t_theme kept = themes::dark;
        if (themes::read(kept, text, &error) || error != says || !same(kept, themes::dark))
            wrong += error + "; ";
    }
    report("", wrong.empty(), "a mistake says its line and leaves the theme alone " + wrong);

    // sizes, fonts and icons reach the widgets
    const themes::t_theme before = themes::active;
    const float gap = style::layout::gap;
    const t_color accent = style::general::main_color;
    t_vec2 plain, bigger;
    const t_ui items = [&] { core::set_cursor(t_vec2(10, 10)); widgets::button("Size"); bigger = core::last.rect.size(); };
    frame(items);
    plain = bigger;
    style::layout::gap = 21.f; // the app's own, no theme says anything about it
    themes::t_theme mine = themes::dark;
    mine.sizes.frame_padding_y = 20.f;
    mine.sizes.rounding = 12.f;
    mine.accent = t_color(255, 120, 0);
    mine.fonts.text = { "mono", 20.f };
    themes::set(mine);
    frame(items);
    const float part = style::frame::size_padding.y;
    for (int i = 0; i < 300; i++)
        frame(items);
    frame(items);
    report("", part > 10.f && part < 20.f && style::frame::size_padding.y == 20.f && style::general::rounding == 12 && bigger.y > plain.y + 15.f, "a theme's sizes and font ease in and make a button bigger: " + std::to_string((int)plain.y) + " to " + std::to_string((int)bigger.y));
    report("", style::layout::gap == 21.f && style::general::main_color.value.x == 1.f && core::font() == resources::fonts::get("mono", 20.f), "sizes the app set stay, the accent and the font are the theme's");
    style::set_scale(1.5f);
    themes::set(themes::dark, true);
    const bool scaled = style::frame::size_padding.y == 15.f && style::general::rounding == 6;
    style::set_scale(1.f);
    report("", scaled && style::frame::size_padding.y == 10.f && style::general::rounding == 4, "they follow the scale");
    style::layout::gap = gap;
    void (*check)() = [] { static bool on = true; core::set_cursor(t_vec2(10, 10)); widgets::checkbox("##check", &on); };
    for (int i = 0; i < 60; i++)
        frame(check);
    const std::vector<unsigned char> drawn = picture(check);
    themes::active.icons.check = "x";
    const bool other = picture(check) != drawn;
    themes::active.icons.check.clear();
    report("", other && picture(check) == drawn, "an icon of the theme takes the place of the checkmark");

    // a file, set again when it's saved
    const std::string path = (std::filesystem::temp_directory_path() / "celosui_checks.theme").string();
    const auto shows = [](int rounding, int tries) {
        for (; tries > 0; tries--) {
            frame([] {});
            if (style::general::rounding == rounding)
                return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        return false;
    };
    mine.sizes.rounding = 8.f;
    const bool set = themes::save(path, mine) && themes::watch(path) && shows(8, 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(20)); // or it could have the same time
    std::ofstream(path) << "size.rounding = 11";
    const bool followed = shows(11, 400);
    std::ofstream(path) << "size.rounding = round";
    const bool kept = !shows(4, 50) && style::general::rounding == 11;
    report("", set && followed && kept, "a watched file is set again when it's saved, a mistake in it keeps the last one");
    themes::watch("");
    std::filesystem::remove(path);
    report("", !themes::load(path, read, &error) && error == "it can't be opened" && !themes::load(std::filesystem::temp_directory_path().string(), read, &error), "a file that isn't there says so, and so does a folder");
    themes::set(before, true);
    style::general::main_color = accent;
    frame([] {});
}

static std::vector<unsigned char> png_of(const std::vector<unsigned char>& rgba, int width, int height) {
    const std::string path = (std::filesystem::temp_directory_path() / "celosui_checks.png").string();
    resources::images::save(path, rgba, width, height);
    std::ifstream file(path, std::ios::binary);
    std::vector<unsigned char> png((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();
    std::filesystem::remove(path);
    return png;
}

static void parameters_by_name() { // of a shader, and as text
    using effects::value, effects::set_value, effects::as_code;
    static effects::t_fill fill;
    fill = shaders::probe{};
    const auto has = [](const char* one, const char* two, const char* yes, const char* four, const char* count, const char* tint, const char* wide) {
        return value(fill, "one") == one && value(fill, "two") == two && value(fill, "yes") == yes && value(fill, "four") == four && value(fill, "count") == count && value(fill, "tint") == tint && value(fill, "wide") == wide;
    };
    report("", has("0.25", "0.5 0.75", "true", "0.1 0.2 0.3 1", "3", "accent", "10") && value(fill, "none").empty() && as_code(fill) == "shaders::probe{}", "a shader's parameters are there by their names, as text");
    bool all = set_value(fill, "one", "0.9") && set_value(fill, "two", "0.8  0.7 ") && set_value(fill, "yes", "false") && set_value(fill, "count", "5") && set_value(fill, "tint", "#00FF00");
    report("", all && has("0.9", "0.8 0.7", "false", "0.1 0.2 0.3 1", "5", "#00FF00", "10"), "and can be set like that");
    const std::vector<unsigned char> changed = picture([] { effects::draw(core::drawlist(), t_vec2(100, 100), t_vec2(200, 200), fill); });
    report("", is(changed, 150, 105, t_vec4(0.9f, 0.8f, 0.7f, 1.f)) && is(changed, 150, 115, t_vec4(0.f, 0.5f, 0.1f, 1.f)) && is(changed, 150, 135, t_vec4(0.f, 1.f, 0.f, 1.f)), "which is what's drawn then");
    report("", as_code(fill) == "shaders::probe{ .one = 0.9f, .two = t_vec2(0.8f, 0.7f), .yes = false, .count = 5, .tint = t_color(0, 255, 0) }", "as code it's what one would write");

    all = true;
    for (const auto& [name, text] : { std::pair("one", ""), { "one", "a" }, { "one", "1 2" }, { "one", "1,5" }, { "one", "nan" }, { "one", "inf" }, { "one", "1e99" }, { "two", "1" }, { "two", "1 2 3" }, { "four", "1 2 3" }, { "yes", "1" }, { "yes", "" },
        { "count", "1.5" }, { "count", "99999999999" }, { "count", "" }, { "tint", "redish" }, { "tint", "#12" }, { "tint", "accent alpha 0.5" }, { "none", "1" }, { "", "1" } })
        all &= !set_value(fill, name, text);
    report("", all && has("0.9", "0.8 0.7", "false", "0.1 0.2 0.3 1", "5", "#00FF00", "10"), "what one can't be changes nothing");
    all = set_value(fill, "tint", "accent_end") && set_value(fill, "one", "-1000000") && set_value(fill, "wide", "0.1") && set_value(fill, "four", "1 1 1 0.5") && set_value(fill, "two", "0.5 0.75") && set_value(fill, "yes", "true") && set_value(fill, "count", "-3");
    report("", all && as_code(fill) == "shaders::probe{ .one = " + std::string(value(fill, "one") == "-1000000" ? "-1000000.f" : "-1e+06f") + ", .four = t_vec4(1.f, 1.f, 1.f, 0.5f), .count = -3, .tint = effects::theme::accent_end, .wide = 0.1f }", "a color can be one of the theme's");

    fill = shaders::around{}; // two that the renderer has to know too
    all = value(fill, "outside") == "20" && set_value(fill, "outside", "50") && fill.outside == 50.f;
    fill = shaders::moving{};
    all &= set_value(fill, "fps", "12") && fill.fps == 12.f && as_code(fill) == "shaders::moving{ .fps = 12.f }";
    fill = shaders::swapped{};
    all &= value(fill, "reach") == "all" && set_value(fill, "reach", "8") && fill.reach == 8.f && set_value(fill, "reach", "all") && fill.reach == FLT_MAX && as_code(fill) == "shaders::swapped{}";
    report("", all, "also how far around it one draws, how often it moves and how far it looks");

    fill = shaders::halves{};
    static const t_rgba yellow = rgba(255, 255, 0);
    const std::vector<unsigned char> png = png_of({ 255, 255, 0, 255 }, 1, 1);
    all = value(fill, "left").empty() && !set_value(fill, "left", "yellow") && resources::images::add("yellow", png.data(), (int)png.size()) && set_value(fill, "left", "yellow") && value(fill, "left") == "yellow";
    all &= fill.image[0] == resources::images::get("yellow").texture && as_code(fill) == "shaders::halves{ .left = resources::images::get(\"yellow\").texture }";
    const t_texture other = platform::create_texture((const unsigned char*)&yellow, 1, 1);
    fill = shaders::halves{ .right = other };
    report("", all && as_code(fill) == "shaders::halves{ .right = /* its picture */ }", "and pictures, by what they're called");
    platform::destroy_texture(other);
    fill = {};
    report("", value(fill, "one").empty() && !set_value(fill, "one", "1") && as_code(fill).empty(), "no shader has none");
}

static void theme_shaders() { // "fill.button = plain" in a theme
    namespace themes = style::themes;
    const themes::t_theme before = themes::active;
    void (*button)() = [] { core::set_cursor(t_vec2(100, 100)); widgets::button("##filled", t_vec2(100, 40)); };
    const auto shows = [&](const t_color& color) { return is(picture(button), 150, 120, color.value); };
    const t_color red(255, 0, 0), blue(0, 0, 255), orange(1.f, 0.5f, 0.f, 1.f);
    std::string error;
    const auto set = [&](std::string_view text) {
        themes::t_theme theme = themes::dark;
        const bool right = themes::read(theme, text, &error);
        themes::set(theme, true);
        return right;
    };
    report("", set("fill.button = plain\nfill.button.tint = #FF0000") && shows(red) && set("fill.button = plain") && shows(orange), "a theme's file puts a shader on all buttons, with its parameters " + error);
    report("", set("text = #FFFF00") && !shows(orange) && !style::fills::button, "another theme takes it off again");

    style::fills::button = shaders::plain{ .tint = blue };
    bool good = set("text = #FFFF00") && shows(blue) && set("fill.button = plain") && shows(orange) && set("fill.button = none") && !style::fills::button && set("fill.panel = plain") && shows(blue);
    report("", good, "the app's own is there where a theme says nothing about it");
    set("fill.button = plain");
    style::fills::button = shaders::plain{ .tint = red };
    good = shows(red) && set("fill.button = plain\ntext = #FFFF00") && shows(red) && set("text = #FFFF00") && shows(red);
    report("", good, "one that the app sets after the theme stays");
    style::fills::button = {};

    themes::t_theme mine = themes::dark, again;
    mine.fills.button = shaders::plain{ .tint = red };
    mine.fills.window = shaders::probe{ .two = t_vec2(0.25f, 1.f), .tint = effects::theme::text };
    mine.fills.tab = effects::t_fill();
    const std::string text = themes::write(mine);
    good = text == "name = dark\nbase = dark\nfill.window = probe\nfill.window.two = 0.25 1\nfill.window.tint = text\nfill.button = plain\nfill.button.tint = #FF0000\nfill.tab = none\n";
    good &= themes::read(again, text, &error) && themes::write(again) == text && again.fills.tab && !*again.fills.tab && themes::read(again, "fill.tab =\nfill.button=\nfill.window =", &error) && themes::write(again) == themes::write(themes::dark);
    report("", good, "given to it in code they're written and read again " + error);
    themes::set(mine, true);
    const bool on = shows(red);
    themes::try_out([&] {
        themes::t_theme other = themes::chosen();
        themes::set_value(other, "fill.button.tint", "#0000FF");
        themes::set_value(other, "fill.popup", "plain");
        themes::set(other, true);
        good = effects::value(style::fills::button, "tint") == "#0000FF" && style::fills::popup;
    });
    report("", on && good && shows(red) && !style::fills::popup, "trying another one out changes nothing");

    const auto value = [&](const char* name) { return themes::value(mine, name); };
    good = value("fill.window") == "probe" && value("fill.window.count") == "3" && value("fill.tab") == "none" && value("fill.tab.count").empty() && value("fill.popup").empty() && value("fill.popup.count").empty() && value("fill.window.").empty() && value("fill.windows").empty();
    good &= themes::set_value(mine, "fill.window.count", "7") && value("fill.window.count") == "7" && themes::set_value(mine, "fill.popup", "around") && value("fill.popup.outside") == "20" && !themes::set_value(mine, "fill.window", "gradient") && value("fill.window.count") == "7" && themes::set_value(mine, "fill.window", "") && !mine.fills.window;
    report("", good, "each has its name, for an app that lets its user change them");

    std::string wrong;
    for (const auto& [text, says] : { std::pair("text = #FFFFFF\nfill.window = plasma", "line 2: there's no shader \"plasma\", there's "), { "fill.window = gradient", "line 1: there's no shader \"gradient\", there's " },
        { "fill.button.tint = #FF0000", "line 1: fill.button needs a shader before its tint" }, { "fill.button = none\nfill.button.tint = #FF0000", "line 2: fill.button needs a shader before its tint" },
        { "fill.button = plain\nfill.button.tin = #FF0000", "line 2: plain has no tin" }, { "fill.button = plain\nfill.button.tint = 12", "line 2: \"12\" isn't something its tint can be" }, { "fill.buttons = plain", "line 1: there's no \"fill.buttons\"" } }) {
        again = themes::dark;
        if (themes::read(again, text, &error) || !error.starts_with(says) || themes::write(again) != themes::write(themes::dark))
            wrong += error + "; ";
    }
    themes::read(again, "fill.window = plasma", &error);
    report("", wrong.empty() && error.find("plain") != std::string::npos && error.find("glow") == std::string::npos, "a mistake says what there is " + wrong);
    themes::set(before, true);
    frame([] {});
}

static void between_pixels() { // where a shader's shape ends
    const std::vector<unsigned char> pixels = picture([] { effects::draw(core::drawlist(), t_vec2(100.f, 100.6f), t_vec2(200.f, 139.4f), shaders::plain{ .tint = t_color(255, 255, 255) }); });
    const auto covered = [&](int y, float part) { return is(pixels, 150, y, lerp(background_color, t_vec4(1.f, 1.f, 1.f, 1.f), part)); };
    report("", covered(99, 0.f) && covered(100, 0.4f) && covered(101, 1.f) && covered(138, 1.f) && covered(139, 0.4f) && covered(140, 0.f), "a shader's shape has smooth edges between two pixels");
}

static void own_colors() { // effects::theme::own, tests/shaders/own.hlsl has nothing else
    static bool shaded = false;
    void (*all)() = [] {
        const effects::t_fill own = shaded ? shaders::own{} : effects::t_fill();
        const style::scoped buttons(style::fills::button, own), frames(style::fills::frame, own), accent(style::fills::accent, own);
        static bool on = true, off = false;
        static int picked = 1;
        static float value = 0.6f;
        static std::string text = "text";
        const char* const names[] = { "One", "Two" };
        core::set_cursor(t_vec2(40, 40));
        widgets::button("Button");
        {
            const style::scoped red(style::themes::active.button.fill.idle, t_color(200, 30, 30)), other(style::themes::active.slider.fill, t_color(30, 200, 30));
            widgets::button("Red one");
            widgets::slider_float("Slider", &value, 0.f, 1.f, "%.1f");
        }
        widgets::toggle("On", &on);
        widgets::toggle("Off", &off);
        widgets::segmented("Choice", &picked, names, 2);
        widgets::combo("Combo", &picked, names, 2);
        widgets::text_box("Text", &text);
        widgets::progress("Progress", 0.4f);
    };
    shaded = false;
    const std::vector<unsigned char> usual = picture(all);
    shaded = true;
    const std::vector<unsigned char> filled = picture(all);
    const size_t shaders = std::count_if(effects::commands.begin(), effects::commands.end(), [](const effects::t_command& command) { return command.shader == effects::find("own"); });
    report("", shaders == 9 && different(usual, filled, 3) < 200, "a shader can have the color each widget has without it"); // only the ends of what's as round as can be aren't quite the same

    const auto fills_with = [](effects::t_fill& kind, void (*items)(), t_vec4 color) {
        const style::scoped look(kind, shaders::own{});
        const style::scoped no_grain(style::window::noise, 0.f);
        const std::vector<unsigned char> pixels = picture(items);
        return is(pixels, 150, 120, lerp(background_color, color, color.w));
    };
    const auto& active = style::themes::active;
    bool good = fills_with(style::fills::panel, [] { render::panel(core::drawlist(), t_vec2(100, 100), t_vec2(200, 140), t_color(200, 100, 50, 128), 4.f); }, t_color(200, 100, 50, 128));
    good &= fills_with(style::fills::window, [] { render::background(); }, active.background.value);
    good &= fills_with(style::fills::button, [] { effects::draw(core::drawlist(), t_vec2(100, 100), t_vec2(200, 140), style::fills::button); }, style::general::accent.value);
    good &= fills_with(style::fills::button, [] { effects::draw(core::drawlist(), t_vec2(100, 100), t_vec2(200, 140), style::fills::button, { .color = t_color(0, 90, 180) }); }, t_color(0, 90, 180));
    report("", good, "panels and the window too, and what an app draws says which one that is");
    const effects::t_fill fill = shaders::own{};
    report("", effects::value(fill, "base") == "own" && effects::as_code(shaders::plain{ .tint = effects::theme::own }) == "shaders::plain{ .tint = effects::theme::own }", "it has a name like the theme's colors");
}

static void lost_device() {
    std::vector<unsigned char> dots(32 * 32 * 4);
    for (size_t i = 0; i < dots.size(); i++)
        dots[i] = i % 4 == 3 ? 255 : (unsigned char)(i * 37);
    std::vector<unsigned char> png = png_of(dots, 32, 32);
    resources::images::add("dots", png.data(), (int)png.size());
    std::fill(png.begin(), png.end(), (unsigned char)0); // the app's may be gone as well

    static t_texture kept, blank;
    kept = platform::create_texture(dots.data(), 32, 32);
    blank = platform::create_texture(dots.data(), 32, 32, false);
    const unsigned char red[] = { 255, 0, 0, 255 };
    platform::update_texture(kept, red, 1, 5, 5, 1, 1);
    const auto all = [] {
        core::set_cursor(t_vec2(100, 100));
        widgets::image("dots", t_vec2(64, 64));
        core::drawlist()->image(kept, t_vec2(200, 100), t_vec2(264, 164));
        effects::gradient(core::drawlist(), t_vec2(300, 100), t_vec2(400, 200), t_color(255, 0, 0), t_color(0, 0, 255), 8.f);
        effects::blur(core::drawlist(), t_vec2(150, 120), t_vec2(350, 180), t_color(20, 20, 20, 100), 8.f);
        core::set_cursor(t_vec2(100, 250));
        widgets::button("Still here");
        effects::draw(core::drawlist(), t_vec2(100, 300), t_vec2(200, 400), shaders::swapped{});
    };
    picture(all);
    const std::vector<unsigned char> before = picture(all);
    static int told;
    platform::on_device_restored = [] { told++; };
    const int restored = platform::devices_restored;
    bool same = true;
    for (int i = 0; i < 3; i++) {
        platform::lose_device("a check");
        same &= picture(all) == before && !platform::device_lost;
    }
    report("", same && told == 3 && platform::devices_restored == restored + 3, "a lost graphics device is made again, with the same text, images, shaders and glass");

    const auto blank_one = [] { core::drawlist()->image(blank, t_vec2(200, 100), t_vec2(264, 164)); };
    const bool empty = is(picture(blank_one), 230, 130, t_vec4(20 / 255.f, 20 / 255.f, 20 / 255.f, 1.f));
    const bool filled = platform::update_texture(blank, dots.data(), 32, 0, 0, 32, 32) && !is(picture(blank_one), 230, 130, t_vec4(20 / 255.f, 20 / 255.f, 20 / 255.f, 1.f));
    report("", empty && filled, "a texture without a copy is blank then, and can be filled again");

    platform::lose_device("a check"); // in between, before the frame that makes it again
    platform::destroy_texture(blank);
    blank = platform::create_texture(dots.data(), 32, 32);
    report("", blank && !is(picture(blank_one), 230, 130, t_vec4(20 / 255.f, 20 / 255.f, 20 / 255.f, 1.f)), "one made while there's no device is there once it's back");
    platform::on_device_restored = nullptr;
    platform::destroy_texture(kept);
    platform::destroy_texture(blank);
}

static void masks() {
    static std::vector<unsigned char> alpha(16 * 16), rgba(16 * 16 * 4, 255);
    const auto fill = [](int step) {
        for (size_t i = 0; i < alpha.size(); i++)
            alpha[i] = rgba[i * 4 + 3] = (unsigned char)(i * step);
    };
    fill(37);
    static t_texture shown;
    const t_texture mask = platform::create_mask(alpha.data(), 16, 16), full = platform::create_texture(rgba.data(), 16, 16);
    const auto draw = [](t_texture texture) {
        shown = texture;
        return picture([] {
            t_drawlist* const list = core::drawlist();
            list->image(shown, t_vec2(100, 100), t_vec2(200, 200), t_vec2(0, 0), t_vec2(1, 1), celosia::rgba(90, 200, 255, 220));
            list->image(shown, t_vec2(210, 100), t_vec2(300, 200), t_vec2(0, 0), t_vec2(1, 1), white, 12.f);
            render::text::draw(list, t_vec2(100, 220), white, "text in between");
            effects::begin(list, t_vec2(100, 250), t_vec2(300, 300), shaders::swapped{});
            list->image(shown, t_vec2(100, 250), t_vec2(300, 300));
            effects::end(list);
        });
    };
    const std::vector<unsigned char> first = draw(mask);
    bool same = first == draw(full);
    report("", same, "a mask looks like a white image with the same alpha, in a color, round and in a shader");
    fill(91);
    platform::update_texture(mask, alpha.data(), 16, 3, 2, 9, 11);
    platform::update_texture(full, rgba.data(), 16, 3, 2, 9, 11);
    same = draw(mask) == draw(full) && draw(mask) != first;
    platform::lose_device("a check");
    same &= draw(mask) == draw(full);
    report("", same, "also a part of it that changed, and once a lost device is back");
    platform::destroy_texture(mask);
    platform::destroy_texture(full);
}

static void on_their_way() { // nothing waits for the gpu, so what a frame needs goes along with it, and what it used is only freed after it
    static const char* more = "";
    const auto characters = [] {
        render::text::draw(core::drawlist(), t_vec2(20.f, 60.f), white, "Never seen in this size", nullptr, resources::fonts::get("default", 23.f));
        render::text::draw(core::drawlist(), t_vec2(20.f, 100.f), white, "or this one", nullptr, resources::fonts::get("default", 51.f));
        render::text::draw(core::drawlist(), t_vec2(20.f, 160.f), white, more, nullptr, resources::fonts::get("default", 23.f));
        render::text::draw(core::drawlist(), t_vec2(20.f, 200.f), white, more, nullptr, resources::fonts::get("default", 51.f));
    };
    const std::vector<unsigned char> first = picture(characters);
    const bool same = first == picture(characters) && first != picture([] {});
    more = "\xD0\x96\xCE\xA9 {gj}";
    const std::vector<unsigned char> added = picture(characters);
    platform::lose_device("a check"); // all of the texture is sent again after it
    report("", same && added != first && added == picture(characters), "new characters are there in the first frame that shows them");

    static std::vector<t_texture> images;
    const auto color = [](int i) { return t_color(20 * i, 255 - 20 * i, 128); };
    const int width = 1024, height = 2048; // so that they're more than what's kept on its way at once
    std::vector<t_rgba> pixels((size_t)width * height);
    for (int i = 0; i < 12; i++) {
        std::fill(pixels.begin(), pixels.end(), (t_rgba)color(i));
        images.push_back(platform::create_texture((const unsigned char*)pixels.data(), width, height, false));
    }
    const auto show = [] {
        for (size_t i = 0; i < images.size(); i++)
            core::drawlist()->image(images[i], t_vec2(10.f + 40.f * i, 50.f), t_vec2(40.f + 40.f * i, 80.f));
    };
    std::vector<unsigned char> shown = picture(show);
    bool all = true;
    for (int i = 0; i < 12; i++)
        all &= is(shown, 25 + 40 * i, 65, color(i));
    report("", all, "many large images made at once all show");

    const t_rgba red = rgba(255, 0, 0, 255), blue = rgba(0, 0, 255, 255);
    std::fill(pixels.begin(), pixels.end(), red);
    platform::update_texture(images[0], (const unsigned char*)pixels.data(), width, 0, 0, width, height);
    std::fill(pixels.begin(), pixels.end(), blue);
    platform::update_texture(images[0], (const unsigned char*)pixels.data(), width, 0, 0, width / 2, height);
    shown = picture(show);
    const int left = ui::right_to_left ? 35 : 15; // the picture isn't mirrored
    report("", is(shown, left, 65, t_color(blue)) && is(shown, 50 - left, 65, t_color(red)), "changed twice before a frame, an image shows both changes");

    for (int i = 0; i < 24; i++) { // the last frames are still being drawn, the validation layers say when something they use is gone
        const t_rgba one = color(i % 12);
        platform::destroy_texture(images[i % 12]);
        images[i % 12] = platform::create_texture((const unsigned char*)&one, 1, 1);
        picture_later(show);
    }
    shown = picture(show);
    all = true;
    for (int i = 0; i < 12; i++)
        all &= is(shown, 25 + 40 * i, 65, color(i));
    report("", all, "images that are replaced while they're drawn show the new one");
    for (const t_texture image : images)
        platform::destroy_texture(image);
    images.clear();
    picture([] {});
}

static void changed_images() { // a frame's draw lists only say which image it is
    static const t_rgba red = rgba(255, 0, 0, 255), green = rgba(0, 255, 0, 255), blue = rgba(0, 0, 255, 255);
    static t_texture image;
    static const auto draw = [] { core::drawlist()->image(image, t_vec2(40.f, 40.f), t_vec2(80.f, 80.f)); };
    static const auto make = [](const t_rgba& color) { image = platform::create_texture((const unsigned char*)&color, 1, 1); };
    const auto shows = [](t_rgba color) {
        draw_changed([] { draw(); });
        return is(platform::capture(), 60, 60, t_color(color));
    };
    make(red);
    bool ok = shows(red);
    platform::update_texture(image, (const unsigned char*)&blue, 1, 0, 0, 1, 1);
    report("", ok && shows(blue), "an image that changes is drawn again");

    ok = true;
    for (int i = 0; i < 10; i++) { // the new one may be where the old one was
        platform::destroy_texture(image);
        make(i % 2 ? red : green);
        ok &= shows(i % 2 ? red : green);
    }
    report("", ok, "so is another one in its place");

    draw_changed([] {
        draw();
        platform::destroy_texture(image);
        make(blue);
    });
    ok = is(platform::capture(), 60, 60, t_color(red));
    report("", ok && shows(blue), "an image can be replaced in the frame that draws it");
    platform::destroy_texture(image);

    const t_rgba two[] = { red, blue };
    image = platform::create_texture((const unsigned char*)two, 2, 1);
    const std::vector<unsigned char> stretched = picture([] { draw(); });
    report("", is(stretched, 41, 60, t_color(red)) && is(stretched, 78, 60, t_color(blue)), "the edge of a stretched image doesn't show its other side");
    platform::destroy_texture(image);
}

#ifdef CELOSUI_SHADER_RELOAD
static effects::t_source as_built(const effects::t_shader& shader) {
    effects::t_source out;
    out.parameters.assign(shader.parameters.begin(), shader.parameters.end());
    out.usual = shader.make();
    return out;
}

static std::string text_in(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::erase(text, '\r');
    return text;
}

static void shader_sources() { // debug builds read a shader's files again while they run, that has to come out like in the build
    std::string wrong;
    int count = 0;
    for (const effects::t_shader* shader : effects::all()) {
        if (!shader->make)
            continue;
        const effects::t_source built = as_built(*shader);
        effects::t_source now;
        effects::t_mistake mistake;
        const std::string name = shader->name;
        if (!effects::read_source(shader->reload->files[0], built, &now, &mistake)) {
            wrong += name + ": " + mistake.text + ", ";
            continue;
        }
        const auto same = [&](const char* what, bool right) { wrong += right ? "" : name + "'s " + what + ", "; };
        same("files", now.files.size() == (size_t)shader->reload->count && std::equal(now.files.begin(), now.files.end(), shader->reload->files, [](const std::string& a, const char* b) { return a == std::filesystem::path(b).lexically_normal().generic_string(); }));
        same("parameters", std::equal(now.parameters.begin(), now.parameters.end(), built.parameters.begin(), built.parameters.end(), [](const effects::t_parameter& a, const effects::t_parameter& b) {
            return !strcmp(a.name, b.name) && a.type == b.type && a.at == b.at && !strcmp(a.comment, b.comment);
        }));
        same("defaults", std::all_of(now.parameters.begin(), now.parameters.end(), [&](const effects::t_parameter& p) { return p.same(now.usual.look + p.at, built.usual.look + p.at); }));
        same("uses", now.uses == shader->uses && now.usual.floats == built.usual.floats);
        same("code", now.main == text_in(std::filesystem::path(EDITED_SHADER).parent_path() / "shaders" / (name + "_main.hlsl")));
        count++;
    }
    report("", count == 11 && wrong.empty(), "a shader that's read while the app runs is what the build made of it: " + (wrong.empty() ? std::to_string(count) + " are" : wrong));

    // the same mistakes, and what it says about them
    const std::filesystem::path folder = std::filesystem::path(EDITED_SHADER).parent_path() / "mistakes_while_running";
    std::filesystem::create_directories(folder / "parts");
    const auto unquoted = [](std::string text) {
        for (const auto& [from, to] : { std::pair("${main}", "float4 effect_main(float2 uv, float2 pixel) { return 1.0; }\n"), { "\\n", "\n" }, { "\\\"", "\"" } })
            for (size_t at; (at = text.find(from)) != std::string::npos;)
                text.replace(at, strlen(from), to);
        return text;
    };
    std::istringstream lines(text_in(std::filesystem::path(__FILE__).parent_path() / "shader_mistakes.cmake"));
    count = 0;
    for (std::string line; std::getline(lines, line);) {
        std::smatch parts;
        if (std::regex_match(line, parts, std::regex("file\\(WRITE \\$\\{FOLDER\\}/(parts/.*) \"(.*)\"\\)")))
            std::ofstream(folder / parts[1].str(), std::ios::binary) << unquoted(parts[2]);
        if (!std::regex_match(line, parts, std::regex("says\\((\\S+) (\\d+) \"(.*)\" \"(.*)\"\\)")))
            continue;
        std::ofstream(folder / "wrong.hlsl", std::ios::binary) << unquoted(parts[4]);
        effects::t_source now;
        effects::t_mistake mistake;
        const bool found = !effects::read_source((folder / "wrong.hlsl").generic_string(), {}, &now, &mistake) && mistake.file.ends_with("/" + parts[1].str()) && mistake.line == std::stoi(parts[2]) && mistake.text.find(unquoted(parts[3])) != std::string::npos;
        if (!found)
            wrong += "\n---- " + line + "\n---- " + mistake.file + ", line " + std::to_string(mistake.line) + ": " + mistake.text;
        count++;
    }
    report("", count == 11 && wrong.empty(), "and finds the same mistakes" + wrong);

    // defaults that are worked out
    const auto usual = [&](const char* type, const char* text) {
        std::ofstream(folder / "right.hlsl", std::ios::binary) << "parameter(" << type << ", a, " << text << ")\nfloat4 effect_main(float2 uv, float2 pixel) { return 1.0; }\n";
        effects::t_source now;
        effects::t_mistake mistake;
        if (!effects::read_source((folder / "right.hlsl").generic_string(), {}, &now, &mistake))
            return mistake.text;
        effects::t_fill fill = effects::find("probe")->make(); // one that has parameters of these types
        const char* const name = !strcmp(type, "float") ? "one" : !strcmp(type, "float2") ? "two" : !strcmp(type, "float4") ? "four" : !strcmp(type, "int") ? "count" : !strcmp(type, "bool") ? "yes" : !strcmp(type, "color") ? "tint" : "wide";
        for (const effects::t_parameter& p : fill.shader->parameters)
            if (!strcmp(p.name, name))
                memcpy(fill.look + p.at, now.usual.look + now.parameters[0].at, p.size());
        return effects::value(fill, name);
    };
    report("", usual("float", "1.0 / 4") == "0.25" && usual("float", "-(1 + 2.5) * 2") == "-7" && usual("float", ".5f") == "0.5" && usual("float", "1e3") == "1000" && usual("float2", "float2( 1 , -2.5 )") == "1 -2.5" && usual("float4", "float4(1.0 / 2, 0, 1, 1)") == "0.5 0 1 1" &&
        usual("int", "2 * 3") == "6" && usual("bool", "false") == "false" && usual("bool", "1") == "true" && usual("color", "float4(1, 0, 0, 1)") == "#FF0000" && usual("color", "panel") == "panel" && usual("pixels", "12") == "12", "it can work out a default");
    bool all = usual("float", "sin(1.0)").ends_with("needs a build");
    for (const char* text : { "1.0 +", "(1.0", "1.0)", "1 2", "1.0 / 0.0", "float2(1, 2)", "0.5x", "speed" })
        all &= usual("float", text).ends_with("needs a build");
    report("", all && usual("float2", "float2(1)").ends_with("needs a build") && usual("float4", "float2(1, 2)").ends_with("needs a build"), "what it can't is said to need a build");
}
#endif

static void shader_reload() {
#ifdef CELOSUI_SHADER_RELOAD
    const auto shows = [](t_vec4 color, int tries) { // looks at the file a few times a second
        for (; tries > 0; tries--) {
            if (is(picture([] { effects::draw(core::drawlist(), t_vec2(100, 100), t_vec2(200, 200), shaders::edited{}); }), 150, 150, color))
                return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        return false;
    };
    const auto save = [](const char* body) {
        std::ofstream(EDITED_SHADER) << "#include \"edited.hlsli\"\nparameter(color, tint, float4(1.0, 0.0, 0.0, 1.0))\nfloat4 effect_main(float2 uv, float2 pixel) { " << body << " }\n";
    };
    const bool before = shows(t_vec4(1.f, 0.f, 0.f, 1.f), 1);
    save("return tint.gbra;");
    report("", before && shows(t_vec4(0.f, 0.f, 1.f, 1.f), 200), "saving a shader's file shows the change");
    save("return tint.nothing;");
    report("", !shows(t_vec4(1.f, 0.f, 0.f, 1.f), 20) && shows(t_vec4(0.f, 0.f, 1.f, 1.f), 1), "a mistake in it keeps the last version that worked");
    const auto mistake = [&](const char* file, int line, const char* word, const char* code) { // waits until it's that one
        for (int tries = 200; tries > 0; tries--) {
            const std::vector<effects::t_mistake>& all = effects::mistakes;
            if (all.size() == 1 && !strcmp(all[0].shader->name, "edited") && all[0].file.ends_with(file) && all[0].line == line && all[0].text.find(word) != std::string::npos && all[0].code.find(code) != std::string::npos)
                return true;
            shows(t_vec4(), 1);
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        for (const effects::t_mistake& one : effects::mistakes)
            printf("---- %s, line %d: %s\n%s----\n", one.file.c_str(), one.line, one.text.c_str(), one.code.c_str());
        return false;
    };
    const auto told = [](const char* text) { // in the window
        accessibility::listen(true);
        frame([] {});
        frame([] {});
        const accessibility::t_tree& tree = accessibility::tree();
        const bool out = std::any_of(tree.nodes.begin(), tree.nodes.begin() + tree.count, [&](const accessibility::t_node& node) { return node.role == accessibility::e_role::message && node.name.starts_with(text); });
        accessibility::listen(false);
        return out;
    };
    report("", mistake("/edited.hlsl", 3, "nothing", "return tint.nothing;") && told("edited.hlsl, line 3\n"), "and is in the window, with the line it's in");
    save("return seen(tint);");
    report("", shows(t_vec4(1.f, 0.f, 0.f, 1.f), 200) && effects::mistakes.empty() && told("edited.hlsl works again"), "and fixing it goes on");
    save("return tint; } float4 more() { return tint;\n\nif (true) {");
    report("", mistake("/edited.hlsl", 0, "may not be closed", "if (true) {"), "one that's only found after its end is said to be in it");
    std::ofstream(EDITED_SHADER "i") << "\n\nfloat4 seen(float3 color) { return color; }\n";
    save("return seen(tint);");
    report("", mistake("/edited.hlsli", 3, "", "float4 seen(float3 color)"), "one in a file it includes is in that one");
    std::ofstream(EDITED_SHADER "i") << "float4 seen(float4 color) { return color.gbra; }\n";
    report("", shows(t_vec4(0.f, 0.f, 1.f, 1.f), 200) && effects::mistakes.empty(), "until all of them are right");
    std::ofstream(EDITED_SHADER "i") << "float4 seen(float4 color) { return color; }\n";
    report("", shows(t_vec4(1.f, 0.f, 0.f, 1.f), 200), "saving a file it includes shows the change too");

    // other parameters than the program was built with
    static effects::t_fill fill;
    const auto fills = [](t_vec4 color, int tries) {
        for (; tries > 0; tries--) {
            if (is(picture([] {
                core::drawlist()->fill_rect(t_vec2(90, 90), t_vec2(210, 210), rgba(0, 0, 255));
                effects::draw(core::drawlist(), t_vec2(100, 100), t_vec2(200, 200), fill);
            }), 150, 150, color))
                return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        return false;
    };
    const auto write = [](const std::string& parameters, const char* body) {
        std::ofstream(EDITED_SHADER) << parameters << "float4 effect_main(float2 uv, float2 pixel) { " << body << " }\n";
    };
    const std::string tint = "parameter(color, tint, float4(1.0, 0.0, 0.0, 1.0))\n";
    write("parameter(float2, two, float2(0.5, 0.25)) // it's new\nparameter(color, tint, float4(0.0, 0.0, 1.0, 1.0))\nparameter(pixels, wide, 20)\n", "return pixel.y < wide ? float4(0.0, 0.0, 0.0, 1.0) : float4(two, tint.b, 1.0);");
    fill = shaders::edited{};
    bool all = fills(t_vec4(0.5f, 0.25f, 1.f, 1.f), 200) && is(picture([] { effects::draw(core::drawlist(), t_vec2(100, 100), t_vec2(200, 200), fill); }), 150, 110, t_vec4());
    report("", all && effects::value(fill, "two") == "0.5 0.25" && effects::value(fill, "tint") == "#0000FF" && shaders::edited::shader.parameters.size() == 3 && !strcmp(shaders::edited::shader.parameters[0].comment, "it's new"), "a new parameter is there while it runs, so is another default");
    fill = shaders::edited{ .tint = t_color(0, 255, 0) };
    all = fills(t_vec4(0.5f, 0.25f, 0.f, 1.f), 1) && effects::set_value(fill, "two", "1 0.75") && fills(t_vec4(1.f, 0.75f, 0.f, 1.f), 1);
    report("", all && effects::as_code(fill) == "shaders::edited{ .two = t_vec2(1.f, 0.75f), .tint = t_color(0, 255, 0) }", "what the app gives it stays, and it can give it the new one");
    write("parameter(float, more, 1.0 / 2)\n" + tint + "parameter(float2, two, float2(0.0, 0.0))\n", "return float4(two, more, 1.0);");
    report("", fills(t_vec4(1.f, 0.75f, 0.5f, 1.f), 200) && effects::value(fill, "tint") == "#00FF00" && effects::value(fill, "wide").empty(), "also when the next ones come and go");
    write(tint + "parameter(float4, two, float4(0.0, 1.0, 1.0, 1.0))\n", "return two;");
    report("", fills(t_vec4(0.f, 1.f, 1.f, 1.f), 200), "one of another type is another one");

    write(tint, "return float4(behind(uv).b, tint.g, 0.0, 1.0);");
    all = fills(t_vec4(1.f, 1.f, 0.f, 1.f), 200) && effects::value(fill, "reach") == "all" && effects::set_value(fill, "reach", "4") && fill.reach == 4.f;
    write(tint, "return float4(0.0, tint.g, 0.0, frac(time));");
    for (int i = 0; i < 200 && shaders::edited::uses == 0 && shaders::edited::shader.uses != effects::uses_time; i++)
        fills(t_vec4(), 1);
    all &= shaders::edited::shader.uses == effects::uses_time && effects::value(fill, "fps") == "0" && !ui::idle();
    write("parameter(pixels, outside, 10)\n" + tint, "return tint;");
    all &= fills(t_vec4(0.f, 1.f, 0.f, 1.f), 200);
    for (int i = 0; i < 200 && shaders::edited::shader.uses != 0; i++)
        fills(t_vec4(), 1);
    report("", all && shaders::edited::shader.uses == 0 && fill.has_edge(), "it can begin to use the time and what's behind it, or to draw around its shape");

    write("parameter(image, photo, none)\n" + tint, "return photo(uv);");
    for (int i = 0; i < 200 && shaders::edited::shader.uses != effects::uses_image; i++)
        fills(t_vec4(), 1);
    static bool drawn = true;
    picture([] { drawn = effects::draw(core::drawlist(), t_vec2(100, 100), t_vec2(200, 200), fill); });
    all = !drawn && told("edited.hlsl doesn't show without a picture") && effects::set_value(fill, "photo", "yellow");
    report("", all && fills(t_vec4(1.f, 1.f, 0.f, 1.f), 1), "a new picture is waited for");
    write(tint + "parameter(float, more, speed)\n", "return tint * more;");
    report("", mistake("/edited.hlsl", 2, "isn't a number, that needs a build", "parameter(float, more, speed)"), "a default that only c++ knows needs a build");
    write("#include \"edited.hlsli\"\n" + tint, "return seen(tint);");
    report("", fills(t_vec4(0.f, 1.f, 0.f, 1.f), 200) && effects::mistakes.empty() && effects::as_code(shaders::edited{}) == "shaders::edited{}", "and everything goes back to how it was");
    for (int i = 0; i < 300; i++) // until the last toast is gone
        frame([] {});
#endif
}

static void idling() {
    static float value;
    static bool background, extra;
    const auto window = [] {
        window::begin("idle", t_vec2(0, 0), ui::size);
        if (background)
            effects::background(core::drawlist(), t_vec2(0, 0), ui::size, t_color(0, 0, 0), t_color(255, 0, 0), t_color(0, 0, 255));
        widgets::slider_float("Slider", &value, 0.f, 1.f);
        if (extra)
            widgets::text("new");
        window::end();
    };
    // a shader that uses the time or the mouse counts as moving, one that doesn't leaves the window idle
    static effects::t_fill fill;
    const auto idles = [&](const effects::t_fill& with) {
        fill = with;
        for (int i = 0; i < 60; i++) {
            mouse_to(t_vec2(300.f + i, 300.f)); // over nothing else
            ui::render([] {
                window::begin("idle", t_vec2(0, 0), ui::size);
                effects::draw(core::drawlist(), t_vec2(0, 0), ui::size, fill);
                window::end();
            });
        }
        return ui::idle();
    };
    report("", idles(shaders::probe{}) && !idles(shaders::moving{}), "only a shader that moves keeps the window from going idle");
    const auto frames_to_idle = [&](int most) {
        for (int i = 1; i <= most; i++) {
            ui::render(window);
            if (ui::idle())
                return i;
        }
        return -1;
    };
    mouse_to(t_vec2(-FLT_MAX, -FLT_MAX));
    report("", frames_to_idle(120) > 0, "a window where nothing moves goes idle");
    mouse_to(t_vec2(700, 500));
    ui::render(window);
    report("", ui::idle(), "the mouse over nothing leaves it idle");
    const float undrawn = ui::due_in(10.f, true); // had the display a frame every 10 seconds
    ui::redraw();
    report("", undrawn > 9.f && ui::due_in(10.f, true) == 0.f, "and doesn't make it build more frames than the display shows, but a new size of the window doesn't wait");
    frames_to_idle(120);
    mouse_to(t_vec2(20, 20));
    ui::render(window);
    ui::render(window);
    report("", !ui::idle(), "the mouse over the slider wakes it up");
    const int settle = frames_to_idle(400);
    report("", settle > 5, "until the knob has grown: " + std::to_string(settle) + " frames");
    extra = true;
    ui::render(window);
    report("", !ui::idle(), "something new to show wakes it up without an event");
    static int rows, last_row;
    static core::t_surface* area;
    rows = 50;
    const auto chat = [] {
        window::begin("idle", t_vec2(0, 0), ui::size);
        scroll_area::begin("chat", t_vec2(200, 200));
        widgets::list("Rows", rows, [](int i) {
            const t_vec2 pos = core::cursor();
            core::layout(t_vec2(100, 20));
            if (core::add(t_rect(pos, pos + t_vec2(100, 20)), core::id("row")))
                last_row = i;
        }, { .follow = true });
        area = core::surface();
        scroll_area::end();
        window::end();
    };
    const auto until_idle = [&] { // what the app's loop does after an event
        ui::render(chat);
        for (int i = 0; i < 400 && !ui::idle(); i++)
            ui::render(chat);
    };
    for (int i = 0; i < 100; i++)
        ui::render(chat);
    area->scroll_target = 1e6f;
    until_idle();
    const bool at_end = last_row == 49;
    rows++;
    until_idle();
    report("", at_end && last_row == 50, "a row that's added out of view is scrolled to before it rests again");
    const float before = area->scroll;
    input::add_key(keys::home, true);
    ui::render(chat);
    input::add_key(keys::home, false);
    until_idle();
    report("", before > 500.f && area->scroll == 0.f, "and so is what a key goes to");
    rows = 200000;
    until_idle();
    area->scroll_target = 1e8f;
    until_idle();
    area->scroll_target = area->scroll_max - 100.f;
    until_idle();
    const bool rests = ui::idle();
    area->scroll_target = area->scroll_max;
    until_idle();
    report("", rests && ui::idle() && last_row == rows - 1 && area->scroll == area->scroll_max, "it rests far down in a long list too, where the smallest step of a float is a large one");
    background = true;
    const auto steps_in = [&](void (*window)(), int frames) { // how often what moves went on
        int steps = 0;
        float last = -1.f;
        for (int i = 0; i < frames; i++) {
            ui::render(window);
            const float now = effects::moving.empty() ? -1.f : effects::constants[effects::moving[0].at];
            steps += now != last;
            last = now;
        }
        return steps;
    };
    const auto about = [](int steps, int goal) { return abs(steps - goal) <= 1; };
    steps_in(window, 30);
    const int slow = steps_in(window, 120);
    report("", about(slow, 30) && ui::idle() && ui::wait_time() > 0.f && ui::wait_time() < 0.067f, "the background moves 15 times a second and the window rests in between: " + std::to_string(slow) + " in two seconds");
    input::add_focus(false);
    steps_in(window, 10);
    const double stands = effects::time;
    report("", steps_in(window, 300) == 1 && effects::time == stands && ui::wait_time() >= 0.1f, "until the window loses the focus");
    input::add_focus(true);
    steps_in(window, 1);
    report("", about(steps_in(window, 60), 15), "and it carries on when it's back");
    const int own = steps_in([] {
        window::begin("idle", t_vec2(0, 0), ui::size);
        effects::draw(core::drawlist(), t_vec2(0, 0), ui::size, shaders::slow{});
        window::end();
    }, 120);
    report("", about(own, 20) && ui::idle() && ui::wait_time() > 0.f && ui::wait_time() < 0.101f, "a shader of the app's own can say how often: " + std::to_string(own) + " in two seconds");
    ui::fixed_step = 0.f; // by the clock
    ui::render(window);
    ui::render(window);
    const double begun = ui::time, moved = effects::time;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    ui::render(window);
    report("", ui::time - begun > 0.049 && fabs((effects::time - moved) - (ui::time - begun)) < 0.001, "the wait is part of its time");
    ui::fixed_step = 1.f / 60.f;
    ui::render(window);
}

static const t_rgba early_color = rgba(200, 100, 50, 255);

static void add_early() { // before there's a device
    std::vector<t_rgba> pixels(8 * 8, early_color);
    const std::vector<unsigned char> png = png_of(std::vector<unsigned char>((unsigned char*)pixels.data(), (unsigned char*)(pixels.data() + pixels.size())), 8, 8);
    resources::images::add("early", png.data(), (int)png.size());
}

static void loading_images() { // other threads make their pixels, a frame waits for the ones it shows
    static const t_rgba red = rgba(255, 0, 0, 255), blue = rgba(0, 0, 255, 255), nothing = rgba(20, 20, 20, 255);
    static t_texture first, second;
    static const auto draw = [](t_texture image, float x) { core::drawlist()->image(image, t_vec2(x, 40.f), t_vec2(x + 40.f, 80.f)); };
    static const auto draw_first = [] { draw(first, 40.f); };
    static const auto draw_both = [] { draw(first, 40.f); draw(second, 140.f); };
    static std::atomic<bool> go;
    static std::atomic<int> made;
    const auto make = [](t_rgba color, bool waits) {
        return platform::create_texture(2, 2, [=] {
            while (waits && !go)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            made++;
            const t_rgba pixels[] = { color, color, color, color };
            return std::vector<unsigned char>((const unsigned char*)pixels, (const unsigned char*)(pixels + 4));
        });
    };
    const auto settle = [] { // the ones no frame shows
        for (int i = 0; i < 500 && platform::textures_loading(); i++) {
            picture([] {});
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return !platform::textures_loading();
    };
    settle();
    report("", is(picture([] { draw(resources::images::get("early").texture, 40.f); }), 60, 60, t_color(early_color)), "an image that's added before there's a window shows");

    go = false;
    made = 0;
    second = make(blue, true); // there may be only one other thread, which this one keeps busy
    first = make(red, false);
    bool ok = is(picture(draw_first), 60, 60, t_color(red)) && platform::textures_loading() && ui::wait_time() == 0.f;
    go = true;
    ok &= is(picture(draw_both), 160, 60, t_color(blue)) && made == 2 && settle();
    report("", ok, "a frame waits for the images it shows and for no others, and the window doesn't rest before all are there");

    platform::lose_device("a check");
    const std::vector<unsigned char> again = picture(draw_both);
    report("", is(again, 60, 60, t_color(red)) && is(again, 160, 60, t_color(blue)) && made == 4, "they're made again with the graphics device");
    settle(); // so are the ones other tests left, and no frame shows them

    platform::destroy_texture(first);
    first = make(red, false);
    platform::update_texture(first, (const unsigned char*)&blue, 1, 0, 0, 1, 1);
    const std::vector<unsigned char> changed = picture(draw_first);
    report("", is(changed, 42, 42, t_color(blue)) && is(changed, 78, 78, t_color(red)), "one that's changed at once shows that");

    platform::destroy_texture(first);
    first = make(blue, false);
    ok = is(picture([] { draw_first(); platform::destroy_texture(first); }), 60, 60, t_color(blue));
    go = false;
    first = make(red, true);
    platform::destroy_texture(first); // it isn't waited for
    ok &= is(picture([] {}), 60, 60, t_color(nothing)) && !platform::textures_loading();
    go = true;
    report("", ok, "one can be destroyed before it's there");

    std::vector<unsigned char> png = png_of(std::vector<unsigned char>(64 * 64 * 4, 255), 64, 64);
    ok = !resources::images::add("cut", png.data(), (int)png.size() - 13) && !resources::images::get("cut").texture;
    std::fill(png.begin() + 50, png.end() - 20, (unsigned char)0xFF);
    ok &= resources::images::add("broken", png.data(), (int)png.size()) && resources::images::get("broken").size.x == 64.f;
    ok &= is(picture([] { draw(resources::images::get("broken").texture, 40.f); }), 60, 60, t_color(nothing));
    report("", ok, "half a png isn't taken, one that's broken inside shows nothing");
    platform::destroy_texture(second);
}

static void drawing(const char* save_to) { // through the renderer and back
    const auto picture = [] {
        ui::render([] {
            window::begin("checks", t_vec2(0, 0), ui::size);
            core::drawlist()->fill_rect(t_vec2(0, 0), ui::size, rgba(20, 20, 20, 255));
            core::drawlist()->fill_rect(t_vec2(100, 100), t_vec2(200, 200), rgba(255, 0, 0, 255));
            effects::gradient(core::drawlist(), t_vec2(300, 100), t_vec2(400, 200), t_color(0, 0, 255), t_color(0, 255, 0));
            effects::blur(core::drawlist(), t_vec2(150, 100), t_vec2(250, 200), t_color(0, 0, 0, 0), 0.f, 20.f);
            window::end();
        });
        return platform::capture();
    };
    const std::vector<unsigned char> pixels = picture();
    const int width = (int)ui::size.x, height = (int)ui::size.y;
    if (pixels.size() != (size_t)width * height * 4) {
        report("", false, "capture() has every pixel of the frame");
        return;
    }
    const auto at = [&](int x, int y) { return &pixels[((size_t)y * width + (ui::right_to_left ? width - 1 - x : x)) * 4]; };
    report("", at(120, 150)[0] == 255 && at(120, 150)[1] == 0 && at(120, 150)[2] == 0, "a red rect is red");
    report("", at(50, 50)[0] == 20 && at(50, 50)[3] == 255, "what's around it isn't");
    report("", at(303, 150)[2] > 240 && at(396, 150)[1] > 240, "a gradient goes from its first color to its second");
    report("", at(200, 150)[0] > 60 && at(200, 150)[0] < 200, "the blur smooths the red rect's edge");

    // glass over one color is that color, for every size it's blurred at. what a blur missed would still have the picture above
    ui::render([] {
        window::begin("checks", t_vec2(0, 0), ui::size);
        core::drawlist()->fill_rect(t_vec2(0, 0), ui::size, rgba(40, 90, 160, 255));
        const float radius[] = { 1.f, 6.f, 12.f, 25.f, 60.f, 12.f };
        for (int i = 0; i < count(radius); i++) // up to the frame's edges
            effects::blur(core::drawlist(), t_vec2(ui::size.x * i / 6.f, 0), t_vec2(ui::size.x * (i + 1) / 6.f - 3.f, ui::size.y), t_color(0, 0, 0, 0), 0.f, radius[i]);
        window::end();
    });
    const std::vector<unsigned char> flat = platform::capture();
    int off = 0;
    for (size_t i = 0; i < flat.size(); i += 4)
        off += abs(flat[i] - 40) > 1 || abs(flat[i + 1] - 90) > 1 || abs(flat[i + 2] - 160) > 1 || flat[i + 3] != 255;
    report("", !flat.empty() && off == 0, "a blur of one color is that color, with any radius");
    if (save_to)
        report("", resources::images::save(save_to, pixels, width, height), std::string("saved ") + save_to);
}

static void type(const char* text, const t_ui& items) { // all at once, \t and \n are the keys
    for (; *text; text++)
        if (const int key = *text == '\t' ? keys::tab : *text == '\n' ? keys::enter : 0) {
            input::add_key(key, true);
            input::add_key(key, false);
        }
        else
            input::add_char((unsigned char)*text);
    do
        frame(items);
    while (input::pending());
}

static void press_with(std::initializer_list<int> held, int key, const t_ui& items) { // ctrl+a and the like
    for (const int k : held)
        input::add_key(k, true);
    input::add_key(key, true);
    input::add_key(key, false);
    for (const int k : held)
        input::add_key(k, false);
    frame(items);
}

static void typing() {
    static std::string text, other, area, secret;
    static widgets::t_text_options options;
    static int submitted, changes;
    static float value;
    static t_rect box;
    const t_ui items = [] {
        core::set_cursor(t_vec2(10, 10));
        const widgets::t_text_result result = widgets::text_box("Text", &text, options);
        box = t_rect(core::last.rect.min, t_vec2(core::last.rect.min.x + core::item_width(render::text::size("Text").x), core::last.rect.max.y));
        changes += result;
        submitted += result.submitted;
        widgets::text_box("Other", &other);
        widgets::text_area("Area", &area, 3);
        widgets::number("Number", &value, -10.f, 10.f, 0.5f);
        widgets::text_box("Secret", &secret, { .password = true });
    };
    const float row = core::frame_height() + style::general::spacing.y;
    const t_vec2 first(300, 25), second(300, 25 + row), third(300, 25 + row * 2.f);

    type("nobody", items);
    report("", text.empty() && !core::typing(), "nothing is typed before a text box is clicked");
    click(first, items);
    type("hello world", items);
    report("", text == "hello world" && changes == 1 && core::typing(), "text goes where it was clicked");
    { // all of it in one frame, in order
        input::add_key(keys::backspace, true);
        input::add_key(keys::backspace, false);
        input::add_char('X');
        input::add_key(keys::left, true);
        input::add_key(keys::left, false);
        input::add_char(0x1F600);
        frame(items);
    }
    report("", text == "hello worl\xF0\x9F\x98\x80X", "keys and characters that come in one frame keep their order, emoji included");
    press_key(keys::backspace, items);
    report("", text == "hello worlX", "backspace takes a whole character");
    press_with({ keys::control }, keys::left, items);
    type("big ", items);
    report("", text == "hello big worlX", "ctrl+left goes to the start of the word");
    press_with({ keys::control, keys::shift }, keys::left, items);
    press_with({ keys::control }, 'C', items);
    press_with({ keys::control }, 'X', items);
    report("", text == "hello worlX" && platform::clipboard() == "big ", "a word is selected and cut");
    press_key(keys::end, items);
    press_with({ keys::control }, 'V', items);
    report("", text == "hello worlXbig ", "and pasted");
    for (int i = 0; i < 20; i++)
        press_with({ keys::control }, 'Z', items);
    const bool undone = text.empty();
    for (int i = 0; i < 20; i++)
        press_with({ keys::control }, 'Y', items);
    report("", undone && text == "hello worlXbig ", "everything can be undone and redone");
    text = "from the app";
    frame(items);
    press_with({ keys::control }, 'Z', items);
    type("!", items);
    report("", text.size() == 13 && text.find('!') != std::string::npos, "the app can change the text while it's typed in");
    text = "1234";
    frame(items);
    press_key(keys::end, items);
    type("5", items);
    text = "1234 5";
    type("6", items);
    report("", text == "1234 56", "and put a space into a number, the cursor stays behind what was typed: " + text);

    text = "one two three";
    mouse_to(in_text(box, t_vec2(10.f + style::frame::size_padding.x + render::text::size("one tw").x, 25.f)));
    for (int i = 0; i < 30; i++)
        frame(items);
    press_mouse(items);
    press_mouse(items);
    press_with({ keys::control }, 'C', items);
    const std::string word = platform::clipboard();
    press_mouse(items);
    press_with({ keys::control }, 'C', items);
    report("", word == "two" && platform::clipboard() == "one two three", "a double click selects a word, a triple one all of it");
    mouse_to(in_text(box, t_vec2(10.f + style::frame::size_padding.x + render::text::size("one two").x - 2.f, 25.f)));
    for (int i = 0; i < 30; i++)
        frame(items);
    press_mouse(items);
    press_mouse(items);
    press_with({ keys::control }, 'C', items);
    report("", platform::clipboard() == "two", "also on the far side of its last letter");
    press_mouse(items);
    input::add_mouse_button(input::left, true);
    frame(items);
    press_with({ keys::control }, 'A', items);
    type("a", items);
    for (const float x : { 60.f, 90.f }) { // it goes on over what was typed
        mouse_to(in_text(box, t_vec2(10.f + style::frame::size_padding.x + x, 25.f)));
        frame(items);
    }
    input::add_mouse_button(input::left, false);
    frame(items);
    type("b", items);
    report("", text == "ab", "the text can be typed over while the mouse still holds the word: " + text);
    press_with({ keys::control }, 'A', items);

    options.max_length = 5;
    options.allow = [](unsigned int c) { return c != 'b'; };
    type("abcdefgh", items);
    report("", text == "acdef", "what may be typed and how much can be limited: " + text);
    options = {};
    press_key(keys::enter, items);
    report("", submitted == 1, "enter submits a line");

    press_key(keys::tab, items);
    type("tab", items);
    report("", other == "tab" && core::typing(), "tab goes on to the next text box");
    press_with({ keys::shift }, keys::tab, items);
    type("n", items);
    report("", text == "n", "going back selects what's there");
    press_key(keys::escape, items);
    type("x", items);
    const bool out = !core::typing() && text == "n";
    press_key(keys::enter, items);
    type("y", items);
    report("", out && text == "y", "escape leaves it, enter goes back in");
    mouse_to(t_vec2(700, 550));
    frame(items);
    frame(items);
    press_mouse(items);
    type("z", items);
    report("", text == "y" && !core::typing(), "so does a click elsewhere");

    // everything before the next frame, a password manager is that fast
    click(first, items);
    press_with({ keys::control }, 'A', items);
    type("name\tword\t\t\tsecret", items);
    report("", text == "name" && other == "word" && secret == "secret", "what comes after tab goes to the next text box, however fast");
    mouse_to(first);
    frame(items);
    for (const t_vec2 pos : { first, second }) { // and after a click
        input::add_mouse_pos(core::in_window(pos));
        input::add_mouse_button(input::left, true);
        input::add_mouse_button(input::left, false);
        press_with({}, keys::end, items);
        type("!", items);
    }
    report("", text == "name!" && other == "word!", "so it does after a click");
    static bool renames;
    static std::string name;
    renames = false;
    const t_ui rename = [] { // it's only there in the frame after enter
        core::set_cursor(t_vec2(10, 10));
        if (renames) {
            widgets::text_box("Name", &name);
            if (!core::typing())
                core::focus(core::last.id);
        }
        renames |= widgets::button("Rename");
    };
    press_key(keys::tab, rename);
    type("\nAda", rename);
    report("", name == "Ada", "and after enter, that may open one");
    text = "y", other = "tab", secret = "";

    // an input method: nothing is typed until it's done
    click(second, items);
    press_key(keys::end, items);
    input::add_composition("\xE3\x81\x8B", 3);
    frame(items);
    const bool waits = other == "tab";
    input::add_composition("", 0);
    input::add_char(0x6F22);
    frame(items);
    report("", waits && other == "tab\xE6\xBC\xA2", "what an input method puts together is typed once it's done");
    int drawn[3];
    for (const int to : { 0, 2, 5 }) { // how much of it something is picked for
        input::add_composition("kanji", 5, 0, to);
        frame(items);
        drawn[to / 2] = core::draw_data()->vertices;
    }
    report("", drawn[1] > drawn[0] && drawn[2] == drawn[0], "a part of it that something is picked for stands out, all of it doesn't");
    input::add_composition("ka", 2);
    frame(items);
    click(first, items);
    frame(items);
    report("", other == "tab\xE6\xBC\xA2ka" && text == "y", "leaving in the middle of it types it where it was");

    click(third, items);
    type("first", items);
    press_key(keys::enter, items);
    type("second", items);
    press_key(keys::up, items);
    press_key(keys::home, items);
    type(">", items);
    press_key(keys::down, items);
    press_key(keys::home, items);
    type("-", items);
    report("", area == ">first\n-second", "an area has lines, up and down go between them");
    for (int i = 0; i < 60; i++)
        area += " and more";
    frame(items);
    press_with({ keys::control }, keys::end, items);
    for (int i = 0; i < 120; i++)
        frame(items);
    const size_t end = area.size();
    press_key(keys::home, items); // of the last line on screen, not of the text's line
    type("|", items);
    report("", area.find('|') > end - 80 && area.find('|') < end, "long lines wrap");
    area = "a\xE0\xA4\nb";
    frame(items);
    press_with({ keys::control }, keys::home, items);
    press_key(keys::down, items);
    type("|", items);
    report("", area == "a\xE0\xA4\n|b", "half a character doesn't take the end of its line with it");

    press_key(keys::tab, items);
    type("2,5", items);
    const bool waits_too = value == 0.f;
    press_key(keys::enter, items);
    const float typed = value;
    press_key(keys::up, items);
    const float stepped = value;
    press_key(keys::up, items); // that's longer
    type("7", items);
    press_key(keys::enter, items);
    report("", value == 7.f, "what's typed after a step replaces all of it");
    type("99", items);
    press_key(keys::tab, items);
    frame(items);
    report("", waits_too && typed == 2.5f && stepped == 3.f && value == 10.f, "a number is taken on enter, by leaving and by steps, inside its range: " + std::to_string(typed) + " " + std::to_string(stepped) + " " + std::to_string(value));
    value = 1.23456789f;
    press_with({ keys::shift }, keys::tab, items);
    frame(items);
    press_key(keys::tab, items);
    frame(items);
    report("", value == 1.23456789f, "looking at a number doesn't round it");

    platform::set_clipboard("before");
    type("hunter2", items);
    press_with({ keys::control }, 'A', items);
    press_with({ keys::control }, 'C', items);
    press_with({ keys::control }, 'X', items);
    report("", secret == "hunter2" && platform::clipboard() == "before", "a password can't be copied");
    core::edit(0);
    frame(items);

    static float height, left;
    frame([] {
        core::set_cursor(t_vec2(10, 37));
        const float bottom = core::cursor().y + core::available().y;
        widgets::text_area("##all of it", &area, 0);
        height = core::last.rect.height(), left = bottom - core::last.rect.max.y;
    });
    report("", height > 400.f && left >= 0.f && left < core::font_size(), "a text area without a number of lines has all the room there is");
}

// a text area whose text changes, and next to it one that never had another text
static std::string changing, unchanged;
static float both_width;
static t_rect both_inner; // of the first one, without the ring around it

static void both_areas() {
    core::set_cursor(t_vec2(10, 10));
    widgets::text_area("##changing", &changing, 50, { .width = both_width });
    both_inner = core::in_window(t_rect(core::last.rect.min + style::frame::size_padding * 0.5f, core::last.rect.max - style::frame::size_padding * 0.5f));
    unchanged = changing;
    const accessibility::t_node* const typed_in = accessibility::tree().focused();
    if (typed_in && typed_in->cursor >= 0 && typed_in->cursor <= (int)unchanged.size()) // what's put together there shows too
        unchanged.insert(typed_in->cursor, input::composition());
    static int made = 0;
    core::set_cursor(t_vec2(410, 10));
    core::push_id(++made);
    widgets::text_area("##unchanged", &unchanged, 50, { .width = both_width });
    core::pop_id();
}

static bool draw_the_same(const t_ui& items = both_areas) {
    do
        frame(items);
    while (input::pending()); // what comes after enter waits for a frame
    if (!input::composition().empty())
        frame(items); // where the cursor is comes from the frame before
    std::vector<t_vec4> letters[2];
    const t_vec2 fill = resources::fonts::atlas.white;
    const t_draw_data* data = core::draw_data();
    for (int list = 0; list < data->lists.size(); list++)
        for (const t_vertex& v : data->lists[list]->vertices) {
            const bool second = (v.pos.x >= 400.f) != ui::right_to_left;
            const t_vec2 pos(!second ? v.pos.x : ui::right_to_left ? v.pos.x + 400.f : v.pos.x - 400.f, v.pos.y);
            if (v.uv.x >= 0.f && (v.uv.x != fill.x || v.uv.y != fill.y) && both_inner.contains(pos))
                letters[second].push_back(t_vec4(pos.x, pos.y, v.uv.x, v.uv.y));
        }
    if (letters[0].size() != letters[1].size())
        return false;
    for (size_t i = 0; i < letters[0].size(); i++) {
        const t_vec4& a = letters[0][i], & b = letters[1][i];
        if (std::abs(a.x - b.x) > 0.01f || a.y != b.y || a.z != b.z || a.w != b.w)
            return false;
    }
    return true;
}

static void add_keys(std::initializer_list<int> keys, int times = 1) { // held together, all in the next frame
    for (int i = 0; i < times; i++)
        for (const bool down : { true, false })
            for (const int key : keys)
                input::add_key(key, down);
}

static int below(unsigned int& random, int end) { return (int)(((random = random * 1664525 + 1013904223) >> 16) % end); }

#ifndef _WIN32
static void messages() { // what programs on linux say to each other
    using namespace celosia_glfw::dbus;
    t_writer values;
    values.number((uint8_t)7);
    values.text("text");
    const t_writer::t_array pairs = values.begin_array(8);
    for (const char* const name : { "one", "two" }) {
        values.align(8);
        values.text(name);
        values.signature("(ud)");
        values.align(8);
        values.number(5u);
        values.number(0.5);
    }
    values.end_array(pairs);
    values.end_array(values.begin_array(8));
    values.number((int16_t)-3);
    t_message sent;
    sent.type = t_message::answer;
    sent.serial = 1234;
    sent.answers = 99;
    sent.path = "/a/path";
    sent.interface = "an.interface";
    sent.member = "Member";
    sent.destination = ":1.5";
    sent.signature = "ysa{sv}atn";
    sent.body = values.bytes;

    const std::string bytes = pack(sent);
    const auto read = [](std::string_view body, std::string_view signature) { // how much of it, npos when it isn't like that
        t_reader in = { .bytes = body };
        while (!signature.empty() && !in.broken)
            in.skip(signature);
        return in.broken ? std::string_view::npos : in.at;
    };
    t_message got;
    bool right = unpack(bytes + "more", got) == bytes.size() && got.type == sent.type && got.serial == sent.serial && got.answers == sent.answers && got.path == sent.path && got.interface == sent.interface
        && got.member == sent.member && got.destination == sent.destination && got.signature == sent.signature && got.body == sent.body && read(got.body, got.signature) == got.body.size();
    for (size_t i = 0; i < bytes.size(); i++)
        right &= unpack(std::string_view(bytes).substr(0, i), got) == 0;
    report("", right, "a message arrives as it was sent, once all of it is there");

    unsigned int random = 1;
    int understood = 0;
    bool inside = true;
    for (int i = 0; i < 20000; i++) { // a vector, so a sanitizer notices when something behind it is read
        std::vector<char> made(bytes.begin(), bytes.end());
        for (int n = below(random, 4); n >= 0; n--)
            made[(size_t)below(random, (int)made.size())] = (char)below(random, 256);
        if (i % 4 == 0)
            made.resize((size_t)below(random, (int)made.size()) + 1);
        const size_t length = unpack({ made.data(), made.size() }, got);
        const bool whole = length != 0 && length != std::string_view::npos;
        inside &= !whole || length <= made.size();
        const std::vector<char> body(got.body.begin(), got.body.end());
        for (int k = 0; k < 2 && whole; k++) {
            const size_t end = read({ body.data(), body.size() }, got.signature);
            inside &= end == std::string_view::npos || end <= body.size();
            understood += k == 0 && end == body.size();
            for (char& type : got.signature) // others than what's in there
                type = "yusavbdogntq(){}"[below(random, 16)];
        }
    }
    report("", inside && understood > 1000 && understood < 19000, "made up ones are read as far as they go or not at all: " + std::to_string(understood) + " of 20000 still make sense");

    const auto arrives = [](std::string_view text) {
        t_writer out;
        out.number((uint8_t)1); // it isn't the first one in there
        out.text(text);
        t_reader in = { .bytes = out.bytes };
        in.number<uint8_t>();
        const std::string read(in.text());
        return in.broken || in.at != out.bytes.size() ? "broken" : read;
    };
    const std::string whole = "na\xC3\xAFve \xF0\x9F\x98\x80 \xEF\xBF\xBD", none = "\xEF\xBF\xBD";
    report("", arrives(whole) == whole && arrives("").empty() && arrives("\xFF") == none && arrives("caf\xE9.txt") == "caf" + none + ".txt" && arrives(std::string_view("a\0b", 3)) == "a" + none + "b"
        && arrives("\xED\xA0\x80") == none && arrives("\xC3") == none, "a text that isn't one is made into one");
}
#endif

static void change_at_random(unsigned int& random, bool by_the_app) {
    static const char* const pieces[] = { "a", "word", "longer", "W", " ", "  ", "\t", "\n", "\n", "it's", ".", "1", "anothertimeitdoesnotfit", "\xC3\xBC" "ber", "e\xCC\x81", "\xCC\x81", "\xD0\xBC\xD0\xB8\xD1\x80", "\xE6\xBC\xA2\xE5\xAD\x97",
        "\xE3\x80\x82", "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9", "\xF0\x9F\x87\xA9\xF0\x9F\x87\xAA", "\xF0\x9F\x87\xA9", "1\xEF\xB8\x8F\xE2\x83\xA3", "\xE2\x80\x8D", "\xEF\xB8\x8F", "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D", "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85",
        "\xE0\xA4\x95\xE0\xA5\x8D\xE0\xA4\xB7\xE0\xA4\xBF", "re-entry", "a/b/word", "3.14", "-", "(", "\"", "\xE2\x80\x9D", "\xE3\x80\x8C", "\xE2\x80\x8B", "\xC2\xA0",
        "\xE0\xB8\xA0\xE0\xB8\xB2\xE0\xB8\xA9\xE0\xB8\xB2\xE0\xB9\x84\xE0\xB8\x97\xE0\xB8\xA2", "\xE0\xB8\x97\xE0\xB8\xB5\xE0\xB9\x88", "\xE6\xBC", "\xF0\x9F", "\x80", "\xD7", "\xE0\xA4" }; // the last ones aren't whole
    static const int moves[] = { keys::left, keys::right, keys::up, keys::down, keys::home, keys::end, keys::page_up, keys::page_down };
    const char* const piece = pieces[below(random, count(pieces))];
    const int at = below(random, (int)changing.size() + 1), move = moves[below(random, count(moves))];
    switch (below(random, by_the_app ? 21 : 15)) {
    case 0: case 1: case 2: case 3: case 4: case 5:
        platform::set_clipboard(piece);
        add_keys({ keys::control, 'V' });
        break;
    case 6: add_keys({ keys::enter }); break;
    case 7: add_keys({ keys::backspace }); break;
    case 8: add_keys({ keys::control, keys::backspace }); break;
    case 9: add_keys({ keys::del }); break;
    case 10: add_keys({ keys::control, below(random, 2) ? 'Z' : 'Y' }); break;
    case 11: case 12: add_keys({ move }); break;
    case 13: add_keys({ keys::shift, move }); break;
    case 14: add_keys({ keys::control, move }); break;
    case 15: changing.insert(at, piece); break;
    case 16: changing += piece; break;
    case 17: changing.erase(at, below(random, 8)); break;
    case 18:
        if (at < (int)changing.size())
            changing[at] = below(random, 4) == 0 ? '\n' : (char)('a' + below(random, 26));
        break;
    case 19: both_width = 60.f + below(random, 200); break;
    case 20: { // a paragraph of many lines, half of the time from right to left
        static const char* const again[] = { "12 ", "W", "\xF0\x9F\x87\xA9\xF0\x9F\x87\xAA" };
        const char* const what = again[below(random, count(again))];
        for (changing = below(random, 2) ? "\xD7\xA9" : ""; changing.size() < 120; )
            changing += what;
        break;
    }
    }
    if (by_the_app && changing.size() > 180)
        changing.erase(below(random, 2) * 100, 80);
}

static void growing() { // a text area that gets taller with its text
    const int most = 5;
    bool measured_first = false, scrolls = false;
    int rows = 0, needed = 0;
    float measured = 0.f;
    t_rect box, room;
    const auto rows_of = [](float height) { return (int)((height - style::frame::size_padding.y * 2.f) / core::font_size() + 0.5f); };
    const auto lines_of = [](t_id area) { return core::find(hash("##text", area)); };
    const auto area = [] { widgets::text_area("##changing", &changing, 1, { .max_lines = most, .width = both_width }); };
    const t_ui items = [&] {
        core::set_cursor(t_vec2(10, 10));
        measured = measured_first ? layout::measure(area).y : -1.f;
        area();
        box = core::last.rect;
        both_inner = core::in_window(t_rect(box.min + style::frame::size_padding * 0.5f, box.max - style::frame::size_padding * 0.5f));
        scrolls = lines_of(core::last.id)->scrollbar;
        room = core::in_window(lines_of(core::last.id)->work);
        rows = rows_of(box.height());
        unchanged = changing;
        const accessibility::t_node* const typed_in = accessibility::tree().focused();
        if (typed_in && typed_in->cursor >= 0 && typed_in->cursor <= (int)unchanged.size())
            unchanged.insert(typed_in->cursor, input::composition());
        static int made = 0;
        core::set_cursor(t_vec2(410, 10));
        core::push_id(--made);
        widgets::text_area("##unchanged", &unchanged, rows, { .width = both_width });
        needed = (int)(lines_of(core::last.id)->content_height / core::font_size() + 0.5f);
        core::pop_id();
    };
    const auto all_fit = [&] { // no line goes on past its end, under a scrollbar for example
        const t_vec2 fill = resources::fonts::atlas.white;
        for (const t_drawlist* list : core::draw_data()->lists)
            for (const t_vertex& v : list->vertices)
                if (v.uv.x >= 0.f && (v.uv.x != fill.x || v.uv.y != fill.y) && both_inner.contains(v.pos) && v.pos.x > room.max.x + 1.f)
                    return false;
        return true;
    };
    accessibility::listen(true); // where something's put together
    changing.clear();
    both_width = 100.f;
    frame(items);
    click(t_vec2(50, 25), items);
    int wrong = 0, late = 0, long_ones = 0;
    unsigned int random = 7;
    for (int i = 0; i < 1500; i++) {
        change_at_random(random, true);
        measured_first = i % 2;
        input::add_composition(below(random, 8) == 0 ? "ka \xE3\x81\x8B" : "", 0);
        const bool same = draw_the_same(items);
        const t_rect at_once = box;
        wrong += rows != clamp(needed, 1, most) || scrolls != (needed > most) || (!scrolls && !same) || !all_fit() || (measured_first && measured != box.height());
        long_ones += needed > most;
        frame(items);
        late += box.min != at_once.min || box.max != at_once.max;
    }
    report("", wrong == 0 && late == 0 && long_ones > 100 && long_ones < 1400, "a text area grows with its text in the frame it changes, and then scrolls: " + std::to_string(wrong) + " times it was the wrong size, " + std::to_string(late) + " times late");
    input::add_composition("", 0);
    frame(items);

    int submitted = 0, changed = 0;
    float above = 0.f;
    const t_ui in_a_column = [&] { // it's measured to know what's left for the other one
        core::set_cursor(t_vec2(0, 0));
        layout::column({ layout::grow(), layout::fit() },
            [&] { above = core::available().y; },
            [&] {
                const widgets::t_text_result result = widgets::text_area("##changing", &changing, 1, { .enter_submits = true, .max_lines = most, .width = 300.f });
                submitted += result.submitted;
                changed += result.changed;
                if (!core::measuring())
                    box = core::last.rect;
            });
    };
    changing.clear();
    frame(in_a_column);
    frame(in_a_column);
    click(box.center(), in_a_column);
    const float all = above + box.height(), one = box.height();
    platform::set_clipboard("two\nlines");
    add_keys({ keys::control, 'V' });
    frame(in_a_column);
    report("", changed == 1 && changing == "two\nlines" && box.height() == one + core::font_size() && above + box.height() == all, "what's over it makes room in the same frame, and the text comes in once");
    press_key(keys::enter, in_a_column);
    report("", submitted == 1 && changed == 1, "enter submits it once");
    changing.clear();
    frame(in_a_column);
    report("", box.height() == one, "it's small again once the app took the text");
    accessibility::perform({ accessibility::e_action::set_text, accessibility::tree().focused()->id, "one\ntwo\nthree" });
    frame(in_a_column);
    report("", changing == "one\ntwo\nthree" && box.height() == one + 2.f * core::font_size(), "a text from a screen reader makes it as tall right away");
    accessibility::listen(false);
    core::edit(0);
    frame(in_a_column);
}

static int lines_differ(unsigned int random, int times) { // how often
    changing.clear();
    both_width = 100.f;
    int differ = 0;
    for (int i = 0; i < times; i++) {
        for (int n = below(random, 3); n >= 0; n--) // some come in the same frame
            change_at_random(random, true);
        input::add_composition(below(random, 8) == 0 ? "ka \xE3\x81\x8B" : "", 0);
        differ += !draw_the_same();
    }
    input::add_composition("", 0);
    frame(both_areas);
    return differ;
}

static void long_text() {
    accessibility::listen(true);
    style::set_scale(0.5f); // more lines fit on the screen
    both_width = 100.f;
    for (int i = 0; i < 60; i++) // nothing of the last test is over them anymore
        frame(both_areas);
    click(t_vec2(50, 25), both_areas);

    const int differ = lines_differ(1, 1500);
    report("", differ == 0, "only the lines around a change are worked out again, and they come out as all of them do: " + std::to_string(differ) + " times they didn't");
    int turned = 0; // in a ui from the right the ones without letters start there
    for (int i = 0; i <= 45; i++) {
        changing = "one two three four 12 12 12 12 12 12 12 12 12";
        frame(both_areas);
        changing.insert(i, "\n");
        turned += !draw_the_same();
        changing.erase(i, 1);
        turned += !draw_the_same();
    }
    report("", turned == 0, "after a line break anywhere in a paragraph too");

    changing = "a line that's a lot longer than the area is wide breaks somewhere else in another font";
    both_width = 100.f;
    bool follows = draw_the_same();
    const auto font = style::themes::active.fonts.text;
    style::themes::active.fonts.text = { "mono", core::font()->size / style::scale };
    follows &= draw_the_same();
    style::themes::active.fonts.text = font;
    report("", follows && draw_the_same(), "also with another font of the same size");
    const auto replace = [](const unsigned char* data, int size) { resources::fonts::add("default", { data, size, 16.f }); };
    replace(resources::font_data::jetbrains_mono, resources::font_data::jetbrains_mono_size);
    follows &= draw_the_same();
    replace(resources::font_data::poppins_regular, resources::font_data::poppins_regular_size);
    report("", follows && draw_the_same(), "and when another one takes the place of its font");

    bool undone = true;
    unsigned int random = 1;
    for (int i = 0; i < 20; i++) {
        const std::string first = changing = "one two\nthree";
        frame(both_areas);
        for (int n = 0; n < 40; n++) {
            change_at_random(random, false);
            frame(both_areas);
        }
        add_keys({ keys::control, 'Y' }, 50);
        frame(both_areas);
        const std::string last = changing;
        add_keys({ keys::control, 'Z' }, 50);
        frame(both_areas);
        undone &= changing == first;
        add_keys({ keys::control, 'Y' }, 50);
        frame(both_areas);
        undone &= changing == last;
    }
    report("", undone, "whatever was typed can be undone and redone");

    // longer than what's looked at in a frame. every line is seven bytes, and only the first ones show
    changing.clear();
    for (int i = 0; i < 20000; i++) {
        char number[16];
        snprintf(number, count(number), "%06d\n", i);
        changing += number;
    }
    both_width = 200.f;
    add_keys({ keys::control, keys::home });
    bool same = draw_the_same();
    changing[7 * 3 + 6] = ' ';
    same &= draw_the_same();
    report("", same, "what the app changes in a long text shows at once");
    const auto line = [](int n) { // what's written in it
        add_keys({ keys::control, keys::home });
        add_keys({ keys::down }, n);
        add_keys({ keys::home });
        add_keys({ keys::shift, keys::end });
        add_keys({ keys::control, 'C' });
        frame(both_areas);
        return platform::clipboard();
    };
    changing += "the end";
    frame(both_areas);
    report("", line(15000) == "015001" && line(19999) == "the end", "so does what it adds to it");
    changing[7 * 15000 + 6] = ' ';
    for (int i = 0; i < 10; i++)
        frame(both_areas);
    report("", line(14999) == "015000 015001" && line(15000) == "015002", "and in place where it doesn't show, a little later");
    changing.insert(7 * 10000, "between\n");
    frame(both_areas);
    report("", line(9999) == "between" && line(10000) == "010000" && line(19999) == "the end", "or in the middle of it");

    changing = "one two";
    add_keys({ keys::control, keys::end });
    add_keys({ keys::left });
    frame(both_areas);
    changing = "zero, one, two";
    frame(both_areas);
    add_keys({ keys::shift, keys::end });
    add_keys({ keys::control, 'C' });
    frame(both_areas);
    report("", platform::clipboard() == "o", "the cursor stays where it was in the text when the app changes what's before it");

    core::edit(0);
    style::set_scale(1.f);
    accessibility::listen(false);
    frame(both_areas);
}

static std::string utf8(std::u32string_view text) {
    std::string out;
    for (const char32_t c : text)
        if (c < 0x80)
            out += (char)c;
        else {
            const int length = c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
            out += (char)(0xF00 >> length | c >> 6 * (length - 1));
            for (int i = length - 2; i >= 0; i--)
                out += (char)(0x80 | (c >> 6 * i & 0x3F));
        }
    return out;
}

static std::string misbroken(std::initializer_list<const char32_t*> texts) { // the ones that can't be broken into lines where they have a |
    std::vector<unsigned char> starts;
    std::string wrong;
    for (const char32_t* const text : texts) {
        const std::string wanted = utf8(text);
        std::string plain = wanted, broken;
        std::erase(plain, '|');
        resources::breaks::find(plain, starts);
        for (size_t i = 0; i < plain.size(); i++) {
            if (starts[i])
                broken += '|';
            broken += plain[i];
        }
        if (broken != wanted)
            wrong += ", not " + broken;
    }
    return wrong;
}

static void line_breaks() {
    namespace breaks = resources::breaks;
    std::string wrong = misbroken({ U"two |words,  |and\t|more", U"a |well-|known |one", U"https://|example.com/|path/|file.html", U"C:\\|Users\\|someone", U"wait\u2026 |what", U"either |- |or", U"one|\u2014|two |\u2013 |three", U"soft\u00AD|hyphen" });
    report("", wrong.empty(), "a line breaks after spaces, hyphens and slashes" + wrong);
    wrong = misbroken({ U"3.14", U"$19.99", U"1,200.50", U"-5", U"50%", U"24/7", U"2026-12-25", U"20\u00B0C", U"f(x)", U"(a |b)", U"a[i]", U"don't", U"\"quoted |text\"", U"\u201Chello |you\u201D, |he |said", U"--option", U"\"--x\"",
        U"c++", U"n/a", U"e-mail", U"./file", U"km/h", U"name@example.com", U"10\u00A0km", U"word\u2060-\u2060joined", U"non\u2011breaking" });
    report("", wrong.empty(), "but not inside of what belongs together" + wrong);
    wrong = misbroken({ U"\u65E5|\u672C|\u8A9E\u3002|\u3067|\u3059", U"\u300C\u65E5|\u672C\u300D|\u3068", U"\u30AD\u30E3\u30C3|\u30B7\u30E5\uFF01", U"\uD55C|\uAD6D |\uC5B4", U"\u4E2D|\u6587|abc|\u5B57", U"zero\u200B|width" });
    report("", wrong.empty(), "chinese, japanese and korean ones break anywhere, but not before a full stop, a closing bracket or a small kana" + wrong);
    wrong = misbroken({ U"\U0001F468\u200D\U0001F469\u200D\U0001F467|\U0001F44D\U0001F3FD|\U0001F1E9\U0001F1EA|\U0001F1EB\U0001F1F7|\u2764\uFE0F|1\uFE0F\u20E3", U"\u05E9\u05DC-|\u05E2\u05D5", U"\u05D4-iPhone" });
    report("", wrong.empty(), "emoji break between two of them, hebrew not before an ending in another script" + wrong);

    // what's looked at is only the end of a line, it has to come out like the whole text
    static const char32_t* const pieces[] = { U"a", U"word", U" ", U" ", U"  ", U"\t", U"-", U"/", U"\\", U".", U",", U"1", U"23", U"$", U"%", U"(", U")", U"\"", U"'", U"\u201C", U"\u201D", U"!", U"\u2014", U"\u2013", U"\u2026", U"\u00A0",
        U"\u200B", U"\u200D", U"\u0301", U"\u65E5", U"\u3002", U"\u300C", U"\u30C3", U"\uD55C", U"\U0001F1E9", U"\U0001F468", U"\u05D0", U"\u0E01", U"\u0E32", U"\n", U"\r" };
    const t_typeface* const font = core::font();
    std::vector<unsigned char> starts;
    unsigned int random = 1;
    int differ = 0, wide = 0;
    for (int i = 0; i < 4000; i++) {
        std::string text;
        for (int n = below(random, 40); n >= 0; n--)
            text += utf8(pieces[below(random, count(pieces))]);
        if (resources::shaping::needed(text.data(), text.data() + text.size()))
            continue; // those go by all of the paragraph
        const size_t newline = text.find('\n');
        const int size = (int)(newline == std::string::npos ? text.size() : newline);
        breaks::find(std::string_view(text).substr(0, size), starts);
        for (int at = 0, last = 0; at < size; at++) {
            if ((text[at] & 0xC0) == 0x80)
                continue;
            if (starts[at])
                last = at;
            differ += breaks::last(text, 0, at) != last;
        }
        const float width = 20.f + below(random, 200); // and in a text that wraps
        for (const char* line = text.data(), * const end = line + size; line < end; ) {
            const char* const next = font->wrap(line, end, width);
            const char* shown = next; // spaces may be over the end
            while (shown > line && (shown[-1] == ' ' || shown[-1] == '\t' || shown[-1] == '\r'))
                shown--;
            wide += next <= line || next > end || (shown - line > 4 && font->measure(line, shown).x > width + 0.01f);
            line = larger(next, line + 1);
        }
    }
    report("", differ == 0, "it takes the last place that fits, whatever comes before it: " + std::to_string(differ) + " times it didn't");
    report("", wide == 0, "and no line is wider than there's room: " + std::to_string(wide) + " are");

    static const char* const text = "It costs 1,200.50 a year, or a well-known half-hour re-entry (see https://example.com/a/rather/long/path.html).";
    const float width = 90.f;
    std::string lines;
    for (const char* line = text, * const end = text + strlen(text); line < end; ) {
        const char* const next = font->wrap(line, end, width);
        lines += std::string(line, next) + "\n";
        for (line = next; *line == ' '; )
            line++;
    }
    changing = text;
    both_width = width + 2.f * style::frame::size_padding.x + 2.f * style::scale; // the text cursor has room at the end of a line
    frame(both_areas);
    std::string in_area;
    core::edit(0);
    frame([] { core::edit(core::id("##changing")); both_areas(); });
    add_keys({ keys::control, keys::home });
    for (int i = 0; i < (int)std::count(lines.begin(), lines.end(), '\n'); i++) {
        add_keys({ keys::home });
        add_keys({ keys::shift, keys::end });
        add_keys({ keys::control, 'C' });
        frame(both_areas);
        in_area += platform::clipboard() + "\n";
        add_keys({ keys::down });
        frame(both_areas);
    }
    core::edit(0);
    frame(both_areas);
    report("", in_area == lines, "a text area breaks its lines where a paragraph does" + (in_area == lines ? std::string() : ":\n" + in_area + "and not\n" + lines));
}

#ifdef WITH_WORDS // CELOSUI_SCRIPTS has thai, lao, khmer and burmese
static void words() {
    static const char32_t* const thai = U"\u0E20\u0E32\u0E29\u0E32|\u0E44\u0E17\u0E22|\u0E40\u0E02\u0E35\u0E22\u0E19|\u0E15\u0E34\u0E14|\u0E01\u0E31\u0E19"; // "thai is written together"
    std::string wrong = misbroken({ thai, U"\u0E15\u0E32\u0E21|\u0E23\u0E31\u0E10\u0E18\u0E23\u0E23\u0E21\u0E19\u0E39\u0E0D", U"\u0E9E\u0EB2\u0EAA\u0EB2|\u0EA5\u0EB2\u0EA7|\u0E82\u0EBD\u0E99|\u0E95\u0EB4\u0E94\u0E81\u0EB1\u0E99",
        U"\u1797\u17B6\u179F\u17B6\u1781\u17D2\u1798\u17C2\u179A|\u179F\u179A\u179F\u17C1\u179A|\u1787\u17B6\u1794\u17CB\u1782\u17D2\u1793\u17B6", U"\u1019\u1004\u103A\u1039\u1002\u101C\u102C|\u1015\u102B|\u1000\u1019\u1039\u1018\u102C|\u101C\u1031\u102C\u1000" });
    report("", wrong.empty(), "thai, lao, khmer and burmese break between words, there are no spaces" + wrong);
    wrong = misbroken({ U"\u0E01\u0E46", U"\u0E44\u0E01", U"\u0E44\u0E17\u0E22-|\u0E25\u0E32\u0E27", U"abc |\u0E44\u0E17\u0E22 |12", U"\u0E44\u0E17\u0E22\u200B|\u0E44\u0E17\u0E22", U"(\u0E44\u0E17\u0E22) |\u0E25\u0E32\u0E27." });
    report("", wrong.empty(), "never inside of a letter with its vowels, and the other rules are the same" + wrong);

    static std::string text;
    std::u32string all = thai;
    std::erase(all, U'|');
    text = utf8(all);
    const auto word = [&](int n) { // of the text
        std::u32string_view rest = thai;
        for (; n > 0; n--)
            rest = rest.substr(rest.find(U'|') + 1);
        return utf8(rest.substr(0, rest.find(U'|')));
    };
    std::vector<unsigned char> starts;
    resources::breaks::find(text, starts);
    t_typeface* const font = core::font();
    int wrong_lines = 0, lines = 0;
    for (float width = render::text::size(word(2).c_str()).x + 2.f; width < 400.f; width += 3.f) {
        const auto& layout = resources::shaping::layout(font, text, width);
        lines += (int)layout.lines.size();
        wrong_lines += layout.width > width;
        for (size_t i = 1; i < layout.lines.size(); i++)
            wrong_lines += !starts[layout.lines[i].begin];
    }
    report("", lines > 0 && wrong_lines == 0, "so do the lines of a text: " + std::to_string(lines) + " of them");

    const t_ui box = [] { widgets::text_box("Words", &text); };
    core::edit(0);
    frame(box);
    frame([&] { core::edit(core::id("Words")); box(); });
    const auto copied = [&] {
        press_with({ keys::control }, 'C', box);
        return platform::clipboard();
    };
    press_key(keys::end, box);
    press_with({ keys::control }, keys::left, box);
    press_with({ keys::control }, keys::left, box);
    press_with({ keys::control, keys::shift }, keys::right, box);
    const bool by_keys = copied() == word(3);
    const t_vec2 pad = style::frame::size_padding;
    t_rect rect;
    frame([&] {
        const float across = core::item_width(render::text::size("Words").x);
        box();
        rect = t_rect(core::last.rect.min, t_vec2(core::last.rect.min.x + across, core::last.rect.max.y));
    });
    mouse_to(in_text(rect, t_vec2(rect.min.x + pad.x + render::text::size(word(0).c_str()).x + render::text::size(word(1).c_str()).x * 0.4f, rect.center().y)));
    for (int i = 0; i < 30; i++)
        frame(box);
    press_mouse(box);
    press_mouse(box);
    report("", by_keys && copied() == word(1), "control and the arrow keys go from word to word, a double click selects one");
    core::edit(0);
    frame(box);
}
#endif

static bool measures_the_same() { // one line of plain text takes a shortcut, a width it can't reach turns that off
    static const char* const pieces[] = { "a", "W", "i", " ", "1", "\t", "\n", "\r", "\xC3\xA9", "\xE2\x82\xAC", "\xF0\x9F\x98\x80", "1\xEF\xB8\x8F\xE2\x83\xA3", "\xEF\xB8\x8F", "\xE0" };
    const t_typeface* font = core::font();
    unsigned int random = 1;
    const auto next = [&random] { return (random = random * 1664525 + 1013904223) >> 16; };
    bool same = true;
    for (int i = 0; i < 3000; i++) {
        std::string made;
        for (unsigned int n = next() % 12; n > 0; n--)
            made += pieces[next() % count(pieces)];
        same &= font->measure(made.c_str(), nullptr, font->size * 1.5f) == font->measure(made.c_str(), nullptr, font->size * 1.5f, 100000.f); // text that may wrap doesn't take it
    }
    return same;
}

static void fonts() {
    using namespace resources::font_data;
    t_typeface* font = resources::fonts::get("default");
    const auto has = [&](unsigned int c) { // not the picture for one that's missing
        const t_character shown = font->character(c), missing = font->character(0xFFFD);
        return shown.visible && shown.uv_min != missing.uv_min;
    };
    bool every = true;
    for (const unsigned int c : { 0x41u, 0xE9u, 0x3A9u, 0x416u, 0x1EA5u, 0x20ACu, 0x2192u, 0x2211u, 0x2502u, 0x2713u, 0x2605u, 0x1F680u })
        every &= has(c);
    report("", every, "accents, greek, cyrillic, arrows, math, symbols and emoji show in the default font");
    report("", !has(0x10FFFE) && font->character(0x10FFFE).visible, "a character no font has shows as the replacement character");
    report("", font->advance(0x200D) == 0.f && font->advance(0xFE0F) == 0.f && font->advance('\t') == font->advance(' ') * 4.f, "joiners and variants take no room, a tab takes four spaces");
    report("", measures_the_same(), "the shortcut for plain text measures the same");

    void (*const items)() = [] {
        render::text::draw(core::drawlist(), t_vec2(20.f, 60.f), white, "The same \xD0\x96 \xE2\x86\x92 \xF0\x9F\x9A\x80");
        render::text::draw(core::drawlist(), t_vec2(20.f, 100.f), white, "in every size", nullptr, resources::fonts::get("default", 37.f));
        core::drawlist()->line(t_vec2(20.f, 160.f), t_vec2(300.f, 190.f), white, 3.f);
    };
    const auto before = picture(items);
    const t_texture texture = resources::fonts::atlas.texture;
    t_typeface* large = resources::fonts::get("title", 90.f);
    for (unsigned int c = 0x21; c < 0x580; c++)
        large->character(c);
    const bool same = picture(items) == before;
    report("", same && resources::fonts::atlas.texture != texture, "text looks the same after the texture it's in was filled up and grew");

    const float width = font->advance('W');
    t_typeface* replaced = resources::fonts::add("default", { jetbrains_mono, jetbrains_mono_size, 16.f });
    const bool mono = replaced == font && font->advance('W') == font->advance('i');
    resources::fonts::add("default", { poppins_regular, poppins_regular_size, 16.f });
    report("", mono && font->advance('W') == width && picture(items) == before, "a font added by a name that's taken replaces it, everywhere it's used");

    style::set_scale(1.5f);
    frame(items);
    const float scaled = font->size;
    style::set_scale(1.f);
    report("", scaled == 24.f && picture(items) == before, "fonts follow the scale when it changes");

    const unsigned char nonsense[64] = { 1, 2, 3 };
    report("", !resources::fonts::add("nonsense", { nonsense, sizeof(nonsense), 16.f }) && !resources::fonts::add_fallback(nonsense, sizeof(nonsense)) && resources::fonts::get("nonsense") == font, "something that isn't a font is refused");
}

static int colors_in(const std::vector<unsigned char>& pixels) { // pixels that are far from gray
    int colored = 0;
    for (size_t i = 0; i < pixels.size(); i += 4)
        colored += larger(larger(pixels[i], pixels[i + 1]), pixels[i + 2]) - smaller(smaller(pixels[i], pixels[i + 1]), pixels[i + 2]) > 90;
    return colored;
}

static void emoji() {
    namespace fonts = resources::fonts;
    static const char* const smile = "\xF0\x9F\x98\x80", * const heart = "\xE2\x9D\xA4\xEF\xB8\x8F", * const flag = "\xF0\x9F\x87\xA9\xF0\x9F\x87\xAA",
        * const family = "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7", * const one = "1\xEF\xB8\x8F\xE2\x83\xA3", * const thumb = "\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD";
    const auto width = [](const char* text) { return render::text::size(text).x; };
    const auto shown = [] { render::text::draw(core::drawlist(), t_vec2(20.f, 20.f), white, (std::string(smile) + heart + flag + family + one + thumb).c_str()); };
    frame([] {});
    const float apart = width(family);
    const int plain = colors_in(picture(shown));

#ifdef _WIN32
    const bool of_the_system = fonts::use_emoji();
    frame([] {});
    report("", of_the_system && colors_in(picture(shown)) > 300 && width(family) < apart * 0.6f, "windows' own emoji are in color, a family is one: " + std::to_string((int)apart) + " to " + std::to_string((int)width(family)) + " pixels wide");
    // characters no font of ours has, hebrew and thai
    const t_typeface* font = core::font();
    const t_character none = font->character(0xFFFF);
    const t_vec2 missing = none.uv_min;
    const t_character alef = font->character(0x5D0);
    const bool alef_there = alef.visible && alef.uv_min != missing && !alef.colored && alef.max.y - alef.min.y > 5.f;
    const t_character ko_kai = font->character(0xE01);
    report("", alef_there && ko_kai.visible && ko_kai.uv_min != missing, "and what no font of ours has comes from its fonts");
    const t_character noncharacter = font->character(0x10FFFE);
    report("", noncharacter.uv_min == missing, "but not what it doesn't have either");
#endif

    report("", !fonts::use_emoji(resources::font_data::poppins_light, resources::font_data::poppins_light_size) && fonts::use_emoji(resources::font_data::emoji, resources::font_data::emoji_size), "emoji are in color from a font that has some");
    frame([] {});
    static bool with_smile;
    const auto text_first = [] {
        render::text::draw(core::drawlist(), t_vec2(20.f, 60.f), white, "letters");
        if (with_smile)
            render::text::draw(core::drawlist(), t_vec2(200.f, 60.f), white, smile);
    };
    const std::vector<unsigned char> letters = picture(text_first);
    with_smile = true;
    std::vector<unsigned char> both = picture(text_first);
    const int first_one = colors_in(both);
    for (int y = 0; y < (int)ui::size.y; y++) // without it, it has to be the same picture
        for (int x = 190; x < (int)ui::size.x; x++)
            memcpy(&both[((size_t)y * (int)ui::size.x + x) * 4], &letters[((size_t)y * (int)ui::size.x + x) * 4], 4);
    report("", first_one > 30 && both == letters, "the first one is in color right away, and the text next to it stays: " + std::to_string(first_one) + " pixels");
    const int colored = colors_in(picture(shown));
    report("", plain == 0 && colored > 300, "they're drawn in its colors: " + std::to_string(colored) + " pixels");
    const float each = width(smile);
    report("", width(flag) == each && width(family) == each && width(one) == each && width(thumb) == each && width(heart) == each, "a flag, a family, a number in a box and a skin tone are one each");
    report("", width("\xE2\x9D\xA4") != each && width("11") == width("1") * 2.f, "a heart without the selector and digits are text");
    report("", measures_the_same(), "the shortcut for plain text still does");
    const std::string unknown = std::string(smile) + "\xE2\x80\x8D" + thumb;
    report("", width(unknown.c_str()) == each * 2.f, "what the font has no picture of is drawn one by one");
    const std::string cut = std::string(family).substr(0, 9);
    report("", width(cut.c_str()) > 0.f && render::text::size(family, family + 4).x == each, "text can end in the middle of one");

    static std::string text;
    text = std::string("a") + family + "b";
    const t_ui box = [] { widgets::text_box("Emoji", &text); };
    frame(box);
    core::edit(core::id("Emoji"));
    frame([&] { core::edit(core::id("Emoji")); box(); });
    press_key(keys::end, box);
    press_key(keys::left, box);
    press_key(keys::backspace, box);
    report("", text == "ab", "in a text box backspace takes all of it");
    core::edit(0);

    for (int i = 0; i < 6000; i++) { // text someone made up
        const std::string made = std::string(smile) + "\xE2\x80\x8D\xF0\x9F" + (char)(0x80 + i / 64 % 16) + (char)(0x80 + i % 64) + "\xE2\x80\x8D\xF0\x9F" + (char)(0x80 + i / 1024) + "\x80";
        width(made.c_str());
    }
    report("", width(family) == each, "thousands of made up ones don't get in the way");
}

#ifdef WITH_SCRIPTS // CELOSUI_SCRIPTS has arabic and hebrew
#define ALEF "\xD7\x90"
#define BET "\xD7\x91"
#define GIMEL "\xD7\x92"
#define SALAM "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85" // seen, lam, alef, meem

static void scripts() {
    namespace shaping = resources::shaping;
    frame([] {});
    t_typeface* font = core::font();
    const auto width = [](const char* text) { return render::text::size(text).x; };
    const auto needed = [](std::string_view text) { return shaping::needed(text.data(), text.data() + text.size()); };
    const auto seen = [&](std::string_view text, shaping::e_direction direction = shaping::automatic) { // the text's parts from left to right
        std::string out;
        for (const auto& part : shaping::layout(font, text, 0.f, direction).parts)
            out += text.substr(part.begin, part.end - part.begin);
        return out;
    };
    report("", !needed("plain \xC3\xA9 \xE2\x82\xAC \xE4\xB8\xAD \xF0\x9F\x98\x80") && needed("a " ALEF) && needed(SALAM) && needed("\xE0\xA4\xA8"), "only text with letters that need it is shaped");
    report("", seen("ab " ALEF BET GIMEL " cd") == "ab " GIMEL BET ALEF " cd", "hebrew in a latin text goes from right to left");
    report("", seen(ALEF BET " ab 12") == "ab 12 " BET ALEF && shaping::layout(font, ALEF BET " ab 12").lines[0].back, "and the other way around, the first letter decides");
    report("", seen("ab " ALEF, shaping::to_left) == ALEF " ab", "unless it's said");
    {
        const auto& layout = shaping::layout(font, ALEF "(" BET);
        report("", layout.glyphs.size() == 3 && layout.glyphs[1].c == ')', "brackets open to the other side");
    }
    {
        const auto& layout = shaping::layout(font, SALAM);
        const float apart = width("\xD8\xB3") + width("\xD9\x84") + width("\xD8\xA7") + width("\xD9\x85");
        report("", width(SALAM) < apart * 0.9f, "arabic letters join: " + std::to_string((int)apart) + " to " + std::to_string((int)width(SALAM)) + " pixels wide");
        const auto& line = layout.lines[0];
        const float inner = layout.place(line, 4);
        report("", layout.place(line, 0) == line.width && layout.place(line, 8) == 0.f && inner > layout.place(line, 6) && inner < layout.place(line, 2), "the cursor has a place between two of them");
        report("", &layout == &shaping::layout(font, SALAM), "a text is only shaped once");
    }
    {
        const std::string words = SALAM " " SALAM " " SALAM " " SALAM " " SALAM "\n" SALAM;
        const float wrap = width(SALAM) * 2.6f;
        const auto& layout = shaping::layout(font, words, wrap);
        bool right = layout.lines.size() == 4 && layout.width <= wrap;
        for (const auto& line : layout.lines)
            right &= line.x + line.width == layout.width;
        report("", right && font->measure(words.c_str(), nullptr, 0.f, wrap).y == 4.f * font->size, "its lines break after spaces and end at the right");
    }
    const auto in_box = [&](std::string* text) { return [text] { widgets::text_box("Shaped", text); }; };
    static std::string text;
    const t_ui box = in_box(&text);
    const auto start = [&](const char* with) {
        text = with;
        core::edit(0);
        frame(box);
        frame([&] { core::edit(core::id("Shaped")); box(); });
        press_key(keys::home, box);
    };
    start(ALEF BET GIMEL);
    press_key(keys::left, box);
    type("x", box);
    report("", text == ALEF "x" BET GIMEL, "in a text box the left key goes on in hebrew");
    start(ALEF "\xD6\xB8" BET); // with a vowel
    press_key(keys::left, box);
    type("x", box);
    const bool over_it = text == ALEF "\xD6\xB8x" BET;
    press_key(keys::backspace, box);
    press_key(keys::backspace, box);
    report("", over_it && text == ALEF BET, "the cursor goes over a letter with its vowel, backspace takes the vowel first");
    start("\xE0\xA4\x95\xE0\xA5\x8D\xE0\xA4\xB7\xE0\xA4\xBF" "a"); // kssi
    press_key(keys::right, box);
    type("x", box);
    const bool over_them = text == "\xE0\xA4\x95\xE0\xA5\x8D\xE0\xA4\xB7\xE0\xA4\xBFxa";
    press_key(keys::backspace, box);
    press_key(keys::backspace, box);
    const bool one_less = text == "\xE0\xA4\x95\xE0\xA5\x8D\xE0\xA4\xB7" "a";
    press_key(keys::home, box);
    press_key(keys::del, box);
    report("", over_them && one_less && text == "a", "hindi consonants that are written as one are like that too, delete takes all of it");
    start(ALEF BET GIMEL);
    const t_vec2 pad = style::frame::size_padding;
    t_rect rect;
    float across = 0.f;
    frame([&] { across = core::item_width(render::text::size("Shaped").x); box(); rect = t_rect(core::last.rect.min, t_vec2(core::last.rect.min.x + across, core::last.rect.max.y)); });
    click(in_text(rect, t_vec2(rect.min.x + pad.x + 2.f, rect.center().y)), box);
    type("y", box);
    const bool at_end = text == ALEF BET GIMEL "y";
    text = ALEF BET GIMEL;
    frame(box);
    const float box_right = rect.min.x + across - pad.x;
    click(in_text(rect, t_vec2(box_right - width(ALEF) - 2.f, rect.center().y)), box);
    type("y", box);
    const bool after_alef = text == ALEF "y" BET GIMEL;
    text = ALEF BET GIMEL;
    for (int i = 0; i < 30; i++) // or it's a double click
        frame(box);
    click(in_text(rect, t_vec2(box_right - width(ALEF) - width(BET) * 0.65f, rect.center().y)), box);
    type("y", box);
    report("", at_end && after_alef && text == ALEF BET "y" GIMEL, "it's at the right side, and the mouse finds the closest side of its letters");
    const auto cursor_right = [&](int key) { // where the text cursor ends then, from the text's side of the box
        press_key(key, box);
        frame([&] {
            const style::scoped seen(style::themes::active.text_box.cursor, t_color(1, 2, 3));
            box();
        });
        float right = -FLT_MAX;
        for (const t_drawlist* list : core::draw_data()->lists)
            for (const t_vertex& v : list->vertices)
                if (v.color == rgba(1, 2, 3, 255))
                    right = larger(right, v.pos.x);
        return right - (core::in_window(t_rect(rect.min, t_vec2(rect.min.x + across, rect.max.y))).max.x - pad.x);
    };
    start(ALEF BET GIMEL);
    const float at_start = cursor_right(keys::home), behind = cursor_right(keys::end) + width(ALEF BET GIMEL);
    report("", at_start <= 0.f && at_start >= -1.f && behind <= 0.f && behind >= -2.f, "the text cursor is on the side the text goes on at, and doesn't cover its last letter: " + std::to_string(at_start) + " " + std::to_string(behind));
    start(ALEF BET " " GIMEL);
    mouse_to(in_text(rect, t_vec2(box_right - width(ALEF BET) + 2.f, rect.center().y)));
    for (int i = 0; i < 30; i++)
        frame(box);
    press_mouse(box);
    press_mouse(box);
    type("y", box);
    report("", text == "y " GIMEL, "and its words");
    start("\xD9\x85\xDB\x8C\xE2\x80\x8C\xD8\xAE"); // persian, with a non-joiner
    press_key(keys::left, box);
    press_key(keys::left, box);
    type("x", box);
    report("", text == "\xD9\x85\xDB\x8C\xE2\x80\x8Cx\xD8\xAE", "what keeps letters from joining isn't a stop of its own");
    start(SALAM "\xD8\x8C" ALEF); // arabic comma
    press_with({ keys::control }, keys::left, box);
    type("x", box);
    report("", text == SALAM "x\xD8\x8C" ALEF, "a word ends before a comma");
    static std::string lines;
    const t_ui area = [] { widgets::text_area("Shaped", &lines, 3, { .width = 200.f }); };
    lines = "abc\n" ALEF BET "\n\n" GIMEL;
    core::edit(0);
    frame([&] { area(); rect = t_rect(core::last.rect.min, t_vec2(core::last.rect.min.x + 200.f, core::last.rect.max.y)); });
    click(in_text(rect, t_vec2(rect.max.x - pad.x - 2.f, rect.min.y + pad.y + core::font_size() * 1.5f)), area);
    type("x", area);
    press_key(keys::end, area);
    type("y", area);
    press_key(keys::down, area);
    press_key(keys::down, area);
    press_key(keys::home, area);
    type("z", area);
    report("", lines == "abc\nx" ALEF BET "y\n\nz" GIMEL, "the lines of an area start at the side their text does");
    core::edit(0);
    changing.clear();
    both_width = 100.f;
    for (int i = 0; i < 40; i++)
        changing += "12 ";
    bool turns = draw_the_same();
    changing += ALEF;
    turns &= draw_the_same();
    report("", turns, "all lines of a paragraph turn around with its first letter, also when that's in the last one");

    bool same = true; // bytes that make no sense, in every width
    unsigned int random = 1;
    const auto next = [&random] { return (random = random * 1664525 + 1013904223) >> 16; };
    static const char* const pieces[] = { ALEF, SALAM, "\xD9\x8E", " ", "\n", "\r", "(", "a", "\xE2\x80\xAE", "\xE2\x80\xAC", "\xE2\x81\xA7", "\xE2\x80\xA9", "\xD7", "\xE0\xA4", "\xFF", "\xE0\xA5\x8D", "\xE0\xA4\x95", "\xE2\x80\x8D", "\xF0\x9F\x98\x80", "\t", "1" };
    for (int i = 0; i < 3000; i++) {
        std::string made;
        for (unsigned int n = next() % 24; n > 0; n--)
            made += pieces[next() % count(pieces)];
        const auto& layout = shaping::layout(font, made, (float)(next() % 80));
        for (const auto& line : layout.lines) {
            int bytes = 0;
            for (int n = line.parts; n < line.parts_end; n++)
                bytes += layout.parts[n].end - layout.parts[n].begin;
            same &= bytes == line.end - line.begin && line.begin >= 0 && line.end <= (int)made.size();
            for (int at = line.begin; at <= line.end; at++)
                same &= layout.place(line, at) >= -0.01f && layout.place(line, at) <= line.width + 1.f;
            for (float x = -3.f; x < line.width + 3.f; x += 7.f)
                same &= layout.at(line, x) >= line.begin && layout.at(line, x) <= line.end;
        }
    }
    report("", same, "text that makes no sense is all there too");
    start(SALAM " " SALAM);
    style::scale = 1.5f;
    frame(box);
    const float bigger = width(SALAM);
    style::scale = 1.f;
    frame(box);
    report("", bigger > width(SALAM) * 1.3f, "it follows the scale");
#ifdef _WIN32
    const char* const bengali = "\xE0\xA6\xAC\xE0\xA6\xBE\xE0\xA6\x82\xE0\xA6\xB2\xE0\xA6\xBE"; // no font compiled in has it
    const auto& drawn = shaping::layout(font, bengali);
    report("", drawn.parts.size() == 1 && drawn.glyphs.size() == 1 && font->character(drawn.glyphs[0].c).visible, "a word none of our fonts has comes from windows in one piece: " + std::to_string((int)drawn.width) + " pixels wide");
#endif
    core::edit(0);
}
#endif

static float half_way = 0.3f;
static const char* const nameless[] = { " ", "  ", "   " };

static void without_texts() { // of all sorts, what's mirrored has to be the picture turned around
    static bool on = true, off = false;
    static int second = 1;
    static float blue[4] = { 0.2f, 0.7f, 0.9f, 0.6f };
    core::set_cursor(t_vec2(10, 10));
    widgets::checkbox("##off", &off);
    widgets::toggle("##on", &on);
    widgets::button("##button", t_vec2(80, 0));
    widgets::slider_float("##slider", &half_way, 0.f, 1.f, "");
    widgets::combo("##combo", &second, nameless, 3);
    widgets::segmented("##segmented", &second, nameless, 3);
    widgets::underline_tabs("##tabs", &second, nameless, 3);
    widgets::progress("##progress", 0.4f);
    widgets::color_edit("##color", blue);
    layout::row({ layout::fixed(50.f), layout::grow(), layout::fit() }, [] { widgets::button("##fixed"); }, [] { widgets::button("##grow"); }, [] { widgets::button("##fit"); });
    scroll_area::begin("##scrolls", t_vec2(150, 100));
    for (int i = 0; i < 9; i++) {
        core::push_id(i);
        widgets::button("##wider", t_vec2(30.f + 10.f * i, 0));
        core::pop_id();
    }
    scroll_area::end();
    t_drawlist* drawlist = core::drawlist();
    render::groupbox::body(drawlist, t_vec2(400, 20), t_vec2(740, 200), " ");
    effects::gradient(drawlist, t_vec2(420, 220), t_vec2(520, 260), t_color(255, 0, 0), t_color(0, 0, 255), 8.f, 0.5f);
    effects::glow(drawlist, t_vec2(560, 230), t_vec2(620, 260), t_color(255, 0, 0), 8.f, 10.f);
    drawlist->fill_circle(t_vec2(590, 245), 11.f, t_color(0, 255, 0));
    drawlist->fill_triangle(t_vec2(420, 300), t_vec2(560, 340), t_vec2(430, 380), t_color(255, 255, 0));
    effects::blur(drawlist, t_vec2(450, 240), t_vec2(600, 330), t_color(20, 20, 20, 100), 6.f, 8.f);
}

static std::vector<unsigned char> turned_around(const std::vector<unsigned char>& pixels) {
    std::vector<unsigned char> out(pixels.size());
    const int width = (int)ui::size.x;
    for (size_t i = 0; i * 4 < pixels.size(); i++)
        memcpy(&out[i * 4], &pixels[(i / width * width + width - 1 - i % width) * 4], 4);
    return out;
}

// a part of a picture, somewhere else in another one
static int moved_different(const std::vector<unsigned char>& a, t_vec2 from, const std::vector<unsigned char>& b, t_vec2 to, t_vec2 size, int by) {
    const int width = (int)ui::size.x;
    int off = 0;
    for (int y = 0; y < (int)size.y; y++)
        for (int x = 0; x < (int)size.x; x++)
            for (int c = 0; c < 3; c++)
                if (abs(a[(((int)from.y + y) * width + (int)from.x + x) * 4 + c] - b[(((int)to.y + y) * width + (int)to.x + x) * 4 + c]) > by) {
                    off++;
                    break;
                }
    return off;
}

static void from_the_right() { // see core::mirrored(). the other tests run in such a ui, too, with --from-the-right
    accessibility::reduced_motion = accessibility::on;
    accessibility::listen(true);
    mouse_to(t_vec2(-FLT_MAX, -FLT_MAX));
    const auto from_left = [](void (*items)()) {
        picture_later(items); // what goes by the last frame
        return picture(items);
    };
    const auto from_right = [&](void (*items)()) {
        const style::scoped way(ui::right_to_left, true);
        return from_left(items);
    };
    const style::themes::t_theme before = style::themes::active;
    style::themes::t_theme no_grain = before; // it isn't mirrored
    no_grain.effects.grain = 0.f;
    style::themes::set(no_grain, true);
    std::vector<unsigned char> left = from_left(without_texts), right = from_right(without_texts);
    style::themes::set(before, true);
    const int off_by = different(turned_around(left), right, 5); // glass is blurred in steps that begin at the left
    report("", left != right && off_by == 0, "a ui from the right is the picture of the one from the left turned around: " + std::to_string(off_by) + " pixels are off");

    const auto as_it_is = [&](void (*items)(), t_vec2 at, t_vec2 size) { // the same there, but on the other side
        left = from_left(items), right = from_right(items);
        size = t_vec2(ceilf(size.x), ceilf(size.y));
        return moved_different(left, at, right, t_vec2(ui::size.x - at.x - size.x, at.y), size, 1);
    };
    static t_texture halves;
    const t_rgba pixels[] = { rgba(255, 0, 0, 255), rgba(0, 0, 255, 255) };
    halves = platform::create_texture((const unsigned char*)pixels, 2, 1);
    static const char* const line = "Some text, (1) and 2", *const lines = "Some that's longer than one line is wide";
    int off = as_it_is([] { render::text::draw(core::drawlist(), t_vec2(100, 100), white, line); }, t_vec2(100, 100), render::text::size(line));
    off += as_it_is([] { core::drawlist()->text(t_vec2(100, 100), white, lines, nullptr, { .wrap_width = 120.f }); }, t_vec2(100, 100),
        core::font()->measure(lines, nullptr, 0.f, 120.f));
    off += as_it_is([] {
        core::drawlist()->image(halves, t_vec2(100, 100), t_vec2(160, 140));
        core::drawlist()->image(halves, t_vec2(100, 150), t_vec2(160, 190), t_vec2(0, 0), t_vec2(1, 1), white, 12.f);
        core::drawlist()->image(halves, { t_vec2(110, 200), t_vec2(160, 210), t_vec2(150, 260), t_vec2(100, 250) }, { t_vec2(0, 0), t_vec2(1, 0), t_vec2(1, 1), t_vec2(0, 1) });
    }, t_vec2(100, 100), t_vec2(60, 160));
    static bool on = true;
    off += as_it_is([] { core::set_cursor(t_vec2(100, 100)); widgets::checkbox("##on", &on); }, t_vec2(100, 100), t_vec2(18, 18));
    report("", off == 0, "texts, pictures and check marks in it are as they were: " + std::to_string(off) + " pixels aren't");
    platform::destroy_texture(halves);

    static std::string written;
    static widgets::t_text_options options;
    options = { .hint = "Nothing yet", .width = 200.f };
    static const auto box = [] { core::set_cursor(t_vec2(100, 100)); widgets::text_area("##written", &written, 3, options); };
    const t_vec2 inside = t_vec2(100, 100) + style::frame::size_padding;
    const auto keeps_side = [&](const char* text) { written = text; return as_it_is(box, t_vec2(100, 100), t_vec2(200, 60)) == 0; };
    const auto changes_side = [&](const char* text, const char* shown) { // its picture is at the other end of the box
        written = text;
        return as_it_is(box, inside, render::text::size(shown)) == 0 && left != right;
    };
    report("", keeps_side("int main() {\n    return 1;") && !keeps_side("12:30"), "a text that has a direction is at the same side of a text box");
    report("", changes_side("12:30", "12:30") && changes_side("(1, 2)", "(1, 2)") && changes_side("", options.hint), "one without letters is at the right, and so is the hint");
    options = {};
    written = "secret";
    static const auto secret = [] { core::set_cursor(t_vec2(100, 100)); widgets::text_box("##secret", &written, { .password = true, .width = 200.f }); };
    left = from_left(secret), right = from_right(secret);
    report("", left != right && different(turned_around(left), right, 2) == 0, "a password's dots start there");

    static const auto probe = [] { effects::draw(core::drawlist(), t_vec2(100, 100), t_vec2(200, 200), shaders::probe{}); };
    left = from_left(probe), right = from_right(probe);
    const int mirrored = (int)ui::size.x - 300; // where the drawing's at then
    const auto colored = [](const std::vector<unsigned char>& pixels, int x, int y, t_vec4 color) { return is(pixels, x, y, color); };
    report("", colored(left, 125, 145, t_vec4(0.f, 0.25f, 0.f, 1.f)) && colored(right, mirrored + 125, 145, t_vec4(1.f, 0.75f, 0.f, 1.f)) && colored(right, mirrored + 125, 160, t_vec4(0.25f, 0.f, 0.f, 1.f)),
        "a shader isn't mirrored, but it can tell");
    static const auto follows = [] { effects::draw(core::drawlist(), t_vec2(100, 100), t_vec2(200, 200), shaders::moving{}); };
    input::add_mouse_pos(t_vec2(mirrored + 130.f, 160.f));
    right = from_right(follows);
    input::add_mouse_pos(t_vec2(-FLT_MAX, -FLT_MAX));
    const unsigned char* const pixel = &right[(150 * (int)ui::size.x + mirrored + 150) * 4];
    report("", abs(pixel[1] - 77) < 3 && abs(pixel[2] - 153) < 3, "and the mouse is where it sees it");

    // the rest of it, with an app's helpers
    testing::t_app app([] {
        window::begin("app", t_vec2(0, 0), ui::size);
        render::titlebar();
        core::set_cursor(t_vec2(20, 60));
        widgets::button("First");
        core::same_line();
        widgets::button("Second");
        widgets::slider_float("Slider", &half_way, 0.f, 1.f);
        {
            const core::from_left as_it_reads;
            widgets::button("Third");
            core::same_line();
            widgets::button("Fourth");
            widgets::slider_float("Other", &half_way, 0.f, 1.f);
            static int color = 0;
            const char* const colors[] = { "Red", "Green" };
            widgets::combo("Color", &color, colors, 2);
        }
        window::end();
    });
    app.use([] {
        ui::right_to_left = true;
        style::titlebar::buttons = true;
        platform::resizable = true;
    });
    app.settle();
    const auto x = [&](const char* name) { return app.find(name)->rect.center().x; };
    const float width = ui::size.x;
    report("", x("First") > x("Second") && x("Second") > width * 0.5f && x("Close") < x("Maximize") && x("Close") < 30.f, "it begins at the right, the window's buttons are at the left");
    report("", x("Third") < x("Fourth") && app.find("Third")->rect.min.x < 100.f, "a part of it can begin at the left");
    float maximize = 0.f;
    app.use([&] { maximize = platform::maximize_button.center().x; });
    report("", fabsf(maximize - x("Maximize")) < 0.01f, "the system is told where they are in the window");

    half_way = 0.5f;
    app.click("Second");
    app.press(keys::tab); // shows where the keyboard is
    app.press(keys::tab);
    app.press(keys::left);
    report("", fabsf(half_way - 0.51f) < 0.0001f, "a slider goes up to the left");
    app.click({ app.find("Slider")->rect.max.x - 20.f, app.find("Slider")->rect.center().y });
    const float near_start = half_way;
    app.click({ app.find("Other")->rect.min.x + 20.f, app.find("Other")->rect.center().y });
    const float in_part = half_way;
    app.press(keys::tab);
    app.press(keys::right);
    report("", near_start > 0.f && near_start < 0.1f && fabsf(near_start - in_part) < 0.01f && half_way > in_part, "the mouse is where it is in the window, and in the part from the left it's the other way around");
    app.click("Color");
    const t_rect opened = app.find({ "Green", accessibility::e_role::option })->rect;
    app.click("Green");
    report("", app.value("Color") == "Green" && opened.min.x < 40.f, "what opens in there is from the left, too");

    const std::vector<unsigned char> as_before = app.picture();
    app.use([] { ui::right_to_left = false; });
    app.settle();
    report("", x("First") < x("Second") && x("First") < 100.f && x("Close") > width - 30.f, "it can be changed while it's running");
    app.use([] { ui::right_to_left = true; });
    app.settle();
    report("", app.picture() == as_before, "and back again");
    accessibility::listen(false);
    accessibility::reduced_motion = accessibility::follow_system;
}

static void menus() {
    static int saved = 0, opened = 0, off = 0;
    t_rect file, save, recent, old, label;
    bool menu_open = false, sub_open = false;
    const t_ui items = [&] {
        core::set_cursor(t_vec2(100, 100));
        if (widgets::button("File"))
            menu::open("file");
        file = core::last.rect;
        menu_open = menu::begin("file");
        if (menu_open) {
            saved += menu::item("Save", "Ctrl+S");
            save = core::last.rect;
            sub_open = menu::sub("Recent");
            if (sub_open) {
                opened += menu::item("Old");
                old = core::last.rect;
                menu::end();
            }
            recent = core::last.rect;
            off += menu::item("Close", nullptr, false, false);
            menu::end();
        }
        core::set_cursor(t_vec2(100, 300));
        widgets::text("A row");
        label = core::last.rect;
        if (menu::context()) {
            saved += menu::item("Save");
            save = core::last.rect;
            menu::end();
        }
    };
    frame(items);
    click(file.center(), items);
    frame(items);
    const bool opens = menu_open;
    click(save.center(), items);
    frame(items);
    report("", opens && saved == 1 && !menu_open, "a menu opens under its button, picking from it closes it");

    click(file.center(), items);
    mouse_to(recent.center());
    for (int i = 0; i < 30; i++) frame(items);
    const bool by_mouse = sub_open && old.min.x >= recent.max.x - 1.f;
    click(old.center(), items);
    frame(items);
    report("", by_mouse && opened == 1 && !menu_open, "a sub menu opens next to the row the mouse is on, picking from it closes both");

    click(file.center(), items);
    mouse_to(recent.center());
    for (int i = 0; i < 30; i++) frame(items);
    mouse_to(save.center());
    for (int i = 0; i < 30; i++) frame(items);
    report("", menu_open && !sub_open, "it closes when the mouse goes on to another row");
    press_key(keys::escape, items);
    frame(items);

    click(file.center(), items);
    mouse_to(save.center());
    for (int i = 0; i < 30; i++) frame(items);
    press_key(keys::down, items);
    press_key(keys::down, items);
    press_key(core::arrow(keys::right), items);
    for (int i = 0; i < 30; i++) frame(items);
    const bool stays = sub_open;
    mouse_to(save.center() + t_vec2(1.f, 0.f));
    for (int i = 0; i < 30; i++) frame(items);
    report("", stays && menu_open && !sub_open, "a mouse that only lies there doesn't close what the keyboard opens");
    press_key(keys::escape, items);
    frame(items);

    press_key(keys::tab, items); // from the keyboard: the button has it
    press_key(keys::enter, items);
    for (int i = 0; i < 3; i++) frame(items);
    press_key(keys::down, items);
    press_key(core::arrow(keys::right), items);
    for (int i = 0; i < 3; i++) frame(items);
    const bool right = sub_open;
    press_key(core::arrow(keys::left), items);
    frame(items);
    const bool left = menu_open && !sub_open;
    press_key(core::arrow(keys::right), items);
    for (int i = 0; i < 3; i++) frame(items);
    press_key(keys::enter, items);
    frame(items);
    report("", right && left && opened == 2 && !menu_open, "the arrows, enter and escape do the same");

    mouse_to(label.center());
    frame(items);
    frame(items);
    input::add_mouse_button(input::right, true);
    frame(items);
    input::add_mouse_button(input::right, false);
    frame(items);
    frame(items);
    const bool there = fabsf(save.min.x - label.center().x) < 12.f;
    click(save.center(), items);
    frame(items);
    report("", there && saved == 2 && off == 0, "a right click opens a menu where the mouse is, on a line of text too");

    int first = 0, last = 0;
    const t_ui on_a_button = [&] {
        widgets::button("With a menu");
        if (menu::context()) {
            first += menu::item("First");
            menu::item("Second");
            last += menu::item("Last");
            menu::end();
        }
    };
    frame(on_a_button);
    press_key(keys::tab, on_a_button);
    for (const int key : { keys::end, keys::home }) {
        press_key(keys::menu, on_a_button);
        for (int i = 0; i < 3; i++) frame(on_a_button);
        press_key(keys::down, on_a_button);
        press_key(key, on_a_button);
        press_key(keys::enter, on_a_button);
        frame(on_a_button);
    }
    report("", first == 1 && last == 1 && core::popup_count() == 0, "the menu key does too, home and end go to its first and last");
}

static void places() { // of popups
    bool fits = false, above = false, beside = false, over = false, large = false;
    frame([&] {
        const float margin = style::general::popup_margin;
        const t_rect room(margin, margin, ui::size.x - margin, ui::size.y - margin);
        const t_vec2 size(200.f, 120.f);
        const auto goes = [&](t_rect anchor, float x, float y) { return popup::place(anchor, size) == t_vec2(x, y); };
        fits = goes({ 100.f, 100.f, 160.f, 130.f }, 100.f, 130.f) && goes({ room.max.x - 60.f, 100.f, room.max.x, 130.f }, room.max.x - 200.f, 130.f);
        above = goes({ 100.f, room.max.y - 30.f, 160.f, room.max.y }, 100.f, room.max.y - 150.f);
        beside = goes({ ui::size.x - 20.f, 100.f, ui::size.x, 130.f }, room.max.x - 200.f, 130.f) && goes({ ui::size.x - 20.f, ui::size.y - 20.f, ui::size.x, ui::size.y }, room.max.x - 200.f, ui::size.y - 140.f)
            && goes({ 0.f, 0.f, 20.f, 20.f }, room.min.x, 20.f);
        over = goes({ 100.f, room.min.y + 50.f, 160.f, room.max.y - 50.f }, 100.f, room.max.y - 120.f);
        large = popup::place({ 100.f, 100.f, 160.f, 130.f }, ui::size * 2.f) == room.min;
    });
    report("", fits && above, "a popup opens below what it belongs to, or above it where there's no room");
    report("", beside, "and next to the window's edge, without covering what's right there");
    report("", over && large, "only when there's no room at all");
}

static void dialogs() {
    static int confirmed = 0, clicked = 0;
    const t_ui items = [&] {
        core::set_cursor(t_vec2(10, 10));
        clicked += widgets::button("Under it");
        if (dialog::confirm("Sure?", "A text that is long enough to be wrapped over a few lines, so the buttons go further down."))
            confirmed++;
    };
    dialog::open("Sure?");
    for (int i = 0; i < 4; i++) frame(items);
    const bool opened = core::popup_count() == 1;
    click(t_vec2(20, 20), items);
    report("", opened && clicked == 0 && core::popup_count() == 1, "a dialog keeps the window under it from being used, a click there doesn't close it");
    press_key(keys::escape, items);
    report("", core::popup_count() == 0 && confirmed == 0, "escape does, without a yes");

    dialog::open("Sure?");
    for (int i = 0; i < 4; i++) frame(items);
    press_key(keys::tab, items); // the first button is cancel
    press_key(keys::tab, items);
    press_key(keys::enter, items);
    frame(items);
    report("", confirmed == 1 && core::popup_count() == 0, "its buttons answer it, from the keyboard too");
    click(t_vec2(20, 20), items);
    report("", clicked == 1, "and the window can be used again");
}

static void tips_and_toasts() {
    const auto floating = [](const char* name) { const core::t_surface* s = core::find(hash(name)); return s && s->frame == core::frame(); };
    t_rect button;
    const t_ui items = [&] {
        core::set_cursor(t_vec2(100, 100));
        widgets::disabled off;
        widgets::button("What");
        widgets::tooltip("Something about it");
        button = core::last.rect;
    };
    mouse_to(t_vec2(400, 400));
    frame(items);
    mouse_to(button.center());
    for (int i = 0; i < 10; i++) frame(items);
    const bool early = floating("##tooltip");
    for (int i = 0; i < 40; i++) frame(items);
    const bool shows = floating("##tooltip");
    mouse_to(t_vec2(400, 400));
    for (int i = 0; i < 3; i++) frame(items);
    report("", !early && shows && !floating("##tooltip"), "a tooltip comes after a moment, on something disabled too, and goes with the mouse");

    const auto count = [] {
        int shown = 0;
        for (int i = 0; i < 100; i++) {
            const core::t_surface* s = core::find(hash_of(i, hash("##toast")));
            shown += s && s->frame == core::frame();
        }
        return shown;
    };
    int clicks = 0;
    const t_ui under = [&] {
        core::set_cursor(t_vec2(0, 0));
        clicks += widgets::button("##everything", ui::size);
    };
    std::thread([] { widgets::toast("From a thread", widgets::toast_success, 60.f); }).join();
    widgets::toast("Short", widgets::toast_info, 1.f);
    for (int i = 0; i < 30; i++) frame(under);
    const int both = count();
    for (int i = 0; i < 120; i++) frame(under);
    const int one = count();
    click(ui::size - t_vec2(60.f, 25.f), under);
    for (int i = 0; i < 90; i++) frame(under);
    report("", both == 2 && one == 1 && count() == 0 && clicks == 0, "toasts come from any thread, go by themselves or by a click, which what's under them doesn't get");

    mouse_to(t_vec2(20.f, 20.f)); // they wait for it
    std::thread([] { widgets::toast("Saving", widgets::toast_info, FLT_MAX, "file"); }).join();
    widgets::toast("Something else", widgets::toast_info, FLT_MAX, "else");
    widgets::toast("Nothing", widgets::toast_info, FLT_MAX);
    for (int i = 0; i < 90; i++) frame(under);
    const int three = count();
    widgets::toast("Saved", widgets::toast_success, 0.5f, "file");
    frame(under);
    const int still = count();
    for (int i = 0; i < 120; i++) frame(under);
    report("", three == 3 && still == 3 && count() == 2, "one about the same thing takes the other's place");
    for (int i = 0; i < 2; i++) {
        click(ui::size - t_vec2(60.f, 25.f), under);
        for (int i = 0; i < 90; i++) frame(under);
    }
    report("", count() == 0, "the ones that stay go with a click");
}

static void suggesting() {
    static std::string text;
    static const char* const all[] = { "one", "two", "three" };
    int picked = -1, submitted = 0;
    t_rect box;
    const t_ui items = [&] {
        core::set_cursor(t_vec2(100, 100));
        submitted += widgets::text_box("##box", &text).submitted;
        box = core::last.rect;
        if (const int now = widgets::suggestions("##list", all, text.empty() ? 0 : 3); now >= 0)
            picked = now;
        widgets::button("After");
    };
    const auto type = [&](char c) { input::add_char(c); frame(items); frame(items); };
    text.clear();
    frame(items);
    click(box.center(), items);
    type('t');
    press_key(keys::down, items);
    press_key(keys::down, items);
    press_key(keys::enter, items);
    report("", picked == 2 && submitted == 0, "up, down and enter go to the suggestions while they're there");
    press_key(keys::enter, items);
    report("", submitted == 1, "after one is picked enter is the text box's again");

    picked = -1;
    type('t');
    press_key(keys::escape, items);
    const bool still = core::typing();
    press_key(keys::enter, items);
    report("", still && picked == -1 && submitted == 2, "escape only hides them");
    accessibility::listen(true);
    const auto suggested = [] {
        const accessibility::t_node* const row = accessibility::suggested(accessibility::tree());
        return row ? row->name : "";
    };
    type('t');
    const std::string first = suggested();
    press_key(keys::down, items);
    const std::string second = suggested();
    press_key(keys::escape, items);
    report("", first == "one" && second == "two" && suggested().empty(), "a reader is told which one is picked, although the keyboard isn't there");
    accessibility::listen(false);
    type('t');
    click(t_vec2(box.min.x + 30.f, box.max.y + 4.f + style::frame::size_padding.y * 0.5f + (core::font_size() + style::general::spacing.y) * 1.5f), items);
    report("", picked == 1 && core::typing(), "one can be clicked, the keyboard stays in the text box");
    core::edit(0);
    frame(items);
}

static void completing() { // a message box, with commands and names to pick from
    static std::string message;
    static const char* const all[] = { "/clear", "/help", "/history", "@anna", "@hanna" };
    static const char* const more[] = { "Forgets everything", "What it can do", nullptr, "Anna", "Hanna" };
    std::vector<const char*> fitting, about;
    std::string word;
    bool by_the_app = false;
    const t_ui items = [&] {
        core::set_cursor(t_vec2(100, 100));
        const widgets::t_text_result typed = widgets::text_area("##message", &message, 1, { .enter_submits = true, .max_lines = 4, .width = 400.f });
        word = typed.word;
        fitting.clear(), about.clear();
        for (int i = 0; i < 5; i++)
            if (!typed.word.empty() && std::string_view(all[i]).starts_with(typed.word))
                fitting.push_back(all[i]), about.push_back(more[i]);
        if (const int i = widgets::suggestions("Commands", fitting.data(), (int)fitting.size(), 8, about.data()); i < 0)
            return;
        else if (by_the_app)
            message = fitting[i];
        else
            widgets::complete(fitting[i]);
    };
    const auto undo = [&] { press_with({ keys::control }, 'Z', items); frame(items); };
    message.clear();
    frame(items);
    click(t_vec2(200, 110), items);
    type("/h", items);
    const std::string first = word;
    press_key(keys::down, items);
    press_key(keys::enter, items);
    type("x", items);
    report("", first == "/h" && message == "/history x", "what was picked is put in for the word at the cursor, which goes on after it");
    undo();
    const std::string without_x = message;
    undo();
    report("", without_x == "/history " && message == "/h", "ctrl+z takes it back");

    message = "tell @ha about it";
    press_key(keys::home, items);
    for (int i = 0; i < 8; i++)
        press_key(keys::right, items);
    const std::string in_the_middle = word;
    type("n", items);
    press_key(keys::tab, items);
    type("x", items);
    report("", in_the_middle == "@ha" && message == "tell @hanna xabout it", "also in the middle of a text, where a space comes after it already");

    by_the_app = true;
    message.clear();
    frame(items);
    type("/he", items);
    press_key(keys::enter, items);
    type("x", items);
    report("", message == "/helpx", "the cursor goes behind what the app puts in where it is");
    message = "123";
    press_key(keys::end, items);
    message = "(123) ";
    type("4", items);
    const std::string number = message;
    press_key(keys::home, items);
    message += "56";
    type("+", items);
    report("", number == "(123) 4" && message == "+(123) 456", "and stays where it is in the text otherwise");

    message = "one two";
    press_with({ keys::control }, 'A', items);
    frame(items);
    const std::string selected = word;
    const t_id area = core::edited();
    widgets::type(area, "a\r\nb");
    frame(items);
    report("", selected.empty() && message == "a\nb" && word == "b", "an app can type something in place of what's selected");
    core::edit(0);
    frame(items);
    widgets::type(area, "!");
    widgets::type(core::id("no such box"), "?");
    frame(items);
    frame(items);
    report("", word.empty() && message == "a\nb!", "and where the cursor was when the keyboard is somewhere else");

    static std::string line, secret;
    t_id ids[2];
    const t_ui others = [&] {
        core::set_cursor(t_vec2(100, 100));
        word = widgets::text_box("##line", &line).word;
        ids[0] = core::last.id;
        core::set_cursor(t_vec2(100, 5000)); // out of view
        word += widgets::text_box("##secret", &secret, { .password = true, .max_length = 6 }).word;
        ids[1] = core::last.id;
    };
    line = "Hello", secret = "abc";
    frame(others);
    for (const t_id id : ids)
        widgets::type(id, " there");
    core::edit(ids[0]);
    frame(others);
    type("!", others);
    report("", line == "Hello there!" && word == "there!" && secret == "abc th", "one that was never typed into gets it at its end, one out of view too");
    core::edit(ids[1]);
    frame(others);
    type("x", others);
    report("", word.empty(), "the app doesn't get the words of a password");

    // a very long list
    std::vector<std::string> names;
    std::vector<const char*> files;
    for (int i = 0; i < 10000; i++)
        names.push_back("file " + std::to_string(i));
    for (const std::string& name : names)
        files.push_back(name.c_str());
    const t_ui with_files = [&] {
        core::set_cursor(t_vec2(100, 100));
        widgets::text_box("##line", &line);
        widgets::suggestions("Files", files.data(), (int)files.size(), 8, files.data());
    };
    accessibility::listen(true);
    core::edit(ids[0]);
    frame(with_files);
    type("x", with_files);
    frame(with_files);
    const int described = accessibility::tree().count;
    for (int i = 0; i < 20; i++) // faster than it scrolls
        input::add_key(keys::down, true), input::add_key(keys::down, false);
    frame(with_files);
    const accessibility::t_node* const row = accessibility::suggested(accessibility::tree());
    report("", described > 8 && described < 20 && row && row->name == "file 20" && row->help == "file 20" && row->position == 21 && row->count == 10000, "of a long list only the rows that show are there, and the picked one");
    accessibility::listen(false);
    core::edit(0);
    frame(with_files);
}

static void small_ones() {
    int tab = 0;
    t_rect tabs, icon;
    float height = 0.f;
    bool icon_pressed = false;
    const char* const names[] = { "First", "Second" };
    const t_ui items = [&] {
        core::set_cursor(t_vec2(100, 100));
        widgets::underline_tabs("##tabs", &tab, names, 2);
        tabs = core::last.rect;
        icon_pressed |= widgets::icon_button("x##icon");
        icon = core::last.rect;
        widgets::progress("Half", 0.5f);
        widgets::progress("Unknown", -1.f);
        widgets::spinner("Busy");
        widgets::paragraph("Words that go on until they don't fit on one line anymore, which takes a while in a window that's this wide, and then a little more of them to be sure.");
        height = core::last.rect.height();
    };
    frame(items);
    click(t_vec2(tabs.min.x + render::text::size("First").x + style::themes::active.underline_tabs.gap * style::scale + 5.f, tabs.center().y), items);
    click(icon.center(), items);
    report("", tab == 1 && icon_pressed && height >= core::font_size() * 2.f, "underlined tabs and icon buttons are clicked, a paragraph wraps");
}

static bool close_to(float a, float b) { return fabsf(a - b) <= 1.f; }

static void snap_preview() { // the picture the platforms draw it from, see platform::show_preview()
    platform::t_preview preview;
    preview.rect = t_rect(10.f, 20.f, 310.f, 220.f);
    preview.fill = rgba(200, 100, 0, 51);
    preview.border = rgba(0, 100, 200, 204);
    preview.border_size = 2.f;
    preview.rounding = 8.f;
    int corner = 0;
    const std::vector<uint32_t> pixels = platform::preview_corners(preview, &corner);
    const int size = corner * 2 + 1;
    const auto at = [&](int x, int y) { return pixels[(size_t)y * size + x]; };
    bool right = corner == 8 && pixels.size() == (size_t)size * size;
    for (int y = 0; y < size && right; y++)
        for (int x = 0; x < size; x++)
            right &= at(x, y) == at(size - 1 - x, y) && at(x, y) == at(x, size - 1 - y) && at(x, y) == at(y, x);
    right = right && at(0, 0) == 0 && at(corner, 0) == 0xCC0050A0 && at(corner, 1) == 0xCC0050A0 && at(corner, 2) == 0x33281400 && at(corner, corner) == 0x33281400;
    report("snap preview", right, "round corners, a border and what's inside, with their alphas");
    for (const t_vec2 small : { t_vec2(1.f, 1.f), t_vec2(2.f, 300.f), t_vec2(9.f, 5.f), t_vec2(16.f, 17.f) }) {
        preview.rect.max = preview.rect.min + small;
        const size_t count = platform::preview_corners(preview, &corner).size();
        right &= corner >= 0 && corner * 2 + 1 <= smaller(small.x, small.y) && count == (size_t)(corner * 2 + 1) * (corner * 2 + 1);
    }
    report("snap preview", right, "one smaller than its corners");
}

static void cells() {
    using namespace layout;
    const float gap = style::layout::gap;
    t_rect a, b, c, after;
    std::string text = "text";
    float value = 0.5f;
    const auto last = [] { return core::last.rect; };
    frame([&] {
        core::set_cursor(t_vec2(100, 100));
        const t_vec2 room = core::available();
        layout::row({ fixed(90.f), grow(), fit() },
            [&] { widgets::button("One"); a = last(); },
            [&] { widgets::text_box("##two", &text); b = last(); },
            [&] { widgets::button("Three"); c = last(); });
        widgets::button("After");
        after = last();
        report("", close_to(a.min.x, 100.f) && close_to(a.width(), 90.f) && close_to(b.min.x, a.max.x + gap) && close_to(c.max.x, 100.f + room.x) && close_to(c.min.x, b.max.x + gap)
            && close_to(c.width(), render::text::size("Three").x + style::frame::size_padding.x * 2.f), "a row has fixed, growing and fitting cells, together as wide as there's room");
        report("", after.min.x < 100.f && after.min.y >= a.max.y, "what comes after a row is under it");
    });

    t_rect narrow[3];
    frame([&] {
        core::set_cursor(t_vec2(0, 100));
        layout::row({ grow(1.f), grow(3.f), grow(1.f, 300.f) },
            [&] { widgets::button("1"); narrow[0] = last(); }, [&] { widgets::button("2"); narrow[1] = last(); }, [&] { widgets::button("3"); narrow[2] = last(); });
        report("", close_to(narrow[2].width(), 300.f) && fabsf(narrow[1].width() - narrow[0].width() * 3.f) <= 3.f && close_to(narrow[2].max.x, core::available().x), "cells grow by their share, one at its least leaves the rest to the others");
        core::set_cursor(t_vec2(0, 200));
        layout::row({ grow(1.f, 0.f, 100.f), grow() }, [&] { widgets::button("1"); narrow[0] = last(); }, [&] { widgets::button("2"); narrow[1] = last(); });
        report("", close_to(narrow[0].width(), 100.f) && close_to(narrow[1].max.x, core::available().x), "and one at its most");
    });

    t_rect slider, label, tall;
    frame([&] {
        core::set_cursor(t_vec2(0, 100));
        layout::row({ grow(), fit(), fixed(100.f) },
            [&] { widgets::slider_float("Volume", &value, 0.f, 1.f); slider = last(); },
            [&] { widgets::text("Middle"); label = last(); },
            [&] { widgets::button("A"); tall = last(); widgets::button("B"); tall.add(last()); });
    });
    report("", close_to(slider.max.x + gap, label.min.x), "a widget fills its cell together with its label");
    report("", close_to(label.center().y, tall.center().y) && close_to(slider.center().y, tall.center().y), "lower cells are in the middle of the row");

    t_rect header, middle, footer, inner;
    frame([&] {
        core::set_cursor(t_vec2(0, 0));
        const float bottom = core::available().y;
        layout::column({ fit(), grow(), fixed(40.f) },
            [&] { widgets::text("Header"); header = last(); },
            [&] {
                middle = t_rect(core::cursor(), core::cursor() + core::available());
                layout::row({ fixed(50.f), grow() }, [] {}, [&] { inner = t_rect(core::cursor(), core::cursor() + core::available()); });
            },
            [&] { footer = t_rect(core::cursor(), core::cursor() + core::available()); });
        report("", close_to(middle.min.y, header.max.y + gap) && close_to(footer.min.y, middle.max.y + gap) && close_to(footer.height(), 40.f) && close_to(footer.max.y, bottom), "a column shares the height the same way");
        report("", close_to(inner.min.x, 50.f + gap) && close_to(inner.max.x, middle.max.x) && close_to(inner.max.y, middle.max.y), "a row goes in a column");
    });

    t_rect tiles[7];
    frame([&] {
        core::set_cursor(t_vec2(0, 0));
        layout::grid(180.f, 7, [&](int i) { widgets::button("Tile"); tiles[i] = last(); });
    });
    const int columns = (int)((ui::size.x + gap) / (180.f + gap));
    report("", close_to(tiles[columns - 1].max.x, ui::size.x) && close_to(tiles[columns].min.x, 0.f) && tiles[columns].min.y > tiles[0].max.y && tiles[0].width() >= 180.f, "a grid has as many columns as fit");

    static const char* const tags[] = { "One", "Quite a long one", "Three", "The fourth of them", "5", "And the last, which is the longest" };
    t_rect in[count(tags)], under, fitting;
    int again = 0;
    const auto flow = [&](float width) {
        frame([&] {
            core::set_cursor(t_vec2(0, 0));
            layout::row({ fixed(width), grow() }, [&] {
                layout::flow(count(tags), [&](int i) {
                    widgets::button(tags[i]);
                    in[i] = last();
                    if (i == 2) { // a taller one, with a flow in it
                        layout::flow(2, [&](int k) { widgets::button(k ? "b" : "a"); again += !core::measuring(); });
                        in[i].add(last());
                    }
                });
                widgets::button("Under it");
                under = last();
            }, [] {});
        });
    };
    flow(300.f);
    bool lines = in[0].min.x == 0.f && in[0].min.y > in[1].min.y, narrow_enough = true;
    int count_of_lines = 1;
    for (int i = 0; i < count(tags); i++) {
        narrow_enough &= in[i].max.x <= 300.f && close_to(in[i].width(), larger(render::text::size(tags[i]).x + style::frame::size_padding.x * 2.f, i == 2 ? in[i].width() : 0.f));
        if (i > 0 && in[i].min.x == 0.f)
            lines &= in[i].min.y >= in[i - 1].max.y && in[i - 1].max.x + gap + in[i].width() > 300.f, count_of_lines++;
        else if (i > 0)
            lines &= close_to(in[i].min.x, in[i - 1].max.x + gap);
    }
    report("", narrow_enough && count_of_lines == 3 && under.min.y >= in[count(tags) - 1].max.y && again == 2, "a flow goes on in the next line when there's no more room, " + std::to_string(count_of_lines) + " of them");
    report("", close_to(in[1].center().y, in[2].center().y) || in[2].min.x == 0.f, "what's lower is in the middle of its line");
    flow(3000.f);
    report("", in[count(tags) - 1].min.x > in[0].max.x && close_to(in[0].center().y, in[5].center().y), "with room for all of them it's one line");
    frame([&] {
        core::set_cursor(t_vec2(0, 0));
        layout::row({ grow(), fit() }, [] {}, [&] {
            layout::flow(2, [&](int i) { widgets::button(tags[i]); fitting = i ? t_rect(smaller(fitting.min, last().min), last().max) : last(); });
        });
    });
    report("", close_to(fitting.max.x, ui::size.x), "it's as wide as what's in it");
}

static void lists_in_columns() { // widgets::list() with a min_width
    static constexpr int count = 20000;
    std::vector<t_rect> shown(count), tiles(7);
    std::vector<int> drawn;
    int built = 0, pressed = -1, all = count, columns = 0;
    float across = 400.f;
    t_id area = 0;
    const auto add = [&](int i, t_rect* rect) {
        *rect = t_rect(core::cursor(), core::cursor() + t_vec2(core::fill_width(1.f), 40.f + (float)(i % 3) * 10.f));
        core::layout(*rect);
        const t_id id = core::id("tile");
        if (core::add(*rect, id))
            drawn.push_back(i);
        if (core::button(*rect, id))
            pressed = i;
    };
    const t_ui items = [&] {
        built = 0;
        drawn.clear();
        scroll_area::begin("grid", t_vec2(across * style::scale, 300.f * style::scale));
        layout::grid(90.f, 7, [&](int i) { add(i, &tiles[i]); });
        scroll_area::end();
        drawn.clear();
        scroll_area::begin("list", t_vec2(across * style::scale, 300.f * style::scale));
        area = core::surface()->id;
        columns = layout::columns(90.f).count;
        widgets::list("tiles", all, [&](int i) { built++; add(i, &shown[i]); }, { .min_width = 90.f });
        scroll_area::end();
    };
    const auto settle = [&] { for (int i = 0; i < 90; i++) frame(items); };
    all = 7;
    settle();
    bool same = true;
    for (int i = 0; i < 7; i++) {
        const t_vec2 at = shown[i].min - shown[0].min, there = tiles[i].min - tiles[0].min;
        same &= at.x == there.x && at.y == there.y && shown[i].width() == tiles[i].width();
    }
    report("", same && shown[0].width() < 180.f, "a list with several in a row puts them where a grid does");

    all = count;
    settle();
    core::t_surface* const s = core::find(area);
    const auto first = [&] { return drawn.empty() ? -1 : drawn.front(); };
    const auto gapless = [&] { // one after the other, and nothing's missing at the top or the bottom
        bool ok = !drawn.empty() && shown[drawn.front()].min.y <= s->clip.min.y + 8.f && (shown[drawn.back()].max.y > s->clip.max.y - 30.f || drawn.back() == count - 1);
        for (size_t k = 1; k < drawn.size(); k++)
            ok &= drawn[k] == drawn[k - 1] + 1;
        return ok;
    };
    const int at_start = built;
    s->scroll_target = s->scroll_eased = 200000.f;
    settle();
    report("", at_start < 60 && built < 60 && gapless() && first() > 5000, "of 20,000 it builds the ones that show, " + std::to_string(built) + " far down");
    int off = 0;
    const int before = first();
    for (across = 400.f; across < 780.f; across += 3.f) { // the window gets wider
        frame(items);
        off = larger(off, abs(first() - before));
    }
    report("", gapless() && off <= 8 && shown[first() + 1].min.y == shown[first()].min.y, "what shows stays there when there's room for more of them in a row, it's off by " + std::to_string(off) + " at most");
    across = 400.f;
    settle();

    const int from = first() + columns; // in the second row
    click(shown[from].center(), items);
    const int beside = ui::right_to_left ? keys::left : keys::right;
    press_key(beside, items); // that only shows where the keyboard is
    press_key(beside, items);
    press_key(keys::enter, items);
    const int next = pressed;
    press_key(keys::down, items);
    press_key(keys::enter, items);
    const int under = pressed;
    for (int i = 0; i < 30; i++) {
        press_key(keys::down, items);
        frame(items);
    }
    settle();
    press_key(keys::enter, items);
    report("", next == from + 1 && under == next + columns && pressed == next + 31 * columns, "the arrows go to the one beside it and the one under it, also through the ones that don't show yet");
    s->scroll_target = 1e9f;
    settle();
    report("", gapless() && drawn.back() == count - 1 && s->scroll == s->scroll_max && shown[count - 1].max.y > s->clip.max.y - 14.f, "it scrolls to the last one");

    accessibility::listen(true);
    frame(items);
    frame(items);
    const accessibility::t_tree& tree = accessibility::tree();
    const accessibility::t_node& last_row = tree.nodes[tree.count - 1];
    report("", last_row.role == accessibility::e_role::row && last_row.position == count && last_row.count == count, "readers count them one by one");
    accessibility::listen(false);
    frame(items);
}

static void measuring() {
    int pressed = 0, runs = 0;
    std::string text = "abc";
    float number = 1.f;
    t_vec2 measured, real;
    t_rect button;
    const auto content = [&] {
        runs++;
        widgets::paragraph("Some text that has to wrap a few times when there isn't a lot of room for it, like in this card.");
        pressed += widgets::button("Press");
        button = core::last.surface ? core::last.rect : button;
        widgets::text_box("Box", &text);
        widgets::number("Number", &number);
        scroll_area::begin("area", t_vec2(100, 50));
        widgets::text("Inside");
        scroll_area::end();
    };
    int repeated = 0;
    const t_ui items = [&] {
        core::set_cursor(t_vec2(50, 50));
        const int before = core::item_count();
        measured = layout::measure(content, 200.f);
        repeated += core::item_count() - before;
        const t_vec2 pos = core::cursor();
        const core::t_cell_before cell = core::begin_cell(t_rect(pos, pos + t_vec2(200.f, 500.f)), false);
        content();
        real = core::end_cell(cell);
    };
    const int logged = core::repeated_ids();
    frame(items);
    report("", measured.x > 0.f && close_to(measured.x, real.x) && close_to(measured.y, real.y), "measuring says how big something is going to be");
    click(button.center(), items);
    report("", pressed == 1 && repeated == 0 && core::repeated_ids() == logged, "what's measured can't be used, what's drawn can once");

    mouse_to(t_vec2(-10, -10));
    t_rect box;
    const t_ui typing = [&] {
        core::set_cursor(t_vec2(0, 100));
        layout::row({ layout::grow(), layout::fit() }, [&] { widgets::text_box("##typed", &text); box = core::last.surface ? core::last.rect : box; }, [&] { widgets::number("##number", &number); });
    };
    text.clear();
    frame(typing);
    click(box.center(), typing);
    for (const char c : { 'h', 'i' }) {
        input::add_char(c);
        frame(typing);
    }
    report("", text == "hi" && core::typing(), "typing into a cell adds each character once");
    core::edit(0);
    frame(typing);
}

static const accessibility::t_node* described(accessibility::e_role role, std::string_view name) {
    const accessibility::t_tree& tree = accessibility::tree();
    for (int i = 0; i < tree.count; i++)
        if (tree.nodes[i].role == role && tree.nodes[i].name == name)
            return &tree.nodes[i];
    return nullptr;
}

static void accessible() {
    using namespace accessibility;
    static bool on, box;
    static float amount;
    static int picked, side, tab, pressed;
    static std::string name, secret;
    on = false, box = true, amount = 25.f, picked = 1, side = 0, tab = 0, pressed = 0, name = "Ada", secret = "hunter2";
    static const char* const fruit[] = { "Apple", "Pear", "Plum" };
    const t_ui items = [] {
        render::groupbox::area(t_rect(t_vec2(0.f, 0.f), ui::size));
        render::groupbox::begin("Settings", "All of them");
        pressed += widgets::button("Save##1");
        widgets::tooltip("Writes it down");
        widgets::toggle("Wifi", &on);
        widgets::checkbox("Loud", &box);
        widgets::slider_float("Volume", &amount, 0.f, 100.f, "%.0f dB");
        widgets::combo("Fruit", &picked, fruit, count(fruit));
        widgets::segmented("Side", &side, fruit, 2);
        layout::row({ layout::fit(), layout::grow() }, [] { widgets::text("Name"); }, [] { widgets::text_box("##name", &name); });
        widgets::text_box("Password", &secret, { .password = true });
        {
            const widgets::disabled no;
            pressed += widgets::button("Never");
        }
        for (int i = 0; i < 40; i++)
            widgets::text("a line");
        widgets::underline_tabs("Pages", &tab, fruit, count(fruit));
        static int far_down;
        widgets::number("Far down", &far_down, 0, 10);
        widgets::list("Log", 1000, [](int i) { widgets::text(("entry " + std::to_string(i)).c_str()); });
        render::groupbox::end();
    };
    const auto frames = [&](int count) { for (int i = 0; i < count; i++) frame(items); };
    const auto act = [&](const t_node* node, t_action action) {
        if (!node) {
            report("", false, "there's no such node");
            return;
        }
        action.id = node->id;
        perform(std::move(action));
        frames(70); // it may scroll there first
    };
    frames(2);
    report("", !active && tree().count == 0, "nothing is described until something asks for it");
    listen(true);
    frames(2);

    const t_node* node = described(e_role::group, "Settings");
    report("", node && node->help == "All of them" && node->rect.width() > 100.f, "a groupbox is a group with its title and description");
    node = described(e_role::button, "Save");
    report("", node && node->help == "Writes it down" && node->state & state_focusable && tree().nodes[node->parent].name == "Settings", "a button is in it, with its tooltip");
    const t_node* wifi = described(e_role::toggle, "Wifi"), * loud = described(e_role::checkbox, "Loud");
    report("", wifi && !(wifi->state & state_on) && loud && loud->state & state_on, "a toggle and a checkbox say whether they're on");
    node = described(e_role::slider, "Volume");
    report("", node && node->value == "25 dB" && node->amount == 25.f && node->max == 100.f, "a slider says its value like it shows it");
    node = described(e_role::text_box, "Name");
    report("", node && node->value == "Ada", "a text box without a label is named after the text before it");
    node = described(e_role::text_box, "Password");
    report("", node && node->value == "\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2" && node->state & state_password, "a password isn't said, only how long it is");
    node = described(e_role::button, "Never");
    report("", node && node->state & state_disabled, "a disabled button says so");
    node = described(e_role::tab, "Plum");
    report("", node && node->state & state_hidden && described(e_role::number, "Far down"), "what's scrolled out of view is there too");
    node = described(e_role::row, "entry 0");
    report("", node && node->position == 1 && node->count == 1000 && tree().count < 200, "a list says how long it is, without all of its rows: " + std::to_string(tree().count) + " nodes");

    act(described(e_role::button, "Save"), { .what = e_action::press });
    act(described(e_role::toggle, "Wifi"), { .what = e_action::press });
    act(described(e_role::button, "Never"), { .what = e_action::press });
    report("", pressed == 1 && on && described(e_role::toggle, "Wifi")->state & state_on, "a reader can press things, but not a disabled one");
    act(described(e_role::slider, "Volume"), { .what = e_action::set_number, .number = 80.0 });
    act(described(e_role::number, "Far down"), { .what = e_action::set_number, .number = 7.0 });
    node = described(e_role::number, "Far down");
    report("", amount == 80.f && node && node->value == "7", "and set numbers, also far down");
    act(described(e_role::text_box, "Name"), { .what = e_action::set_text, .text = "Grace" });
    act(described(e_role::text_box, "Name"), { .what = e_action::select, .from = 1, .to = 3 });
    node = described(e_role::text_box, "Name");
    report("", name == "Grace" && node && node->anchor == 1 && node->cursor == 3 && node->state & state_focused && node == tree().focused(), "and write text and select in it, which the keyboard goes to");
    act(described(e_role::text_box, "Name"), { .what = e_action::select, .from = 2, .to = 1000 });
    node = described(e_role::text_box, "Name");
    const bool ends = node && node->anchor == 2 && node->cursor == 5;
    act(described(e_role::text_box, "Password"), { .what = e_action::select, .from = 3, .to = 9 }); // the second and third dot
    input::add_char('x');
    frames(3);
    report("", ends && secret == "hxter2", "not past its end, and in a password by its dots");
    core::edit(0);

    act(described(e_role::combo, "Fruit"), { .what = e_action::open });
    node = described(e_role::option, "Pear");
    report("", node && node->state & state_picked && node->state & state_focused && tree().nodes[tree().nodes[node->parent].parent].role == e_role::combo, "an open combo has its list, the keyboard is on the picked one");
    act(described(e_role::option, "Plum"), { .what = e_action::press });
    node = described(e_role::combo, "Fruit");
    report("", picked == 2 && node && node->value == "Plum" && !(node->state & state_open), "picking from it closes it");
    act(described(e_role::choice, "Pear"), { .what = e_action::press });
    act(described(e_role::tab, "Plum"), { .what = e_action::focus });
    node = described(e_role::tab, "Plum");
    report("", side == 1 && node && !(node->state & state_hidden) && node->state & state_focused, "the keyboard can be sent to something, which scrolls it into view");
    announce("Hello");
    report("", announced == "Hello", "messages are announced");
    listen(false);
    frames(2);
}

static void preferences() {
    using namespace accessibility;
    static bool on;
    static float widest;
    on = false;
    style::drawing::toggle = [](const widgets::t_item& item) { widest = item.amount; };
    const t_ui items = [] { widgets::toggle("Moves", &on); };
    frame(items);
    on = true;
    frame(items);
    const float eased = widest;
    on = false;
    reduced_motion = accessibility::on;
    frame(items);
    report("", eased > 0.f && eased < 1.f && widest == 0.f, "with less motion things are where they go at once");
    const double before = effects::time;
    frame(items);
    report("", effects::time == before, "and what moves by itself stands still");
    reduced_motion = follow_system;
    style::drawing::toggle = nullptr;

    high_contrast = accessibility::on;
    float worst = 100.f;
    for (const style::themes::t_theme* theme : { &style::themes::light, &style::themes::graphite, &style::themes::dark })
        for (const t_color& accent : style::presets::accents) {
            const style::scoped look(style::general::main_color, accent);
            style::themes::set(*theme, true);
            frame(items);
            worst = smaller(worst, smaller(style::themes::contrast(style::themes::active.text, style::themes::active.background), style::themes::contrast(style::general::accent, style::themes::active.background)));
            worst = smaller(worst, style::themes::contrast(style::tones::colors[style::tones::on_accent], style::general::accent));
        }
    report("", worst >= 6.9f && style::window::background_color().value.w == 1.f, "high contrast has at least 7 with every accent in every theme: " + std::to_string(worst).substr(0, 4));
    high_contrast = follow_system;
    frame(items);
    for (int i = 0; i < 200; i++)
        frame(items);
    report("", memcmp((const style::t_look*)&style::themes::active, (const style::t_look*)&style::themes::dark, sizeof(style::t_look)) == 0, "off again, the theme is what it was");
}

static std::vector<unsigned char> drawn() { // the whole frame, as it goes to the renderer
    std::vector<unsigned char> bytes;
    const auto put = [&bytes](const void* data, size_t size) { bytes.insert(bytes.end(), (const unsigned char*)data, (const unsigned char*)data + size); };
    const t_draw_data* data = core::draw_data();
    for (int n = 0; n < data->lists.size(); n++) {
        const t_drawlist* list = data->lists[n];
        for (const t_vertex& vertex : list->vertices) { // but for where a glyph is in the texture, that's shared and may be made anew
            put(&vertex.pos, sizeof(vertex.pos));
            put(&vertex.color, sizeof(vertex.color));
        }
        put(list->indices.data(), list->indices.size() * sizeof(t_index));
        for (const t_draw& command : list->draws)
            put(&command.clip, sizeof(command.clip));
    }
    return bytes;
}

static const widgets::t_file& a_picture() { // of 6x4 pixels, red with a blue edge
    static const widgets::t_file it = { .name = "it.png", .contents = [] {
        std::vector<unsigned char> rgba;
        for (int i = 0; i < 6 * 4; i++)
            for (const int c : { i % 6 ? 255 : 0, 0, i % 6 ? 0 : 255, 255 })
                rgba.push_back((unsigned char)c);
        return resources::images::png(rgba, 6, 4);
    }() };
    return it;
}

static t_ui unseen;
static void unseen_window() {
    window::begin("checks", t_vec2(0, 0), ui::size);
    unseen();
    window::end();
}

static void states() { // one ui doesn't notice another being built between its frames
    struct t_values { // what the widgets change
        bool on = false;
        float amount = 0.3f;
        std::string name = "a name", notes = "some\nlines\nof\ntext\nto\nscroll", keys = "Ctrl+S";
        int picked = 0, side = 0;
        std::vector<widgets::t_file> files = { a_picture(), { .name = "notes.txt" } };
        std::vector<std::string> rows = { "one", "two", "three", "four", "five", "six" };
        widgets::t_picked_rows picked_rows;
        std::string columns;
        std::vector<std::string> order = { "first", "second", "third", "fourth" };
        int dropped = 0;
    };
    static t_values app;
    static int dragging = 0; // in so many frames something was
    static const char* const picks[] = { "one", "two", "three" };
    const t_ui items = [] {
        widgets::checkbox("State", &app.on);
        widgets::tooltip("What it's for");
        widgets::slider_float("Amount", &app.amount, 0.f, 1.f);
        widgets::list("In any order", &app.order, [](std::string& row) { widgets::text(row.c_str()); });
        widgets::button(("Dropped " + std::to_string(app.dropped) + "###dropped").c_str());
        app.dropped += widgets::takes<std::string>().has_value();
        dragging += widgets::dragged<std::string>() != nullptr;
        widgets::table("Table", app.rows, {
            { "Text", [](const std::string& row) { return row; }, { .key = true } },
            { "Letters", [](const std::string& row) { return (int)row.size(); } },
            { "Longer", [](std::string& row) { if (widgets::button("Longer")) row += "!"; } },
        }, { .picked = &app.picked_rows, .columns = &app.columns, .max_rows = 4 });
        widgets::text_box("Name", &app.name);
        const std::vector<const char*> names = { "a name", "another", "and one more" };
        widgets::suggestions("Names", names.data(), (int)names.size());
        widgets::text_area("Notes", &app.notes, 3);
        widgets::shortcut("Keys", &app.keys, { .plain = true });
        for (const widgets::t_file& file : widgets::takes_files())
            app.name = file.name;
        widgets::combo("Pick", &app.picked, picks, 3);
        widgets::segmented("Side", &app.side, picks, 3);
        widgets::checkbox_map("By name");
        widgets::fold("More", [] { widgets::text("what's in it"); });
        widgets::spinner("Busy");
        widgets::ask("Do it?", picks, 2);
        widgets::picture(a_picture(), { -1.f, 30.f }, { .how = widgets::picture_fills, .button = true });
        widgets::attachments("Files", &app.files);
        widgets::attachment({ .name = "sound.mp3" }, { .removable = true, .about = "1 MB", .sent = 0.5f });
        if (menu::context("menu")) {
            menu::item("One");
            if (menu::sub("More")) {
                menu::item("Two");
                menu::end();
            }
            menu::end();
        }
        widgets::list("Rows", 500, [](int i) { widgets::text(("row " + std::to_string(i)).c_str()); });
    };
    bool trying = false;
    const auto step = [&items, &trying](int i) { // clicks, keys, the wheel and a popup
        mouse_to(t_vec2(40.f + (i * 37) % 300, 20.f + (i * 53) % 420));
        if (i % 7 == 2) input::add_mouse_button(input::left, true);
        if (i % 7 == 4) input::add_mouse_button(input::left, false);
        if (i % 11 == 5) input::add_wheel(-1.f);
        if (i % 13 == 6) input::add_key(keys::tab, true);
        if (i % 13 == 7) input::add_key(keys::tab, false);
        if (i % 13 == 8) input::add_char('a' + i % 26);
        if (i % 13 == 9) input::add_key(keys::down, true);
        if (i % 13 == 10) input::add_key(keys::down, false);
        if (i % 37 == 12) input::add_mouse_button(input::right, true);
        if (i % 37 == 13) input::add_mouse_button(input::right, false);
        if (i % 19 == 8) given::drag(t_vec2(60.f, 60.f + i), { .paths = { "/a", "/b" } });
        if (i % 19 == 14) given::drop();
        if (i == 30) style::themes::set(style::themes::light);
        if (i == 60) style::set_scale(1.5f);
        if (i == 80) widgets::toast("saved", widgets::toast_success, 0.4f);
        if (trying)
            style::themes::try_out([i] {
                style::themes::t_theme other = i % 2 ? style::themes::light : style::themes::graphite;
                other.sizes.spacing_y = 40.f; // everything is somewhere else
                other.sizes.frame_padding_y = 0.f;
                style::themes::set(other, true);
                core::try_out(unseen_window);
            });
        frame(items);
    };
    constexpr int frames = 150;
    const auto run = [&](const std::function<void(int)>& between) {
        ui::t_state state;
        std::vector<std::vector<unsigned char>> all;
        app = {};
        for (int i = 0; i < frames; i++) {
            {
                ui::within in(state);
                if (i == 0) input::add_focus(true);
                step(i);
                all.push_back(drawn());
            }
            between(i);
        }
        return all;
    };
    const float scale = style::scale;
    const t_vec2 mouse = input::mouse_pos();
    const std::string theme = style::themes::active.name;
    run([](int) {}); // the glyphs and what else is shared are there after this
    dragging = 0;
    const auto alone = run([](int) {});
    report("", dragging > 5, "something is dragged in " + std::to_string(dragging) + " frames of the next ones");
    ui::t_state other;
    const auto among = run([&](int i) {
        const t_values before = app;
        ui::within in(other);
        step((i * 5 + 3) % frames);
        app = before;
    });
    int differs = -1;
    for (int i = 0; i < frames && differs < 0; i++)
        if (alone[i] != among[i])
            differs = i;
    report("", differs < 0 && alone[0] != alone[frames - 1], "a ui draws the same with another built between its frames" + (differs < 0 ? std::string() : ", not in frame " + std::to_string(differs)));
    report("", style::scale == scale && input::mouse_pos().x == mouse.x && input::mouse_pos().y == mouse.y && style::themes::active.name == theme, "and the one outside keeps its scale, mouse and theme");
    unseen = items;
    trying = true;
    const auto tried = run([](int) {});
    trying = false;
    differs = -1;
    for (int i = 0; i < frames && differs < 0; i++)
        if (alone[i] != tried[i])
            differs = i;
    report("", differs < 0, "and with a frame nobody sees before each one, in another theme" + (differs < 0 ? std::string() : ", not in frame " + std::to_string(differs)));

    ui::t_state one;
    {
        ui::within in(one);
        variables::config::ints["kept"] = 1;
        style::general::rounding = 3;
        frame(items);
    }
    ui::t_state moved = std::move(one);
    bool kept = variables::config::ints.find("kept") == variables::config::ints.end();
    {
        ui::within in(moved);
        kept &= variables::config::ints["kept"] == 1 && style::general::rounding == 3;
        ui::t_state inner;
        ui::within deeper(inner);
        kept &= variables::config::ints.empty() && style::general::rounding != 3;
    }
    report("", kept, "what's in one can be moved, and one can be used inside another");

    style::themes::t_theme here = style::themes::dark, there = style::themes::graphite;
    here.name = "a name that's too long to be in the string itself";
    here.fonts.code = { "title", 20.f };
    here.icons.check = here.icons.file = "x";
    here.accent = t_color(1, 2, 3);
    here.sizes.groupbox_title = here.glass_floor = 1.f;
    here.toggle.knob = here.button.fill.idle = style::tones::accent;
    const style::themes::t_theme first = here, second = there;
    const auto same = [](const style::themes::t_theme& a, const style::themes::t_theme& b) { return a.name == b.name && style::themes::write(a, b) == style::themes::write(a, a); };
    swap(here, there);
    report("", same(here, second) && same(there, first) && !same(first, second), "two themes change places");

    ui::t_state large;
    const auto both = [&] {
        frame(items);
        ui::within in(large);
        style::set_scale(2.f);
        frame(items);
    };
    for (int i = 0; i < 30; i++)
        both();
    const auto place = [] { return core::font()->character('a').uv_min; }; // in the texture
    const t_vec2 at = place();
    both();
    report("", place().x == at.x && place().y == at.y, "two uis at different scales don't make the characters again every frame");
    const auto quickest = [](const auto& f) { // of many, some wait for other programs. in microseconds
        double best = DBL_MAX;
        for (int i = 0; i < 200; i++) {
            const auto before = std::chrono::steady_clock::now();
            f();
            best = smaller(best, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - before).count());
        }
        return best;
    };
    const double change = quickest([&] { ui::within in(large); }), whole = quickest([&] { frame(items); });
    char took[96];
    snprintf(took, sizeof(took), "going to another ui and back takes %.1f microseconds, a frame %.1f", change, whole);
    report("", change < whole, took); // how long they take depends on the computer, which of them is longer doesn't
}

static std::string went_wrong; // testing::on_broken

// a frame is only drawn where it's different from the last one, see ui/core/changes.cpp
namespace {
    struct t_shape { int kind; t_rect rect; t_rgba color; float size; };
}
static std::vector<t_shape> shapes;
static unsigned int dice;

static t_shape random_shape() {
    t_shape shape;
    shape.kind = below(dice, 9);
    const bool large = shape.kind < 3;
    shape.rect.min = t_vec2((float)below(dice, 820) - 10.f, (float)below(dice, 620) - 10.f);
    shape.rect.max = shape.rect.min + t_vec2(10.f + (float)below(dice, large ? 400 : 160), 10.f + (float)below(dice, large ? 300 : 120));
    shape.color = rgba(below(dice, 256), below(dice, 256), below(dice, 256), 60 + below(dice, 196));
    shape.size = 1.f + (float)below(dice, 40);
    return shape;
}

static void change_shapes() { // some of them, now and then
    if (below(dice, 3) == 0)
        return;
    for (int n = 1 + below(dice, 3); n > 0; n--) {
        const int at = below(dice, (int)shapes.size());
        t_shape& shape = shapes[at];
        const t_vec2 by((float)below(dice, 9) - 4.f, (float)below(dice, 9) - 4.f);
        switch (below(dice, 8)) {
        case 0: shapes.insert(shapes.begin() + at, random_shape()); break;
        case 1: if (shapes.size() > 6) shapes.erase(shapes.begin() + at); break;
        case 2: shape = random_shape(); break;
        case 3: std::swap(shape, shapes[below(dice, (int)shapes.size())]); break;
        case 4: shape.color = random_shape().color; break;
        case 5: shape.size = random_shape().size; break;
        default: shape.rect = t_rect(shape.rect.min + by, shape.rect.max + by); break;
        }
    }
    if (shapes.size() > 20)
        shapes.pop_back();
}

static void draw_shapes() {
    t_drawlist* const list = core::drawlist();
    for (const t_shape& shape : shapes) {
        const t_vec2 min = shape.rect.min, max = shape.rect.max;
        const t_color color(shape.color);
        if (shape.kind < 3)
            effects::blur(list, min, max, t_color(color.value.x, color.value.y, color.value.z, 0.2f), shape.size * 0.5f, shape.size);
        else if (shape.kind < 6)
            list->fill_rect(min, max, shape.color, shape.size * 0.5f);
        else if (shape.kind == 6)
            list->text(min, shape.color, "some text in between");
        else if (shape.kind == 7)
            effects::glow(list, min, max, color, 4.f, shape.size);
        else
            effects::gradient(list, min, max, color, t_color(shape.color ^ 0xFFFFFF), shape.size * 0.5f, 0.f, shape.size > 20.f ? 0.4f : 0.f);
    }
}

static uint64_t look_of(const std::vector<unsigned char>& pixels) {
    uint64_t hash = pixels.size();
    for (size_t i = 0; i + 8 <= pixels.size(); i += 8) {
        uint64_t two;
        memcpy(&two, &pixels[i], 8);
        hash = (hash ^ two) * 0x9E3779B97F4A7C15ull;
        hash ^= hash >> 32;
    }
    return hash;
}

static int pixels_drawn(void (*items)()) { // for one more frame of it
    platform::frame_stats.drawn_pixels = 0;
    draw_changed(items);
    return platform::frame_stats.drawn_pixels;
}

static void in_parts() {
    unsigned int random = 7;
    bool covered = true, once = true, few = true, knows = true;
    for (int round = 0; round < 200; round++) {
        core::changes::t_region region;
        bool added[40][40] = {};
        for (int n = below(random, 14); n >= 0; n--) {
            const int x = below(random, 40), y = below(random, 40), w = 1 + below(random, 40 - x), h = 1 + below(random, 40 - y);
            const int narrow = round % 2 ? 1 : 6; // a few small ones, that aren't all put together into one
            const t_rect rect((float)x * 50.f, (float)y * 50.f, (float)(x + larger(w / narrow, 1)) * 50.f, (float)(y + larger(h / narrow, 1)) * 50.f);
            region.add(rect);
            for (int i = y; i < (int)(rect.max.y / 50.f); i++)
                for (int k = x; k < (int)(rect.max.x / 50.f); k++)
                    added[i][k] = true;
        }
        few &= region.count <= core::changes::t_region::most;
        for (int i = 0; i < 40; i++)
            for (int k = 0; k < 40; k++) {
                const t_rect cell((float)k * 50.f, (float)i * 50.f, (float)(k + 1) * 50.f, (float)(i + 1) * 50.f);
                int in = 0;
                for (int r = 0; r < region.count; r++)
                    in += region.rects[r].contains(cell);
                covered &= in > 0 || !added[i][k];
                once &= in <= 1;
                knows &= region.contains(cell) == (in > 0) && region.overlaps(cell) == (in > 0);
            }
    }
    report("", covered && once && few && knows, "the parts of a frame that are drawn cover everything that changed, and nothing twice");

    static int round = 0; // each has ids of its own, so all of them begin the same
    double share = 0.0;
    int changes = 0;
    const auto same_in_parts = [&](void (*items)(), int frames, const std::function<void(int)>& before) { // as in whole frames, the number of the first that isn't
        std::vector<uint64_t> looks[2];
        double drawn = 0.0;
        for (const bool parts : { false, true }) {
            core::changes::only = parts;
            effects::time = 0.0;
            round++;
            for (int i = 0; i < frames; i++) {
                before(i);
                platform::frame_stats.drawn_pixels = 0;
                draw_changed(items);
                looks[parts].push_back(look_of(platform::capture()));
                drawn += parts ? platform::frame_stats.drawn_pixels : 0;
            }
        }
        share = drawn / frames / (ui::size.x * ui::size.y);
        changes = 0;
        for (int i = 1; i < frames; i++)
            changes += looks[0][i] != looks[0][i - 1];
        for (int i = 0; i < frames; i++)
            if (looks[0][i] != looks[1][i])
                return i;
        return -1;
    };
    const auto result = [&](int differs) { return differs < 0 ? ": " + std::to_string((int)(share * 100.0 + 0.5)) + "% of the pixels, " + std::to_string(changes) + " frames are new" : ", not in frame " + std::to_string(differs); };
    mouse_to(t_vec2(-FLT_MAX, -FLT_MAX));
    int differs = same_in_parts(draw_shapes, 160, [](int i) {
        if (i == 0) {
            dice = 11;
            shapes.clear();
            while (shapes.size() < 12)
                shapes.push_back(random_shape());
        }
        change_shapes();
    });
    report("", differs < 0 && share < 0.3 && changes > 80, "shapes and glass that move, change and go look the same as when all of it is drawn again" + result(differs));

    static float along;
    const auto scrolling = [] { // hundreds of them at once, in two columns that are far apart, over glass and under it
        t_drawlist* const list = core::drawlist();
        effects::blur(list, t_vec2(580.f, 40.f), t_vec2(760.f, 200.f), t_color(1.f, 1.f, 1.f, 0.1f), 8.f, 12.f);
        for (int row = 0; row < 40; row++) {
            const float y = (float)row * 20.f - fmodf(along, 200.f);
            for (int letter = 0; letter < 6; letter++) {
                list->fill_rect(t_vec2(30.f + (float)letter * 16.f, y), t_vec2(42.f + (float)letter * 16.f, y + 3.f + (float)((row * 7 + letter * 3) % 11)), rgba(200, 40 + row * 5, 90, 255));
                list->fill_rect(t_vec2(600.f + (float)letter * 16.f, y + 5.f), t_vec2(603.f + (float)(letter * 16 + row % 9), y + 12.f), rgba(60, 200, 40 + row * 5, 200));
            }
        }
        effects::blur(list, t_vec2(20.f, 300.f), t_vec2(110.f, 420.f), t_color(1.f, 1.f, 1.f, 0.2f), 8.f, 6.f);
        list->text(t_vec2(300.f, 300.f), rgba(255, 255, 255, 255), "this one stays");
    };
    differs = same_in_parts(scrolling, 60, [](int i) { along = (float)(i / 4 * 4 * 3 + i % 4); });
    report("", differs < 0 && share < 0.5 && changes > 50, "and hundreds of things that move at once" + result(differs));

    static bool on;
    static float amount;
    static std::string text;
    static int picked;
    const auto use = [](int i) { // from a window that's at rest
        if (i == 0) {
            on = false, amount = 0.3f, picked = 0, text = "some\nlines\nof\ntext\nto\nscroll";
            core::close_popups(0);
        }
        mouse_to(i < 20 ? t_vec2(-FLT_MAX, -FLT_MAX) : t_vec2(40.f + (float)(i * 5 % 200), 70.f + (float)(i * 3 % 400)));
        if (i % 13 == 2 && i > 20) input::add_mouse_button(input::left, true);
        if (i % 13 == 4) input::add_mouse_button(input::left, false);
        if (i % 11 == 5 && i > 20) input::add_wheel(-1.f);
        if (i % 5 == 0 && i > 20) input::add_char('a');
    };
    static const auto widgets_on_glass = [] {
        core::push_id(round);
        effects::gradient(core::drawlist(), t_vec2(0.f, 0.f), ui::size, t_color(60, 20, 90), t_color(10, 60, 40), 0.f);
        render::titlebar();
        render::groupbox::area(t_rect(t_vec2(0, style::titlebar::height), ui::size));
        render::groupbox::begin("Glass", "", render::groupbox::e_group_layout::fullscreen);
        static const char* const picks[] = { "one", "two", "three" };
        widgets::checkbox("State", &on);
        widgets::slider_float("Amount", &amount, 0.f, 1.f);
        widgets::text_area("Notes", &text, 3);
        widgets::combo("Pick", &picked, picks, 3);
        widgets::list("Rows", 500, [](int i) { widgets::text(("row " + std::to_string(i)).c_str()); });
        render::groupbox::end();
        core::pop_id();
    };
    differs = same_in_parts([] { widgets_on_glass(); }, 150, use);
    report("", differs < 0 && share < 0.3 && changes > 80, "so does a window that's used, with its panels and popups of glass" + result(differs));
    input::add_mouse_button(input::left, false);
    core::close_popups(0);

    // how much of it is drawn for what
    const int all = (int)(ui::size.x * ui::size.y);
    static const t_rgba colors[] = { rgba(255, 0, 0, 255), rgba(0, 255, 0, 255) };
    static t_texture image;
    static float x = 300.f;
    static bool own = false, turns = false;
    image = platform::create_texture((const unsigned char*)&colors[0], 1, 1);
    static const auto few_things = [] {
        core::drawlist()->fill_rect(t_vec2(x, 300.f), t_vec2(x + 20.f, 320.f), rgba(255, 255, 255, 255));
        core::drawlist()->image(image, t_vec2(40.f, 40.f), t_vec2(80.f, 80.f));
        effects::blur(core::drawlist(), t_vec2(500.f, 300.f), t_vec2(600.f, 400.f), t_color(1.f, 1.f, 1.f, 0.1f), 4.f, 10.f);
        if (own)
            core::drawlist()->callback([](const t_drawlist*, const t_draw*) {}, nullptr);
        if (turns)
            effects::draw(core::drawlist(), t_vec2(200.f, 500.f), t_vec2(230.f, 520.f), shaders::moving{});
    };
    const auto draw = [] { return pixels_drawn([] { few_things(); }); };
    draw();
    report("", draw() == 0, "nothing's drawn when nothing changed");
    x += 5.f;
    const int moved = draw();
    platform::update_texture(image, (const unsigned char*)&colors[1], 1, 0, 0, 1, 1);
    const int repainted = draw();
    report("", moved > 0 && moved < 40 * 40 && repainted >= 40 * 40 && repainted < 80 * 80, "a shape that moves only draws where it was and is, an image that changes its own place: " + std::to_string(moved) + " and " + std::to_string(repainted) + " pixels");
    turns = true;
    draw();
    const int turning = draw();
    turns = false;
    draw();
    report("", turning >= 30 * 20 && turning < 40 * 30 && draw() == 0, "a shader that moves only draws its own place: " + std::to_string(turning) + " pixels");
    own = true;
    const int first = draw();
    x += 5.f;
    const int next = draw();
    own = false;
    const int without = draw();
    x += 5.f;
    report("", first == all && next == all && without == all && draw() == moved, "what an app draws with a callback of its own can be anywhere, so all of the frame is drawn then, and of the next one without it");
    platform::destroy_texture(image);

    ui::render([] {
        const style::scoped none(style::themes::active.background, t_color(0.f, 0.f, 0.f, 0.f));
        window::begin("glass", t_vec2(0.f, 0.f), ui::size);
        popup::begin_floating(core::id("only"), t_vec2(100.f, 100.f), t_vec2(200.f, 100.f), t_vec2(8.f, 8.f), false);
        core::drawlist()->fill_rect(t_vec2(120.f, 120.f), t_vec2(180.f, 180.f), rgba(255, 0, 0, 255));
        core::end_surface();
        window::end();
    });
    report("", is(platform::capture(), 150, 150, t_vec4(1.f, 0.f, 0.f, 1.f)), "a popup can be the only thing in a frame, with nothing under its glass");
}

static void tested() { // the helpers for an app's own tests. what they can do is in examples/testing, this is what goes wrong
    accessibility::reduced_motion = accessibility::on;
    accessibility::listen(true);
    testing::on_broken = [](const char* what, const std::source_location& where) { went_wrong = std::string(what) + "|" + std::to_string(where.line()); };
    const auto said = [](std::string_view what) {
        const bool there = went_wrong.find(what) != std::string::npos;
        if (!there)
            printf("     it said: %s\n", went_wrong.c_str());
        went_wrong.clear();
        return there;
    };
    static int saves, deletes;
    static float amount;
    static std::string text;
    saves = deletes = 0, amount = 50.f, text = "before";
    testing::t_app app([] {
        window::begin("tested", t_vec2(0, 0), ui::size);
        render::groupbox::begin("Things");
        saves += widgets::button("Save");
        widgets::tooltip("Keeps it");
        {
            const widgets::disabled no;
            widgets::button("Never");
        }
        widgets::slider_float("Amount", &amount, 0.f, 100.f);
        widgets::text_box("Text", &text);
        if (widgets::button("Delete"))
            dialog::open("Sure?");
        for (int i = 0; i < 60; i++)
            widgets::text("a line");
        widgets::button("Far down");
        widgets::list("Rows", 1000, [](int i) { widgets::text(("row " + std::to_string(i)).c_str()); });
        render::groupbox::end();
        deletes += dialog::confirm("Sure?", "There's no way back.", "Delete");
        window::end();
    });

    report("", !app.click("Sav") && said("there's no \"Sav\", but \"Save\"") && !app.click({ "Save", accessibility::e_role::toggle }) && said("(toggle)"), "a click on what isn't there says what is");
    const int line = __LINE__ + 1;
    app.click("Nope");
    report("", said("|" + std::to_string(line)), "and where in the test it was");
    report("", !app.click("Never") && said("is disabled") && app.disabled("Never"), "a disabled button can't be clicked");
    report("", app.click("Save") && saves == 1 && app.double_click("Save") && saves == 3 && went_wrong.empty(), "one that can be is");
    app.hover("Save");
    app.wait(1.0);
    report("", app.find("Save")->help == "Keeps it" && app.show("Far down") && app.click("Far down") && app.find("Save")->state & accessibility::state_hidden, "it's scrolled to what's out of view");
    app.wheel("Rows", 200.f);
    report("", !(app.find("Save")->state & accessibility::state_hidden), "the wheel scrolls back");
    app.use([] { style::set_scale(1.5f); });
    const bool found = app.click("Far down");
    app.use([] { style::set_scale(1.f); });
    app.wheel("Rows", 200.f);
    report("", found && went_wrong.empty(), "right after the scale changed what's out of view is found as well");
    app.set("Amount", 80);
    const float set = amount;
    app.drag("Amount", { -1000.f, 0.f });
    report("", set == 80.f && amount == 0.f && !app.set("Save", 1) && said("isn't a number"), "a slider can be set and dragged");
    app.fill("Text", "a \xC3\xA9 \xF0\x9F\x98\x80");
    const std::string filled = text;
    app.fill("Text", "");
    report("", filled == "a \xC3\xA9 \xF0\x9F\x98\x80" && text.empty() && !app.fill("Save", "x") && said("isn't something to type in"), "a text box is filled and emptied");
    app.click("Delete");
    report("", !app.click("Save") && said("something is over") && app.click("Delete") && deletes == 1, "with a dialog open what's behind it can't be clicked, and its own button goes first");

    const std::string path = (std::filesystem::temp_directory_path() / "celosui_checks_looks.png").string(), another = (std::filesystem::temp_directory_path() / "celosui_checks_looks.new.png").string();
    std::filesystem::remove(path);
    std::filesystem::remove(another);
    const bool first = app.same_as(path) || !said("there was no");
    const bool again = app.same_as(path);
    app.set("Amount", 60);
    const bool changed = app.same_as(path) || !said("looks different") || !std::filesystem::exists(another);
    app.set("Amount", 0);
    const bool back = app.same_as(path, 0) && !std::filesystem::exists(another);
    report("", !first && again && !changed && back, "a picture is compared with the one before, and a different one is saved next to it");
    std::filesystem::remove(path);
    const t_vec2 size = ui::size;
    const int saved = saves;
    app.resize({ 300.f, 200.f });
    const bool resized = app.picture().size() == 300 * 200 * 4 && app.click("Far down") && app.click("Save") && saves == saved + 1;
    app.resize(size);
    report("", resized && went_wrong.empty() && app.picture().size() == (size_t)(size.x * size.y) * 4 && size == ui::size, "the window can be made smaller and larger");

    std::vector<unsigned char> noise(61 * 47 * 4), out; // through every length and distance deflate has
    unsigned int random = 1;
    for (size_t i = 0; i < noise.size(); i++) {
        random = random * 1664525u + 1013904223u;
        noise[i] = (i / 700) % 3 == 0 ? (unsigned char)(random >> 24) : (i / 700) % 3 == 1 ? 7 : (unsigned char)(noise[i - 1 - (i / 700) * 5] + ((random >> 28) == 0));
    }
    bool same = resources::images::save(path, noise, 61, 47);
    {
        std::ifstream file(path, std::ios::binary);
        const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)), {});
        int width = 0, height = 0;
        same &= resources::images::decode(bytes.data(), (int)bytes.size(), &width, &height) == noise && width == 61 && height == 47;
    }
    std::filesystem::remove(path);
    report("", same, "a png comes back as it was saved");
    testing::on_broken = nullptr;
    accessibility::reduced_motion = accessibility::follow_system;
    accessibility::listen(false);
}

static void several_windows() { // off-screen, tests/window.cpp has real ones
    accessibility::reduced_motion = accessibility::on;
    accessibility::listen(true);
    testing::on_broken = [](const char* what, const std::source_location& where) { went_wrong = std::string(what) + "|" + std::to_string(where.line()); };
    using accessibility::e_role;
    static bool wifi, deeper;
    static int first_asked, second_asked;
    static std::string name;
    static bool from_thread;
    wifi = deeper = from_thread = false, first_asked = second_asked = 0, name.clear();
    const auto about = [] {
        window::begin("about", t_vec2(0, 0), ui::size);
        render::titlebar();
        core::set_cursor(t_vec2(10.f, 60.f));
        widgets::text("Version 2");
        window::end();
    };
    static std::function<void()> draw_about;
    draw_about = about;
    static const auto settings = [] {
        window::begin("settings", t_vec2(0, 0), ui::size);
        render::titlebar();
        render::groupbox::area(t_rect(t_vec2(0.f, style::titlebar::height), ui::size));
        render::groupbox::begin("Settings");
        widgets::toggle("Wifi", &wifi);
        widgets::text_box("Name", &name);
        if (widgets::button("Light"))
            style::themes::set(style::themes::light, true);
        if (widgets::button("Ask"))
            dialog::open("Sure?");
        if (widgets::button("Say it")) {
            widgets::toast("Said here", widgets::toast_info, 30.f);
            std::thread([] { widgets::toast("Said elsewhere", widgets::toast_info, 30.f); }).join();
        }
        if (widgets::button("About"))
            windows::open("About", { 200.f, 120.f }, draw_about, { .resizable = true });
        widgets::checkbox_map("Remembered");
        for (int i = 0; i < 60; i++)
            widgets::text("a line");
        widgets::button("Last one");
        render::groupbox::end();
        second_asked += dialog::confirm("Sure?", "In the settings.", "Yes");
        window::end();
    };
    static const auto preview = [] {
        if (style::themes::active.name != style::themes::graphite.name)
            style::themes::set(style::themes::graphite, true);
        window::begin("preview", t_vec2(0, 0), ui::size);
        render::titlebar();
        core::set_cursor(t_vec2(10.f, 60.f));
        widgets::button("Like this");
        window::end();
    };
    static const auto main_window = [] {
        window::begin("main", t_vec2(0, 0), ui::size);
        render::groupbox::begin("Main");
        if (widgets::button("Preview"))
            windows::open("Preview", { 300.f, 200.f }, preview, { .own_look = true });
        if (widgets::button("Settings"))
            windows::open("Settings##of the app", { 400.f, 500.f }, settings);
        widgets::toggle("Wifi too", &wifi);
        if (widgets::button("Close them"))
            windows::close("Settings##of the app"), windows::close("About");
        if (widgets::button("Ask"))
            dialog::open("Sure?");
        widgets::text(name.empty() ? "no name" : name.c_str());
        render::groupbox::end();
        first_asked += dialog::confirm("Sure?", "In the first.", "Yes");
        window::end();
    };

    std::vector<unsigned char> alone;
    {
        testing::t_app app(+main_window);
        testing::t_app& second = app.window("Settings##of the app");
        report("", !app.is_open("Settings##of the app") && !second.has("Wifi") && !second.click("Wifi") && went_wrong.find("isn't open") != std::string::npos, "a window that isn't open can't be used");
        went_wrong.clear();
        alone = app.picture();
        app.click("Settings");
        report("", app.is_open("Settings##of the app") && second.has("Wifi") && !app.has("Wifi") && !second.has("Wifi too"), "another window opens and has a ui of its own");
        std::string title;
        t_vec2 size;
        second.use([&] { title = variables::title.name, size = platform::display_size(); });
        report("", title == "Settings" && size.x == 400.f && size.y == 500.f, "with its own title and size");

        second.click("Wifi");
        const bool shows = app.on("Wifi too");
        app.click("Wifi too");
        report("", shows && !wifi && !second.on("Wifi"), "a click in one shows in the other, both ways");
        second.fill("Name", "Ada");
        app.type("x");
        report("", name == "Ada" && app.has("Ada"), "what's typed goes to the one that has the focus");

        second.click("Ask");
        const bool blocked = !second.click("Wifi");
        app.click("Wifi too");
        const bool free = wifi;
        app.click("Wifi too");
        second.click({ "Yes", e_role::button });
        report("", blocked && free && second_asked == 1 && first_asked == 0, "a dialog is in its own window, the other one can still be used");
        went_wrong.clear();

        second.click("Say it");
        report("", second.has("Said here") && !app.has("Said here") && app.has("Said elsewhere") && !second.has("Said elsewhere"), "a message shows in the window it's said in, one from another thread in the first");
        second.show("Last one");
        app.click("Settings");
        report("", second.find("Wifi")->state & accessibility::state_hidden, "opening it again leaves it as it is");

        app.wait(31.0); // the messages are gone
        second.use([] {
            variables::config::ints["other"] = 1;
            style::set_scale(2.f);
        });
        app.wait(0.5);
        float large = 0.f, normal = 0.f, scale = 0.f;
        second.use([&] { large = style::titlebar::height, scale = style::scale; });
        app.use([&] { normal = style::titlebar::height; });
        report("", scale == 2.f && large == normal * 2.f && platform::display_size().x > 0.f, "each has its own scale");
        name.clear();
        app.hover("Settings");
        app.use([] { mouse_to(t_vec2(-FLT_MAX, -FLT_MAX)); });
        app.wait(0.5);
        report("", app.picture() == alone, "and the first one looks like it did before there was another");
        second.use([] { style::set_scale(1.f); });
        second.click("Light");
        std::string theme;
        app.use([&] { theme = style::themes::active.name; });
        report("", theme == style::themes::light.name && variables::config::ints.find("other") == variables::config::ints.end(), "the theme is the app's, for all of its windows");
        app.click("Preview");
        testing::t_app& shown = app.window("Preview");
        float height = 0.f;
        std::string shown_theme;
        shown.use([&] {
            shown_theme = style::themes::active.name;
            height = style::titlebar::height;
            style::titlebar::height = 30.f;
            style::set_scale(2.f);
        });
        app.use([&] { style::themes::set(style::themes::dark, true); });
        app.wait(0.5);
        float shown_height = 0.f;
        shown.use([&] { shown_theme += style::themes::active.name, shown_height = style::titlebar::height; });
        app.use([&] { theme = style::themes::active.name, normal = style::titlebar::height; });
        report("", shown_theme == "graphitegraphite" && theme == "dark" && height == normal && shown_height == 60.f && shown.has("Like this"), "but a window can have a look of its own");
        shown.click("Close");
        app.click("Preview");
        shown.use([&] { shown_height = style::titlebar::height; });
        report("", shown_height == normal, "a new one each time it's opened");
        shown.click("Close");

        second.click("Remembered");
        second.click("About");
        testing::t_app& third = app.window("About");
        report("", app.is_open("About") && third.has("Version 2") && third.click("Close") && !app.is_open("About") && app.is_open("Settings##of the app"), "one can open another, and its button closes it");
        second.click("About");
        app.click("Close them");
        report("", !app.is_open("Settings##of the app") && !app.is_open("About") && !second.has("Wifi"), "the app can close them");
        app.click("Settings");
        report("", second.has("Wifi") && !(second.find("Wifi")->state & accessibility::state_hidden) && second.on("Remembered"), "opened again it starts at the top, but knows the app's settings");

        testing::t_app another(+main_window);
        report("", !another.is_open("Settings##of the app") && another.picture() == alone, "another ui has none of them");
        another.click("Settings");
        another.window("Settings##of the app").click("Close");
        report("", !another.is_open("Settings##of the app") && app.is_open("Settings##of the app") && went_wrong.empty(), "and its own");
    } // both end with a window that's still open

    testing::on_broken = nullptr;
    accessibility::reduced_motion = accessibility::follow_system;
    accessibility::listen(false);
}

static void whose_drawing() { // accessibility::watcher, that's how tools::open() knows what something is drawn with
    struct t_part { int node; const t_drawlist* list; int from; };
    static std::vector<t_part> parts;
    static bool on;
    static int picked;
    static float amount, color[4];
    static std::string text, area;
    static std::vector<widgets::t_file> files;
    on = true, picked = 1, amount = 0.5f, text = "text", area = "more\nof\nit", files = { a_picture(), { .name = "notes.txt" } };
    static const t_color colors[] = { t_color(255, 0, 0), t_color(0, 0, 255) };
    memcpy(color, &colors[1], sizeof(color));
    const t_ui items = [] {
        static const char* const names[] = { "one", "two", "three" };
        parts.clear();
        render::groupbox::area(t_rect(t_vec2(0.f, 0.f), ui::size));
        render::groupbox::begin("Box", "", render::groupbox::fullscreen);
        widgets::button("Button");
        widgets::checkbox("Checkbox", &on);
        widgets::toggle("Toggle", &on);
        widgets::slider_float("Slider", &amount, 0.f, 1.f);
        widgets::text_box("Text box", &text);
        widgets::text_area("Text area", &area, 2);
        widgets::combo("Combo", &picked, names, count(names));
        widgets::segmented("Side", &picked, names, count(names));
        widgets::underline_tabs("Tabs", &picked, names, count(names));
        widgets::swatches("Swatches", color, colors, count(colors));
        widgets::card([] { widgets::text("on a card"); });
        widgets::picture(a_picture(), { 60.f, 40.f });
        widgets::attachments("Files", &files);
        widgets::attachment(files.front(), { .sent = 0.5f });
        widgets::markdown("Text", "# Title\n\nA line.\n\n> A quote.");
        render::groupbox::end();
    };
    accessibility::watched = true;
    frame(items);
    accessibility::watcher = [](int index, const accessibility::t_node&) { parts.push_back({ index, core::drawlist(), core::drawlist()->vertices.size() }); };
    frame(items);
    frame(items);
    accessibility::watcher = nullptr;

    const accessibility::t_tree& tree = accessibility::tree();
    std::vector<int> drawn(tree.count);
    int elsewhere = 0;
    for (size_t i = 0; i < parts.size(); i++) {
        const auto next = std::find_if(parts.begin() + i + 1, parts.end(), [&](const t_part& part) { return part.list == parts[i].list; });
        t_rect rect = tree.nodes[parts[i].node].rect;
        rect.expand(16.f); // the glow around a toggle, the line in front of a quote
        for (int v = parts[i].from; v < (next == parts.end() ? parts[i].list->vertices.size() : next->from); v++) {
            const t_vec2 at = parts[i].list->vertices[v].pos;
            const bool inside = at.x >= rect.min.x && at.x <= rect.max.x && at.y >= rect.min.y && at.y <= rect.max.y;
            if (!inside && elsewhere++ == 0)
                printf("     %s at %.1f %.1f is outside of %.1f %.1f %.1f %.1f\n", tree.nodes[parts[i].node].name.c_str(), at.x, at.y, rect.min.x, rect.min.y, rect.max.x, rect.max.y);
            drawn[parts[i].node]++;
        }
    }
    std::string nothing;
    for (int i = 0; i < tree.count; i++)
        if (drawn[i] == 0)
            nothing += " " + std::string(tree.nodes[i].name.empty() ? "?" : tree.nodes[i].name);
    report("", parts.size() > 20 && elsewhere == 0, "what's drawn is told apart: " + std::to_string(parts.size()) + " pieces, each inside of what it's of");
    report("", nothing == " celosUI Files it.png, Remove it.png notes.txt, Remove notes.txt Text", "all have a part of it but what only holds others:" + nothing);
    accessibility::watched = false;
    frame(items);
    report("", accessibility::tree().count == 0, "there's no tree when nobody needs it");
}

static void made_by_an_app() { // widgets::custom(), beside what examples/own_widgets/ tests
    static float turned, up;
    static int pressed, shown_pressed;
    static t_rect frame_of, rect_of;
    static bool seen;
    static float room;
    turned = 150.f, up = 0.5f, pressed = shown_pressed = 0;
    const t_ui items = [] {
        widgets::t_custom w = widgets::custom("Knob", { .size = { 50.f, 40.f }, .about = { .max = 100.f } });
        w.slide(&turned, widgets::slide_turn);
        frame_of = w.frame, rect_of = w.rect;
        w = widgets::custom("Upright", { .size = { 20.f, 100.f }, .about = { .min = 0.f, .max = 1.f }, .label = false });
        w.slide(&up, widgets::slide_up);
        pressed += w.pressed;
        shown_pressed += widgets::custom("Shows", { .size = { 20.f, 20.f }, .shows_only = true }).pressed;
        const float left = core::available().x;
        room = left - widgets::custom("##to the right", { .size = { -1.f, 20.f } }).frame.width();
        core::set_cursor(t_vec2(0.f, 5000.f));
        seen = widgets::custom("Out of view").visible;
    };
    style::set_scale(2.f);
    frame(items);
    const bool scaled = frame_of.width() == 100.f && frame_of.height() == 80.f && rect_of.width() > 100.f;
    const float room_scaled = room;
    style::set_scale(1.f);
    frame(items);
    report("", scaled && frame_of.width() == 50.f && !seen, "a widget of an app's own is scaled, has its label and isn't drawn out of view");
    report("", room == 1.f && room_scaled == 2.f, "its size can be what it leaves free, also when that's one pixel");
    click(frame_of.center(), items);
    const bool left_alone = turned == 150.f;
    input::add_mouse_button(input::left, true);
    frame(items);
    mouse_to(frame_of.center() + t_vec2(0.f, 75.f));
    frame(items);
    input::add_mouse_button(input::left, false);
    frame(items);
    report("", left_alone && fabsf(turned - 50.f) < 0.01f, "a knob outside of its range stays there until it's turned, 75 pixels are half of it");
    const float top = rect_of.max.y + style::general::spacing.y;
    click(t_vec2(rect_of.min.x + 10.f, top + 25.f), items);
    report("", fabsf(up - 0.75f) < 0.011f && pressed == 1, "an upright one goes to where the mouse is");
    click(t_vec2(rect_of.min.x + 10.f, top + 100.f + style::general::spacing.y + 10.f), items);
    report("", shown_pressed == 0, "one that only shows something can't be clicked");
}

static void old_names() { // code written with Dear ImGui's draws the same, see old_names.h
    printf("old names\n");
    const std::vector<unsigned char> now = picture([] {
        t_drawlist* const list = core::drawlist();
        t_rect r(t_vec2(40, 40), t_vec2(200, 120));
        list->fill_rect(r.min, r.max, t_color(255, 80, 40), 12.f, corners::top);
        r.expand(-10.f);
        r.move(t_vec2(20, 0));
        r.add(t_vec2(260, 60));
        r.clip(t_rect(0, 0, 250, 300));
        list->rect(r.min, r.max, rgba(0, 200, 255, 255), 8.f, 2.f);
        list->line(r.bottom_left(), r.top_right(), white, 3.f);
        list->circle(r.center(), r.height() * 0.5f, t_color::hsv(0.3f, 1.f, 1.f), 1.5f);
        const t_vec2 points[] = { { 300, 40 }, { 360, 60 }, { 340, 120 } };
        list->polyline(points, 3, white, 2.f, true);
        list->text(r.min, t_color(1.f, 1.f, 1.f, r.contains(t_vec2(100, 100)) ? 0.5f : 1.f), "Text");
    });
    const std::vector<unsigned char> before = picture([] {
        ImDrawList* const list = core::drawlist();
        ImRect r(ImVec2(40, 40), ImVec2(200, 120));
        list->AddRectFilled(r.Min, r.Max, ImColor(255, 80, 40), 12.f, ImDrawFlags_RoundCornersTop);
        r.Expand(-10.f);
        r.Translate(ImVec2(20, 0));
        r.Add(ImVec2(260, 60));
        r.ClipWith(ImRect(0, 0, 250, 300));
        list->AddRect(r.Min, r.Max, IM_COL32(0, 200, 255, 255), 8.f, 0, 2.f);
        list->AddLine(r.GetBL(), r.GetTR(), IM_COL32_WHITE, 3.f);
        list->AddCircle(r.GetCenter(), r.GetHeight() * 0.5f, ImColor::HSV(0.3f, 1.f, 1.f), 0, 1.5f);
        list->PathLineTo({ 300, 40 });
        list->PathLineTo({ 360, 60 });
        list->PathLineTo({ 340, 120 });
        list->PathStroke(IM_COL32_WHITE, ImDrawFlags_Closed, 2.f);
        ImColor color(1.f, 1.f, 1.f);
        color.Value.w = r.Contains(ImVec2(100, 100)) ? 0.5f : 1.f;
        list->AddText(r.Min, color, "Text");
    });
    report("", !now.empty() && now == before, "it's the same picture as with the new ones");
}

static void round_shapes() { // the shader's are where triangles would be, see t_drawlist::round()
    printf("round shapes\n");
    static bool triangles;
    const auto shapes = [](bool with_triangles) {
        triangles = with_triangles;
        return picture([] {
            t_drawlist* const list = core::drawlist();
            list->fill_rect(t_vec2(0, 0), ui::size, rgba(0, 0, 0, 255));
            for (int corners = 1; corners <= corners::all; corners++) {
                const t_vec2 at((float)(corners % 8) * 60.f + 10.f, (float)(corners / 8) * 120.f + 10.3f), to = at + t_vec2(50.f, 40.f), down(0.f, 50.f), half(0.5f, 0.5f);
                if (triangles) {
                    list->path_rect(at, to, 14.f, corners);
                    list->fill_path(white);
                    list->path_rect(at + down + half, to + down - half, 9.f, corners);
                    list->stroke(white, 2.f, true);
                }
                else {
                    list->fill_rect(at, to, white, 14.f, corners);
                    list->rect(at + down, to + down, white, 9.f, 2.f, corners);
                }
            }
            list->fill_circle(t_vec2(100, 300), 30.f, white, triangles ? 128 : 0);
            list->circle(t_vec2(200, 300), 30.f, white, 3.f, triangles ? 128 : 0);
        });
    };
    const std::vector<unsigned char> now = shapes(false), before = shapes(true);
    int most = 0;
    for (size_t i = 0; i < now.size(); i++)
        most = larger(most, abs(now[i] - before[i]));
    report("", !now.empty() && now.size() == before.size() && most < 90, "they cover the same pixels, but for how much of an edge: " + std::to_string(most) + " of 255");
}

static void sizes_nobody_tries() {
    printf("sizes nobody tries\n");
    int added = 0;
    bool fine = true;
    const auto draw = [&](const auto& shape) { // true when what it adds can be drawn
        frame([&] {
            t_drawlist* const list = core::drawlist();
            const int before = list->vertices.size();
            shape(list);
            added = list->vertices.size() - before;
            fine = true;
            for (int i = before; i < list->vertices.size(); i++)
                fine &= std::isfinite(list->vertices[i].pos.x) && std::isfinite(list->vertices[i].pos.y);
            for (const t_draw& d : list->draws)
                for (unsigned int i = 0; i < d.count; i++)
                    fine &= (int)(d.vertex + list->indices[(int)(d.index + i)]) < list->vertices.size();
        });
        return fine;
    };
    const auto arc = [&](float radius, float length) {
        return draw([&](t_drawlist* list) {
            list->path_arc(t_vec2(300, 200), radius, 1.f, 1.f + length);
            list->stroke(white, 3.f);
        });
    };
    report("", arc(150.f, 0.f), "a large ring with nothing of it filled");
    report("", arc(150.f, 1e-6f) && added < 300, "with nearly nothing, that doesn't take more than others: " + std::to_string(added) + " vertices");
    report("", arc(150.f, 1e5f) && added < 1000, "one that goes around thousands of times");
    report("", draw([](t_drawlist* list) { list->fill_circle(t_vec2(), 1e9f, white, 0); list->path_arc(t_vec2(), 1e9f, 0.f, 1.f); list->stroke(white); }), "a circle of a billion pixels");
    report("", draw([](t_drawlist* list) { list->rect(t_vec2(), t_vec2(10, 10), white, 1e20f, 1e20f); }), "an outline as thick as anything");

    static std::vector<t_vec2> points;
    for (const int count : { 16384, 32767, 32768, 100000 }) { // a line of one point more than indices reach is in two parts
        points.clear();
        for (int i = 0; i < count; i++)
            points.push_back(t_vec2((float)i * 600.f / (float)count, 200.f + 100.f * sinf((float)i * 20.f / (float)count)));
        bool all = true;
        for (const float thickness : { 1.f, 1.5f })
            for (const bool closed : { false, true }) {
                all &= draw([&](t_drawlist* list) { list->polyline(points.data(), count, white, thickness, closed); });
                all &= added >= count * (thickness == 1.f ? 2 : 4);
            }
        report("", all, "a line with " + std::to_string(count) + " points");
    }
    static int count;
    const auto line_of = [](int with) { // the same line, however many points it has
        count = with;
        return picture([] {
            std::vector<t_vec2> line;
            for (int i = 0; i < count; i++)
                line.push_back(t_vec2(20.f + (float)i * 500.f / (float)(count - 1), 100.f));
            core::drawlist()->polyline(line.data(), count, white, 3.f);
        });
    };
    report("", line_of(40000) == line_of(400), "it's the same picture as with a few");
    report("", draw([](t_drawlist* list) {
        std::vector<t_vec2> round;
        for (int i = 0; i < 70000; i++)
            round.push_back(t_vec2(300.f + 100.f * cosf((float)i * pi / 35000.f), 200.f + 100.f * sinf((float)i * pi / 35000.f)));
        list->fill_polygon(round.data(), (int)round.size(), white);
    }) && added > 1000 && added < 65536, "a shape with 70000 points");

    report("", draw([](t_drawlist* list) {
        const std::string_view nothing;
        list->text(t_vec2(10, 10), white, nothing.data(), nothing.data() + nothing.size());
        render::text::draw(list, t_vec2(10, 10), white, nothing.data(), nothing.data() + nothing.size());
    }) && added == 0 && core::font()->measure(nullptr, nullptr, 0.f).x == 0.f, "a text that isn't there");

    // looking for what changed never ended with these, and neither did the squares of a checkerboard
    static float far_away;
    for (const float size : { 1e10f, 1e20f, FLT_MAX }) {
        far_away = size;
        const std::vector<unsigned char> seen = picture([] { core::drawlist()->fill_rect(t_vec2(-far_away, -far_away), t_vec2(far_away, far_away), rgba(255, 0, 0, 255)); });
        draw([](t_drawlist* list) { render::checkered(list, t_rect(-far_away, -far_away, far_away, far_away), rgba(255, 0, 0, 100), 7.f); });
        report("", added > 1000 && added < 80000, "a checkerboard as large as " + std::to_string(size).substr(0, 5) + "... only has the squares that show: " + std::to_string(added / 4));
        report("", is(seen, 5, 5, t_vec4(1.f, 0.f, 0.f, 1.f)) && is(seen, 500, 500, t_vec4(1.f, 0.f, 0.f, 1.f)), "a rect like that fills the window");
    }
    report("", picture([] { render::checkered(core::drawlist(), t_rect(-700.f, -280.f, 2100.f, 1400.f), rgba(255, 0, 0, 100), 7.f); }) ==
        picture([] { render::checkered(core::drawlist(), t_rect(-14.f, -14.f, 1400.f, 1400.f), rgba(255, 0, 0, 100), 7.f); }), "they're where they were with the others");
}

int main(int argc, char** argv) {
    const bool from_the_right = argc > 1 && std::string_view(argv[1]) == "--from-the-right";
    initialize::context();
    add_early();
    if (!platform::create_offscreen(ui::size))
        return 1;
    initialize::fonts();
    ui::fixed_step = 1.f / 60.f;
    input::add_focus(true);
    ui::right_to_left = from_the_right;
    frame([] {});

    wheel_backlog();
    wheel_to_side();
    pointing();
    same_label();
    same_title();
    slider_out_of_range();
    late_font();
    titles();
    picker_keyboard();
    scale_round_trip();
    scrolled_at_another_scale();
    picked_row_contrast();
    layout_rules();
    cells();
    lists_in_columns();
    measuring();
    keyboard();
    paging();
    long_lists();
    very_long_lists();
    names();
    text();
    find_shader();
    shader_parameters();
    parameters_by_name();
    theme_shaders();
    between_pixels();
    own_colors();
    shader_outside();
    if (!from_the_right) { // what's in a picture or a shader isn't mirrored
        shader_pictures();
        shader_on_text();
    }
    shader_fills();
    customizing();
    strengths();
    theme_files();
    typing();
    fonts();
    menus();
    places();
    dialogs();
    tips_and_toasts();
    suggesting();
    completing();
    small_ones();
    snap_preview();
    accessible();
    long_text();
    growing();
#ifndef _WIN32
    messages();
#endif
    line_breaks();
#ifdef WITH_WORDS
    words();
#endif
    preferences();
    idling();
#ifdef CELOSUI_SHADER_RELOAD
    shader_sources();
#endif
    shader_reload();
    states();
    in_parts();
    tested();
    if (!from_the_right)
        ::from_the_right();
    several_windows();
    whose_drawing();
    made_by_an_app();
    old_names();
    round_shapes();
    sizes_nobody_tries();
    lost_device();
    masks();
    on_their_way();
    if (!from_the_right) {
        changed_images();
        loading_images();
    }
    drawing(argc > 1 && !from_the_right ? argv[1] : nullptr);
    many_effects();
#ifdef WITH_SCRIPTS
    scripts();
#endif
    emoji(); // last, the rest is with plain ones

    printf("%d broken\n", broken);
    platform::destroy();
    initialize::destroy();
    return broken ? 1 : 0;
}
