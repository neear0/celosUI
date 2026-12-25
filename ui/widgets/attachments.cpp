#include "../ui.h"
#include "../system/paths.h"

// attachments(): files in a row, and one under the other when there are many. a picture is a small one of itself, everything else has
// its name, and its kind in capitals

using namespace celosia;
using celosia::widgets::t_file;

static std::string_view name_of(const t_file& file) {
    return !file.name.empty() ? std::string_view(file.name) : std::string_view(file.path).substr(file.path.find_last_of("/\\") + 1);
}

static std::string kind_of(const t_file& file, std::string_view name) { // "PDF"
    const size_t dot = name.rfind('.');
    if (file.folder || dot == name.npos || dot == 0 || name.size() - dot > 9)
        return "";
    std::string out(name.substr(dot + 1));
    for (char& c : out)
        c = c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
    return out;
}

static float width_of(std::string_view text) { return render::text::size(text.data(), text.data() + text.size()).x; }

static bool page(const t_file& file, t_id id, const t_rect& rect, std::string_view name, std::string_view about, const widgets::t_attachment_options& options) {
    const style::t_look::t_attachment& look = style::themes::active.attachment;
    core::layout(rect);
    const bool visible = core::add(rect, id);
    accessibility::item(accessibility::e_role::button, "");
    if (!visible)
        return false;
    bool hovered = false, held = false;
    const bool pressed = core::button(rect, id, &hovered, &held);
    t_drawlist* const drawlist = core::drawlist();
    const float rounding = (float)style::general::rounding, line = rounded(look.border_size * style::scale), text = core::font_size();
    widgets::render_frame_animated(id, rect.min, rect.max, look.fill.get(hovered, held), rounding);
    if (line > 0.f)
        drawlist->rect(rect.min, rect.max, options.failed ? look.failed : look.border, rounding, line);

    const float icon = whole(rect.height() * 0.5f), left = whole(rect.height() * 0.8f);
    const t_vec2 center(rect.min.x + whole(left * 0.5f), rect.center().y);
    const style::themes::t_icons& icons = style::themes::active.icons;
    if (options.sent < 0.f)
        render::spinner(drawlist, center, whole(icon * 0.7f));
    else if (!render::icon(drawlist, file.folder ? icons.folder : icons.file, center, icon, look.about))
        file.folder ? render::folder(drawlist, center, icon, look.about) : render::page(drawlist, center, icon, look.about);

    const float gap = whole(text * 0.3f), height = about.empty() ? text : text * 2.f + gap, top = whole(rect.center().y - height * 0.5f);
    const float room = rect.max.x - rect.min.x - left - whole(style::frame::size_padding.x) - (options.removable ? whole(rect.height() * 0.3f) : 0.f);
    for (const bool first : { true, false }) {
        const std::string_view fits = render::text::fitting(first ? name : about, room);
        if (!fits.empty())
            render::text::draw(drawlist, t_vec2(rect.min.x + left, first ? top : top + text + gap), first ? look.text : options.failed ? look.failed : look.about, fits.data(), fits.data() + fits.size());
    }
    return pressed;
}

