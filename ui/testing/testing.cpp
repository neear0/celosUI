#include "testing.h"
#include "../system/given.h"
#include "../system/paths.h"
#include "../system/saved.h"
#include <fstream>
#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#endif

// what's on screen is known from what the ui tells screen readers (accessibility.h), so a widget that can be read can be
// tested. the mouse and the keyboard go through input::add_*() like the real ones

using namespace celosia;
using accessibility::e_action;
using accessibility::e_role;
using accessibility::t_node;

static constexpr int longest = 180; // frames it waits for things to stop moving
static int count_broken = 0;
static t_vec2 first_size; // start()'s

static const char* role_name(e_role role) {
    static const char* const names[] = { "window", "group", "text", "image", "button", "checkbox", "toggle", "slider", "number", "text box", "progress",
        "combo", "color", "list", "option", "row", "choices", "choice", "tabs", "tab", "menu", "menu item", "dialog", "message",
        "heading", "link", "table", "column", "table row", "cell" };
    static_assert(count(names) == (int)e_role::cell + 1);
    return names[(int)role];
}

static bool fail(const std::string& what, const testing::at& where) {
    if (testing::on_broken) {
        testing::on_broken(what.c_str(), where);
        return false;
    }
    count_broken++;
    printf("BROKEN  %s\n        %s:%u\n", what.c_str(), where.file_name(), (unsigned)where.line());
    fflush(stdout);
    return false;
}

static std::string quoted(const testing::t_what& what) {
    return "\"" + std::string(what.name) + "\"" + (what.role ? std::string(" (") + role_name(*what.role) + ")" : std::string());
}

static void never_wait() { // a debug build of visual c++ opens a window when it finds a mistake, like an index past the end, and goes on once somebody answers. nobody does on a server
#if defined(_MSC_VER) && defined(_DEBUG)
    for (const int kind : { _CRT_WARN, _CRT_ERROR, _CRT_ASSERT }) {
        _CrtSetReportMode(kind, _CRTDBG_MODE_FILE | _CRTDBG_MODE_DEBUG);
        _CrtSetReportFile(kind, _CRTDBG_FILE_STDERR);
    }
#endif
}

bool celosia::testing::start(t_vec2 size) {
    never_wait();
    initialize::context();
    ui::size = first_size = size;
    if (!platform::create_offscreen(size)) {
        initialize::destroy();
        return false;
    }
    initialize::fonts();
    ui::fixed_step = 1.f / 60.f;
    accessibility::reduced_motion = accessibility::on;  // whatever this computer is set to. a background that moves would look different every time
    accessibility::high_contrast = accessibility::off;
    accessibility::listen(true);
    platform::takes_arguments = false;
    saved::in_memory(true);
    count_broken = 0;
    return true;
}

int celosia::testing::finish() {
    printf("%d broken\n", count_broken);
    platform::destroy();
    initialize::destroy();
    return count_broken ? 1 : 0;
}

bool celosia::testing::check(bool ok, const char* what, at where) {
    if (!ok)
        return fail(what, where);
    if (!on_broken)
        printf("ok      %s\n", what);
    return true;
}

int celosia::testing::broken() { return count_broken; }

testing::t_app::t_app(void (*window)()) : draw(window), size(first_size) {
    use([] { input::add_focus(true); });
    settle();
}

testing::t_app& testing::t_app::window(std::string_view title) {
    t_app& app = first();
    for (const auto& other : app.others)
        if (other->title == title)
            return *other;
    return *app.others.emplace_back(new t_app(app, title));
}

bool testing::t_app::is_open(std::string_view title) {
    const ui::within in(first().state);
    return windows::is_open(title);
}

void testing::t_app::resize(t_vec2 size) {
    if (of)
        use([size] { platform::resize_offscreen(size); });
    else
        this->size = size;
    settle();
}

