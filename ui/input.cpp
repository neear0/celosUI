#include "ui.h"
#include <algorithm>

// the window's input: the platform adds events as they arrive and new_frame() applies them in order. a mouse button
// changing a second time, or the mouse moving after a button changed, waits for the next frame, so a click that went down
// and up between two frames is still seen, where it happened. moving and scrolling share a frame however often they take
// turns, or a device that sends both at once would fill the queue faster than the frames empty it. what's typed after tab, enter
// or a click waits until the ui showed where that led, so a password manager that types a name, tab and a password at once
// doesn't leave the password where the name is

struct t_event {
    enum e_kind { mouse_pos, mouse_button, wheel, fingers, fingers_up, key, character, focus } kind;
    t_vec2 pos;   // mouse_pos. wheel and fingers: x is how far to the side
    int code;     // mouse_button: the button, key: the key, character: its code point
    bool down;    // mouse_button, key, focus: focused
    float amount; // wheel, fingers
};
static std::vector<t_event> events;

static t_vec2 mouse(-FLT_MAX, -FLT_MAX);
static std::array<bool, celosia::input::button_count> buttons_down{}, buttons_clicked{}, buttons_released{};
static float wheel_notches = 0.f;
static t_vec2 notches_to_side; // x of a wheel for that, y of the other one while shift is held

struct t_fingers { // on a touchpad. x is to the side
    bool used = false;       // this frame's notches are from there
    t_vec2 went;             // how far they went lately, whichever way, and when that was
    double went_at = 0.0;
    t_vec2 push;             // how fast what they pushed still goes, in notches a second. they were lifted
    bool pushed = false;     // this frame's notches are from that
    double guessed_at = -1.0; // when add_wheel_or_fingers() last had something that no wheel does
};
static t_fingers fingers;
static bool was_used = false;
static std::array<bool, 256> keys_down{}, keys_pressed{}, keys_pressed_first{}; // first: not a repeat
static bool has_focus = false;
static std::vector<celosia::input::t_typed> typed_now; // this frame
static int way = 0;                   // the frames since a key or a click may have led the keyboard elsewhere, until it's there what's typed waits. 0: it is
static int way_key = 0;               // that key, 0: it was a click
static constexpr int longest_way = 8; // something else may move it all the time
namespace {
    struct t_composition {
        std::string text;
        int cursor = 0, marked_from = 0, marked_to = 0;
        bool operator==(const t_composition& other) const = default;
    };
}
static t_composition composed, composed_next; // the second one is what the platform last said

struct t_last_click { // for double clicks
    double time = -1.0;
    t_vec2 pos;
    int count = 0;
};
static std::array<t_last_click, celosia::input::button_count> last_click{};
static std::array<int, celosia::input::button_count> clicks{}; // this frame
static constexpr double click_time = 0.4;    // seconds between two clicks that belong together
static constexpr float click_distance = 5.f; // and how far apart they are at most, at scale 1

static void count_click(int button) {
    t_last_click& last = last_click[button];
    const t_vec2 moved = mouse - last.pos;
    const float distance = click_distance * celosia::style::scale;
    const bool again = last.count > 0 && celosia::ui::time - last.time < click_time && fabsf(moved.x) <= distance && fabsf(moved.y) <= distance;
    last = { celosia::ui::time, mouse, again ? last.count + 1 : 1 };
    clicks[button] = last.count;
}

void celosia::input::add_mouse_pos(t_vec2 pos) { events.push_back({ t_event::mouse_pos, pos, 0, false, 0.f }); }

void celosia::input::add_mouse_button(int button, bool down) {
    if (button >= 0 && button < button_count)
        events.push_back({ t_event::mouse_button, t_vec2(), button, down, 0.f });
}