celosia::widgets::e_attachment celosia::widgets::attachment(const t_file& file, const t_attachment_options& options) {
    const style::t_look::t_attachment& look = style::themes::active.attachment;
    const std::string_view name = name_of(file);
    const std::string kind = kind_of(file, name);
    const std::string_view about = options.about ? options.about : std::string_view(kind);
    const float size = rounded(look.size * style::scale), text = whole(size * 0.8f), after = whole(style::frame::size_padding.x) + (options.removable ? whole(size * 0.3f) : 0.f);
    const bool picture = !file.folder && has_ending(name, resources::pictures::endings) && !resources::pictures::get(file).failed;
    const float needed = picture ? size : ceilf(text + larger(width_of(name), width_of(about)) + after), width = clamp(needed, size, larger(smaller(rounded(look.width * style::scale), core::room().x), size));
    const t_rect rect(core::cursor(), core::cursor() + t_vec2(width, size));

    core::push_id((int)hash_number((uint32_t)file.contents.size(), hash(file.path.empty() ? name : std::string_view(file.path))));
    const float across = rounded(18.f * style::scale), inset = rounded(4.f * style::scale);
    const t_rect corner(t_vec2(rect.max.x - inset - across, rect.min.y + inset), t_vec2(rect.max.x - inset, rect.min.y + inset + across));
    const t_id remove = core::id("##remove");
    if (options.removable)
        core::hoverable(corner, remove); // it's over the rest, so the mouse is on it first
    static std::string said; // what's before it isn't of use
    said = name;
    const bool pressed = picture ? widgets::picture(file, t_vec2(look.size, look.size), { .how = picture_fills, .button = true, .name = said.c_str() }) : page(file, core::id("##file"), rect, name, about, options);
    const core::t_last all = core::last;
    if (!core::measuring() && rect.overlaps(core::drawlist()->clip())) {
        t_drawlist* const drawlist = core::drawlist();
        const float rounding = (float)style::general::rounding, sending = animations::set(animations::key("sending", all.id), options.sent < 1.f ? 1.f : 0.f, style::themes::active.color_speed);
        if (picture && options.failed)
            drawlist->rect(rect.min, rect.max, look.failed, rounding, larger(rounded(look.border_size * 2.f * style::scale), 1.f));
        const style::scoped fades(style::opacity, style::opacity * sending);
        if (picture && sending > 0.f)
            drawlist->fill_rect(rect.min, rect.max, look.behind, rounding);
        if (picture && options.sent < 0.f)
            render::spinner(drawlist, rect.center(), whole(size * 0.4f), sending);
        else if (sending > 0.f) {
            const float line = rounded(3.f * style::scale), beside = whole(size * 0.14f);
            const t_vec2 from(rect.min.x + beside, rect.max.y - beside * 0.5f - line), to(rect.max.x - beside, from.y + line);
            const float sent = animations::set(animations::key("sent", all.id), saturate(options.sent), style::themes::active.color_speed);
            drawlist->fill_rect(from, to, look.track, line * 0.5f);
            drawlist->fill_rect(from, t_vec2(from.x + larger((to.x - from.x) * sent, line), to.y), look.sent, line * 0.5f);
        }
    }
    if (picture && options.about)
        tooltip(options.about);
    else if (needed > width) // not all of its name shows
        tooltip(said.c_str());
    if (accessibility::active && !core::measuring()) {
        accessibility::name(said.c_str());
        said = about;
        const std::string sending = options.sent < 0.f ? accessibility::words.busy : options.sent < 1.f ? std::to_string((int)(options.sent * 100.f)) + "%" : "";
        for (const std::string_view part : { std::string_view(sending), std::string_view(options.failed ? accessibility::words.failed : "") })
            if (!part.empty())
                (said += said.empty() ? "" : ", ") += part;
        accessibility::help(said.c_str());
    }

    bool removed = false;
    if (options.removable) {
        const bool visible = core::add(corner, remove);
        if (accessibility::active && !core::measuring()) {
            said = accessibility::words.remove;
            if (const size_t at = said.find("%s"); at != said.npos)
                said.replace(at, 2, name);
            accessibility::item(accessibility::e_role::button, "");
            accessibility::name(said.c_str());
        }
        if (visible) {
            bool hovered = false, held = false;
            removed = core::button(corner, remove, &hovered, &held, core::item_no_focus); // the keyboard stays where it is, in the message
            render_frame_animated(remove, corner.min, corner.max, look.remove.get(hovered, held), across * 0.5f);
            if (!render::icon(core::drawlist(), style::themes::active.icons.close, corner.center(), across * 0.7f, look.cross.get(hovered, held)))
                render::cross(core::drawlist(), corner.center(), across * 0.45f, look.cross.get(hovered, held));
        }
        removed |= core::focus_key(all.id, keys::del) || core::focus_key(all.id, keys::backspace);
    }
    core::pop_id();
    core::last = all; // what comes after is about all of it
    return removed ? attachment_removed : pressed ? attachment_clicked : attachment_untouched;
}

static int show(const char* label, const std::vector<t_file>& files, bool removable, int* removed) {
    if (files.empty())
        return -1;
    const t_id id = core::id(label), next = hash("##next", id);
    const bool describes = accessibility::active && !core::measuring();
    int clicked = -1;
    if (describes)
        accessibility::begin(id, accessibility::e_role::list, label, { .count = (int)files.size() });
    core::push_id(label);
    layout::flow((int)files.size(), [&](int i) {
        const bool here = describes && !core::measuring();
        if (here)
            accessibility::begin(core::id("##row"), accessibility::e_role::row, nullptr, { .position = i + 1, .count = (int)files.size() });
        const int before = core::item_count();
        const widgets::e_attachment what = widgets::attachment(files[i], { .removable = removable });
        if (here)
            accessibility::end();
        if (core::measuring())
            return;
        if (what == widgets::attachment_clicked)
            clicked = i;
        else if (what == widgets::attachment_removed) {
            *removed = i;
            if (core::keyboard_in(before)) // it goes on to the one that takes its place
                core::keep(next, smaller(i, (int)files.size() - 2));
        }
        else if (core::kept(next, -1) == i) {
            core::focus(core::last.id);
            core::keep(next, -1);
        }
    });
    core::pop_id();
    if (describes)
        accessibility::end();
    return clicked;
}

int celosia::widgets::attachments(const char* label, const std::vector<t_file>& files) { return show(label, files, false, nullptr); }

int celosia::widgets::attachments(const char* label, std::vector<t_file>* files) {
    int removed = -1;
    const int clicked = show(label, *files, true, &removed);
    if (removed < 0)
        return clicked;
    files->erase(files->begin() + removed);
    ui::animate();
    return -1;
}
