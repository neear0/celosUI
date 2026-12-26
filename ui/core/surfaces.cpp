#include "../ui.h"

// the surfaces widgets go on: the window the ui fills, scroll areas inside it and popups over it, on core's surfaces.
// scrolling is smooth: the mouse wheel and dragging the scrollbar set where a surface scrolls to, begin_surface() eases
// its scroll there. with a touchpad it goes along with the fingers

using celosia::core::t_surface;

void celosia::window::begin(const char* name, t_vec2 pos, t_vec2 size) {
    core::begin_surface(hash(name), t_surface::window, pos, whole(size), t_vec2(0.f, 0.f));
}

void celosia::window::end() {
    core::end_surface();
}

void celosia::scroll_area::begin(t_id id, t_vec2 size) {
    t_surface* parent = core::surface();
    const t_id area_id = hash_of(id, parent->id);
    if (const t_surface* existing = core::find(area_id); existing && existing->frame == core::frame() && !core::measuring())
        core::repeated_id(id);
    // on whole pixels, end() lays it out from where it ends up
    t_surface* area = core::begin_surface(area_id, t_surface::scroll_area, parent->cursor, whole(size), t_vec2(0.f, 0.f));
    parent->cursor = area->pos;
}

void celosia::scroll_area::begin(const char* name, t_vec2 size) {
    begin(core::id(name), size);
}

void celosia::scroll_area::end() {
    const t_vec2 size = core::surface()->size;
    core::end_surface();
    core::layout(size);
}

float celosia::core::wheel_step(float room) {
    const float lines = 5.f * font_size();
    return (input::wheel_is_exact() ? lines : whole(smaller(lines, room * 0.67f))) * style::general::scroll_multiplier;
}

void celosia::core::scroll_by(t_surface* s, float notches) {
    const float step = wheel_step(s->inner.height()) * notches;
    if (input::wheel_is_exact()) {
        const double to = clamp(s->scroll_target - step, 0.0, s->scroll_max), by = to - s->scroll_target;
        s->scroll_target = to;
        s->scroll_eased = clamp(s->scroll_eased + by, 0.0, s->scroll_max); // what a wheel has begun goes on
        if (by == 0.0 && input::wheel_to_side() == 0.f)
            input::stop_wheel();
        return;
    }
    // from where it's heading, so quick wheel ticks add up. without a scrollbar there's nothing to ease
    s->scroll_target = clamp((s->scrollbar ? s->scroll_target : s->scroll) - step, 0.0, s->scroll_max);
}

namespace {
    struct t_grabbed { // a scrollbar, by the mouse
        t_id id = 0;
        float from_center = 0.f;    // where on its grab, it stays there under the mouse
        float clicked_at = 0.f;
        t_id next_to = 0;           // the mouse isn't on it, but close
        t_id clicked_next_to = 0;   // in the frame before
    };
}
static t_grabbed grabbed;

static t_rect scrollbar_rect(const celosia::core::t_surface* s) { return t_rect(larger(s->pos.x, s->pos.x + s->size.x - celosia::style::scrollbar::width), s->inner.min.y, s->pos.x + s->size.x, s->inner.max.y); }
static float scrollbar_shows(const t_rect& frame) { // it fades out while it's too short to grab
    if (frame.width() <= 0.f || frame.height() <= 0.f)
        return 0.f;
    const float around = celosia::style::frame::size_padding.y * 2.f;
    return frame.height() < celosia::core::font_size() + around ? saturate((frame.height() - celosia::core::font_size()) / around) : 1.f;
}

void celosia::core::next_to_scrollbar(t_surface* s) {
    t_rect rect = scrollbar_rect(s);
    if (trial || scrollbar_shows(rect) < 1.f)
        return;
    rect.max.x = rect.min.x;
    rect.min.x -= rounded(8.f * style::scale);
    const float clipped = std::exchange(s->clip.max.x, larger(s->clip.max.x, rect.max.x)); // the padding isn't part of it
    const t_id id = hash("#SCROLLY", s->id);
    bool hovered = false;
    button(rect, id, &hovered, nullptr, item_no_focus | item_moves);
    s->clip.max.x = clipped;
    if (hovered)
        grabbed.next_to = id;
    else if (grabbed.next_to == id)
        grabbed.next_to = 0;
    if (activated(id) && grabbed.id != id) {
        grabbed.clicked_next_to = id;
        grabbed.clicked_at = input::mouse_pos().y;
    }
}

