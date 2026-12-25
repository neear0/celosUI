#include "../ui.h"

// picture(). resources::pictures reads them, here is how large they are and what shows until they're there

using namespace celosia;
using namespace celosia::resources;

static bool show(const pictures::t_from& from, t_id number, std::string_view file_name, t_vec2 size, const widgets::t_picture_options& options) {
    const auto& look = style::themes::active.picture;
    const auto pixels = [](float size) { return size < 0.f ? smaller(-rounded(-size * style::scale), -FLT_MIN) : rounded(size * style::scale); };
    const t_vec2 room = core::item_size(t_vec2(pixels(size.x), pixels(size.y)), core::fill_width(FLT_MAX), FLT_MAX);
    const auto limited = [](float room) { return room < FLT_MAX; };

    pictures::t_picture picture = pictures::get(from);
    const t_vec2 own = picture.size * style::scale;
    t_vec2 place, shown;
    if (own.x > 0.f && options.how == widgets::picture_fills) {
        const t_vec2 whole_one = limited(room.x) || limited(room.y) ? pictures::fitting(own, room) : pictures::fitting(own, own);
        place = t_vec2(limited(room.x) ? rounded(room.x) : whole_one.x, limited(room.y) ? rounded(room.y) : whole_one.y);
        shown = pictures::fitting(own, place, true);
    }
    else if (own.x > 0.f) {
        place = shown = pictures::fitting(own, smaller(room, own));
        if (options.how == widgets::picture_inside)
            place = t_vec2(limited(room.x) ? rounded(room.x) : shown.x, limited(room.y) ? rounded(room.y) : shown.y);
    }
    else { // it isn't known, most are like this
        place.x = limited(room.x) ? rounded(room.x) : limited(room.y) ? rounded(room.y * 4.f / 3.f) : rounded(160.f * style::scale);
        place.y = limited(room.y) ? rounded(room.y) : rounded(place.x * 0.75f);
    }

    const t_id id = core::id((int)number);
    const t_rect rect(core::cursor(), core::cursor() + place);
    core::layout(rect);
    const bool visible = core::add(rect, options.button ? id : 0);
    static std::string name; // what's before it isn't of use
    if (accessibility::active || (visible && picture.failed))
        name = options.name ? std::string_view(options.name) : file_name.substr(file_name.find_last_of("/\\") + 1);
    accessibility::item(options.button ? accessibility::e_role::button : accessibility::e_role::image, name.c_str());
    if (!visible)
        return false;
    bool hovered = false, held = false;
    const bool pressed = options.button && core::button(rect, id, &hovered, &held);

    if (own.x > 0.f)
        picture = pictures::get(from, shown * ui::framebuffer_scale);
    t_drawlist* const drawlist = core::drawlist();
    const float rounding = options.rounding >= 0.f ? options.rounding * style::scale : (float)style::general::rounding;
    const float there = animations::set(animations::key("picture", id), picture.texture ? 1.f : 0.f, look.speed);
    const auto faded = [](const style::t_tone& tone, float amount) {
        t_vec4 color = tone.get();
        color.w *= amount;
        return packed(color);
    };
    if (there < 1.f)
        drawlist->fill_rect(rect.min, rect.max, faded(look.fill, 1.f - there), rounding);
    if (picture.failed && place.y >= core::font_size()) {
        const float gap = style::frame::size_padding.x;
        const std::string_view text = render::text::fitting(name, place.x - gap * 2.f);
        const t_vec2 size = render::text::size(text.data(), text.data() + text.size());
        render::text::draw(drawlist, whole(rect.center() - size * 0.5f), look.text, text.data(), text.data() + text.size());
    }
    t_rect on = rect; // the picture's
    if (picture.texture) {
        t_vec2 uv_min, uv_max(1.f, 1.f);
        if (options.how == widgets::picture_fills) { // whole pixels of it, so they are the screen's
            const t_vec2 cut = whole((shown - place) * 0.5f);
            uv_min = cut / shown, uv_max = (cut + place) / shown;
        }
        else {
            on.min = rect.min + whole((place - shown) * 0.5f);
            on.max = on.min + shown;
        }
        drawlist->image(picture.texture, on.min, on.max, uv_min, uv_max, packed(t_vec4(1.f, 1.f, 1.f, style::opacity * there)), rounding);
    }
    if (options.button) {
        const t_color over = animations::set(animations::key("picture_over", id), look.over.get(hovered, held).get(), style::themes::active.color_speed);
        if (over.value.w > 0.f)
            drawlist->fill_rect(on.min, on.max, over, rounding);
    }
    const float line = rounded(look.border_size * style::scale);
    if (line > 0.f && picture.opaque)
        drawlist->rect(on.min, on.max, look.border, rounding, line);
    return pressed;
}

bool celosia::widgets::picture(std::string_view path, t_vec2 size, const t_picture_options& options) { return show(path, hash(path), path, size, options); }

bool celosia::widgets::picture(const t_file& file, t_vec2 size, const t_picture_options& options) {
    if (!file.path.empty())
        return picture(std::string_view(file.path), size, options);
    return show(file, hash_number((uint32_t)file.contents.size(), hash(file.name)), file.name, size, options);
}
