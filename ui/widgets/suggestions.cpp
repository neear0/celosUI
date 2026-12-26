#include "../ui.h"

// suggestions(): a list that belongs to a text box. the keyboard stays in the text box, which leaves up, down, enter, tab
// and escape to the list while there is one (core::take_keys())

static t_id open = 0;     // the one that shows
static int selected = 0, last_frame = -1;
static bool hidden = false;  // by escape or a pick, until something is typed
static t_vec2 mouse;         // the row under a mouse that isn't moved doesn't take over from the keys

int celosia::widgets::suggestions(const char* label, const char* const items[], int count, int max_items, const char* const about[]) {
    const core::t_last box = core::last;
    const t_id id = core::id(label);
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
    if (hidden || count <= 0)
        return -1;

    int picked = -1;
    bool moved = false;
    selected = clamp(selected, 0, count - 1);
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
    const t_vec2 padding = style::frame::size_padding, spacing = style::general::spacing;
    const float row = core::font_size() + spacing.y;
    const int rows = smaller(count, larger(max_items, 1));
    const t_vec2 size = whole(t_vec2(larger(about ? box.rect.width() : core::item_width(), core::font_size() * 12.f), rows * row + padding.y));
    t_rect anchor = box.rect;
    anchor.expand(t_vec2(0.f, whole(4.f * style::scale)));
    core::t_surface* surface = popup::begin_floating(id, popup::place(anchor, size), size, t_vec2(padding.x, whole(padding.y * 0.5f)), true);
    accessibility::begin(id, accessibility::e_role::list, label, { .count = count }, accessibility::place_on_top);
    accessibility::extent(surface->rect());
    core::set_cursor(surface->padding);
    const float top = core::cursor().y, left = surface->pos.x + padding.x * 0.5f, right = surface->inner.max.x - padding.x * 0.5f, gap = padding.x * 1.5f;
    const auto width_of = [&](int i) { return render::text::size(items[i], render::text::label_end(items[i])).x; };
    float longest = 0.f; // of the first ones, what's about them starts after it in every row
    for (int i = 0; about && i < smaller(count, 50); i++)
        longest = larger(longest, width_of(i));
    longest = smaller(longest, whole((right - left) * 0.4f));

    const auto add_row = [&](int i) {
        core::push_id(i);
        const t_rect rect(left, top + row * i, right, top + row * (i + 1));
        const t_id item = core::id("##item");
        bool hovered = false, held = false;
        const bool visible = core::add(rect, item, core::item_no_focus);
        accessibility::item(accessibility::e_role::option, items[i], { .help = about ? about[i] : nullptr, .state = i == selected ? accessibility::state_picked : 0u, .position = i + 1, .count = count });
        if (visible) {
            if (core::button(rect, item, &hovered, &held, core::item_no_focus))
                picked = i;
            if (hovered && (mouse.x != input::mouse_pos().x || mouse.y != input::mouse_pos().y))
                selected = i;
            if (hovered)
                mouse = input::mouse_pos();
            render_frame_animated(item, rect.min, rect.max, look.row.get(i == selected, held), (float)style::general::rounding * 0.5f);
            const t_vec2 from(rect.min.x + padding.x * 0.5f, rect.min.y), to(rect.max.x - padding.x * 0.5f, rect.max.y);
            render::text::draw_aligned(core::drawlist(), from, to, t_vec2(0.f, 0.5f), look.text, items[i], render::text::label_end(items[i]));
            if (const float x = about && about[i] ? from.x + larger(longest, width_of(i)) + gap : to.x; x < to.x)
                render::text::draw_aligned(core::drawlist(), t_vec2(x, from.y), to, t_vec2(0.f, 0.5f), look.shortcut, about[i]);
        }
        core::pop_id();
    };
    // the ones that show, and the picked one: the keys can be faster than the list scrolls, and readers say which one it is
    const int first = clamp((int)((surface->inner.min.y - top) / row), 0, count), end = clamp((int)((surface->inner.max.y - top) / row) + 1, first, count);
    const int with = selected;
    if (with < first)
        add_row(with);
    for (int i = first; i < end; i++)
        add_row(i);
    if (with >= end)
        add_row(with);
    core::set_cursor(t_vec2(surface->padding.x, top - surface->pos.y + (float)surface->scroll));
    core::layout(t_vec2(1.f, row * count));
    accessibility::end();
    if (moved) { // what the keys went to comes into view
        const float view = surface->inner.height() - surface->padding.y * 2.f;
        surface->scroll_target = clamp(surface->scroll_target, (double)(row * (selected + 1) - view), (double)(row * selected));
    }
    core::end_surface();
    if (picked >= 0)
        hidden = true;
    return picked;
}

static const celosia::ui::t_kept kept(open, selected, last_frame, hidden, mouse);
