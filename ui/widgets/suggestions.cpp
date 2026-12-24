#include "../ui.h"

// suggestions(): a list that belongs to a text box. the keyboard stays in the text box, which leaves up, down, enter, tab
// and escape to the list while there is one (core::take_keys())

static ImGuiID open = 0;     // the one that shows
static int selected = 0, last_frame = -1;
static bool showing = false;
static bool hidden = false;  // by escape or a pick, until something is typed
static ImVec2 mouse;         // the row under a mouse that isn't moved doesn't take over from the keys

int celosia::widgets::suggestions(const char* label, const char* const items[], int count, int max_items) {
    const core::t_last box = core::last;
    const ImGuiID id = core::id(label);
    if (box.id == 0 || !core::editing(box.id) || !input::focused())
        return -1;
    if (open != id || last_frame < core::frame() - 1) {
        open = id;
        selected = 0;
        hidden = true; // the text box was only just entered
    }
    last_frame = core::frame();
    for (const input::t_typed& typed : input::typed())
        if (typed.character || typed.key == keys::backspace || typed.key == keys::del) {
            hidden = false;
            selected = 0;
        }
    if (hidden || count <= 0) {
        showing = false;
        return -1;
    }

    int picked = -1;
    bool moved = false;
    selected = ImClamp(selected, 0, count - 1);
    for (const int key : core::taken_keys()) {
        if (key == keys::up || key == keys::down) {
            selected = (selected + (key == keys::down ? 1 : count - 1)) % count;
            moved = true;
        }
        else if (key == keys::escape) {
            hidden = true;
            return -1;
        }
        else
            picked = selected;
    }
    core::take_keys();

    const style::t_look::t_menu& look = style::themes::active.menu;
    const ImVec2 padding = style::frame::size_padding, spacing = style::general::spacing;
    const float row = core::font_size() + spacing.y;
    const int rows = ImMin(count, ImMax(max_items, 1));
    const ImVec2 size = ImTrunc(ImVec2(ImMax(core::item_width(), core::font_size() * 12.f), rows * row + padding.y));
    ImRect anchor = box.rect;
    anchor.Expand(ImVec2(0.f, IM_TRUNC(4.f * style::scale)));
    core::t_surface* surface = popup::begin_floating(id, popup::place(anchor, size), size, ImVec2(padding.x, IM_TRUNC(padding.y * 0.5f)), true);
    accessibility::begin(id, accessibility::e_role::list, label, {}, accessibility::place_on_top);
    core::set_cursor(surface->padding);
    const float top = core::cursor().y;
    for (int i = 0; i < count; i++) {
        core::push_id(i);
        const ImRect rect(surface->pos.x + padding.x * 0.5f, top + row * i, surface->inner.Max.x - padding.x * 0.5f, top + row * (i + 1));
        const ImGuiID item = core::id("##item");
        bool hovered = false, held = false;
        const bool visible = core::add(rect, item, core::item_no_focus);
        accessibility::item(accessibility::e_role::option, items[i], { .state = i == selected ? accessibility::state_picked : 0u });
        if (visible) {
            if (core::button(rect, item, &hovered, &held, core::item_no_focus))
                picked = i;
            if (hovered && (mouse.x != input::mouse_pos().x || mouse.y != input::mouse_pos().y))
                selected = i;
            if (hovered)
                mouse = input::mouse_pos();
            render_frame_animated(item, rect.Min, rect.Max, look.row.get(i == selected, held), (float)style::general::rounding * 0.5f);
            render::text::draw_aligned(core::drawlist(), ImVec2(rect.Min.x + padding.x * 0.5f, rect.Min.y), ImVec2(rect.Max.x - padding.x * 0.5f, rect.Max.y), ImVec2(0.f, 0.5f), look.text, items[i], render::text::label_end(items[i]));
        }
        core::pop_id();
    }
    core::set_cursor(ImVec2(surface->padding.x, top - surface->pos.y + surface->scroll));
    core::layout(ImVec2(1.f, row * count));
    accessibility::end();
    if (moved) { // what the keys went to comes into view
        const float view = surface->inner.GetHeight() - surface->padding.y * 2.f;
        surface->scroll_target = ImClamp(surface->scroll_target, row * (selected + 1) - view, row * selected);
    }
    core::end_surface();
    if (accessibility::active && (moved || !showing)) // the keyboard stays in the text box
        accessibility::announce(items[selected], true);
    showing = true;
    if (picked >= 0)
        hidden = true;
    return picked;
}

static const celosia::ui::t_kept kept(open, selected, last_frame, showing, hidden, mouse);
