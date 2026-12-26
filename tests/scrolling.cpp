#include <ui/testing/testing.h>
#include <cstring>

// scrolling with a wheel, and with the fingers on a touchpad: how far it goes, what it is that scrolls and what stops it. that a wheel
// comes in at all is in checks.cpp, and that a touchpad does in window.cpp

using namespace celosia;
using testing::check;

static bool from_the_right = false;

struct t_seen { // of an area, in the last frame
    t_rect rect;
    double at = 0.0, most = 0.0; // so far down it is
    float notch = 0.f; // so far one goes
};
static t_seen outer, inner;
static bool rested = false;

static t_seen seen() {
    const core::t_surface& s = *core::surface();
    return { core::in_window(s.hover_rect), s.scroll, s.scroll_max, 5.f * core::font_size() * style::general::scroll_multiplier };
}

static void rows(int count) {
    for (int i = 0; i < count; i++)
        widgets::text(("Row " + std::to_string(i)).c_str());
}

static int rows_above = 10, rows_inside = 30, rows_below = 200;
static bool in_popup = false, open_now = false;

static void areas() { // one inside another
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    if (widgets::button("Open") || std::exchange(open_now, false))
        menu::open("over");
    scroll_area::begin("outer", t_vec2(400.f, 400.f));
    outer = seen();
    rows(rows_above);
    if (rows_inside > 0) {
        scroll_area::begin("inner", t_vec2(300.f, 150.f));
        inner = seen();
        rows(rows_inside);
        scroll_area::end();
    }
    rows(rows_below);
    scroll_area::end();
    in_popup = menu::begin("over");
    if (in_popup) {
        menu::item("Nothing");
        menu::end();
    }
    window::end();
    rested = ui::idle();
}

struct t_page : testing::t_app {
    t_page(void (*page)() = areas) : t_app(page) {
        use([] { ui::right_to_left = from_the_right; });
        settle();
    }
    void mouse(t_vec2 pos) {
        use([pos] { input::add_mouse_pos(pos); });
        frames(2);
    }
    void fingers(float notches, float to_side = 0.f, int count = 1) { // in one frame, or as much in each of several
        for (int i = 0; i < count; i++) {
            use([&] { input::add_fingers(notches, to_side); });
            frames(1);
        }
    }
    void lift(float speed = 0.f, float to_side = 0.f) {
        use([&] { input::add_fingers_up(speed, to_side); });
        frames(1);
    }
    void wheel(float notches) {
        use([&] { input::add_wheel(notches); });
        frames(1);
    }
    int until_it_rests() { // frames
        for (int i = 0; i < 1000; i++) {
            frames(1);
            if (rested)
                return i;
        }
        return 1000;
    }
};

static bool about(double a, double b, double by = 1.0) { return fabs(a - b) <= by; }
static std::string text(const char* what, double was, double wanted) { return std::string(what) + ": " + std::to_string(was) + ", " + std::to_string(wanted) + " expected"; }

static void with_the_fingers() {
    rows_inside = 0;
    t_page app;
    app.mouse(outer.rect.center());
    app.fingers(-0.25f);
    app.frames(1); // seen() is from before the content was moved
    check(outer.at == std::floor(0.25 * outer.notch + 0.5), text("it's as far as the fingers went in the frame they did", outer.at, 0.25 * outer.notch).c_str());
    const double before = outer.at;
    app.fingers(-0.003f, 0.f, 100);
    app.frames(1);
    check(about(outer.at - before, 0.3 * outer.notch), text("many small steps are as far as a large one", outer.at - before, 0.3 * outer.notch).c_str());
    app.fingers(0.3f + 0.25f);
    app.frames(1);
    check(outer.at == 0.0, text("and back", outer.at, 0.0).c_str());
    app.wheel(-1.f);
    app.frames(1);
    const double first = outer.at;
    app.settle();
    check(first > 0.0 && first < outer.at * 0.7 && about(outer.at, outer.notch), text("a wheel's step is eased", outer.at, outer.notch).c_str());
    app.wheel(-1.f);
    app.fingers(-0.5f);
    app.settle();
    check(about(outer.at, outer.notch * 2.5), text("the fingers go on while one is", outer.at, outer.notch * 2.5).c_str());
}