testing::t_app::t_in::t_in(t_app& of) : app(of.first().state) {
    ui::t_state* const state = of.of ? windows::state(of.title) : nullptr;
    open = state || !of.of;
    if (state)
        window.emplace(*state);
}

bool testing::t_app::there(const std::string& action, const at& where) {
    return !of || is_open(title) || fail(action + ": the window \"" + title + "\" isn't open", where);
}

void testing::t_app::to_front() { // the one that's used has the focus, like on a real screen
    t_app& app = first();
    if (app.front != this)
        app.front->use([] { input::add_focus(false); });
    app.front = this;
    use([] { input::add_focus(true); });
}

bool testing::t_app::step(bool show) { // a frame of all the app's windows. true when nothing moves in any of them
    t_app& app = first();
    const ui::within in(app.state);
    platform::resize_offscreen(app.size);
    windows::make_calls();
    ui::build(app.draw);
    ui::show(show);
    const bool still = windows::step(show);
    return ui::idle() && still;
}

bool testing::t_app::settle() {
    bool still = step(); // what was just fed in
    for (int i = 0; i < longest && !still; i++)
        still = step();
    return still;
}

void testing::t_app::frames(int count) {
    for (int i = 0; i < count; i++)
        step();
}

void testing::t_app::wait(double seconds) { frames(larger((int)(seconds / ui::fixed_step + 0.5), 1)); }

const t_node* testing::t_app::find(const t_what& what) {
    const t_in in(*this);
    if (!in)
        return nullptr;
    const accessibility::t_tree& tree = accessibility::tree();
    const t_node* best = nullptr;
    // over the others first, a dialog's button and not one behind it. then what can be used, and not the text next to it
    const auto better = [](const t_node& a, const t_node& b) { return a.level != b.level ? a.level > b.level : a.is_item > b.is_item; };
    for (int i = 0; i < tree.count; i++) {
        const t_node& node = tree.nodes[i];
        if (node.name == what.name && (!what.role || node.role == *what.role) && (!best || better(node, *best)))
            best = &node;
    }
    return best;
}

const t_node* testing::t_app::look(const t_what& what, const char* action, const at& where) { // find(), and says so when there's none
    const t_node* const node = find(what);
    if (node || !there(action, where))
        return node;
    std::string others; // what it could have been
    int more = 0;
    use([&] {
        const accessibility::t_tree& tree = accessibility::tree();
        for (int i = 1; i < tree.count; i++) {
            const t_node& other = tree.nodes[i];
            if (other.name.empty() || (what.role ? other.role != *what.role : !other.is_item))
                continue;
            if (others.size() > 300)
                more++;
            else
                others += (others.empty() ? "\"" : ", \"") + other.name + "\"";
        }
    });
    fail(std::string(action) + ": there's no " + quoted(what) + (others.empty() ? "" : ", but " + others) + (more ? " and " + std::to_string(more) + " more" : ""), where);
    return nullptr;
}

const t_node* testing::t_app::get(const t_what& what, const char* action, const at& where) { // look(), and scrolls it into view
    const t_node* node = look(what, action, where);
    if (!node || node->floating)
        return node;
    const t_id id = node->id;
    for (int i = 0; i < 2 && node && (i == 0 || node->state & accessibility::state_hidden); i++) { // again when it was elsewhere by then, the app changed its scale for example
        use([id] { accessibility::perform({ .what = e_action::show, .id = id }); });
        settle();
        node = nullptr;
        use([&] { node = accessibility::tree().find(id); });
    }
    if (!node)
        fail(std::string(action) + ": " + quoted(what) + " went away", where);
    return node;
}

bool testing::t_app::show(const t_what& what, at where) {
    const t_node* node = get(what, "show", where);
    return node && (!(node->state & accessibility::state_hidden) || fail("show: " + quoted(what) + " can't be scrolled into view", where));
}

