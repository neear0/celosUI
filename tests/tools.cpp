#include <ui/testing/testing.h>
#include <shaders/changed.h>
#include <shaders/ticking.h>
#include <shaders/tried.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>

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
    app.tools.click({ "Costs", accessibility::e_role::tab });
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

// its shaders

static bool every_frame = false, ticks = false;
static t_texture photo = nullptr;

static void shaded_window() {
    if (every_frame)
        style::fills::button = shaders::tried{ .tint = t_color(255, 255, 0) };
    in_window([] {
        if (widgets::button("Tools"))
            tools::open();
        effects::draw(core::drawlist(), t_vec2(100.f, 200.f), t_vec2(200.f, 300.f), shaders::tried{ .amount = 1.f }, { .color = t_color(200, 100, 0) });
        for (const float x : { 300.f, 420.f })
            effects::draw(core::drawlist(), t_vec2(x, 200.f), t_vec2(x + 100.f, 300.f), shaders::tried{ .tint = t_color(0, 255, 0) });
        if (ticks)
            effects::draw(core::drawlist(), t_vec2(100.f, 400.f), t_vec2(200.f, 500.f), shaders::ticking{ .photo = photo });
    });
}

static void shaded() {
    t_page app(shaded_window);
    app.use([] {
        style::window::background = style::window::blur;
        style::general::main_color = t_color(255, 0, 0);
    });
    const auto shows = [&](float x, float y, t_rgba color) { // in the app, about
        const std::vector<unsigned char> pixels = app.picture();
        const size_t at = ((size_t)y * 800 + (size_t)(from_the_right ? 799.f - x : x)) * 4;
        bool same = at + 3 < pixels.size();
        for (int i = 0; same && i < 3; i++)
            same = abs((int)pixels[at + i] - (int)(color >> i * 8 & 0xFF)) <= 4;
        return same;
    };
    app.click("Tools");
    testing::t_app& tools = app.tools;
    tools.click({ "Shaders", accessibility::e_role::tab });
    app.show(20);
    const auto groups = [&] { // the rows of shaders, with what's said about them
        std::vector<std::string> out;
        tools.use([&] {
            for (const accessibility::t_node& node : std::span(accessibility::tree().nodes).first(accessibility::tree().count))
                if (node.role == accessibility::e_role::button && effects::find(node.name))
                    out.push_back(node.name + ": " + node.help);
        });
        return out;
    };
    std::vector<std::string> all = groups();
#ifdef CELOSUI_SHADER_RELOAD // a release build doesn't know where they're from
    check(all.size() == 2 && all[0].starts_with("tried: tools.cpp, line ") && all[0].ends_with(", once") && all[1].starts_with("tried: tools.cpp, line ") && all[1].ends_with(", 2 times") && all[0] != all[1], "the page has the app's shaders by where they get their parameters");
#else
    check(all.size() == 1 && all[0] == "tried: 3 times", "the page has the app's shaders");
#endif
    check(tools.value("tint") == "accent" && tools.value({ "amount", accessibility::e_role::number }) == "1" && tools.value("two, y") == "1" && tools.value("four") == "0 0 1 1" && tools.value({ "steps", accessibility::e_role::number }) == "4" && !tools.on("turned"),
        "and what the app gives them");

    const bool before = shows(150.f, 250.f, rgba(255, 0, 0));
    tools.set({ "amount", accessibility::e_role::number }, 0.5);
    const bool darker = shows(150.f, 250.f, rgba(128, 0, 0));
    tools.fill("tint", "#0000FF");
    check(before && darker && shows(150.f, 250.f, rgba(0, 0, 128)), "another value shows in the app right away");
#ifdef CELOSUI_SHADER_RELOAD
    check(shows(350.f, 250.f, rgba(0, 128, 0)) && shows(470.f, 250.f, rgba(0, 128, 0)), "but not in the ones from another line of code");
#endif
    tools.fill("tint", "#0000F");
    const bool kept = shows(150.f, 250.f, rgba(0, 0, 128));
    tools.fill("tint", "text");
    const bool white = shows(150.f, 250.f, rgba(128, 128, 128));
    tools.click("Pick tint");
    tools.click({ "own", accessibility::e_role::choice });
    app.show(3);
    const bool its_own = tools.value("tint") == "own" && shows(150.f, 250.f, rgba(100, 50, 0));
    tools.click({ "accent", accessibility::e_role::choice });
    tools.press(keys::escape);
    check(kept && white && its_own && tools.value("tint") == "accent" && shows(150.f, 250.f, rgba(128, 0, 0)), "a color can be one of the theme's or what's there without the shader, typed or picked");
    tools.fill("two, x", "0.5");
    tools.press(keys::enter);
    tools.fill({ "steps", accessibility::e_role::number }, "8");
    tools.press(keys::enter);
    check(shows(150.f, 205.f, rgba(128, 255, 204)), "so can the other kinds");
    std::string code;
    tools.click("Copy as code");
    tools.use([&] { code = platform::clipboard(); });
#ifdef CELOSUI_SHADER_RELOAD
    check(code == "shaders::tried{ .two = t_vec2(0.5f, 1.f), .steps = 8 }", "what they are now can be copied as code");
#endif
    tools.click("turned");
    tools.fill("four", "0 1 1 1");
    check(shows(150.f, 250.f, rgba(0, 255, 255)), "one after the other");

    tools.click("Close");
    app.show(3);
    const bool stays = shows(150.f, 250.f, rgba(0, 255, 255));
    app.click("Tools");
    app.show(20);
    tools.click("Put turned back");
    const bool one = shows(150.f, 250.f, rgba(128, 0, 0));
    tools.click("Put all back");
    check(stays && one && shows(150.f, 250.f, rgba(255, 0, 0)) && shows(150.f, 205.f, rgba(0, 255, 102)) && !effects::instead, "they stay when the tools are closed, and can be put back");

    // where it is
    tools.hover("Where it is");
    tools.use([] { input::add_mouse_button(input::left, true); });
    app.show(3);
    const bool marked = !shows(150.f, 250.f, rgba(255, 0, 0)) && !shows(150.f, 205.f, rgba(0, 255, 102)) && shows(250.f, 250.f, rgba(12, 12, 12));
    tools.use([] { input::add_mouse_button(input::left, false); });
    app.show(3);
    check(marked && shows(150.f, 250.f, rgba(255, 0, 0)), "holding a button down shows where in the app it is");

    // on all widgets of a kind
    const accessibility::t_node* const button = app.find("Tools");
    const t_vec2 place = button ? button->rect.min + t_vec2(6.f, 14.f) : t_vec2();
    const float at = from_the_right ? 799.f - place.x : place.x; // it's in the window already
    const style::themes::t_theme dark = style::themes::dark; // the tools change it
    tools.click({ "fill.button", accessibility::e_role::combo });
    tools.click({ "tried", accessibility::e_role::option });
    app.show(20);
    const bool filled = shows(at, place.y, rgba(128, 0, 0));
    all = groups();
    check(filled && !all.empty() && all.back() == "tried: the theme's fill.button, once", "one of the app's shaders can be put on all buttons");
    tools.click({ "tried", accessibility::e_role::button }); // closes the first one, there's another amount in it
    tools.click({ "fill.button", accessibility::e_role::combo });
    tools.click({ "changed", accessibility::e_role::option });
    app.show(20);
    tools.click({ "changed", accessibility::e_role::button });
    tools.set({ "amount", accessibility::e_role::number }, 0.25);
    app.show(3);
    std::string in_theme;
    app.use([&] { in_theme = style::themes::write(style::themes::chosen(), dark); });
    tools.click("Copy as code");
    tools.use([&] { code = platform::clipboard(); });
    check(shows(at, place.y, rgba(64, 0, 0)) && in_theme.ends_with("fill.button = changed\nfill.button.amount = 0.25\n") && code == "style::fills::button = shaders::changed{ .amount = 0.25f };", "it's in the theme then, with what's changed of it");
    tools.click({ "Look", accessibility::e_role::tab });
    tools.fill("Search", "fill.button");
    const bool on_look = tools.value({ "fill.button", accessibility::e_role::combo }) == "changed" && tools.has("1 changed");
    tools.click("Copy as text");
    tools.use([&] { code = platform::clipboard(); });
    tools.click("Put fill.button back");
    const bool off = tools.value({ "fill.button", accessibility::e_role::combo }) == "no shader" && tools.has("0 changed");
    tools.fill("Search", "");
    tools.click({ "Shaders", accessibility::e_role::tab });
    app.show(20);
    check(on_look && code == in_theme && off, "and on its page, to save and to put back");
    check(!shows(at, place.y, rgba(64, 0, 0)) && tools.value({ "fill.button", accessibility::e_role::combo }) == "no shader", "and off them");
    every_frame = true;
    app.show(20);
    check(tools.disabled({ "fill.button", accessibility::e_role::combo }) && tools.value({ "fill.button", accessibility::e_role::combo }) == "tried", "unless the app does that itself in every frame");
    every_frame = false;
    app.show(20);
    check(!tools.disabled({ "fill.button", accessibility::e_role::combo }) && tools.value({ "fill.button", accessibility::e_role::combo }) == "tried", "and not only once");
    app.use([] { style::fills::button = {}; });
    app.show(20);

    // one with a picture that moves
    const t_rgba pixel = rgba(255, 255, 0);
    app.use([&] { photo = platform::create_texture((const unsigned char*)&pixel, 1, 1); });
    ticks = true;
    app.show(20);
    accessibility::reduced_motion = accessibility::off;
    double seconds[3] = {};
    const auto time = [&](double* out) { app.use([&] { *out = effects::time; }); };
    time(&seconds[0]);
    app.show(30);
    time(&seconds[1]);
    tools.set({ "time", accessibility::e_role::number }, 0);
    time(&seconds[2]);
    app.show(30);
    double still = 0.0;
    time(&still);
    check(fabs(seconds[1] - seconds[0] - 0.5) < 0.04 && still == seconds[2], "the time of what moves can stand still");
    tools.click({ "Costs", accessibility::e_role::tab });
    app.show(30);
    time(&still);
    bool watched = true;
    app.use([&] { watched = effects::watch != nullptr; });
    check(still > seconds[2] + 0.4 && !watched, "and goes on when the page is left");
    accessibility::reduced_motion = accessibility::on;
    ticks = false;
    app.use([] { platform::destroy_texture(photo); });
}

