#include "ui.h"
#include <algorithm>
#include <atomic>
#include <mutex>
#include <optional>
#include <utility>

// windows::open(), and platform::poll() for all of the app's windows. each has a ui of its own (ui::t_state) and is only built
// when there's a reason to: something came in for it, something in it moves, or now and then to see if the app has something
// new to show. so a window that moves costs nothing for the others, and none waits for the display another one is on

using namespace celosia;

namespace {
    struct t_window;
    struct t_turn { // the next frame of a window
        t_window* window = nullptr; // null is the first one
        double due = 0.0;   // when it should be built, by now()
        bool came = false;  // something came in for it, it doesn't wait for more to happen
        bool ready = true;  // the last one is on screen, see platform::ready()
        double shown = 0.0; // when it should be, or be asked for again
    };
    struct t_window : ui::t_state {
        std::string name, title;   // what it was opened with, and what shows of that
        t_vec2 size;
        std::function<void()> draw, draw_next;
        const windows::t_options options;
        bool made = false;         // it's on the screen
        bool to_front = false, closes = false;
        t_turn turn;

        explicit t_window(const windows::t_options& options);
        ~t_window();
    };
    struct t_in { // its ui is the one that's worked with
        std::optional<ui::within> in;
        explicit t_in(const t_turn& turn) {
            if (turn.window)
                in.emplace(*turn.window);
        }
    };
}

static std::vector<t_window*>& everywhere = *new std::vector<t_window*>; // of all apps, see ui::t_state. never destroyed, an app may keep a window until after the statics are gone
static std::vector<std::unique_ptr<t_window>>& list = *new std::vector<std::unique_ptr<t_window>>; // the app's, but for its first one
static t_turn first;                      // that one's
static t_by_name<windows::t_place> closed_at; // where they were then, or when the app ended the last time
static t_window* current = nullptr;       // the one being worked with, null is the first
static bool away = false;                 // hide()
static struct {
    bool closes = false; // close()
    bool stays = false, said = false; // stay_open(), and whether it was called in this frame
    bool wanted = false; // the user wants to close it, and it stays
} close_state;
static std::atomic<bool> woken = false;   // ui::wake()
static std::vector<std::function<void()>>& calls = *new std::vector<std::function<void()>>; // ui::call(). other threads may still make some when the app ends
static std::mutex& calling = *new std::mutex; // of that

static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

t_window::t_window(const windows::t_options& options) : options(options) {
    has_window = true;
    own_look = options.own_look;
    turn.window = this;
    everywhere.push_back(this);
}

t_window::~t_window() {
    std::erase(everywhere, this);
    if (!made)
        return;
    const ui::meanwhile in(this);
    platform::close_window();
}

static t_window* find(std::string_view name) {
    for (const auto& window : list)
        if (window->name == name)
            return window.get();
    return nullptr;
}

void celosia::windows::open(std::string_view title, t_vec2 size, std::function<void()> draw, const t_options& options) {
    if (t_window* const window = find(title)) {
        window->draw_next = std::move(draw); // it may be the one that's being drawn
        window->to_front = true;
        window->closes = false;
        return;
    }
    t_window& window = *list.emplace_back(std::make_unique<t_window>(options));
    window.name = title;
    window.title = title.substr(0, title.find("##"));
    window.size = size;
    window.draw = std::move(draw);
}

void celosia::windows::close(std::string_view title) {
    if (t_window* const window = find(title))
        window->closes = true;
}

bool celosia::windows::is_open(std::string_view title) {
    const t_window* const window = find(title);
    return window && !window->closes;
}

bool celosia::windows::is_first() { return !current; }
std::string_view celosia::windows::name() { return current ? std::string_view(current->name) : std::string_view(); }
bool celosia::windows::stays_above() { return current && !current->options.apart; }

t_by_name<windows::t_place>& celosia::windows::places() { return closed_at; }

static bool on_a_screen(t_vec2 pos, t_vec2 size) { // so that it can be moved. the one it was on may be gone
    const t_vec2 top = pos + t_vec2(size.x * 0.5f, style::titlebar::height * 0.5f);
    return platform::screen_at(top).all.contains(top);
}

bool celosia::windows::put_back(std::string_view name, bool resizable, t_vec2* pos, t_vec2* size) {
    const auto it = closed_at.find(name);
    if (it == closed_at.end())
        return false;
    const t_place& place = it->second;
    if (resizable && place.size.x > 0.f)
        *size = place.size;
    if (place.size.x > 0.f && on_a_screen(place.pos, *size * style::scale))
        *pos = place.pos;
    return resizable && place.maximized;
}

void celosia::windows::note_place() {
    if (!platform::on_screen() || platform::hidden() || platform::display_size().x <= 0.f) // or minimized
        return;
    t_place& place = closed_at[name()];
    const t_place before = place;
    if (platform::window_state() == platform::window_normal)
        place = { platform::window_rect().min, ui::size / style::scale };
    else if (platform::window_state() == platform::window_maximized)
        place.maximized = true;
    if (keep_place && !(place == before))
        keep_place(name(), place);
}

