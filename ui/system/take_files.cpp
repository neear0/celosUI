#include "../ui.h"
#include "given.h"
#include "paths.h"
#include <algorithm>
#include <system_error>
#include <utility>

// takes_files(). each call is a place in the window that something can be dropped on. where it's dragged is compared with the places
// of the last frame, those are the ones that show. of several under the mouse it's the smallest: a box in a window that takes files
// too gets its own

using namespace celosia;

namespace {
    struct t_place {
        t_id id = 0, widget = 0; // widget: the one it's for, what's pasted while it has the keyboard goes there
        t_rect rect;             // in the window
        std::string endings;
        bool folders = false, anywhere = false;
        int frame = -1;          // the last one it was there in
    };
    struct t_arrived { // for one of them, until its next frame
        t_id to = 0;
        std::vector<widgets::t_file> files;
        std::shared_ptr<given::t_contents> contents; // of those without a path
        std::vector<size_t> which;                   // of them they are
        bool just_now = true;                        // no frame knew of it yet
    };
    struct t_dragged {
        bool on = false;
        t_vec2 pos;
        given::t_offer offer;
        std::vector<char> folders; // which of the paths are
    };
}
static std::vector<t_place> places;
static std::vector<t_arrived> arrived;
static t_dragged dragged;
static bool takes_drops = false; // the window does
static bool pasting = false;     // that was pressed, and it isn't known yet where the keyboard is
static int frame = -1;

static bool fits(const t_place& place, std::string_view path, bool folder) {
    if (folder || place.endings.empty())
        return !folder || place.folders;
    bool fits = false;
    dialog::each_ending(place.endings, [&](std::string_view ending) {
        const size_t name = path.size() - smaller(ending.size(), path.size());
        fits |= name > 0 && path[name - 1] == '.' && std::equal(ending.begin(), ending.end(), path.begin() + name, [](char a, char b) { return (a | 0x20) == (b | 0x20); });
    });
    return fits;
}

static std::vector<char> folders_of(const std::vector<std::string>& paths) {
    std::vector<char> out;
    std::error_code error;
    for (const std::string& path : paths)
        out.push_back(std::filesystem::is_directory(path_of(path), error));
    return out;
}

static bool takes(const t_place& place, const given::t_offer& offer, const std::vector<char>& folders) { // some of it at least
    for (size_t i = 0; i < offer.paths.size(); i++)
        if (fits(place, offer.paths[i], folders[i]))
            return true;
    return offer.paths.empty() && std::any_of(offer.names.begin(), offer.names.end(), [&](const std::string& name) { return fits(place, name, false); });
}

std::string celosia::given::only_name(std::string_view name) {
    const size_t slash = name.find_last_of("/\\");
    std::string out(slash == name.npos ? name : name.substr(slash + 1));
    for (char& c : out)
        if ((unsigned char)c < 0x20 || std::string_view(":*?\"<>|").find(c) != std::string_view::npos)
            c = '_';
    return out.empty() || out == "." || out == ".." ? "file" : out;
}

static void arrives(const t_place& place, const given::t_offer& offer, const std::vector<char>& folders, const std::shared_ptr<given::t_contents>& contents) {
    t_arrived& one = arrived.emplace_back(place.id);
    for (size_t i = 0; i < offer.paths.size(); i++)
        if (fits(place, offer.paths[i], folders[i]))
            one.files.push_back({ .path = offer.paths[i], .name = utf8_of(path_of(offer.paths[i]).filename()) });
    if (!offer.paths.empty())
        return;
    one.contents = contents;
    for (size_t i = 0; i < offer.names.size(); i++)
        if (fits(place, offer.names[i], false)) {
            one.files.push_back({ .name = given::only_name(offer.names[i]) });
            one.which.push_back(i);
        }
}

static const t_place* under_drag(int since) { // of the places that were there since that frame
    const auto area = [](const t_place& place) { return place.rect.width() * place.rect.height(); };
    const t_place* found = nullptr;
    for (const t_place& place : places)
        if (dragged.on && place.frame >= since && place.rect.contains(dragged.pos) && (!found || area(place) < area(*found)) && takes(place, dragged.offer, dragged.folders))
            found = &place;
    return found;
}

bool celosia::given::drag(t_vec2 pos, const t_offer& offer) {
    const bool another = !dragged.on || dragged.offer.paths != offer.paths || dragged.offer.names != offer.names;
    if (another)
        dragged = { .on = true, .offer = offer, .folders = folders_of(offer.paths) };
    if (another || pos.x != dragged.pos.x || pos.y != dragged.pos.y) // it's told over and over
        windows::happened();
    dragged.pos = pos;
    return under_drag(core::frame()) != nullptr;
}

void celosia::given::drag_ends() {
    dragged = {};
    windows::happened();
}

bool celosia::given::drop(const std::shared_ptr<t_contents>& contents) {
    const t_place* const place = under_drag(core::frame());
    if (place)
        arrives(*place, dragged.offer, dragged.folders, contents);
    drag_ends();
    return place != nullptr;
}

std::shared_ptr<given::t_contents> celosia::given::just(std::vector<unsigned char> file) {
    const auto out = std::make_shared<t_contents>();
    out->files.push_back(std::move(file));
    out->there = true;
    return out;
}

static bool paste(const t_place& place) { // false when there's nothing for it in the clipboard
    const given::t_offer offer = given::in_clipboard();
    const std::vector<char> folders = folders_of(offer.paths);
    if ((offer.paths.empty() && offer.text) || !takes(place, offer, folders)) // a picture along with a text is one of the text, of a table for example
        return false;
    arrives(place, offer, folders, offer.paths.empty() ? given::copied(offer) : nullptr);
    return true;
}