static void pushed() {
    rows_inside = 0;
    t_page app;
    app.mouse(outer.rect.center());
    app.fingers(-0.1f, 0.f, 5);
    app.frames(1);
    const double before = outer.at;
    app.lift(-10.f);
    double last = before, step = 1000.0;
    bool slower = true;
    for (int i = 0; i < 30; i++) {
        app.frames(1);
        slower &= outer.at - last <= step + 1.0 && outer.at > last;
        step = outer.at - last, last = outer.at;
    }
    const int frames = app.until_it_rests();
    const double wanted = 10.0 / style::general::scroll_friction * outer.notch;
    check(slower && frames < 60 && about(outer.at - before, wanted, wanted * 0.02), text("what's pushed goes on by itself and gets slower", outer.at - before, wanted).c_str());
    app.fingers(-0.01f, 0.f, 5);
    app.frames(1);
    const double there = outer.at;
    app.lift(-0.5f);
    app.settle();
    check(outer.at == there, "with fingers that hardly moved it stays where it is");

    const auto push = [&] {
        app.fingers(5.f, 0.f, 20);
        app.lift(-20.f);
        app.frames(5);
    };
    const auto stays = [&] { // after what was just done
        app.frames(3);
        const double at = outer.at;
        app.frames(20);
        return at > outer.notch * 0.3 && at < outer.notch * 4.0 && outer.at == at;
    };
    push();
    app.use([] { input::add_mouse_button(input::left, true); });
    check(stays(), "a click stops it");
    app.use([] { input::add_mouse_button(input::left, false); });
    push();
    app.use([] { input::add_key(keys::shift, true), input::add_key(keys::shift, false); });
    check(stays(), "and a key");
    push();
    app.fingers(-0.001f);
    check(stays(), "and the fingers when they're back");
    push();
    const double here = outer.at;
    app.wheel(1.f);
    app.settle();
    check(outer.at < here, "with a wheel it goes where that says");

    push();
    app.mouse(outer.rect.max + t_vec2(100.f, 50.f));
    const double away = outer.at;
    app.frames(20);
    check(outer.at > away + outer.notch, "it goes on while the mouse is somewhere else");

    app.mouse(outer.rect.center());
    push();
    open_now = true;
    app.frames(1);
    const bool rests = stays();
    app.fingers(-0.1f, 0.f, 5);
    app.frames(1);
    const double under = outer.at;
    app.fingers(-0.1f, 0.f, 5);
    check(in_popup && rests && outer.at == under, "a popup that the app opens stops it, and what's under that stays where it is");
    app.press("Escape");

    app.use([] { accessibility::reduced_motion = accessibility::on; });
    app.mouse(outer.rect.center());
    push();
    check(outer.at == 0.0, "for somebody who wants less motion it doesn't");
    app.use([] { accessibility::reduced_motion = accessibility::off; style::general::scroll_friction = 1000.f; });
    push();
    app.settle();
    check(outer.at < outer.notch * 0.1, "a theme or the app can have it stop at once");
    app.use([] { style::general::scroll_friction = 4.f; });
}

static void at_the_end() {
    rows_inside = 0;
    t_page app;
    app.mouse(outer.rect.center());
    app.fingers(-1000.f);
    app.fingers(0.5f);
    app.lift(-200.f);
    const int frames = app.until_it_rests();
    check(outer.at == outer.most && frames < 12, ("at the end it stops, and rests after " + std::to_string(frames) + " frames").c_str());
    app.fingers(-3.f); // further than it goes
    app.fingers(0.1f);
    app.frames(1);
    check(about(outer.most - outer.at, 0.1 * outer.notch), text("back from there it moves at once", outer.most - outer.at, 0.1 * outer.notch).c_str());
}

