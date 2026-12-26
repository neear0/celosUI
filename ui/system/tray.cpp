#include "../ui.h"
#include <atomic>
#include <utility>

// the icon next to the clock, the way the app sees it: there as long as it's asked for. the platform gets to know when it changes

using namespace celosia;

static std::shared_ptr<const platform::t_tray_look> shown; // null while there's no icon
static struct {
    const platform::t_icon* icon = nullptr;
    const unsigned char* pixels = nullptr; // of that one
    t_id menu = 0; // all that's in it
    bool keeps_running = false;
    bool said = false; // tray() was called in this frame
    std::string window; // the one whose
} last;
static std::atomic<bool> clicked = false, there = false;
static std::atomic<t_id> picked = 0;

static void put(const std::shared_ptr<const platform::t_tray_look>& look) {
    shown = look;
    if (platform::on_screen())
        platform::show_tray(look);
}

static void look_for_it() { // after a frame of any window
    if (!shown || core::trial || (windows::name() != last.window && (last.window.empty() || windows::is_open(last.window))))
        return;
    if (!std::exchange(last.said, false))
        put(nullptr);
}

static bool keeps_running() { return shown && last.keeps_running && platform::has_tray(); }

bool celosia::platform::tray(const t_tray& options, const layout::t_cell* menu) {
    menu::t_outside in;
    if (core::trial)
        return false;
    ui::after_frames(look_for_it);
    close_hides = keeps_running;
    last.said = true;
    last.keeps_running = options.keeps_running;
    if (last.window != windows::name())
        last.window = windows::name();
    if (menu) {
        in.picked = picked.exchange(0);
        const style::scoped outside(menu::outside, &in);
        (*menu)();
    }
    const t_icon& icon = options.icon ? *options.icon : platform::icon;
    const std::string_view tip = options.tip ? std::string_view(options.tip) : app_name.empty() ? opened_as : app_name;
    const bool same_icon = shown && last.icon == &icon && last.pixels == icon.rgba.data();
    if (!same_icon || shown->tip != tip || last.menu != in.all || shown->from_the_right != ui::right_to_left) {
        const auto now = std::make_shared<t_tray_look>();
        menu::t_outside again = { .entries = &now->entries };
        if (menu) {
            const style::scoped outside(menu::outside, &again);
            (*menu)();
        }
        now->tip = tip;
        now->from_the_right = ui::right_to_left;
        now->icon = same_icon ? shown->icon : icon.sized(256);
        last.icon = &icon;
        last.pixels = icon.rgba.data();
        last.menu = again.all;
        put(now);
    }
    const bool was_clicked = clicked.exchange(false);
    if (was_clicked || in.picked)
        ui::animate(); // what the app does about it may only show in the next frame
    return was_clicked;
}

bool celosia::platform::has_tray() { return shown && (there || !on_screen()); }
std::shared_ptr<const platform::t_tray_look> celosia::platform::tray_look() { return shown; }

void celosia::platform::tray_clicked() {
    clicked = true;
    ui::wake();
}

void celosia::platform::tray_picked(t_id entry) {
    picked = entry;
    ui::wake();
}

void celosia::platform::tray_there(bool now) {
    if (there.exchange(now) != now)
        ui::wake();
}

static const ui::t_kept kept(ui::of_app, shown, last);