void celosia::input::add_wheel(float notches, float to_side) { events.push_back({ t_event::wheel, t_vec2(to_side, 0.f), 0, false, notches }); }
void celosia::input::add_fingers(float notches, float to_side) { events.push_back({ t_event::fingers, t_vec2(to_side, 0.f), 0, false, notches }); }
void celosia::input::add_fingers_up(float notches, float to_side) { events.push_back({ t_event::fingers_up, t_vec2(to_side, 0.f), 0, false, notches }); }
void celosia::input::add_wheel_or_fingers(float notches, float to_side, float of_fingers) {
    const auto of_wheel = [](float amount) {
        for (const float parts : { 8.f, 10.f, 12.f })
            if (fabsf(amount * parts - rounded(amount * parts)) < 0.001f)
                return true;
        return false;
    };
    if (!of_wheel(fabsf(notches)) || !of_wheel(fabsf(to_side)))
        fingers.guessed_at = ui::time;
    if (fingers.guessed_at >= 0.0 && ui::time - fingers.guessed_at < 0.5) // some of a touchpad's are like a wheel's by chance
        add_fingers(notches * of_fingers, to_side * of_fingers);
    else
        add_wheel(notches, to_side);
}
void celosia::input::add_key(int key, bool down) { events.push_back({ t_event::key, t_vec2(), key & 0xFF, down, 0.f }); }
void celosia::input::add_char(unsigned int character) {
    if (character >= 32 && character != 127 && character <= 0x10FFFF && (character < 0xD800 || character > 0xDFFF)) // enter, backspace and the like are keys
        events.push_back({ t_event::character, t_vec2(), (int)character, false, 0.f });
}

void celosia::input::add_composition(const std::string& text, int cursor, int marked_from, int marked_to) {
    const int size = (int)text.size();
    marked_from = clamp(marked_from, 0, size);
    composed_next = { text, clamp(cursor, 0, size), marked_from, clamp(marked_to, marked_from, size) };
}

void celosia::input::add_focus(bool focused) { events.push_back({ t_event::focus, t_vec2(), 0, focused, 0.f }); }

static bool leads_on(const t_event& e) {
    using namespace celosia;
    return e.kind == t_event::mouse_button || (e.kind == t_event::key && e.down && (e.code == keys::tab || e.code == keys::enter || e.code == keys::escape));
}

static celosia::input::t_typed held_with(int key, unsigned int character) {
    using namespace celosia;
    return { key, character, keys_down[keys::control], keys_down[keys::shift], keys_down[keys::alt], keys_down[keys::super] || keys_down[keys::super + 1] };
}

bool celosia::input::settled() { return way == 0 && std::none_of(events.begin(), events.end(), leads_on); }

void celosia::input::settle(bool stayed) {
    if (way > 0)
        way = stayed || way == longest_way ? 0 : way + 1;
}

static void go_on() { // what the fingers pushed, on its own
    using namespace celosia;
    const float friction = larger(style::general::scroll_friction, 0.1f), slower = expf(-friction * smaller(ui::delta_time, 0.1f));
    const t_vec2 by = fingers.push * ((1.f - slower) / friction);
    wheel_notches = by.y;
    notches_to_side = t_vec2(by.x, keys_down[keys::shift] ? by.y : 0.f);
    fingers.used = fingers.pushed = true;
    fingers.push = fingers.push * slower;
    if (larger(fabsf(fingers.push.x), fabsf(fingers.push.y)) < 0.1f)
        fingers.push = {};
}

static void straighten() { // fingers never go quite straight, a little to the side isn't meant
    fingers.went = fingers.went * expf((float)(fingers.went_at - celosia::ui::time) / 0.15f) + t_vec2(fabsf(notches_to_side.x), fabsf(wheel_notches));
    fingers.went_at = celosia::ui::time;
    if (fingers.went.x < fingers.went.y * 0.6f)
        notches_to_side.x = 0.f;
    else if (fingers.went.y < fingers.went.x * 0.6f)
        wheel_notches = notches_to_side.y = 0.f;
}