#ifdef CELOSUI_SHADER_RELOAD
static void changed_window() {
    in_window([] {
        if (widgets::button("Tools"))
            tools::open();
        effects::draw(core::drawlist(), t_vec2(100.f, 200.f), t_vec2(200.f, 300.f), shaders::changed{ .amount = 0.5f });
    });
}

static void changing_shaders() { // while the page shows them
    t_page app(changed_window);
    app.click("Tools");
    testing::t_app& tools = app.tools;
    tools.click({ "Shaders", accessibility::e_role::tab });
    app.show(20);
    const auto save = [](const char* parameters, const char* body) { std::ofstream(CHANGED_SHADER) << parameters << "float4 effect_main(float2 uv, float2 pixel) { " << body << " }\n"; };
    const auto shows = [&](t_rgba color) { // in the app, once it was looked at the file
        for (int tries = 0; tries < 200; tries++) {
            app.show(5);
            const std::vector<unsigned char> pixels = app.picture();
            const size_t at = ((size_t)250 * 800 + (from_the_right ? 649 : 150)) * 4;
            bool same = at + 3 < pixels.size();
            for (int i = 0; same && i < 3; i++)
                same = abs((int)pixels[at + i] - (int)(color >> i * 8 & 0xFF)) <= 4;
            if (same)
                return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        return false;
    };
    check(tools.value({ "amount", accessibility::e_role::number }) == "0.5" && !tools.has("added") && shows(rgba(128, 0, 0)), "a shader has the parameters it was built with");
    save("parameter(color, added, float4(0.0, 1.0, 0.0, 1.0)) // what's new\nparameter(float, amount, 1.0)\n", "return float4(amount, added.gb, 1.0);");
    check(shows(rgba(128, 255, 0)) && tools.value("added") == "#00FF00" && tools.value({ "amount", accessibility::e_role::number }) == "0.5", "one that's written while the app runs shows on the page");
    tools.fill("added", "#0000FF");
    std::string code;
    tools.click("Copy as code");
    tools.use([&] { code = platform::clipboard(); });
    check(shows(rgba(128, 0, 255)) && code == "shaders::changed{ .added = t_color(0, 0, 255), .amount = 0.5f }", "and can be tried and copied like the others");
    save("parameter(float, amount, 1.0)\nparameter(bool, dim, true)\nparameter(color, added, float4(0.0, 0.0, 0.0, 1.0))\n", "return float4(amount * (dim ? 0.5 : 1.0), added.gb, 1.0);");
    check(shows(rgba(64, 0, 255)) && tools.on("dim") && tools.value("added") == "#0000FF", "what was tried stays when it's saved again");

    save("parameter(float, amount, 1.0)\n\n", "return float4(amnt, 0.0, 0.0, 1.0);");
    for (int tries = 0; tries < 200 && !tools.has("A mistake in line 3"); tries++) {
        app.show(5);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    check(tools.has("A mistake in line 3") && tools.has({ "changed.hlsl", accessibility::e_role::group }) && tools.has("Mistake\nfloat4 effect_main(float2 uv, float2 pixel) { return float4(amnt, 0.0, 0.0, 1.0); }") && shows(rgba(64, 0, 255)),
        "a mistake is on the page, with the lines around it");
    save("parameter(float, amount, 1.0) // up to 2\n", "return float4(amount, 0.0, 0.0, 1.0);");
    check(shows(rgba(128, 0, 0)) && !tools.has("A mistake in line 3") && !tools.has("added"), "until it's right");
}
#endif

// what each thing is

static bool wifi = true;
static int fruit = 1, presses = 0, tried = 0, line_of_wifi = 0;
static float hovered = 0.f; // the app's own thing
static bool twice = false;

static void pointed_window() {
    tried += core::trial; // these frames nobody sees
    in_window([] {
        if (widgets::button("Tools"))
            tools::open();
        widgets::toggle("Wifi", &wifi), line_of_wifi = __LINE__;
        const char* const names[] = { "apple", "pear", "plum" };
        widgets::combo("Fruit", &fruit, names, 3);
        const widgets::t_custom own = widgets::custom("Own one", { .size = { 30.f, 30.f } });
        hovered = own.hovered;
        presses += own.pressed;
        if (own.visible)
            own.drawlist->fill_rect(own.frame.min, own.frame.max, style::tones::accent, (float)style::general::rounding);
        widgets::custom("##nameless", { .size = { 30.f, 30.f } });
        for (int i = 0; i < (twice ? 2 : 1); i++)
            widgets::button("Save");
        render::groupbox::area(t_rect(400.f, 0.f, 780.f, 300.f)); // next to the others
        render::groupbox::begin("Box", "what it's for");
        widgets::text("In it");
        render::groupbox::end();
        core::layout(t_vec2(10.f, 900.f));
        widgets::button("Far away");
    });
}

static void pointed() {
    t_page app(pointed_window);
    app.use([] { style::window::background = style::window::blur; }); // the other one moves
    testing::t_app& tools = app.tools;
    const auto on_button = [](const char* name) { return testing::t_what(name, accessibility::e_role::button); };
    const auto row = [](const char* name) { return testing::t_what(name, accessibility::e_role::option); };
    const auto shown = [&](const char* name) { return tools.has({ name, accessibility::e_role::heading }); };
    const auto points = [&] {
        bool on = false;
        app.use([&] { on = input::pointing.on; });
        return on;
    };
    const auto middle = [&](const char* name) { // of one of the app's, in its window
        const accessibility::t_node* const node = app.find(name);
        return node ? node->rect.center() : t_vec2(-1.f, -1.f);
    };

    app.click("Tools");
    app.show(3);
    check(tools.has(row("Wifi")) && tools.has(row("Own one")) && tools.has(row("In it")) && tools.has(row("Far away")), "everything in the window is in a list");

    // pointing at it
    tools.click("Point at it");
    const t_vec2 own = middle("Own one");
    app.use([&] { input::add_mouse_pos(own); });
    app.show(2);
    const bool over = hovered > 0.f;
    app.click(own);
    app.show(40);
    check(!over && presses == 0 && shown("Own one") && tools.on(row("Own one")) && !points(), "a click while pointing picks what's there, and nothing in the app gets it");
    app.click("Own one");
    check(presses == 1 && shown("Own one"), "the next one is the app's again");
    tools.click("Point at it");
    app.wheel("Own one", -2.f);
    const bool scrolled = (app.find("Tools")->state & accessibility::state_hidden) != 0;
    app.wheel("Own one", 20.f);
    const bool still = points();
    app.press(keys::escape);
    check(scrolled && still && !points() && !(app.find("Tools")->state & accessibility::state_hidden), "the wheel scrolls meanwhile, escape ends it");
    tools.click("Point at it");
    tools.press(keys::escape);
    check(!points(), "in the tools' window too");
    app.use(tools::point);
    const bool again = points();
    app.click(middle("Own one"), input::right);
    check(again && !points() && presses == 1, "and so does the right button");

    // what it is
    tools.click(row("Wifi"));
    const accessibility::t_node* const wifi_node = app.find("Wifi");
    const t_vec2 size = wifi_node ? wifi_node->rect.size() : t_vec2();
    check(shown("Wifi") && tools.has("size: " + std::to_string((int)rounded(size.x)) + " \xC3\x97 " + std::to_string((int)rounded(size.y))) && tools.has("state: on") && tools.has({ "celosUI", accessibility::e_role::link }), "it says what it is, and what it's in");
    check(tools.has("toggle.track_on") && tools.has("toggle.text") && tools.has("toggle.width") && tools.has("accent") && !tools.has("toggle.track.idle") && !tools.has("button.text") && !tools.has("combo.text"), "and which values it's drawn with");
    app.click("Wifi");
    app.show(5);
    tools.settle();
    check(tools.has("state: off, has the keyboard") && tools.has("toggle.track.idle") && !tools.has("toggle.track_on"), "others when it's off");
    tools.fill("toggle.text", "#FF0000");
    t_color text;
    app.use([&] { text = themes::active.toggle.text; });
    check(packed(text) == rgba(255, 0, 0), "its values can be changed right there");
    tools.click("Put toggle.text back");
    app.click("Wifi");
    app.show(5);
    tools.settle();
    const testing::t_what fill = { "fill.accent", accessibility::e_role::combo };
    const bool none = tools.value(fill) == "no shader" && !tools.has("More of fill");
    tools.click(fill);
    tools.click(row("tried"));
    app.show(3);
    tools.settle();
    bool filled = false;
    app.use([&] { filled = style::fills::accent && themes::value(themes::chosen(), "fill.accent") == "tried"; });
    check(none && filled && tools.value(fill) == "tried" && tools.has("shader: tried"), "one of the app's shaders too");
    tools.click("Put fill.accent back");
    app.click("Wifi");
    app.show(5);
    tools.settle();
    check(!tools.has(fill) && !tools.has("shader: tried"), "where it's drawn with one");
    tools.click("More of toggle");
    check(tools.has("toggle.glow_size"), "the ones it only uses at other times are there too");
    tools.click(row("Own one"));
    check(tools.has("accent") && tools.has("size.rounding") && !tools.has("size.frame_padding"), "an app's own widget has values as well");
    tools.click(row("Box"));
    check(tools.has("about: what it's for") && tools.has("groupbox.fill") && !tools.has("toggle.text"), "and what others are in");
    tools.click({ "celosUI", accessibility::e_role::link });
    check(shown("celosUI") && tools.has("It's what everything is in"), "a click on what it's in goes there");
    tools.click(row("button"));
    const std::string repeated = "One before it has the same label, so this one can't be used. \"Save##2\" is another one that shows the same text.";
    const bool nameless = tools.has("A screen reader can't say what it is. accessibility::name(\"...\") after it gives it a name, a tooltip does too.");
    tools.click(row("Save"));
    const bool alone = !tools.has(repeated);
    twice = true;
    app.show(3);
    app.use(tools::point);
    app.click(middle("Save") + t_vec2(0.f, 40.f));
    app.show(40);
    check(nameless && alone && shown("Save") && tools.has(repeated), "it says when something has no name, or the same as another one");
    twice = false;
    app.show(3);
    check(tools.has("It isn't in the window right now."), "and when it's gone");

    // the list
    tools.fill("Search", "TOG");
    const bool found = tools.has(row("Wifi")) && !tools.has(row("Own one"));
    tools.fill("Search", "own butt");
    check(found && tools.has(row("Own one")) && !tools.has(row("Wifi")) && !tools.has(row("Save")), "it can be searched, also for what kind of thing it is");
    tools.fill("Search", "nothing like it");
    check(tools.has("There's nothing like that in the window"), "or for nothing");
    app.use(tools::point);
    app.click(middle("Wifi"));
    app.show(40);
    check(shown("Wifi") && tools.on(row("Wifi")) && tools.value("Search").empty(), "what's picked in the app is there anyway");
    tools.click(row("Far away"));
    const accessibility::t_node* const far_away = app.find("Far away");
    check(far_away && !(far_away->state & accessibility::state_hidden) && !tools.has("state: out of view") && shown("Far away"), "one that's out of view is scrolled to");
    tools.click(row("Tools"));

    // where it is
    const auto pixel = [&](t_vec2 at) { // in the app
        const std::vector<unsigned char> pixels = app.picture();
        const size_t from = ((size_t)at.y * 800 + (size_t)at.x) * 4;
        return from + 3 < pixels.size() ? rgba(pixels[from], pixels[from + 1], pixels[from + 2]) : 0;
    };
    const t_rgba pink = rgba(255, 0, 255);
    app.show(70); // what was picked is marked for a second
    const accessibility::t_node* const own_node = app.find("Own one");
    const t_vec2 side = !own_node ? t_vec2() : t_vec2(from_the_right ? own_node->rect.max.x - 1.f : own_node->rect.min.x, own_node->rect.center().y); // at the window's edge, so the line is on it
    const bool plain = pixel(side) != pink;
    tools.hover(row("Own one"));
    app.show(2);
    const bool marked = pixel(side) == pink;
    tools.hover("Search");
    app.show(2);
    check(plain && marked && pixel(side) != pink, "the one the mouse is on in the list is marked in the app");

    // popups
    app.click("Fruit");
    app.show(2);
    app.use(tools::point);
    app.click(middle("plum"));
    app.show(5);
    tools.settle();
    check(shown("plum") && tools.has({ "Fruit", accessibility::e_role::link }) && tools.has("combo.row.idle") && app.has({ "plum", accessibility::e_role::option }) && fruit == 1, "what's in a popup can be looked at without closing it");
    app.press(keys::escape);

    // nothing of it stays
    const auto state_of_app = [&] {
        std::string out;
        app.use([&] { out = themes::write(themes::chosen(), themes::dark) + std::to_string(packed(style::general::main_color)) + std::to_string(style::general::spacing.y) + std::to_string(ui::size.x); });
        return out + app.everything();
    };
    app.use([] { style::general::main_color = t_color(0, 200, 100); });
    app.show(70);
    const std::string before = state_of_app();
    const std::vector<unsigned char> picture = app.picture();
    tried = 0;
    tools.click(row("Box"));
    tools.hover("Search");
    app.show(90);
    const int before_rest = tried;
    app.show(30);
    bool rests = false, tools_rest = false;
    app.use([&] { rests = ui::idle(); });
    tools.use([&] { tools_rest = ui::idle(); });
    check(tools.has("groupbox.fill") && tried > 20 && tried < 300 && tried == before_rest && state_of_app() == before && app.picture() == picture, "finding it out leaves nothing behind");
    check(rests && tools_rest, "and then both windows rest");
#ifdef CELOSUI_DEBUG
    tools.click(row("Wifi"));
    const std::string place = "tools.cpp:" + std::to_string(line_of_wifi);
    if (check(tools.has({ place, accessibility::e_role::link }), "in a debug build it says where in the code it's made")) {
        tools.click({ place, accessibility::e_role::link });
        std::string copied;
        tools.use([&] { copied = platform::clipboard(); });
        check(copied.ends_with(place) && copied.size() > place.size() + 5, "with its folders to copy");

        const std::filesystem::path file = std::filesystem::temp_directory_path() / "celosui_opened.txt";
        std::filesystem::remove(file);
        const std::string editor = "echo {line} {file} > \"" + file.string() + "\"";
#ifdef _WIN32
        _putenv_s("CELOSUI_EDITOR", editor.c_str());
#else
        setenv("CELOSUI_EDITOR", editor.c_str(), 1);
#endif
        tools.click({ place, accessibility::e_role::link });
        std::string opened;
        for (int tries = 0; tries < 200 && opened.empty(); tries++) { // it's another program
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            std::getline(std::ifstream(file), opened);
        }
        check(opened.starts_with(std::to_string(line_of_wifi) + " ") && opened.find("tools.cpp") != opened.npos, ("or to open in an editor " + opened).c_str());
        std::filesystem::remove(file);
    }
    app.press(tools::key, { keys::shift });
    check(points(), "shift + f12 points right away");
#endif
    tools.click("Close");
    bool watched = true, over_it = true;
    app.use([&] { watched = accessibility::watched || core::trials, over_it = core::over != nullptr; });
    check(!points() && !watched && !over_it, "once they're closed the app is alone again");
}

int main(int argc, char** argv) {
    from_the_right = argc > 1 && !strcmp(argv[1], "--from-the-right");
    if (!testing::start({ 800.f, 600.f }))
        return 1;
    costs();
    pointed();
    look();
    shaded();
#ifdef CELOSUI_SHADER_RELOAD
    changing_shaders();
#endif
    return testing::finish();
}
