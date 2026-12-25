#include <ui/testing/testing.h>
#include <cstring>

// the tools' window (tools::open()), about an app that does what they have to find out

using namespace celosia;
using testing::check;

static bool from_the_right = false;

struct t_page : testing::t_app {
    void (*const page)();
    testing::t_app& tools;
    explicit t_page(void (*page)()) : t_app(page), page(page), tools(window(tools::title)) {
        use([] { ui::right_to_left = from_the_right; });
        settle();
    }
    void show(int frames) { // drawn as well, the others only build them
        for (; frames > 0; frames--)
            use([this] {
                ui::render(page);
                windows::step();
            });
    }
};

template<class T> static void in_window(const T& items) {
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    render::background();
    scroll_area::begin("all", core::available());
    items();
    scroll_area::end();
    window::end();
}

// what frames cost

static bool spins = false, blinks = false;

static void another() {
    in_window([] {
        if (widgets::button("Tools about this one"))
            tools::open();
        if (widgets::button("Close it"))
            platform::close();
    });
}

static void app_window() {
    in_window([] {
        if (blinks && core::frame() % 2)
            core::drawlist()->fill_rect(t_vec2(700.f, 500.f), t_vec2(720.f, 520.f), white);
        if (widgets::button("Tools"))
            tools::open();
        if (widgets::button("Another window"))
            windows::open("Another##of the app", { 300.f, 200.f }, another);
        if (spins)
            widgets::spinner("Working");
        widgets::text("That's all");
    });
}

static void costs() {
    t_page app(app_window);
    app.use([] { style::window::background = style::window::blur; }); // the other one moves
    bool counts = true;
    app.use([&] { counts = core::costs::counting; });
    check(!counts && !app.is_open(tools::title), "nothing is counted until somebody wants to know");
#ifdef CELOSUI_DEBUG
    app.press(tools::key);
    const bool opened = app.is_open(tools::title);
    app.press(tools::key);
    check(opened && !app.is_open(tools::title), "f12 opens and closes the tools in a debug build");
#endif

    app.click("Tools");
    app.show(70);
    check(app.is_open(tools::title) && app.tools.has("At rest") && app.tools.has("Nothing, it waits until something comes in"), "an app at rest is");
    std::string look, own_look;
    app.use([&] { look = style::themes::active.name; });
    app.tools.use([&] { own_look = style::themes::active.name; });
    check(look == "dark" && own_look == "graphite", "the tools' look is their own");

    accessibility::reduced_motion = accessibility::off;
    accessibility::listen(false); // the names have to be found without it
    spins = true;
    app.show(150);
    accessibility::listen(true);
    app.show(1);
    const std::string spinner = "Working, a progress bar, 60 a second";
    check(app.tools.has("60 frames a second") && app.tools.has(spinner) && !app.tools.has("At rest"), "something that spins is why it doesn't rest");
    std::vector<core::costs::t_frame> frames;
    app.use([&] { frames = core::costs::frames(); });
    bool small = frames.size() > 100, measured = small;
    for (size_t i = frames.size() - 50; small && i < frames.size(); i++) {
        small = frames[i].drawn && !frames[i].parts.whole && frames[i].pixels > 0 && frames[i].pixels < 3000;
        measured &= frames[i].build > 0.f && frames[i].compare > 0.f && frames[i].draw > 0.f && frames[i].draws > 0;
    }
    check(small && measured, "only that is drawn again, which takes a while");

    const accessibility::t_node* graph = nullptr;
    app.tools.use([&] {
        for (const accessibility::t_node& node : accessibility::tree().nodes)
            if (!graph && node.role == accessibility::e_role::image && node.name.starts_with("The processor, "))
                graph = &node;
    });
    check(graph != nullptr, "there's a graph of them");
    if (graph) {
        const t_rect at = graph->rect;
        const auto columns = [&] { return app.tools.has("this one, middle, worst"); };
        const bool before = columns();
        app.tools.use([&] { input::add_mouse_pos(at.center()); });
        app.show(3);
        const bool under = columns();
        app.tools.click(at.center());
        app.tools.use([&] { input::add_mouse_pos(t_vec2(-1.f, -1.f)); });
        app.show(20);
        const bool picked = columns();
        app.tools.click(at.center());
        app.tools.use([&] { input::add_mouse_pos(t_vec2(-1.f, -1.f)); });
        app.show(3);
        check(!before && under && picked && !columns(), "one of them can be looked at with the mouse, a click keeps it");
    }

    app.tools.click("Copy as text");
    std::string text;
    app.use([&] { text = platform::clipboard(); });
    check(text.find("frames built") != text.npos && text.find("Building") != text.npos && text.find("kept awake by Working, a progress bar: 60 a second") != text.npos, "all of it can be copied");

    spins = false;
    blinks = true;
    app.show(150);
    check(app.tools.has("something that isn't a widget, 60 a second"), "so is what the app draws itself");
    blinks = false;
    app.use([] { style::window::background = style::window::shader; });
    app.show(150);
    check(app.tools.has("background, a shader that moves, 15 a second"), "and a shader");
    app.use([] { style::window::background = style::window::blur; });
    accessibility::reduced_motion = accessibility::on;
    app.show(70);
    check(app.tools.has("At rest"), "it rests again without them");

    app.click("Another window");
    testing::t_app& other = app.window("Another##of the app");
    other.click("Tools about this one");
    app.show(3);
    std::string title;
    app.tools.use([&] { title = variables::title.name + variables::title.accent; });
    app.use([&] { counts = core::costs::counting; });
    bool counts_there = false;
    other.use([&] { counts_there = core::costs::counting; });
    check(title == "Tools Another" && counts_there && !counts, "they can be about another window of the app");
    other.click("Close it");
    app.settle();
    check(!app.is_open(tools::title), "and close along with it");

    app.click("Tools");
    app.tools.click("Close");
    app.use([&] { counts = core::costs::counting; });
    check(!counts && !platform::measure_gpu && !app.is_open(tools::title), "once they're closed nothing is counted anymore");
}

int main(int argc, char** argv) {
    from_the_right = argc > 1 && !strcmp(argv[1], "--from-the-right");
    if (!testing::start({ 800.f, 600.f }))
        return 1;
    costs();
    return testing::finish();
}
