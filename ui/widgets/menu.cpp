#include "../ui.h"

// menus are popups with rows as wide as the widest. a sub menu is a popup opened from inside one, core keeps the stack

static int depth = 0; // menus being drawn, each in the one before
static struct { ImGuiID row = 0; int frame = -1; double since = 0.0; } resting; // the row the mouse is on

static bool rested(ImGuiID row) { // the mouse was on it for long enough to mean it
    using namespace celosia;
    if (resting.row != row || resting.frame < core::frame() - 1)
        resting = { row, core::frame(), ui::time };
    resting.frame = core::frame();
    const double left = resting.since + style::themes::active.menu.delay - ui::time;
    if (left > 0.0)
        ui::animate_in((float)left);
    return left <= 0.0;
}

static bool begin(ImGuiID id, const char* label, const ImRect& anchor) {
    using namespace celosia;
    const ImVec2 padding = style::frame::size_padding;
    if (!popup::begin(id, anchor, ImVec2(padding.x, IM_TRUNC(padding.y * 0.8f)), IM_TRUNC(core::font_size() * 10.f)))
        return false;
    depth++;
    accessibility::begin(id, accessibility::e_role::menu, label, {}, accessibility::place_on_top);
    return true;
}

struct t_row { bool pressed, hovered; ImRect rect; ImGuiID id; };

static t_row row(const char* label, const char* right, bool checked, bool arrow, bool open) { // arrow: it opens a sub menu
    using namespace celosia;
    const style::t_look::t_menu& look = style::themes::active.menu;
    const ImGuiID id = core::id(label);
    const char* end = render::text::label_end(label);
    const ImVec2 size = render::text::size(label, end), spacing = style::general::spacing;
    const float line = core::font_size(), gap = line * 1.5f;
    const float right_width = right ? render::text::size(right).x : checked || arrow ? line : 0.f;
    const ImVec2 pos = core::cursor();
    core::layout(ImVec2(size.x + (right_width > 0.f ? gap + right_width : 0.f), size.y), 0.f);

    // the box goes past the text to the sides, and to the next one without a gap
    ImRect rect(pos, ImVec2(ImMax(pos.x + size.x, core::line_end()), pos.y + size.y));
    const float side = IM_TRUNC(style::frame::size_padding.x * 0.5f);
    rect.Expand(ImVec2(side, 0.f));
    rect.Min.y -= IM_TRUNC(spacing.y * 0.5f);
    rect.Max.y += spacing.y - IM_TRUNC(spacing.y * 0.5f);
    t_row out = { false, false, rect, id };
    const bool visible = core::add(rect, id);
    accessibility::item(accessibility::e_role::menu_item, label, { .help = right, .state = (checked ? accessibility::state_on | accessibility::state_checkable : 0u) | (arrow ? accessibility::state_opens : 0u) | (open ? accessibility::state_open : 0u) });
    if (!visible)
        return out;
    bool held;
    out.pressed = core::button(rect, id, &out.hovered, &held);
    widgets::render_frame_animated(id, rect.Min, rect.Max, look.row.get(out.hovered || open, held), (float)style::general::rounding * 0.5f);
    ImDrawList* drawlist = core::drawlist();
    render::text::draw(drawlist, pos, look.text, label, end);
    const ImVec2 at(rect.Max.x - side - right_width, pos.y), center = at + ImVec2(line, line) * 0.5f;
    const style::themes::t_icons& icons = style::themes::active.icons;
    if (right)
        render::text::draw(drawlist, at, look.shortcut, right);
    else if (arrow && !render::icon(drawlist, icons.right, center, line, look.shortcut, true))
        ImGui::RenderArrow(drawlist, at + ImVec2(line * 0.15f, 0.f), look.shortcut, ImGuiDir_Right, 0.8f);
    else if (!arrow && checked && !render::icon(drawlist, icons.check, center, line, look.check)) {
        const core::from_left as_it_is(at.x, at.x + line);
        ImGui::RenderCheckMark(drawlist, at + ImVec2(line * 0.15f, line * 0.2f), look.check, line * 0.7f);
    }
    return out;
}

void celosia::menu::open(const char* label) { core::open_popup(core::id(label)); }

bool celosia::menu::begin(const char* label) {
    ImRect anchor = core::last.rect;
    anchor.Expand(ImVec2(0.f, IM_TRUNC(4.f * style::scale)));
    return ::begin(core::id(label), label, anchor);
}

bool celosia::menu::context(const char* label) {
    const ImGuiID id = core::id(label), at = ImHashStr("at", 0, id);
    ImGuiStorage* storage = core::storage();
    const bool keyboard = core::last.id != 0 && core::focused(core::last.id) && (input::key_pressed(keys::menu, false) || (input::key_down(keys::shift) && input::key_pressed(keys::f1 + 9, false))); // or shift+f10
    if (keyboard || (core::over_last() && input::mouse_clicked(input::right))) {
        const ImVec2 pos = keyboard ? core::last.rect.GetBL() : input::mouse_pos();
        storage->SetFloat(at, pos.x);
        storage->SetFloat(at + 1, pos.y);
        core::open_popup(id, keyboard);
    }
    if (!core::popup_open(id))
        return false;
    const ImVec2 pos(storage->GetFloat(at), storage->GetFloat(at + 1));
    return ::begin(id, label, ImRect(pos, pos));
}

bool celosia::menu::item(const char* label, const char* shortcut, bool checked, bool enabled) {
    const widgets::disabled off(!enabled);
    const t_row r = row(label, shortcut, checked, false, false);
    if (r.hovered && core::popup_count() > core::popup_level() && rested(r.id)) // away from an open sub menu
        core::close_popups(core::popup_level());
    if (r.pressed)
        core::close_popups(core::popup_level() - depth);
    return r.pressed;
}

bool celosia::menu::sub(const char* label) {
    const ImGuiID id = ImHashStr("##sub", 0, core::id(label));
    const t_row r = row(label, nullptr, false, true, core::popup_open(id));
    const bool key = core::focus_key(r.id, keys::right);
    if (!core::popup_open(id) && (r.pressed || key || (r.hovered && rested(r.id))))
        core::open_popup(id, key);
    if (!core::popup_open(id))
        return false;

    // to the right of the row, its first one level with it. to the left when there's no room
    const core::t_surface* parent = core::surface();
    const core::t_surface* existing = core::find(id);
    const float width = existing ? existing->size.x : 0.f, top = r.rect.Min.y - IM_TRUNC(style::frame::size_padding.y * 0.8f);
    const bool fits = parent->pos.x + parent->size.x + width <= core::window_rect().Max.x - style::general::popup_margin;
    const float x = fits ? parent->pos.x + parent->size.x : parent->pos.x - width;
    if (!::begin(id, label, ImRect(x, top, x, top)))
        return false;
    if (core::popup_count() == core::popup_level() && input::key_pressed(core::arrow(keys::left), false) && input::focused())
        popup::close_current();
    return true;
}

void celosia::menu::separator() {
    const ImVec2 pos = core::cursor();
    const float thickness = ImMax(1.f, IM_ROUND(style::scale));
    core::layout(ImVec2(0.f, thickness));
    core::drawlist()->AddRectFilled(pos, ImVec2(core::line_end(), pos.y + thickness), style::themes::active.menu.separator);
}

void celosia::menu::end() {
    depth--;
    accessibility::end();
    popup::end();
}

static const celosia::ui::t_kept kept(depth, resting);