static void one_in_another() {
    rows_above = 10, rows_inside = 30;
    t_page app;
    const float inner_top = inner.rect.min.y;
    app.mouse(t_vec2(inner.rect.center().x, inner_top - 20.f));
    app.fingers(-0.1f, 0.f, 5);
    app.frames(1);
    const bool under = inner.rect.contains(t_vec2(inner.rect.center().x, inner_top - 20.f));
    app.fingers(-0.02f, 0.f, 5);
    app.frames(1);
    check(under && inner.at == 0.0 && about(outer.at, 0.6 * outer.notch), "an area that comes by under the mouse doesn't take what's being scrolled");
    app.wait(0.7);
    app.fingers(-0.1f);
    app.frames(1);
    check(about(inner.at, 0.1 * outer.notch), "after a pause it's the one that's scrolled");
    const double before = outer.at;
    app.fingers(-100.f);
    app.fingers(-0.3f, 0.f, 10);
    app.frames(1);
    check(inner.at == inner.most && outer.at == before, "once that's at its end the one around it stays, for as long as it goes on");
    app.wait(0.7);
    app.fingers(-0.1f);
    app.frames(1);
    check(about(outer.at - before, 0.1 * outer.notch), "after a pause that one goes on, there's nowhere for the other one to go");
    app.fingers(0.1f);
    app.frames(1);
    check(outer.at == before && inner.at == inner.most, "back as well while it's the same");
    app.wait(0.7);
    app.fingers(0.1f);
    app.frames(1);
    check(outer.at == before && inner.at < inner.most, "and up the inner one can go again");
    app.wait(0.7);
    app.fingers(100.f);
    app.mouse(t_vec2(from_the_right ? outer.rect.min.x + 15.f : outer.rect.max.x - 15.f, inner.rect.center().y)); // next to it
    const double at = outer.at;
    app.fingers(-0.1f);
    app.frames(1);
    check(outer.at > at, "a mouse that's moved somewhere else scrolls what's there right away");

    rows_above = 0;
    app.settle();
    app.mouse(inner.rect.center());
    app.fingers(100.f);
    app.wait(0.7);
    app.fingers(-0.1f, 0.f, 5);
    app.lift(-10.f);
    app.frames(3);
    const double down = inner.at, around = outer.at;
    rows_inside = 0;
    app.settle();
    check(down > 0.5 * outer.notch && outer.at == around, "when what was pushed is gone the one around it doesn't go on instead");

    app.click("Open");
    check(in_popup, "a popup is open");
    const double behind = outer.at;
    app.mouse(outer.rect.center());
    app.fingers(-0.5f);
    app.frames(1);
    check(outer.at == behind, "nothing behind one scrolls");
}

static void wheels_and_fingers() { // where only a number says what it was
    static float notches = 0.f, to_side = 0.f;
    static bool exact = false;
    t_page app([] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        if (input::wheel() != 0.f || input::wheel_to_side() != 0.f)
            notches = input::wheel(), to_side = input::wheel_to_side(), exact = input::wheel_is_exact();
        window::end();
    });
    const auto was = [&](float amount, float wanted, bool of_fingers) {
        app.use([&] { input::add_wheel_or_fingers(amount, 0.f, 0.5f); });
        app.frames(1);
        return about(notches, wanted, 0.0001) && exact == of_fingers;
    };
    check(was(1.f, 1.f, false) && was(-3.f, -3.f, false), "whole notches are a wheel's");
    check(was(-0.125f, -0.125f, false) && was(0.1f, 0.1f, false) && was(1.f / 12.f, 1.f / 12.f, false) && was(0.25f, 0.25f, false), "and the usual parts of one are a fine wheel's");
    check(was(7.f / 120.f, 3.5f / 120.f, true) && was(-0.4242f, -0.2121f, true), "others are a touchpad's");
    check(was(-1.f, -0.5f, true), "also a whole one right after");
    app.wait(1.0);
    check(was(-1.f, -1.f, false), "later it's a wheel's again");
    app.use([] { input::add_fingers(-0.1f, 0.02f); });
    app.frames(1);
    const bool down = notches == -0.1f && to_side == 0.f;
    app.wait(1.0);
    app.use([] { input::add_fingers(-0.02f, 0.1f); });
    app.frames(1);
    const bool side = notches == 0.f && to_side == (from_the_right ? -0.1f : 0.1f);
    app.wait(1.0);
    app.use([] { input::add_fingers(-0.1f, 0.09f); });
    app.frames(1);
    check(down && side && notches == -0.1f && fabsf(to_side) == 0.09f, "fingers go one way when they hardly go the other one, and both when they do");
}