void celosia::core::scrollbar(t_surface* s) {
    const t_rect frame = scrollbar_rect(s);
    const float alpha = scrollbar_shows(frame);
    if (alpha <= 0.f)
        return;
    const t_grabbed before = grabbed;

    t_rect bb = frame;
    bb.expand(t_vec2(-clamp(whole((frame.width() - 2.f) * 0.5f), 0.f, 3.f), -clamp(whole((frame.height() - 2.f) * 0.5f), 0.f, 3.f)));
    const float track = bb.height();

    // the grab is as big as the part that shows, never shorter than grab_min
    const int64_t visible = (int64_t)s->inner.height(), total = (int64_t)smaller(s->content_height + s->padding.y * 2.f, 1e15);
    const int64_t total_or_visible = larger(larger(total, visible), (int64_t)1);
    const float grab_height = clamp(track * ((float)visible / (float)total_or_visible), style::scrollbar::grab_min, track);
    const float grab_norm = grab_height / track;

    const t_id id = hash("#SCROLLY", s->id);
    add(frame, id, item_no_focus);
    bool hovered, held;
    button(frame, id, &hovered, &held, item_no_focus | item_moves);
    hovered |= grabbed.next_to == id;
    if (activated(id))
        grabbed.clicked_at = input::mouse_pos().y;
    if (grabbed.clicked_next_to == id) {
        grabbed.clicked_next_to = 0;
        held = true; // however short that click was
    }
    if (!held && grabbed.id == id)
        grabbed.id = 0;

    const int64_t scroll_max = larger((int64_t)1, total - visible);
    int64_t scroll = (int64_t)s->scroll;
    float grab_v = saturate((float)((double)scroll / scroll_max)) * (track - grab_height) / track;
    if (held && alpha >= 1.f && grab_norm < 1.f) {
        const auto on_track = [&](float y) { return saturate((y - bb.min.y) / track); };
        const float mouse = on_track(input::mouse_pos().y);
        hover(id);
        bool seek = false; // clicked off the grab, it jumps there
        if (grabbed.id != id) {
            grabbed.id = id;
            const float clicked = on_track(grabbed.clicked_at);
            seek = clicked < grab_v || clicked > grab_v + grab_norm;
            grabbed.from_center = seek ? 0.f : clicked - grab_v - grab_norm * 0.5f;
        }
        const double scroll_norm = saturate((mouse - grabbed.from_center - grab_norm * 0.5f) / (1.f - grab_norm));
        scroll = (int64_t)(scroll_norm * scroll_max);
        grab_v = saturate((float)((double)scroll / scroll_max)) * (track - grab_height) / track;
        if (seek)
            grabbed.from_center = mouse - grab_v - grab_norm * 0.5f;
        s->scroll_target = scroll_norm * scroll_max;
    }
    if (trial)
        grabbed = before;

    const style::t_look::t_scrollbar& look = style::themes::active.scrollbar;
    t_drawlist* drawlist = s->parent ? &s->parent->drawlist : &s->drawlist; // a scroll area's goes into what it's in, before its content
    const float rounding = s->kind == t_surface::popup ? (float)style::general::rounding_popup : 0.f;
    drawlist->fill_rect(frame.min, frame.max, look.track, rounding, corners::top_right | corners::bottom_right);
    t_vec4 grab = look.grab.get(hovered, held).get();
    grab.w *= alpha;
    const t_rect grab_rect(bb.min.x, lerp(bb.min.y, bb.max.y, grab_v), bb.max.x, lerp(bb.min.y, bb.max.y, grab_v) + grab_height);
    drawlist->fill_rect(grab_rect.min, grab_rect.max, t_color(animations::set(animations::key("scrollbar_grab", s->id), grab, style::themes::active.color_speed)), style::scrollbar::rounding);
}

void celosia::popup::open(t_id id) {
    core::open_popup(id);
}

bool celosia::popup::is_open(t_id id) {
    return core::popup_open(id);
}

static t_vec2 fit_size(t_vec2 content, t_vec2 padding, float min_width, float max_height) { // what's in it with the padding around it, within the limits
    const bool constrained = min_width > 0.f || max_height < FLT_MAX;
    const auto constrain = [&](t_vec2 size) {
        if (constrained)
            size = whole(t_vec2(larger(size.x, min_width), smaller(size.y, max_height)));
        return larger(size, t_vec2(4.f, 4.f));
    };
    const t_vec2 room = celosia::ui::display_size - t_vec2(celosia::style::general::popup_margin, celosia::style::general::popup_margin) * 2.f;
    t_vec2 size = clamp(content + padding * 2.f, t_vec2(4.f, 4.f), larger(t_vec2(4.f, 4.f), room));
    if (constrain(size).y - padding.y * 2.f < content.y) // it'll scroll, the scrollbar takes room next to the content
        size.x += celosia::style::scrollbar::width;
    return constrain(size);
}