bool testing::t_app::mouse(const t_what& what, int button, int times, const char* action, const at& where) {
    const t_node* node = get(what, action, where);
    if (!node)
        return false;
    const std::string start = std::string(action) + ": " + quoted(what);
    if (node->state & accessibility::state_disabled && times > 0)
        return fail(start + " is disabled", where);
    if (node->state & accessibility::state_hidden)
        return fail(start + " can't be scrolled into view", where);
    const t_id id = node->id;
    const bool is_item = node->is_item;
    const t_vec2 pos = node->shown.center();
    to_front();
    use([pos] { input::add_mouse_pos(pos); });
    step();
    step(); // what the mouse is over comes from where things were in the last frame
    for (int i = 0; i < times; i++) {
        bool there = false;
        use([button] { input::add_mouse_button(button, true); });
        step();
        use([&] {
            there = core::active() == id;
            input::add_mouse_button(button, false);
        });
        step();
        if (i == 0 && button == input::left && is_item && !there) {
            settle();
            return fail(start + " didn't get it, something is over it", where);
        }
    }
    settle();
    return true;
}

bool testing::t_app::click(const t_what& what, at where) { return mouse(what, input::left, 1, "click", where); }
bool testing::t_app::double_click(const t_what& what, at where) { return mouse(what, input::left, 2, "double_click", where); }
bool testing::t_app::right_click(const t_what& what, at where) { return mouse(what, input::right, 1, "right_click", where); }
bool testing::t_app::hover(const t_what& what, at where) { return mouse(what, input::left, 0, "hover", where); }

void testing::t_app::hold() {
    use([] { input::add_mouse_button(input::left, true); });
    step();
}

void testing::t_app::take_to(t_vec2 pos) {
    t_vec2 from;
    use([&from] { from = input::mouse_in_window(); });
    for (int i = 1; i <= 10; i++) {
        use([&] { input::add_mouse_pos(from + (pos - from) * (i / 10.f)); });
        step();
    }
}

void testing::t_app::let_go() {
    use([] { input::add_mouse_button(input::left, false); });
    settle();
}

bool testing::t_app::drag(const t_what& what, t_vec2 by, at where) {
    if (!mouse(what, input::left, 0, "drag", where))
        return false;
    t_vec2 from;
    use([&from] { from = input::mouse_in_window(); });
    hold();
    take_to(from + by);
    let_go();
    return true;
}

bool testing::t_app::drag(const t_what& what, const t_what& onto, t_vec2 there, at where) {
    if (!look(onto, "drag", where) || !mouse(what, input::left, 0, "drag", where))
        return false;
    hold();
    const auto goal = [&]() -> std::optional<t_vec2> {
        const t_node* const node = find(onto);
        if (!node || node->state & accessibility::state_hidden)
            return std::nullopt;
        t_rect rect = node->rect;
        rect.clip(node->shown);
        return rect.min + rect.size() * there;
    };
    std::optional<t_vec2> pos = goal();
    if (pos) {
        take_to(*pos);
        if (const std::optional<t_vec2> now = goal(); now && length_squared(*now - *pos) > 1.f) // something made room for it
            take_to(*now);
    }
    let_go();
    return pos || fail("drag: " + quoted(onto) + " doesn't show where " + quoted(what) + " is", where);
}

bool testing::t_app::fingers(const t_what& what, float notches, float speed, at where) {
    if (!mouse(what, input::left, 0, "fingers", where))
        return false;
    constexpr int parts = 10;
    for (int i = 0; i < parts; i++) {
        use([&] { input::add_fingers(notches / parts); });
        step();
    }
    use([&] { input::add_fingers_up(speed); });
    settle();
    return true;
}

bool testing::t_app::wheel(const t_what& what, float notches, at where) {
    if (!mouse(what, input::left, 0, "wheel", where))
        return false;
    use([notches] { input::add_wheel(notches); });
    settle();
    return true;
}