static bool paste_first(t_id text_box) {
    const auto place = std::find_if(places.begin(), places.end(), [text_box](const t_place& one) { return one.frame >= core::frame() - 1 && one.widget == text_box; });
    return place != places.end() && paste(*place);
}

static void begin_frame() { // at the first one in it
    if (std::exchange(frame, core::frame()) == core::frame())
        return;
    std::erase_if(places, [](const t_place& place) { return place.frame < core::frame() - 1; });
    std::erase_if(arrived, [](t_arrived& one) {
        if (std::exchange(one.just_now, false))
            ui::animate(); // it's only known in the next one whether the place is still there
        return std::none_of(places.begin(), places.end(), [&](const t_place& place) { return place.id == one.to; });
    });
    if (!std::exchange(takes_drops, true))
        given::take_drops();
    input::paste_first = ::paste_first;
    if (pasting) // no widget had the keyboard and took it
        if (const auto place = std::find_if(places.begin(), places.end(), [](const t_place& one) { return one.anywhere; }); place != places.end())
            paste(*place);
    const bool control = input::key_down(keys::control) && !input::key_down(keys::alt), shift = input::key_down(keys::shift);
    pasting = !core::typing() && ((control && input::key_pressed('V', false)) || (shift && input::key_pressed(keys::insert, false)));
    if (pasting)
        ui::animate();
}

static std::vector<widgets::t_file> take(t_id id) {
    std::vector<widgets::t_file> out;
    std::erase_if(arrived, [&](t_arrived& one) {
        if (one.to != id || (one.contents && !one.contents->there))
            return false;
        for (size_t i = 0; i < one.which.size(); i++)
            if (one.which[i] < one.contents->files.size())
                one.files[i].contents = std::move(one.contents->files[one.which[i]]);
        for (widgets::t_file& file : one.files)
            if (!file.path.empty() || !file.contents.empty())
                out.push_back(std::move(file));
        return true;
    });
    return out;
}

static void draw(const t_place& place, const t_rect& rect, const char* text) { // over what's there, while something is dragged that fits
    const bool fits = dragged.on && takes(place, dragged.offer, dragged.folders);
    const t_id key = animations::key("takes_files", place.id);
    if (!fits && animations::get(key) == 0.f)
        return;
    const style::t_look::t_drop& look = style::themes::active.drop;
    const float shown = animations::set(key, fits ? 1.f : 0.f, look.speed);
    const float over = animations::set(animations::key("dropped_here", place.id), fits && under_drag(core::frame() - 1) == &place ? 1.f : 0.f, look.speed);
    core::t_surface* const surface = core::begin_surface(place.id, core::t_surface::popup, rect.min, rect.size(), t_vec2());
    surface->shown = true;
    const style::scoped fades(style::opacity, style::opacity * shown);
    const auto between = [over](const style::t_tone& a, const style::t_tone& b) { return t_color(lerp(a.get(), b.get(), over)); };
    const float line = larger(1.f, rounded(look.border_size * style::scale)), rounding = (float)style::general::rounding;
    t_drawlist* const list = core::drawlist();
    list->fill_rect(rect.min, rect.max, between(look.fill, look.fill_over), rounding);
    list->rect(rect.min, rect.max, between(look.border, look.border_over), rounding, line);
    if (over > 0.f) {
        const std::string_view fitting = render::text::fitting(text, rect.width() - line * 6.f);
        const t_vec2 size = render::text::size(fitting.data(), fitting.data() + fitting.size());
        render::text::draw(list, whole(rect.center() - size * 0.5f), style::t_tone(look.text).alpha(over), fitting.data(), fitting.data() + fitting.size());
    }
    core::end_surface();
}

std::vector<widgets::t_file> celosia::widgets::takes_files(const t_takes_options& options) {
    if (core::measuring() || core::disabled || core::popup_level() != core::popup_count()) // it's under a popup
        return {};
    if (!core::trial)
        begin_frame();
    const core::t_last last = core::last;
    const t_id id = hash("##takes_files", options.anywhere || !last.id ? core::id("##takes_files") : last.id);
    const float margin = options.anywhere ? whole(style::general::spacing.y) : 0.f;
    t_rect rect = options.anywhere ? t_rect(t_vec2(0.f, 0.f), ui::display_size) : core::in_window(last.rect);
    rect.expand(t_vec2(-margin, -margin));
    if (!options.anywhere)
        rect.clip(core::clip_in_window(last.surface));

    auto place = std::find_if(places.begin(), places.end(), [id](const t_place& one) { return one.id == id; });
    if (rect.width() <= 0.f || rect.height() <= 0.f || (core::trial && place == places.end()))
        return {};
    if (!core::trial) {
        if (place == places.end())
            place = places.insert(places.end(), t_place { .id = id });
        place->widget = last.id;
        place->rect = rect;
        place->folders = options.folders;
        place->anywhere = options.anywhere;
        if (place->endings != options.endings)
            place->endings = options.endings;
        place->frame = core::frame();
        if (pasting && last.id && core::keyboard_item() == last.id) {
            pasting = false;
            paste(*place);
        }
    }
    t_rect in_ui(core::from_window(rect.min), core::from_window(rect.max));
    if (in_ui.min.x > in_ui.max.x)
        std::swap(in_ui.min.x, in_ui.max.x);
    draw(*place, in_ui, options.text ? options.text : dialog::words.drop);
    return core::trial ? std::vector<t_file>() : take(id);
}

static const ui::t_kept kept(ui::of_ui, places, arrived, dragged, pasting, frame);
static const ui::t_kept window_kept(ui::of_window, takes_drops);