static bool make(t_window& window) {
    const float zoom = platform::zoom();
    t_vec2 pos = window.options.pos;
    const bool maximized = pos.x == FLT_MAX && windows::put_back(window.name, window.options.resizable, &pos, &window.size);
    const t_vec2 size = window.size * style::scale;
    if (platform::on_screen() && (pos.x == FLT_MAX || !on_a_screen(pos, size))) { // in the middle of the first one, but all of it on the screen
        const t_vec2 center = platform::window_rect().center();
        const t_rect work = platform::screen_at(center).work;
        pos = larger(work.min, smaller(center - size * 0.5f, work.max - size));
        pos = t_vec2(whole(pos.x), whole(pos.y));
        const auto taken = [&pos] {
            return std::any_of(list.begin(), list.end(), [&pos](const auto& other) {
                if (!other->made)
                    return false;
                const ui::meanwhile in(other.get());
                const t_vec2 there = platform::window_rect().min;
                return there.x == pos.x && there.y == pos.y;
            });
        };
        const t_vec2 step = whole(t_vec2(style::titlebar::height, style::titlebar::height));
        while (taken() && work.contains(t_rect(pos, pos + size + step))) // one after the other, so that all of them can be seen
            pos += step;
    }
    const bool snapping = platform::snapping, topmost = platform::topmost;
    ui::within in(window);
    current = &window;
    variables::title = { window.title, "" };
    ui::follow_title(); // from this one on
    platform::snapping = snapping;
    platform::topmost = topmost;
    platform::resizable = window.options.resizable;
    platform::min_size = window.options.min_size;
    if (!platform::open_window(window.title.c_str(), pos, window.size, zoom, window.options.apart, &window))
        return false;
    if (maximized)
        platform::maximize();
    return true;
}

static void change_list() { // what was opened and closed, never while one is built
    for (size_t i = 0; i < list.size(); i++) {
        t_window& window = *list[i];
        if (window.draw_next)
            window.draw = std::exchange(window.draw_next, nullptr);
        if (!window.made && !window.closes && !platform::device_lost && ui::time > 0.0) { // it's made again along with the first one's next frame, which also has to be there first
            window.made = make(window);
            if (!window.made) {
                std::cerr << "[windows] \"" << window.name << "\" couldn't be opened" << std::endl;
                window.closes = true;
            }
        }
        if (window.closes) {
            if (window.made && platform::on_screen()) {
                ui::within in(window);
                windows::note_place();
            }
            list.erase(list.begin() + i--);
            continue;
        }
        if (std::exchange(window.to_front, false)) {
            ui::within in(window);
            platform::focus();
        }
    }
}

template<class F> static void each_turn(const F& f) { // of the app's windows
    f(first);
    for (const auto& window : list)
        if (window->made)
            f(window->turn);
}

static double due(const t_turn& turn) { return now() + ui::due_in(platform::frame_time(), turn.came); } // the one that's worked with

static void bring_forward(t_turn& turn) {
    turn.came = true;
    const t_in in(turn);
    turn.due = smaller(turn.due, due(turn));
}

static void tell_others(const t_turn& from) { // they may show what was done in this one
    each_turn([&from](t_turn& turn) {
        if (&turn != &from)
            bring_forward(turn);
    });
}

static void built(t_turn& turn) { // a frame of the one that's worked with
    turn.came = false;
    turn.ready = platform::ready(0.f);
    turn.shown = now() + platform::frame_time();
    turn.due = due(turn);
}

static bool build(t_window& window, bool draw = true) { // true when nothing moves in it
    bool used, still;
    {
        ui::within in(window);
        ui::build([] { current->draw(); });
        ui::show(draw);
        built(window.turn);
        window.closes |= platform::closed();
        used = input::used();
        still = ui::idle();
    }
    if (used)
        tell_others(window.turn);
    return still;
}

bool celosia::windows::step(bool draw) {
    change_list();
    bool still = true;
    for (size_t i = 0; i < list.size(); i++) // one that's opened in here has to wait for the next time
        if (list[i]->made)
            still &= build(*list[i], draw);
    change_list();
    return still;
}

ui::t_state* celosia::windows::state(std::string_view title) {
    t_window* const window = find(title);
    return window && window->made ? window : nullptr;
}

template<class F> static void with_what_stays_above(const F& f) { // the one that's worked with, and when it's the first one the others that go along with it
    f();
    for (const auto& window : list)
        if (!current && window->made && !window->options.apart) {
            const ui::meanwhile in(window.get());
            f();
        }
}

void celosia::platform::hide() {
    std::optional<ui::meanwhile> in;
    if (windows::stays_above())
        in.emplace(nullptr);
    with_what_stays_above([] {
        if (std::exchange(away, true))
            return;
        input::add_mouse_pos(t_vec2(-FLT_MAX, -FLT_MAX));
        input::add_focus(false);
        set_shown(false);
    });
}