bool testing::t_app::fill(const t_what& what, std::string_view text, at where) {
    if (!click(what, where))
        return false;
    bool typing = false;
    use([&typing] { typing = core::typing(); });
    if (!typing)
        return fail("fill: " + quoted(what) + " isn't something to type in", where);
    press('A', { keys::control }, where);
    return text.empty() ? press(keys::del, {}, where) : type(text, where);
}

bool testing::t_app::set(const t_what& what, double number, at where) {
    const t_node* node = get(what, "set", where);
    if (!node)
        return false;
    if (node->max <= node->min)
        return fail("set: " + quoted(what) + " isn't a number", where);
    if (node->state & accessibility::state_disabled)
        return fail("set: " + quoted(what) + " is disabled", where);
    use([&] { accessibility::perform({ .what = e_action::set_number, .id = node->id, .number = number }); });
    settle();
    return true;
}

bool testing::t_app::click(t_vec2 pos, int button, int times, at where) {
    if (!there("click", where))
        return false;
    to_front();
    use([pos] { input::add_mouse_pos(pos); });
    step();
    step();
    for (int i = 0; i < times; i++)
        for (const bool down : { true, false }) {
            use([&] { input::add_mouse_button(button, down); });
            step();
        }
    settle();
    return true;
}

bool testing::t_app::pick(std::string_view name, const std::vector<std::string>& paths, at where) {
    std::shared_ptr<dialog::t_pick> open;
    use([&] { open = dialog::pick_of(name); });
    if (!open)
        return fail("pick: nothing asked for \"" + std::string(name) + "\"", where);
    dialog::answer(*open, paths);
    settle();
    return true;
}

const platform::t_notice* testing::t_app::notice(std::string_view name) {
    std::shared_ptr<platform::t_shown> shown;
    first().use([&] { shown = platform::notice_of(name); });
    return shown && !shown->over ? &shown->notice : nullptr;
}

bool testing::t_app::click_notice(std::string_view name, int button, at where) {
    std::shared_ptr<platform::t_shown> shown;
    first().use([&] { shown = platform::notice_of(name); });
    if (!shown || shown->over)
        return fail("click_notice: there's no notification \"" + std::string(name) + "\"", where);
    if (button != platform::the_notice && (button < 0 || button >= (int)shown->notice.buttons.size()))
        return fail("click_notice: \"" + std::string(name) + "\" has no button " + std::to_string(button), where);
    shown->over = true; // that takes it away
    platform::answer(*shown, button);
    settle();
    return true;
}

void testing::t_app::start_again(const std::vector<std::string>& arguments) {
    first().use([&] {
        platform::start_again(arguments);
        platform::show();
    });
    settle();
}

std::string testing::t_app::settings() {
    std::string out;
    first().use([&out] { out = saved::memory(saved::settings); });
    return out;
}

void testing::t_app::settings(std::string_view before) {
    first().use([before] { saved::start_with(saved::settings, std::string(before)); });
}

const platform::t_tray_look* testing::t_app::tray() {
    const platform::t_tray_look* out = nullptr;
    first().use([&out] { out = platform::tray_look().get(); });
    return out;
}

bool testing::t_app::click_tray(at where) {
    if (!tray())
        return fail("click_tray: there's no icon", where);
    first().use([] { platform::tray_clicked(); });
    settle();
    return true;
}

bool testing::t_app::pick_in_tray(std::string_view label, at where) {
    const platform::t_tray_look* const look = tray();
    if (!look)
        return fail("pick_in_tray: there's no icon", where);
    for (const menu::t_entry& entry : look->entries) {
        if (entry.label != label || entry.line || entry.opens)
            continue;
        if (!entry.enabled)
            return fail("pick_in_tray: \"" + entry.label + "\" is disabled", where);
        first().use([&entry] { platform::tray_picked(entry.id); });
        settle();
        return true;
    }
    return fail("pick_in_tray: there's no \"" + std::string(label) + "\"", where);
}

