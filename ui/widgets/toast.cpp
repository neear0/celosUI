#include "../ui.h"
#include <algorithm>
#include <mutex>

// toast(): messages stacked up from the bottom right corner, they slide in from the side and out again

struct t_toast {
    int number;
    std::string text;
    celosia::widgets::e_toast kind;
    float left;       // seconds it still stays, the mouse on it stops that
    float in = 0.f;   // 0 to 1, how far it slid in
    float up = -1.f;  // how far over the corner it is, eased
};
static std::vector<t_toast> toasts, added; // added: since the last frame, by any thread
static std::mutex added_mutex;

void celosia::widgets::toast(const char* text, e_toast kind, float seconds) {
    {
        const std::lock_guard lock(added_mutex);
        static int count = 0;
        added.push_back({ count++, text, kind, seconds });
    }
    ui::wake();
}

namespace celosia::widgets { void draw_toasts(); }

void celosia::widgets::draw_toasts() {
    {
        const std::lock_guard lock(added_mutex);
        for (t_toast& toast : added) {
            accessibility::announce(toast.text.c_str(), toast.kind == toast_error);
            toasts.push_back(std::move(toast));
        }
        added.clear();
    }
    if (toasts.empty())
        return;
    const style::t_look::t_toast& look = style::themes::active.toast;
    const float scale = style::scale, margin = style::frame::size_padding.x, bar = look.bar * scale;
    const ImVec2 padding = style::frame::size_padding;
    const float width = ImMin(IM_TRUNC(look.width * scale), ui::display_size.x - margin * 2.f), text_width = width - padding.x * 3.f - bar;
    float up = 0.f;
    for (int i = (int)toasts.size() - 1; i >= 0; i--) { // the newest at the bottom
        t_toast& toast = toasts[i];
        const bool leaving = toast.left <= 0.f;
        toast.in = animations::functions::calc_smooth(toast.in, leaving ? 0.f : 1.f, look.speed);
        toast.up = toast.up < 0.f ? up : animations::functions::calc_smooth(toast.up, up, look.speed);
        const float height = IM_TRUNC(core::font()->CalcTextSizeA(core::font_size(), FLT_MAX, text_width, toast.text.c_str()).y + padding.y * 2.f);
        const ImVec2 size(width, height);
        const ImVec2 pos = ui::display_size - ImVec2(margin, margin) - size - ImVec2((toast.in - 1.f) * (width + margin), toast.up);

        const ImGuiID id = ImHashData(&toast.number, sizeof(toast.number), ImHashStr("##toast"));
        const core::t_surface* surface = popup::begin_floating(id, pos, size, padding, true);
        const ImRect rect(surface->pos, surface->pos + size);
        bool hovered = false;
        const bool visible = core::add(rect, id, core::item_no_focus);
        accessibility::item(accessibility::e_role::message, nullptr);
        accessibility::name(toast.text.c_str());
        if (visible && core::button(rect, id, &hovered, nullptr, core::item_no_focus))
            toast.left = 0.f;
        ImDrawList* drawlist = core::drawlist();
        drawlist->PushClipRect(rect.Min, rect.Max);
        drawlist->AddRectFilled(rect.Min + padding, ImVec2(rect.Min.x + padding.x + bar, rect.Max.y - padding.y), look.kinds[toast.kind], bar * 0.5f);
        drawlist->AddText(nullptr, 0.f, rect.Min + padding + ImVec2(bar + padding.x, 0.f), look.text, toast.text.c_str(), nullptr, text_width);
        drawlist->PopClipRect();
        core::end_surface();

        if (!leaving) {
            up += height + look.gap * scale;
            if (!hovered && toast.left > 0.f) {
                toast.left -= ui::delta_time;
                ui::animate_in(ImMax(toast.left, 0.f));
            }
        }
    }
    std::erase_if(toasts, [](const t_toast& toast) { return toast.left <= 0.f && toast.in < 0.01f; });
}

static const celosia::ui::t_kept kept(toasts);
static const celosia::ui::t_kept added_kept(added_mutex, added);
