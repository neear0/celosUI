#include "../ui.h"

// menus are popups with rows as wide as the widest. a sub menu is a popup opened from inside one, core keeps the stack

static int depth = 0; // menus being drawn, each in the one before
static struct { t_id row = 0; int frame = -1; double since = 0.0; } resting; // the row the mouse is on
static celosia::t_vec2 left_at(-FLT_MAX, -FLT_MAX); // where the mouse was at the last key for a menu. until it moves only the keyboard opens and closes
static struct { t_id id = 0; int frame = -1; bool keyboard = false; } asked; // for the menu a widget has by itself, in the last frame

static bool rested(t_id row) { // the mouse was on it for long enough to mean it
    using namespace celosia;
    if (input::mouse_in_window() == left_at) {
        resting.row = 0;
        return false;
    }
    left_at = t_vec2(-FLT_MAX, -FLT_MAX);
    if (resting.row != row || resting.frame < core::frame() - 1)
        resting = { row, core::frame(), ui::time };
    resting.frame = core::frame();
    const double left = resting.since + style::themes::active.menu.delay - ui::time;
    if (left > 0.0)
        ui::animate_in((float)left);
    return left <= 0.0;
}

static bool begin(t_id id, const char* label, const t_rect& anchor) {
    using namespace celosia;
    const t_vec2 padding = style::frame::size_padding;
    if (!popup::begin(id, anchor, t_vec2(padding.x, whole(padding.y * 0.8f)), whole(core::font_size() * 10.f)))
        return false;
    depth++;
    for (const int key : { keys::left, keys::right, keys::up, keys::down, keys::home, keys::end, keys::enter, keys::space })
        if (input::key_pressed(key))
            left_at = input::mouse_in_window();
    accessibility::begin(id, accessibility::e_role::menu, label, {}, accessibility::place_on_top);
    accessibility::extent(core::surface()->rect());
    return true;
}

struct t_row { bool pressed, hovered; t_rect rect; t_id id; };

static t_row row(const char* label, const char* right, bool checked, bool arrow, bool open) { // arrow: it opens a sub menu
    using namespace celosia;
    const style::t_look::t_menu& look = style::themes::active.menu;
    const t_id id = core::id(label);
    const char* end = render::text::label_end(label);
    const t_vec2 size = render::text::size(label, end), spacing = style::general::spacing;
    const float line = core::font_size(), gap = line * 1.5f;
    const float right_width = right ? render::text::size(right).x : checked || arrow ? line : 0.f;
    const t_vec2 pos = core::cursor();
    core::layout(t_vec2(size.x + (right_width > 0.f ? gap + right_width : 0.f), size.y), 0.f);

    // the box goes past the text to the sides, and to the next one without a gap
    t_rect rect(pos, t_vec2(larger(pos.x + size.x, core::line_end()), pos.y + size.y));
    const float side = whole(style::frame::size_padding.x * 0.5f);
    rect.expand(t_vec2(side, 0.f));
    rect.min.y -= whole(spacing.y * 0.5f);
    rect.max.y += spacing.y - whole(spacing.y * 0.5f);
    t_row out = { false, false, rect, id };
    const bool visible = core::add(rect, id);
    accessibility::item(accessibility::e_role::menu_item, label, { .help = right, .state = (checked ? accessibility::state_on | accessibility::state_checkable : 0u) | (arrow ? accessibility::state_opens : 0u) | (open ? accessibility::state_open : 0u) });
    if (!visible)
        return out;
    bool held;
    out.pressed = core::button(rect, id, &out.hovered, &held);
    widgets::render_frame_animated(id, rect.min, rect.max, look.row.get(out.hovered || open, held), (float)style::general::rounding * 0.5f);
    t_drawlist* drawlist = core::drawlist();
    render::text::draw(drawlist, pos, look.text, label, end);
    const t_vec2 at(rect.max.x - side - right_width, pos.y), center = at + t_vec2(line, line) * 0.5f;
    const style::themes::t_icons& icons = style::themes::active.icons;
    if (right)
        render::text::draw(drawlist, at, look.shortcut, right);
    else if (arrow && !render::icon(drawlist, icons.right, center, line, look.shortcut, true))
        render::arrow(drawlist, at + t_vec2(line * 0.15f, 0.f) + t_vec2(line * 0.5f, line * 0.5f * 0.8f), line * 0.4f * 0.8f, look.shortcut, true);
    else if (!arrow && checked && !render::icon(drawlist, icons.check, center, line, look.check)) {
        const core::from_left as_it_is(at.x, at.x + line);
        render::check_mark(drawlist, at + t_vec2(line * 0.15f, line * 0.2f), line * 0.7f, look.check);
    }
    return out;
}

