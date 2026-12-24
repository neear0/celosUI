#include "testing.h"
#include <filesystem>
#include <fstream>

// what's on screen is known from what the ui tells screen readers (accessibility.h), so a widget that can be read can be
// tested. the mouse and the keyboard go through input::add_*() like the real ones

using namespace celosia;
using accessibility::e_action;
using accessibility::e_role;
using accessibility::t_node;

static constexpr int longest = 180; // frames it waits for things to stop moving
static int count_broken = 0;

static const char* role_name(e_role role) {
    static const char* const names[] = { "window", "group", "text", "image", "button", "checkbox", "toggle", "slider", "number", "text box", "progress",
        "combo", "color", "list", "option", "row", "choices", "choice", "tabs", "tab", "menu", "menu item", "dialog", "message" };
    static_assert(IM_ARRAYSIZE(names) == (int)e_role::message + 1);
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

bool celosia::testing::start(ImVec2 size) {
    initialize::context();
    ui::size = size;
    if (!platform::create_offscreen(size)) {
        initialize::destroy();
        return false;
    }
    initialize::fonts();
    ui::fixed_step = 1.f / 60.f;
    accessibility::reduced_motion = accessibility::on;  // whatever this computer is set to. a background that moves would look different every time
    accessibility::high_contrast = accessibility::off;
    accessibility::listen(true);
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

testing::t_app::t_app(void (*window)()) : window(window) {
    ui::within in(state);
    input::add_focus(true);
    settle_now();
}

void testing::t_app::step() {
    ui::build(window);
    ui::show(false);
}

void testing::t_app::settle_now() {
    step(); // what was just fed in
    for (int i = 0; i < longest && !ui::idle(); i++)
        step();
}

bool testing::t_app::settle() {
    ui::within in(state);
    settle_now();
    return ui::idle();
}

void testing::t_app::frames(int count) {
    ui::within in(state);
    for (int i = 0; i < count; i++)
        step();
}

void testing::t_app::wait(double seconds) { frames(ImMax((int)(seconds / ui::fixed_step + 0.5), 1)); }

const t_node* testing::t_app::find(const t_what& what) {
    ui::within in(state);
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

const t_node* testing::t_app::get(const t_what& what, const char* action, const at& where) {
    const t_node* node = find(what);
    if (!node) {
        std::string there; // what it could have been
        ui::within in(state);
        const accessibility::t_tree& tree = accessibility::tree();
        int more = 0;
        for (int i = 1; i < tree.count; i++) {
            const t_node& other = tree.nodes[i];
            if (other.name.empty() || (what.role ? other.role != *what.role : !other.is_item))
                continue;
            if (there.size() > 300)
                more++;
            else
                there += (there.empty() ? "\"" : ", \"") + other.name + "\"";
        }
        fail(std::string(action) + ": there's no " + quoted(what) + (there.empty() ? "" : ", but " + there) + (more ? " and " + std::to_string(more) + " more" : ""), where);
        return nullptr;
    }
    if (node->floating)
        return node;
    const ImGuiID id = node->id;
    ui::within in(state);
    accessibility::perform({ .what = e_action::show, .id = id });
    settle_now();
    node = accessibility::tree().find(id);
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
    const ImGuiID id = node->id;
    const bool is_item = node->is_item;
    ui::within in(state);
    input::add_mouse_pos(node->shown.GetCenter());
    step();
    step(); // what the mouse is over comes from where things were in the last frame
    for (int i = 0; i < times; i++) {
        input::add_mouse_button(button, true);
        step();
        const bool there = core::active() == id;
        input::add_mouse_button(button, false);
        step();
        if (i == 0 && button == input::left && is_item && !there) {
            settle_now();
            return fail(start + " didn't get it, something is over it", where);
        }
    }
    settle_now();
    return true;
}

bool testing::t_app::click(const t_what& what, at where) { return mouse(what, input::left, 1, "click", where); }
bool testing::t_app::double_click(const t_what& what, at where) { return mouse(what, input::left, 2, "double_click", where); }
bool testing::t_app::right_click(const t_what& what, at where) { return mouse(what, input::right, 1, "right_click", where); }
bool testing::t_app::hover(const t_what& what, at where) { return mouse(what, input::left, 0, "hover", where); }

bool testing::t_app::drag(const t_what& what, ImVec2 by, at where) {
    if (!mouse(what, input::left, 0, "drag", where))
        return false;
    ui::within in(state);
    const ImVec2 from = input::mouse_pos();
    input::add_mouse_button(input::left, true);
    step();
    for (int i = 1; i <= 10; i++) {
        input::add_mouse_pos(from + by * (i / 10.f));
        step();
    }
    input::add_mouse_button(input::left, false);
    settle_now();
    return true;
}

bool testing::t_app::wheel(const t_what& what, float notches, at where) {
    if (!mouse(what, input::left, 0, "wheel", where))
        return false;
    ui::within in(state);
    input::add_wheel(notches);
    settle_now();
    return true;
}

bool testing::t_app::fill(const t_what& what, std::string_view text, at where) {
    if (!click(what, where))
        return false;
    {
        ui::within in(state);
        if (!core::typing())
            return fail("fill: " + quoted(what) + " isn't something to type in", where);
    }
    press('A', { keys::control });
    if (text.empty())
        press(keys::del);
    else
        type(text);
    return true;
}

bool testing::t_app::set(const t_what& what, double number, at where) {
    const t_node* node = get(what, "set", where);
    if (!node)
        return false;
    if (node->max <= node->min)
        return fail("set: " + quoted(what) + " isn't a number", where);
    if (node->state & accessibility::state_disabled)
        return fail("set: " + quoted(what) + " is disabled", where);
    ui::within in(state);
    accessibility::perform({ .what = e_action::set_number, .id = node->id, .number = number });
    settle_now();
    return true;
}

void testing::t_app::click(ImVec2 pos, int button, int times) {
    ui::within in(state);
    input::add_mouse_pos(pos);
    step();
    step();
    for (int i = 0; i < times; i++) {
        input::add_mouse_button(button, true);
        step();
        input::add_mouse_button(button, false);
        step();
    }
    settle_now();
}

void testing::t_app::type(std::string_view text) {
    ui::within in(state);
    for (const char* at = text.data(), *end = at + text.size(); at < end;) {
        unsigned int character = 0;
        at += ImTextCharFromUtf8(&character, at, end);
        if (character == '\n') {
            input::add_key(keys::enter, true);
            input::add_key(keys::enter, false);
        }
        else if (character)
            input::add_char(character);
        step();
    }
    settle_now();
}

void testing::t_app::press(int key, std::initializer_list<int> held) {
    ui::within in(state);
    for (const int other : held)
        input::add_key(other, true);
    input::add_key(key, true);
    step();
    input::add_key(key, false);
    for (const int other : held)
        input::add_key(other, false);
    settle_now();
}

bool testing::t_app::on(const t_what& what, at where) {
    const t_node* node = find(what);
    if (!node)
        return fail("on: there's no " + quoted(what), where);
    return (node->state & (accessibility::state_on | accessibility::state_picked | accessibility::state_open)) != 0;
}

bool testing::t_app::disabled(const t_what& what, at where) {
    const t_node* node = find(what);
    if (!node)
        return fail("disabled: there's no " + quoted(what), where);
    return (node->state & accessibility::state_disabled) != 0;
}

std::string testing::t_app::value(const t_what& what, at where) {
    const t_node* node = find(what);
    if (!node) {
        fail("value: there's no " + quoted(what), where);
        return {};
    }
    return node->value;
}

std::string testing::t_app::everything() {
    ui::within in(state);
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

std::vector<unsigned char> testing::t_app::picture() {
    ui::within in(state);
    ui::redraw();
    ui::render(window);
    return platform::capture();
}

static ImVec2 pixels() { return platform::display_size() * platform::framebuffer_scale(); }

bool testing::t_app::save(const std::string& png) { return resources::images::save(png, picture(), (int)pixels().x, (int)pixels().y); }

bool testing::t_app::same_as(const std::string& png, int tolerance, int pixels_off, at where) {
    const std::vector<unsigned char> now = picture();
    const int width = (int)pixels().x, height = (int)pixels().y;
    const std::string another = std::filesystem::path(png).replace_extension(".new.png").string();
    const auto keep = [&](const std::string& path) { return resources::images::save(path, now, width, height) ? path : "nowhere, " + path + " can't be written"; };

    std::ifstream file(png, std::ios::binary);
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
    ImRect part(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
    for (int i = 0; i < width * height; i++)
        for (int channel = 0; channel < 4; channel++)
            if (abs(now[i * 4 + channel] - before[i * 4 + channel]) > tolerance) {
                off++;
                part.Add(ImVec2((float)(i % width), (float)(i / width)));
                break;
            }
    std::error_code ignored;
    if (off <= pixels_off) {
        std::filesystem::remove(another, ignored); // from the last time
        return true;
    }
    char text[160];
    snprintf(text, sizeof(text), "%d pixels are off, between %d,%d and %d,%d. it's saved to ", off, (int)part.Min.x, (int)part.Min.y, (int)part.Max.x, (int)part.Max.y);
    return fail("same_as: " + png + " looks different, " + text + keep(another), where);
}