static void in_a_list() { // that stays at its end
    static int count = 100;
    static t_seen list;
    t_page app([] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        scroll_area::begin("messages", t_vec2(400.f, 400.f));
        list = seen();
        widgets::list("rows", count, [](int i) { widgets::text(("Message " + std::to_string(i)).c_str()); }, { .follow = true });
        scroll_area::end();
        window::end();
        rested = ui::idle();
    });
    app.mouse(list.rect.center());
    app.fingers(-1000.f);
    app.settle();
    count += 10;
    app.settle();
    check(list.at == list.most, "a list that's at its end stays there when rows come");
    app.fingers(0.002f, 0.f, 50); // a third of a pixel in each
    app.frames(1);
    check(about(list.most - list.at, 0.1 * list.notch, 1.5), text("fingers that go up slowly take it away from there", list.most - list.at, 0.1 * list.notch).c_str());
    const double at = list.at;
    count += 10;
    app.settle();
    check(list.at == at, "it stays where they left it");
    app.fingers(-0.5f, 0.f, 20);
    app.settle();
    count += 10;
    app.settle();
    check(list.at == list.most, "and follows again once they're back at the end");
}

struct t_thing { std::string name; int size; };

static void in_a_table() {
    static std::vector<t_thing> things;
    for (int i = 0; i < 1000; i++)
        things.push_back({ "Thing " + std::to_string(i), i });
    t_page app([] {
        window::begin("page", t_vec2(0.f, 0.f), ui::size);
        widgets::table("Things", things, {
            { "Name", &t_thing::name, { .width = layout::fixed(400.f), .key = true } },
            { "Size", &t_thing::size, { .width = layout::fixed(400.f) } },
            { "Again", &t_thing::name, { .width = layout::fixed(400.f) } },
        }, { .height = 400.f });
        window::end();
        rested = ui::idle();
    });
    const auto place = [&](const char* name, accessibility::e_role role) {
        const accessibility::t_node* const node = app.find(testing::t_what(name, role));
        return node ? node->rect.min : t_vec2(-1000.f, -1000.f);
    };
    const auto left = [&] { return place("Thing 5", accessibility::e_role::cell); }; // where the first column begins
    app.hover("Thing 5");
    const t_vec2 start = left();
    float notch = 0.f;
    app.use([&] { notch = 5.f * core::font_size() * style::general::scroll_multiplier; });
    const float way = from_the_right ? -1.f : 1.f;
    app.fingers(0.f, -0.5f * way);
    app.frames(2);
    const t_vec2 side = left();
    check(about(start.x - side.x, 0.5f * notch * way) && side.y == start.y, text("a table goes to the side with the fingers", start.x - side.x, 0.5f * notch * way).c_str());
    const auto name = [&] { return place("Size", accessibility::e_role::column).x; };
    const float between = name() - side.x;
    bool together = true;
    for (int i = 0; i < 5; i++) {
        app.fingers(0.f, 0.05f * way);
        together &= name() - left().x == between;
    }
    check(together && left().x != side.x, "the names of its columns go along in the same frame");
    app.fingers(0.f, 0.5f * way);
    app.lift(0.f, -10.f * way);
    app.frames(2);
    const float then = left().x;
    app.mouse(t_vec2(0.f, 0.f));
    app.settle();
    const float there = left().x;
    check(fabsf(then - there) > notch, "and goes on there after a push, also while the mouse is somewhere else");
    app.mouse(app.find(testing::t_what("Size", accessibility::e_role::column))->rect.center());
    app.fingers(0.f, 0.1f * way);
    app.frames(2);
    check(about(left().x - there, 0.1f * notch * way), "over the names the fingers move it as well");
    app.mouse(t_vec2(0.f, 0.f)); // nothing lights up under it
    app.settle();
    app.lift(0.f, 200.f * way);
    const int frames = app.until_it_rests();
    check(left().x == start.x && frames < 12, ("at its side it stops, and rests after " + std::to_string(frames) + " frames").c_str());
}