void celosia::platform::show() {
    if (!hidden())
        return focus();
    std::optional<ui::meanwhile> in;
    if (windows::stays_above())
        in.emplace(nullptr);
    with_what_stays_above([] {
        if (!std::exchange(away, false))
            return;
        set_shown(true);
        ui::redraw();
        windows::happened();
    });
}

bool celosia::platform::hidden() { return away; }

bool celosia::platform::stays() { return close_state.stays; }
void celosia::platform::close() { close_state.closes = true; }
bool celosia::platform::closed() { return close_state.closes; }

void celosia::platform::ask_to_close() {
    if (close_state.stays) {
        close_state.wanted = true;
        windows::happened();
    }
    else if (windows::is_first() && close_hides && close_hides())
        hide();
    else
        close();
}

static void look_for_stay() { // after a frame
    if (!core::trial && !std::exchange(close_state.said, false))
        close_state.stays = false;
}

bool celosia::platform::stay_open(bool stays) {
    if (core::trial)
        return false;
    ui::after_frames(look_for_stay);
    close_state.stays = stays;
    close_state.said = true;
    if (close_state.wanted)
        ui::animate(); // like for a click, what comes of it may only show in the next frame
    return std::exchange(close_state.wanted, false);
}

static std::vector<void (*)()> parts;

void celosia::platform::at_end(void (*f)()) {
    if (std::find(parts.begin(), parts.end(), f) == parts.end())
        parts.push_back(f);
}

void celosia::platform::end_parts() {
    for (void (*const f)() : std::exchange(parts, {}))
        f();
}

void celosia::windows::start() {
    close_state = {};
    away = false;
}

void celosia::windows::destroy() {
    for (t_window* window : everywhere)
        if (std::exchange(window->made, false)) {
            const ui::meanwhile in(window);
            platform::close_window();
        }
    list.clear();
    const std::lock_guard lock(calling);
    calls.clear();
}

void celosia::windows::each(const std::function<void()>& f) {
    {
        const ui::meanwhile in(nullptr);
        f();
    }
    for (t_window* window : everywhere)
        if (window->made) {
            const ui::meanwhile in(window);
            f();
        }
}

void celosia::windows::happened() { (current ? current->turn : first).came = true; }

void celosia::ui::wake() {
    woken = true;
    platform::wake();
}

void celosia::ui::call(std::function<void()> f) {
    {
        const std::lock_guard lock(calling);
        calls.push_back(std::move(f));
    }
    wake();
}

void celosia::windows::make_calls() {
    std::vector<std::function<void()>> now;
    {
        const std::lock_guard lock(calling);
        now.swap(calls);
    }
    for (const std::function<void()>& f : now) // what they call for in turn waits for the next time
        f();
}

// a window isn't built before its last frame is on screen, so its input is as new as it can be (platform::low_latency). one can
// be waited for at a time: the one that should be there first, and once it's late in small steps, so that the others and what
// comes in for them don't have to wait for one that's covered
static void wait_for_display() {
    const double start = now();
    t_turn* next = nullptr;
    bool one_ready = false;
    each_turn([&](t_turn& turn) {
        if (turn.due > start)
            return;
        one_ready |= turn.ready;
        if (!turn.ready && (!next || turn.shown < next->shown))
            next = &turn;
    });
    if (!next)
        return;
    const float step = 0.002f;
    if (!one_ready) {
        const t_in in(*next);
        next->ready = platform::ready(list.empty() ? 0.1f : larger((float)(next->shown - start), step));
        next->shown = now() + step;
    }
    each_turn([&](t_turn& turn) { // the display may have shown the others along with it
        if (turn.due > start || turn.ready || &turn == next && !one_ready)
            return;
        const t_in in(turn);
        turn.ready = platform::ready(one_ready ? 0.f : step * 0.25f);
    });
}

bool celosia::platform::poll() {
    if (!on_screen()) {
        windows::make_calls();
        windows::step();
        return true;
    }
    platform::free_destroyed_textures();
    built(first);
    if (input::used())
        tell_others(first);
    for (;;) {
        change_list();
        double next = DBL_MAX;
        each_turn([&next](const t_turn& turn) { next = smaller(next, turn.due); });
        const double start = now();
        const float wait = (float)larger(next - start, 0.0);
        if (wait == 0.f)
            wait_for_display();
        handle_events(wait);
        const bool all = woken.exchange(false);
        if (all)
            windows::make_calls();
        bool known = all;
        each_turn([&known](const t_turn& turn) { known |= turn.came; });
        if (!known && wait > 0.001f && now() < start + wait - 0.001)
            first.came = true; // it was something that isn't known here, the app may
        each_turn([all](t_turn& turn) {
            if (turn.came || all)
                bring_forward(turn);
        });

        for (size_t i = 0; i < list.size(); i++)
            if (list[i]->made && list[i]->turn.ready && list[i]->turn.due <= now())
                build(*list[i]);
        if (closed())
            return false;
        if (first.ready && first.due <= now())
            return true;
    }
}

static const ui::t_kept shared(ui::of_app, list, first, closed_at);
static const ui::t_kept its(close_state, away);
static const ui::t_kept kept(ui::of_window, current);