void celosia::input::new_frame() {
    buttons_clicked.fill(false);
    buttons_released.fill(false);
    keys_pressed.fill(false);
    keys_pressed_first.fill(false);
    clicks.fill(0);
    typed_now.clear();
    wheel_notches = 0.f;
    notches_to_side = {};
    fingers.used = fingers.pushed = false;
    if (core::trial) // what came in is for the next real frame
        return;
    was_used = composed != composed_next;
    composed = composed_next;

    bool button_changed = false, wheeled = false, led = false;
    std::array<bool, button_count> changed{};
    size_t applied = 0;
    for (; applied < events.size(); applied++) {
        const t_event& e = events[applied];
        if (e.kind == t_event::mouse_pos) {
            if (button_changed) // the click lands where the mouse was when it happened
                break;
            mouse = e.pos;
            was_used |= buttons_down[left] || buttons_down[right] || buttons_down[middle];
        }
        else if (e.kind == t_event::mouse_button) {
            if (changed[e.code] || wheeled || !typed_now.empty()) // what was typed is for where the keyboard is
                break;
            if (buttons_down[e.code] != e.down) {
                buttons_down[e.code] = e.down;
                (e.down ? buttons_clicked : buttons_released)[e.code] = true;
                if (e.down)
                    count_click(e.code);
                changed[e.code] = button_changed = was_used = led = true;
                way = 1;
                way_key = 0;
            }
        }
        else if (e.kind == t_event::wheel || e.kind == t_event::fingers) {
            if (button_changed)
                break;
            wheel_notches += e.amount;
            notches_to_side += t_vec2(e.pos.x, keys_down[keys::shift] ? e.amount : 0.f);
            fingers.used |= e.kind == t_event::fingers;
            fingers.push = {};
            wheeled = was_used = true;
        }
        else if (e.kind == t_event::fingers_up) {
            fingers.push = t_vec2(e.pos.x, e.amount);
            if (accessibility::less_motion || larger(fabsf(fingers.push.x), fabsf(fingers.push.y)) < 1.f) // who moves them that slowly wants it to stay where it is
                fingers.push = {};
        }
        else if (e.kind == t_event::key) {
            const bool again = e.down && keys_down[e.code], held_with_others = e.code == keys::control || e.code == keys::shift || e.code == keys::alt;
            if (e.down && !again && way > 0 && (led || (!held_with_others && e.code != way_key))) // tab after tab only needs a frame of its own
                break;
            if (leads_on(e)) {
                led = true;
                way = 1;
                way_key = e.code;
            }
            if (e.down) {
                keys_pressed[e.code] = true; // a repeat as well
                keys_pressed_first[e.code] |= !keys_down[e.code];
                typed_now.push_back(held_with(e.code, 0));
            }
            keys_down[e.code] = e.down;
            was_used = true;
        }
        else if (e.kind == t_event::character) {
            if (way > 0)
                break;
            typed_now.push_back(held_with(0, (unsigned int)e.code));
            was_used = true;
        }
        else if (e.kind == t_event::focus) {
            if (!typed_now.empty()) // that was still typed into the window
                break;
            has_focus = e.down;
            if (!has_focus) { // what goes up while another window has the focus never arrives. let go of, not released: no click
                keys_down.fill(false);
                buttons_down.fill(false);
                mouse = t_vec2(-FLT_MAX, -FLT_MAX);
            }
        }
    }
    events.erase(events.begin(), events.begin() + applied);
    if (was_used && !wheeled) // a click or a key stops it
        fingers.push = {};
    if (fingers.push != t_vec2()) {
        if (!wheeled)
            go_on();
        ui::animate();
    }
    if (fingers.used)
        straighten();
    if (pointing.on)
        pointing = { true, mouse, buttons_released[left], buttons_released[right] || take(keys::escape) };
}

static bool is_button(int button) { return button >= 0 && button < celosia::input::button_count && !celosia::input::pointing.on; }