bool testing::t_app::close() {
    bool closes = false;
    use([&closes] {
        platform::ask_to_close();
        closes = platform::closed();
    });
    first().settle();
    return closes;
}

static given::t_offer offer_of(const testing::t_things& things) {
    given::t_offer out = { .paths = things.paths, .text = !things.paths.empty() };
    if (!things.contents.empty())
        out.names.push_back(things.name);
    return out;
}

bool testing::t_app::drag_over(const t_what& what, const t_things& things, at where) {
    const t_node* const node = get(what, "drag_over", where);
    if (!node)
        return false;
    bool taken = false;
    for (int i = 0; i < 2; i++) { // where it's going to be taken may only come up by it
        use([&, pos = node->shown.center()] { taken = given::drag(pos, offer_of(things)); });
        settle();
    }
    return taken;
}

bool testing::t_app::drop(const t_what& what, const t_things& things, at where) {
    const bool taken = drag_over(what, things, where);
    use([&] {
        if (taken)
            given::drop(given::just(things.contents));
        given::drag_ends();
    });
    settle();
    return taken;
}

bool testing::t_app::paste(const t_things& things, at where) {
    use([&] {
        std::string text; // file managers have the paths as text as well
        for (const std::string& path : things.paths)
            text += (text.empty() ? "" : "\n") + path;
        platform::set_clipboard(text);
        given::offscreen = offer_of(things);
        given::offscreen_file = things.contents;
    });
    return press('V', { keys::control }, where);
}

bool testing::t_app::type(std::string_view text, at where) {
    if (!there("type", where))
        return false;
    to_front();
    for (const char* at = text.data(), *end = at + text.size(); at < end;) {
        unsigned int character = 0;
        at += read_character(&character, at, end);
        use([character] {
            if (character == '\n') {
                input::add_key(keys::enter, true);
                input::add_key(keys::enter, false);
            }
            else if (character)
                input::add_char(character);
        });
        step();
    }
    settle();
    return true;
}

bool testing::t_app::press(int key, std::initializer_list<int> held, at where) {
    if (!there("press", where))
        return false;
    to_front();
    for (const bool down : { true, false }) {
        use([&] {
            for (const int other : held)
                if (down)
                    input::add_key(other, true);
            input::add_key(key, down);
            for (const int other : held)
                if (!down)
                    input::add_key(other, false);
        });
        step();
    }
    settle();
    return true;
}

bool testing::t_app::press(std::string_view text, at where) {
    const t_shortcut keys = shortcuts::read(text);
    bool shift = false;
    const int key = keys.key ? keys.key : shortcuts::key_with(keys.sign, &shift);
    if (!key)
        return fail("press: there are no keys called \"" + std::string(text) + "\"", where);
    if (!there("press", where))
        return false;
    to_front();
    const std::pair<bool, int> held[] = { { keys.super, keys::super }, { keys.control, keys::control }, { keys.alt, keys::alt }, { keys.shift || shift, keys::shift } };
    for (const bool down : { true, false }) {
        use([&] {
            for (const auto& [is, other] : held)
                if (is && down)
                    input::add_key(other, true);
            input::add_key(key, down);
            for (const auto& [is, other] : held)
                if (is && !down)
                    input::add_key(other, false);
        });
        step();
    }
    settle();
    return true;
}

bool testing::t_app::hotkey(std::string_view text, at where) {
    if (!there("hotkey", where))
        return false;
    bool asked = false;
    use([&] { asked = platform::hotkey_pressed(platform::id_of_keys(shortcuts::read(text))); });
    settle();
    return asked || fail("hotkey: the app doesn't ask for \"" + std::string(text) + "\"", where);
}

bool testing::t_app::on(const t_what& what, at where) {
    const t_node* node = look(what, "on", where);
    return node && node->state & (accessibility::state_on | accessibility::state_picked | accessibility::state_open);
}

