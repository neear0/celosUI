#include <ui/testing/testing.h>
#include <algorithm>
#include <cstring>
#include <filesystem>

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

// how it looks

namespace themes = style::themes;

static int theme_wanted = 0; // what somebody picked in the app

static void themed_window() {
    in_window([] {
        const char* const names[] = { "Dark", "Light" };
        if (widgets::segmented("Theme", &theme_wanted, names, 2))
            themes::set(theme_wanted ? themes::light : themes::dark);
        if (widgets::button("Tools"))
            tools::open();
        widgets::text("Some text");
    });
}

static void look() {
    const themes::t_theme dark = themes::dark, light = themes::light;
    t_page app(themed_window);
    app.click("Tools");
    testing::t_app& tools = app.tools;
    tools.click({ "Look", accessibility::e_role::tab });
    const auto in_app = [&](const char* name) {
        std::string value;
        app.use([&] { value = themes::value(themes::chosen(), name); });
        return value;
    };
    const auto search = [&](const char* text) { tools.fill("Search", text); };

    check(tools.value("Theme") == "dark" && tools.value("background") == "#0C0C0CB4" && tools.has("0 changed") && tools.disabled("0 changed"), "the theme of the app's window shows");
    search("glow button");
    check(tools.has("button.glow") && tools.has({ "button.glow_size", accessibility::e_role::slider }) && !tools.has("tab.glow") && !tools.has("button.text"), "values are found by their names");
    search("#dc4646");
    const bool none = tools.has("There's nothing by that name");
    search("#DC4646");
    check(none && tools.has("toast.error") && tools.has("fold.failed") && !tools.has("toast.info"), "and by their color");

    search("button.");
    tools.set("button.glow_size", 12);
    float size = 0.f, own_size = 0.f;
    app.use([&] { size = themes::active.button.glow_size; });
    tools.use([&] { own_size = themes::active.button.glow_size; });
    check(size == 12.f && own_size == 8.f && in_app("button.glow_size") == "12" && tools.has("1 changed"), "a slider changes it in the app, right away, and not in the tools");
    tools.fill({ "button.glow_size", accessibility::e_role::number }, "40");
    tools.press(keys::enter);
    check(in_app("button.glow_size") == "40" && tools.value({ "button.glow_size", accessibility::e_role::slider }) == "", "a number can be more than the slider goes to");

    tools.fill("button.fill.idle", "accent alpha 0.3");
    const std::string right = in_app("button.fill.idle");
    tools.type(" mix");
    const std::string wrong = tools.value("button.fill.idle"), still = in_app("button.fill.idle");
    tools.click({ "Look", accessibility::e_role::tab });
    check(right == "accent alpha 0.3" && wrong == "accent alpha 0.3 mix" && still == right && tools.value("button.fill.idle") == right, "a color is typed the way it is in a file, what isn't one yet changes nothing");
    tools.fill("button.fill.hovered", "acc");
    tools.press(keys::enter);
    tools.type("alpha 0.5");
    check(in_app("button.fill.hovered") == "accent alpha 0.5", "names are completed");

    tools.click("Pick button.text");
    const bool all_there = tools.has("on_accent") && tools.has("Opacity");
    tools.click({ "accent", accessibility::e_role::choice });
    const bool follows = in_app("button.text") == "accent" && tools.on("accent");
    tools.set("Opacity", 40);
    const bool covers = in_app("button.text") == "accent alpha 0.4";
    tools.click({ "text", accessibility::e_role::choice });
    const bool kept = in_app("button.text") == "text alpha 0.4";
    tools.set("Hue", 50);
    const accessibility::t_node* const shade = tools.find("Saturation and brightness");
    if (check(shade, "there's a square to pick from"))
        tools.click(shade->rect.center());
    const std::string own = in_app("button.text");
    tools.press(keys::escape);
    check(all_there && follows && covers && kept && own.size() == 9 && own[0] == '#', "one of the theme's colors can be picked, how much it covers, and any other");

    check(tools.has("4 changed"), "it says how many are different");
    search("");
    tools.click("4 changed");
    const bool only = tools.has("button.fill.idle") && tools.has("button.glow_size") && !tools.has("background");
    tools.click("Put button.fill.idle back");
    check(only && in_app("button.fill.idle") == "idle mix panel 0.25" && !tools.has("button.fill.idle") && tools.has("3 changed"), "they can be looked at alone, and be put back one by one");

    app.click("Light");
    app.show(3);
    const bool other = tools.value("Theme") == "light" && tools.has("0 changed");
    app.click("Dark");
    app.show(3);
    check(other && tools.value("Theme") == "dark" && tools.has("3 changed") && in_app("button.glow_size") == "40", "changes stay when the app goes to another theme and back");
    tools.click("Copy as text");
    std::string text, error;
    tools.use([&] { text = platform::clipboard(); });
    themes::t_theme read = dark;
    check(text.starts_with("name = dark\nbase = dark\n") && std::count(text.begin(), text.end(), '\n') == 5 && themes::read(read, text, &error) && read.button.glow_size == 40.f, "all of it is a theme's file");
    tools.click("Put all back");
    app.use([&] { text = themes::write(themes::chosen(), dark); });
    check(text == "name = dark\nbase = dark\n" && tools.has("0 changed") && themes::write(themes::dark, dark) == text, "all of them can be put back");

    // the accent is the one the user picked, until the theme has one
    app.use([] { style::general::main_color = t_color(0, 200, 100); });
    app.show(3);
    search("accent");
    const bool users = tools.value("accent").empty();
    tools.fill("accent", "#FF8000");
    t_color accent, after;
    app.use([&] { accent = style::general::main_color; });
    tools.click("Put accent back");
    app.use([&] { after = style::general::main_color; });
    check(users && packed(accent) == rgba(255, 128, 0) && packed(after) == rgba(0, 200, 100) && in_app("accent") == "#00000000", "the user's accent comes back");

    // where it is
    search("");
    app.use([&] { text = themes::value(themes::active, "text"); });
    accessibility::reduced_motion = accessibility::off;
    tools.hover("Where text is");
    tools.use([] { input::add_mouse_button(input::left, true); });
    int lit = 0, unlit = 0, switched = 0;
    std::string last = text;
    for (int i = 0; i < 60; i++) {
        app.show(1);
        const std::string now = in_app("text");
        lit += now == "#FF00FF";
        unlit += now == text;
        switched += now != last;
        last = now;
    }
    tools.use([] { input::add_mouse_button(input::left, false); });
    app.show(2);
    check(lit > 20 && unlit > 20 && lit + unlit == 60 && switched >= 2 && switched <= 4 && in_app("text") == text && tools.has("0 changed"), "a name that's held down makes it blink where it is, not too fast");
    accessibility::reduced_motion = accessibility::on;

    tools.click("colors");
    tools.click("font");
    tools.click({ "font.code", accessibility::e_role::combo });
    tools.click({ "default", accessibility::e_role::option });
    const bool other_font = in_app("font.code") == "default 14" || in_app("font.code") == "default";
    tools.fill("font.code, size", "18");
    tools.press(keys::enter);
    check(other_font && in_app("font.code") == "default 18", "a font is picked by its name, and how large it is");
    tools.click("font");
    tools.click("size");
    tools.fill("size.padding, up and down", "3");
    tools.press(keys::enter);
    check(in_app("size.padding") == "10 3", "a size with two numbers has two");

    // to a file
    const std::filesystem::path path = std::filesystem::temp_directory_path() / "celosui_tools.theme";
    const std::u8string full = path.u8string();
    const std::string file(full.begin(), full.end());
    std::filesystem::remove(path);
    tools.click("Save");
    tools.fill("Name", "Mine");
    const bool named = tools.value("File") == "Mine.theme";
    tools.fill("File", file);
    tools.click({ "Save", accessibility::e_role::button });
    themes::t_theme saved = dark;
    check(named && tools.has("Saved as " + file) && themes::load(file, saved, &error) && saved.name == "Mine" && saved.sizes.padding_y == 3.f && saved.fonts.code.name == "default", ("it's saved as a file " + error).c_str());
    app.use([&] { themes::watch(file); });
    app.show(3);
    const bool watched = tools.value("Theme") == "Mine" && tools.has("0 changed");
    tools.fill("size.padding, sideways", "4");
    tools.click("Save");
    check(watched && themes::load(file, saved, &error) && saved.sizes.padding_x == 4.f, "one the app watches is saved right where it is");
    app.use([] { themes::watch(""); });
    std::filesystem::remove(path);

    tools.click("Close");
    app.click("Tools");
    check(tools.has("Theme") && tools.value("Theme") == "Mine", "opened again it's where it was");
    themes::dark = dark;
    themes::light = light;
}

int main(int argc, char** argv) {
    from_the_right = argc > 1 && !strcmp(argv[1], "--from-the-right");
    if (!testing::start({ 800.f, 600.f }))
        return 1;
    costs();
    look();
    return testing::finish();
}