// the scrollbar

static struct t_bar {
    t_rect area;
    double at = 0.0, most = 0.0;
    int clicks = 0;
    bool wide = false; // what's in it goes up to the bar
} bar;

static void one_area() {
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    scroll_area::begin("area", t_vec2(200.f, 160.f));
    bar.area = core::in_window(core::surface()->rect());
    bar.at = core::surface()->scroll, bar.most = core::surface()->scroll_max;
    if (bar.wide) {
        for (int i = 0; i < 30; i++)
            bar.clicks += widgets::button(("Button " + std::to_string(i)).c_str(), t_vec2(-FLT_MIN, 0.f));
    }
    else
        rows(60);
    scroll_area::end();
    window::end();
}

static void by_the_bar() {
    bar = {};
    t_page app(one_area);
    const auto from_edge = [](float in, float y) { return t_vec2(from_the_right ? bar.area.min.x + in : bar.area.max.x - in, bar.area.min.y + y); };
    const auto button = [&](bool down) {
        app.use([&] { input::add_mouse_button(input::left, down); });
        app.frames(1);
    };
    const auto drag = [&](float in, float from, float to) {
        app.mouse(from_edge(in, from));
        button(true);
        app.mouse(from_edge(in, (from + to) * 0.5f));
        app.mouse(from_edge(in, to));
        button(false);
        app.settle();
        return bar.at;
    };
    const auto top = [&] {
        app.mouse(from_edge(100.f, 80.f));
        app.wheel(1000.f);
        app.settle();
    };
    const double on_it = drag(2.f, 5.f, 45.f);
    check(on_it > bar.most * 0.2 && on_it < bar.most * 0.4, "the scrollbar takes it along");
    top();
    check(bar.at == 0.0, "and the wheel goes back up");
    for (const float in : { 0.5f, 3.5f, 6.f, 11.f }) {
        const double there = drag(in, 5.f, 45.f);
        check(there == on_it, ("also " + std::to_string(in) + " pixels from the edge, that's " + std::to_string(there) + " and " + std::to_string(on_it)).c_str());
        top();
    }
    check(drag(30.f, 5.f, 45.f) == 0.0, "not where the text is");
    for (const float in : { 2.f, 8.f }) { // a click next to its grab
        app.mouse(from_edge(in, 80.f));
        app.use([] { input::add_mouse_button(input::left, true), input::add_mouse_button(input::left, false); });
        app.settle();
        check(fabs(bar.at - bar.most * 0.5) < bar.most * 0.02, "a short click goes there");
        top();
    }
    bar.wide = true;
    app.settle();
    drag(8.f, 5.f, 6.f);
    check(bar.clicks == 1 && bar.at == 0.0, "a button next to it is one up to its end");
    check(drag(3.f, 5.f, 45.f) > bar.most * 0.2, "and the scrollbar is one still");
}

int main(int argc, char** argv) {
    from_the_right = argc > 1 && !strcmp(argv[1], "--from-the-right");
    if (!testing::start({ 800.f, 600.f }))
        return 1;
    accessibility::reduced_motion = accessibility::off; // a wheel's steps are eased
    with_the_fingers();
    pushed();
    at_the_end();
    one_in_another();
    wheels_and_fingers();
    in_a_list();
    in_a_table();
    by_the_bar();
    return testing::finish();
}
