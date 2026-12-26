#include "../ui.h"
#include <algorithm>
#include <utility>

// keys that work while another program is in front, the way the app sees them: its own as long as they're asked for. the platform gets to know
// when that changes

using namespace celosia;

namespace {
    struct t_asked { // for one of them
        platform::t_asked_keys is;
        std::string window; // the last one that did
        bool said = false;  // in its frame
        bool pressed = false;
        bool works = true;
    };
}
static std::vector<t_asked> asked;
static bool changed = false;
static bool picking = false; // some are, see shortcuts::picking()
static std::string picks;    // the window where they are
static bool in_front = false; // the window

static t_asked* find(t_id id) {
    for (t_asked& one : asked)
        if (one.is.id == id)
            return &one;
    return nullptr;
}

static void look_for_them() { // after a frame of any window
    if (core::trial)
        return;
    const size_t before = asked.size();
    std::erase_if(asked, [](t_asked& one) {
        if (one.window == windows::name())
            return !std::exchange(one.said, false);
        return !one.window.empty() && !windows::is_open(one.window);
    });
    changed |= asked.size() != before;
    if (picking != shortcuts::picking() && (!picking || picks == windows::name() || !(picks.empty() || windows::is_open(picks)))) {
        picking = !picking;
        picks = windows::name();
        changed = true;
    }
    else if (picking && picks == windows::name() && shortcuts::picked_in != core::frame())
        ui::animate(); // they're over in the next frame
    if (!std::exchange(in_front, input::focused()) && in_front) // the user is back, whoever had the others may be gone
        changed |= std::any_of(asked.begin(), asked.end(), [](const t_asked& one) { return !one.works; });
    if (!std::exchange(changed, false) || !platform::on_screen())
        return;
    std::vector<platform::t_asked_keys> all;
    for (const t_asked& one : asked)
        all.push_back(one.is);
    platform::take_keys(all, picking);
}

celosia::platform::t_hotkey celosia::platform::hotkey(std::string_view text, const char* about) {
    const t_shortcut keys = shortcuts::read(text);
    if (keys.empty())
        return {};
    const t_id id = id_of_keys(keys);
    t_asked* one = find(id);
    if (core::trial || core::measuring())
        return { .works = !one || one->works };
    if (!one) {
        ui::after_frames(look_for_them);
        one = &asked.emplace_back();
        one->is = { id, keys };
        changed = true;
    }
    one->said = true;
    if (one->window != windows::name())
        one->window = windows::name();
    if (about && one->is.about != about) {
        one->is.about = about;
        changed = true;
    }
    if (one->pressed)
        ui::animate(); // what the app does about it may only show in the next frame
    return { std::exchange(one->pressed, false), one->works };
}

t_id celosia::platform::id_of_keys(const t_shortcut& keys) {
    return hash_number((unsigned int)keys.key | (unsigned int)keys.control << 16 | (unsigned int)keys.shift << 17 | (unsigned int)keys.alt << 18 | (unsigned int)keys.super << 19, hash_number(keys.sign));
}

bool celosia::platform::hotkey_pressed(t_id id) {
    t_asked* const one = find(id);
    if (one && !picking)
        one->pressed = true;
    ui::wake();
    return one != nullptr;
}

void celosia::platform::hotkey_works(t_id id, bool works) {
    t_asked* const one = find(id);
    if (one && std::exchange(one->works, works) != works)
        ui::wake();
}

static const ui::t_kept kept(ui::of_app, asked, changed, picking, picks);
static const ui::t_kept its(ui::of_window, in_front);