static bool write_down(const char* label, const char* shortcut, bool checked, bool enabled, bool opens) { // for a menu of the system's. no label is a separator
    using namespace celosia;
    menu::t_outside& to = *menu::outside;
    const t_id in = to.inside[to.level], id = label ? hash(label, in) : hash_number((uint32_t)++to.lines, in);
    enabled &= !core::disabled;
    const uint32_t state = (uint32_t)to.level << 4 | (uint32_t)opens << 3 | (uint32_t)!label << 2 | (uint32_t)enabled << 1 | (uint32_t)checked;
    to.all = hash_number(state, hash(shortcut ? shortcut : "", hash_number(id, to.all)));
    if (to.entries)
        to.entries->push_back({ label ? std::string(label, render::text::label_end(label)) : "", shortcut ? shortcut : "", id, to.level, checked, enabled, !label, opens });
    if (opens && to.level + 1 < count(to.inside))
        to.inside[++to.level] = id;
    return id == to.picked && enabled;
}

void celosia::menu::open(const char* label) { core::open_popup(core::id(label)); }

bool celosia::menu::begin(const char* label) {
    t_rect anchor = core::last.rect;
    anchor.expand(t_vec2(0.f, whole(4.f * style::scale)));
    return ::begin(core::id(label), label, anchor);
}

static bool asks(t_id id, bool* keyboard) { // for a menu about the last item, which goes there
    using namespace celosia;
    const core::t_last& last = core::last;
    *keyboard = core::has_keyboard(last.id) && (input::key_pressed(keys::menu, false) || (input::key_down(keys::shift) && input::key_pressed(keys::f1 + 9, false))); // or shift+f10
    if (!*keyboard && !core::asks_for_menu())
        return false;
    core::keep(hash("at", id), !*keyboard ? input::mouse_pos() : last.menu_at.x >= 0.f ? last.menu_at : last.rect.bottom_left());
    return true;
}

static bool begin_there(t_id id, const char* label) {
    using namespace celosia;
    if (!core::popup_open(id))
        return false;
    const t_vec2 pos = core::kept(hash("at", id), t_vec2());
    return begin(id, label, t_rect(pos, pos));
}

bool celosia::menu::context(const char* label) {
    const t_id id = core::id(label);
    if (bool keyboard; asks(id, &keyboard))
        core::open_popup(id, keyboard);
    return begin_there(id, label);
}

bool celosia::menu::built_in(t_id id, const char* label) {
    if (core::trial)
        return begin_there(id, label);
    if (asked.id == id && asked.frame == core::frame() - 1 && core::popup_count() == core::popup_level()) // otherwise the app opened its own
        core::open_popup(id, asked.keyboard);
    if (bool keyboard; asks(id, &keyboard)) {
        asked = { id, core::frame(), keyboard };
        ui::animate();
    }
    return begin_there(id, label);
}

bool celosia::menu::item(const char* label, const char* shortcut, bool checked, bool enabled) {
    if (outside)
        return write_down(label, shortcut, checked, enabled, false);
    const widgets::disabled off(!enabled);
    const t_row r = row(label, shortcut, checked, false, false);
    if (r.hovered && core::popup_count() > core::popup_level() && rested(r.id)) // away from an open sub menu
        core::close_popups(core::popup_level());
    if (r.pressed)
        core::close_popups(core::popup_level() - depth);
    return r.pressed;
}

bool celosia::menu::sub(const char* label) {
    if (outside) {
        const bool room = outside->level + 1 < count(outside->inside);
        write_down(label, nullptr, false, true, room);
        return room;
    }
    const t_id id = hash("##sub", core::id(label));
    const t_row r = row(label, nullptr, false, true, core::popup_open(id));
    const bool key = core::focus_key(r.id, keys::right);
    if (!core::popup_open(id) && (r.pressed || key || (r.hovered && rested(r.id))))
        core::open_popup(id, key);
    if (!core::popup_open(id))
        return false;

    // to the right of the row, its first one level with it. to the left when there's no room
    const core::t_surface* parent = core::surface();
    const core::t_surface* existing = core::find(id);
    const float width = existing ? existing->size.x : 0.f, top = r.rect.min.y - whole(style::frame::size_padding.y * 0.8f);
    const bool fits = parent->pos.x + parent->size.x + width <= core::window_rect().max.x - style::general::popup_margin;
    const float x = fits ? parent->pos.x + parent->size.x : parent->pos.x - width;
    if (!::begin(id, label, t_rect(x, top, x, top)))
        return false;
    if (core::popup_count() == core::popup_level() && input::key_pressed(core::arrow(keys::left), false) && input::focused())
        popup::close_current();
    return true;
}

void celosia::menu::separator() {
    if (outside) {
        write_down(nullptr, nullptr, false, true, false);
        return;
    }
    const t_vec2 pos = core::cursor();
    const float thickness = larger(1.f, rounded(style::scale));
    core::layout(t_vec2(0.f, thickness));
    core::drawlist()->fill_rect(pos, t_vec2(core::line_end(), pos.y + thickness), style::themes::active.menu.separator);
}

void celosia::menu::end() {
    if (outside) {
        outside->level--;
        return;
    }
    depth--;
    accessibility::end();
    popup::end();
}

static const celosia::ui::t_kept kept(depth, resting, left_at, asked);