t_vec2 celosia::input::mouse_pos() { return core::from_window(mouse_in_window()); }
t_vec2 celosia::input::mouse_in_window() { return pointing.on ? t_vec2(-FLT_MAX, -FLT_MAX) : mouse; }
bool celosia::input::mouse_down(int button) { return is_button(button) && buttons_down[button]; }
bool celosia::input::mouse_clicked(int button) { return is_button(button) && buttons_clicked[button]; }
bool celosia::input::mouse_released(int button) { return is_button(button) && buttons_released[button]; }
int celosia::input::mouse_clicks(int button) { return is_button(button) ? clicks[button] : 0; }
bool celosia::input::pending() { return !events.empty() || way > 0; }
bool celosia::input::used() { return was_used; }
float celosia::input::wheel() { return wheel_notches; }
float celosia::input::wheel_to_side() { return notches_to_side.y + (core::mirrored() ? -notches_to_side.x : notches_to_side.x); }
bool celosia::input::wheel_is_exact() { return fingers.used; }
bool celosia::input::wheel_goes_on() { return fingers.pushed; }
void celosia::input::stop_wheel() { fingers.push = {}; }
bool celosia::input::key_down(int key) { return keys_down[key & 0xFF]; }
bool celosia::input::key_pressed(int key, bool repeat) { return (repeat ? keys_pressed : keys_pressed_first)[key & 0xFF]; }
bool celosia::input::focused() { return has_focus; }
const std::vector<celosia::input::t_typed>& celosia::input::typed() { return typed_now; }
bool celosia::input::take(int key) {
    for (auto it = typed_now.begin(); it != typed_now.end(); ++it)
        if (it->key == key && !it->control && !it->shift && !it->alt) {
            typed_now.erase(it);
            keys_pressed[key & 0xFF] = keys_pressed_first[key & 0xFF] = false;
            return true;
        }
    return false;
}

static bool used_there(const celosia::input::t_typed& typed) { // by a text box, or by what the keyboard is on
    using namespace celosia;
    const int key = typed.key;
    const bool moves = (key >= keys::page_up && key <= keys::down) || key == keys::tab;
    if (typed.alt || typed.super)
        return false;
    if (core::typing()) {
        if (typed.control)
            return (moves && key != keys::tab) || key == keys::backspace || key == keys::del || key == keys::insert || key == keys::enter || (key && strchr("ACVXYZ", key));
        return key < keys::f1 || key >= keys::f1 + 24;
    }
    return !typed.control && core::keyboard_nav && (key == keys::tab || (core::keyboard_shows() && (moves || key == keys::enter || key == keys::space)));
}

bool celosia::input::shortcut(std::string_view keys, bool repeat) {
    if (typed_now.empty() || core::trial || core::disabled || core::measuring() || shortcuts::picking() || core::popup_level() < core::popup_count())
        return false;
    const t_shortcut wanted = shortcuts::read(keys);
    for (auto it = typed_now.begin(); it != typed_now.end(); ++it) {
        if (!shortcuts::fits(wanted, *it) || used_there(*it) || (!repeat && !keys_pressed_first[it->key]))
            continue;
        const auto next = it + 1;
        const bool typed = next != typed_now.end() && next->character != 0;
        if (typed && it->alt) // it was altgr, for a character
            continue;
        keys_pressed[it->key] = keys_pressed_first[it->key] = false;
        typed_now.erase(it, typed ? next + 1 : next);
        return true;
    }
    return false;
}

const std::string& celosia::input::composition() { return composed.text; }
int celosia::input::composition_cursor() { return composed.cursor; }
void celosia::input::composition_marked(int* from, int* to) {
    *from = composed.marked_from;
    *to = composed.marked_to;
}

void celosia::input::end_composition() {
    if (composed.text.empty() && composed_next.text.empty())
        return;
    composed = composed_next = {};
    platform::end_composition();
}

static const celosia::ui::t_kept kept(events, mouse, buttons_down, buttons_clicked, buttons_released, wheel_notches, notches_to_side, fingers, was_used, keys_down, keys_pressed, keys_pressed_first, has_focus, typed_now, way, way_key, composed, composed_next, last_click, clicks, celosia::input::pointing);
