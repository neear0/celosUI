#include "ui.h"
#include <algorithm>

// drawing only when there's something new to show. every frame is still built, but one that comes out the same as the last
// isn't given to the gpu (see changes.cpp), and once a few in a row did with nothing easing the window waits for an event
// before it builds another. so nothing has to say that it changed: a hovered button, an app's own animation or a new line of
// text all end up in the draw lists. effects that move by themselves say when they go on (animate_in()), in between it waits
// as well

static bool must_show = true;    // redraw()
static bool easing = false;      // animate()
static float change_in = FLT_MAX, change_in_next = FLT_MAX; // animate_in(), of the last frame and the one being built
static int same_frames = 0;      // in a row
static bool presented = true;    // the last frame was shown, which waited for the display
static bool waits = false;       // it's idle, or minimized
static celosia::ui::e_cursor cursor_shown = celosia::ui::cursor_arrow;
static std::string titled;       // variables::title, of the last frame
static constexpr int settled = 3; // popups and scroll areas are sized by the frame before, so a change can take a few to show
static std::chrono::steady_clock::time_point built;

void celosia::ui::animate() {
    easing = true;
    if (core::costs::counting)
        core::costs::add_cause(0.f);
}
void celosia::ui::animate_in(float seconds) {
    change_in_next = smaller(change_in_next, seconds);
    if (core::costs::counting)
        core::costs::add_cause(seconds);
}
void celosia::ui::redraw() { must_show = true; same_frames = 0; }

void celosia::ui::follow_title() {
    const auto& [name, accent] = variables::title;
    if (titled.size() == name.size() + accent.size() && titled.starts_with(name) && titled.ends_with(accent))
        return;
    const bool changed = !titled.empty(); // what it starts with goes with the name the window was opened by
    titled.assign(name).append(accent);
    if (changed)
        platform::set_title(titled.c_str());
}

static std::vector<void (*)()> parts;

void celosia::ui::after_frames(void (*f)()) {
    if (std::find(parts.begin(), parts.end(), f) == parts.end())
        parts.push_back(f);
}

void celosia::ui::show(bool draw) {
    for (void (*const f)() : parts)
        f();
    if (cursor != cursor_shown)
        platform::set_cursor(cursor_shown = cursor);
    follow_title();
    if (must_show)
        core::changes::forget();
    const bool changed = core::changes::find() == core::changes::something;
    same_frames = !changed && !easing && !input::pending() ? same_frames + 1 : 0;
    easing = false;
    must_show = false;
    change_in = change_in_next;
    change_in_next = FLT_MAX;
    built = std::chrono::steady_clock::now();
    waits = wait_time() > 0.f;
    presented = draw && !core::changes::undrawn.empty() && !platform::hidden(); // hide() may be called in the frame
    if (core::costs::counting)
        core::costs::compared(changed, presented);
    if (presented) {
        platform::present();
        core::changes::undrawn.clear();
    }
    else
        platform::finish_textures(nullptr);
    if (core::costs::counting)
        core::costs::drawn();
    platform::free_destroyed_textures();
}

bool celosia::ui::idle() { return same_frames >= settled; }

float celosia::ui::wait_time() {
    const float longest = 3600.f; // what the system's waits can take for sure
    if (display_size.x <= 0.f || display_size.y <= 0.f) // minimized, whatever still moves
        return clamp(idle_interval, 0.1f, longest);
    return idle() && !platform::textures_loading() ? clamp(smaller(idle_interval, change_in), 0.001f, longest) : 0.f;
}

float celosia::ui::due_in(float frame_time, bool came) {
    const float since = std::chrono::duration<float>(std::chrono::steady_clock::now() - built).count();
    const float wait = came || input::pending() ? 0.f : wait_time();
    // the mouse moving over nothing sends events far more often than the display shows frames, one that wasn't drawn doesn't wait for it
    return larger(larger(wait, presented || must_show ? 0.f : frame_time) - since, 0.f);
}

float celosia::ui::step_after(float seconds) { // what an animation that starts now steps by, the time spent waiting isn't part of it
    if (!waits)
        return seconds;
    return smaller(seconds, animations::delta_time > 0.f ? animations::delta_time : 1.f / 60.f);
}

static const celosia::ui::t_kept kept(must_show, easing, change_in, change_in_next, same_frames, presented, waits, built, cursor_shown, titled);