static t_vec2 place(const t_rect& anchor, t_vec2 size) { // under the anchor, above it when there's no room below, inside the window's edges
    const float margin = celosia::style::general::popup_margin;
    t_rect room = celosia::core::window_rect();
    room.expand(t_vec2(room.width() > margin * 2.f ? -margin : 0.f, room.height() > margin * 2.f ? -margin : 0.f));
    const t_vec2 tries[] = {
        t_vec2(anchor.min.x, anchor.max.y),                   // below, from the left edge
        t_vec2(anchor.min.x, anchor.min.y - size.y),          // above, from the left edge
        t_vec2(anchor.max.x - size.x, anchor.max.y),          // below, from the right edge
        t_vec2(anchor.max.x - size.x, anchor.min.y - size.y), // above, from the right edge
    };
    for (const t_vec2& pos : tries)
        if (room.contains(t_rect(pos, pos + size)))
            return pos;
    // as far to the side as it has to be, and over the anchor only when there's no room above it and below
    const float x = larger(smaller(anchor.min.x + size.x, room.max.x) - size.x, room.min.x), above = anchor.min.y - size.y;
    return t_vec2(x, anchor.max.y + size.y <= room.max.y ? anchor.max.y : above >= room.min.y ? above : larger(room.max.y - size.y, room.min.y));
}

void celosia::popup::glass(t_surface* surface) { // frosted, over whatever is behind the popup, all the way to its edges
    t_drawlist* drawlist = &surface->drawlist;
    const t_vec2 min = surface->pos, max = surface->pos + surface->size;
    const float rounding = (float)style::general::rounding_popup;
    drawlist->push_clip(min, max);
    if (accessibility::more_contrast || !effects::draw(drawlist, min, max, style::fills::popup, { .rounding = rounding, .color = style::themes::active.popup.tint.get() }))
        effects::blur(drawlist, min, max, style::themes::active.popup.tint, rounding, style::window::glass_blur);
    effects::noise(drawlist, min, max, style::window::noise, rounding);
    drawlist->pop_clip();
}

void celosia::popup::border(t_surface* surface) {
    const style::t_look::t_popup& look = style::themes::active.popup;
    surface->drawlist.rect(surface->pos, surface->pos + surface->size, look.border, (float)style::general::rounding_popup, larger(1.f, rounded(look.border_size * style::scale)));
}

t_vec2 celosia::popup::place(const t_rect& anchor, t_vec2 size) { return ::place(anchor, size); }

t_surface* celosia::popup::begin_floating(t_id id, t_vec2 pos, t_vec2 size, t_vec2 padding, bool under_mouse) {
    t_surface* surface = core::begin_surface(id, t_surface::popup, pos, size, padding);
    surface->shown = true; // its size is known, there's no frame to wait for
    surface->floating = under_mouse;
    glass(surface);
    return surface;
}

bool celosia::popup::begin_centered(t_id id, t_vec2 padding, float width) {
    if (!is_open(id))
        return false;
    const t_surface* existing = core::find(id);
    const t_vec2 size = fit_size(t_vec2(width - padding.x * 2.f, existing ? (float)existing->content_height : 0.f), padding, 0.f, FLT_MAX);
    core::begin_popup();
    glass(core::begin_surface(id, t_surface::popup, core::window_rect().min + (ui::display_size - size) * 0.5f, size, padding));
    core::surface()->item_width = size.x - padding.x * 2.f;
    return true;
}

bool celosia::popup::begin(t_id id, const t_rect& anchor, t_vec2 padding, float min_width, float max_height) {
    if (!is_open(id))
        return false;

    // sized to what it held last frame. the frame it opens it isn't shown, there's nothing to size it by yet
    const t_surface* existing = core::find(id);
    const t_vec2 size = fit_size(existing ? t_vec2(existing->content_width, (float)existing->content_height) : t_vec2(0.f, 0.f), padding, min_width, max_height);
    const t_vec2 pos = existing && existing->frame == core::frame() - 1 ? ::place(anchor, size) : anchor.bottom_left();

    core::begin_popup();
    glass(core::begin_surface(id, t_surface::popup, pos, size, padding));
    return true;
}

void celosia::popup::end() {
    core::end_surface();
    core::end_popup();
}

void celosia::popup::close_current() {
    core::close_popup();
}

static const celosia::ui::t_kept kept(grabbed);
