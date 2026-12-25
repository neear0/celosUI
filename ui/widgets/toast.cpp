#include "../ui.h"
#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>
#include <utility>

// toast(): messages stacked up from the bottom right corner, they slide in from the side and out again

struct t_toast {
    int number;
    std::string text;
    celosia::widgets::e_toast kind;
    float left;       // seconds it still stays, the mouse on it stops that
    std::string about;
    float in = 0.f;   // 0 to 1, how far it slid in
    float up = -1.f;  // how far over the corner it is, eased
    bool announced = false;
};
static std::vector<t_toast> toasts;
static std::vector<t_toast> from_threads; // the ones from other threads than the ui's, for the app's first window
static std::mutex adding;
static std::atomic<std::thread::id> ui_thread;

static void add(std::vector<t_toast>& to, t_toast&& toast) {
    for (t_toast& other : to)
        if (!toast.about.empty() && other.about == toast.about && other.left > 0.f) {
            toast.number = other.number, toast.in = other.in, toast.up = other.up; // it stays where it is
            other = std::move(toast);
            return;
        }
    to.push_back(std::move(toast));
}

void celosia::widgets::toast(const char* text, e_toast kind, float seconds, const char* about) {
    {
        const std::lock_guard lock(adding);
        static int count = 0;
        add(ui_thread == std::this_thread::get_id() ? toasts : from_threads, { count++, text, kind, seconds, about ? about : "" });
    }
    ui::wake();
}

namespace celosia::widgets { void draw_toasts(); }

void celosia::widgets::draw_toasts() {
    ui_thread = std::this_thread::get_id();
    if (windows::is_first()) {
        const std::lock_guard lock(adding);
        for (t_toast& toast : from_threads)
            add(toasts, std::move(toast));
        from_threads.clear();
    }
    for (t_toast& toast : toasts)
        if (!core::trial && !std::exchange(toast.announced, true))
            accessibility::announce(toast.text.c_str(), toast.kind == toast_error);
    if (toasts.empty())
        return;
    const std::vector<t_toast> before = core::trial ? toasts : std::vector<t_toast>();
    const style::t_look::t_toast& look = style::themes::active.toast;
    const float scale = style::scale, margin = style::frame::size_padding.x, bar = look.bar * scale;
    const t_vec2 padding = style::frame::size_padding;
    const float width = smaller(whole(look.width * scale), ui::display_size.x - margin * 2.f), text_width = width - padding.x * 3.f - bar;
    float up = 0.f;
    for (int i = (int)toasts.size() - 1; i >= 0; i--) { // the newest at the bottom
        t_toast& toast = toasts[i];
        const bool leaving = toast.left <= 0.f;
        toast.in = animations::functions::calc_smooth(toast.in, leaving ? 0.f : 1.f, look.speed);
        toast.up = toast.up < 0.f ? up : animations::functions::calc_smooth(toast.up, up, look.speed);
        const float height = whole(core::font()->measure(toast.text.c_str(), nullptr, 0.f, text_width).y + padding.y * 2.f);
        const t_vec2 size(width, height);
        const t_vec2 pos = ui::display_size - t_vec2(margin, margin) - size - t_vec2((toast.in - 1.f) * (width + margin), toast.up);

        const t_id id = hash_of(toast.number, hash("##toast"));
        const core::t_surface* surface = popup::begin_floating(id, pos, size, padding, true);
        const t_rect rect(surface->pos, surface->pos + size);
        bool hovered = false;
        const bool visible = core::add(rect, id, core::item_no_focus);
        accessibility::item(accessibility::e_role::message, nullptr);
        accessibility::name(toast.text.c_str());
        if (visible && core::button(rect, id, &hovered, nullptr, core::item_no_focus))
            toast.left = 0.f;
        t_drawlist* drawlist = core::drawlist();
        drawlist->push_clip(rect.min, rect.max);
        drawlist->fill_rect(rect.min + padding, t_vec2(rect.min.x + padding.x + bar, rect.max.y - padding.y), look.kinds[toast.kind], bar * 0.5f);
        drawlist->text(rect.min + padding + t_vec2(bar + padding.x, 0.f), look.text, toast.text.c_str(), nullptr, { .wrap_width = text_width });
        drawlist->pop_clip();
        core::end_surface();

        if (!leaving) {
            up += height + look.gap * scale;
            if (!hovered && toast.left > 0.f) {
                toast.left -= ui::delta_time;
                ui::animate_in(larger(toast.left, 0.f));
            }
        }
    }
    if (core::trial) // nobody saw it
        toasts = before;
    else
        std::erase_if(toasts, [](const t_toast& toast) { return toast.left <= 0.f && toast.in < 0.01f; });
}

static const celosia::ui::t_kept kept(toasts);