bool testing::t_app::disabled(const t_what& what, at where) {
    const t_node* node = look(what, "disabled", where);
    return node && node->state & accessibility::state_disabled;
}

std::string testing::t_app::value(const t_what& what, at where) {
    const t_node* node = look(what, "value", where);
    return node ? node->value : std::string();
}

std::string testing::t_app::everything() {
    const t_in in(*this);
    if (!in)
        return {};
    const accessibility::t_tree& tree = accessibility::tree();
    std::string out;
    const auto add = [&](const auto& add, int index, int depth) -> void {
        const t_node& node = tree.nodes[index];
        out.append((size_t)depth * 2, ' ').append(role_name(node.role));
        if (!node.name.empty())
            out += " \"" + node.name + "\"";
        if (!node.value.empty())
            out += " = \"" + node.value + "\"";
        static constexpr struct { unsigned int state; const char* name; } states[] = { { accessibility::state_on, "on" }, { accessibility::state_picked, "picked" },
            { accessibility::state_open, "open" }, { accessibility::state_disabled, "disabled" }, { accessibility::state_focused, "focused" }, { accessibility::state_hidden, "out of view" } };
        for (const auto& [state, name] : states)
            if (node.state & state)
                out.append(", ").append(name);
        out += '\n';
        for (int child = node.first; child >= 0; child = tree.nodes[child].next)
            add(add, child, depth + 1);
    };
    if (tree.count > 0)
        add(add, 0, 0);
    return out;
}

testing::t_app::t_picture testing::t_app::take() {
    use([] { ui::redraw(); });
    step(true);
    t_picture picture;
    use([&picture] {
        const t_vec2 size = platform::display_size() * platform::framebuffer_scale();
        picture = { platform::capture(), (int)size.x, (int)size.y };
    });
    return picture;
}

std::vector<unsigned char> testing::t_app::picture() { return take().pixels; }

bool testing::t_app::save(const std::string& png) {
    const t_picture now = take();
    return !now.pixels.empty() && resources::images::save(png, now.pixels, now.width, now.height);
}

bool testing::t_app::same_as(const std::string& png, int tolerance, int pixels_off, at where) {
    if (!there("same_as", where))
        return false;
    const auto [now, width, height] = take();
    const std::string another = utf8_of(path_of(png).replace_extension(".new.png"));
    const auto keep = [&](const std::string& path) { return resources::images::save(path, now, width, height) ? path : "nowhere, " + path + " can't be written"; };

    std::ifstream file(path_of(png), std::ios::binary);
    if (!file)
        return fail("same_as: there was no " + png + " to compare with, this one is saved to " + keep(png) + ". look at it and run the test again", where);
    const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)), {});
    int before_width = 0, before_height = 0;
    const std::vector<unsigned char> before = resources::images::decode(bytes.data(), (int)bytes.size(), &before_width, &before_height);
    if (before.empty())
        return fail("same_as: " + png + " isn't a png", where);
    if (before_width != width || before_height != height)
        return fail("same_as: " + png + " is " + std::to_string(before_width) + "x" + std::to_string(before_height) + " and this is " + std::to_string(width) + "x" + std::to_string(height) + ", saved to " + keep(another), where);
    int off = 0;
    t_rect part(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
    for (int i = 0; i < width * height; i++)
        for (int channel = 0; channel < 4; channel++)
            if (abs(now[i * 4 + channel] - before[i * 4 + channel]) > tolerance) {
                off++;
                part.add(t_vec2((float)(i % width), (float)(i / width)));
                break;
            }
    std::error_code ignored;
    if (off <= pixels_off) {
        std::filesystem::remove(another, ignored); // from the last time
        return true;
    }
    char text[160];
    snprintf(text, sizeof(text), "%d pixels are off, between %d,%d and %d,%d. it's saved to ", off, (int)part.min.x, (int)part.min.y, (int)part.max.x, (int)part.max.y);
    return fail("same_as: " + png + " looks different, " + text + keep(another), where);
}
