#include "../ui.h"
#include "../resources/loading.h"
#include "folders.h"
#include "paths.h"
#include <algorithm>
#include <optional>
#include <utility>

// celosui's own window to pick files in, for where the system has none: a small window manager on linux mostly comes without a
// portal. folders are read by another thread, a slow one only takes longer itself. the keyboard stays in the box that's typed
// into, which leaves up and down to the list

using namespace celosia;
using dialog::t_pick;
using dialog::words;
namespace fs = std::filesystem;

namespace {
    enum e_column { by_name, by_size, by_time, column_count };

    class t_browser {
    public:
        explicit t_browser(const std::shared_ptr<t_pick>& pick);
        ~t_browser() { if (pick->state != t_pick::answered) dialog::answer(*pick, {}); }
        void draw();
    private:
        void go(const std::string& to);
        void go_up();
        void go_back();
        void go_to_typed();
        void read();
        void fit();
        bool fits(const t_file_entry& entry) const;
        void take_keys();
        void move(int by, bool more);
        void pick_one(int row, bool add, bool up_to);
        void press(int row);
        void accept();
        void save_as(const std::string& path);
        void finish(const std::vector<std::string>& paths) { dialog::answer(*pick, paths, kind); }

        void top();
        void crumbs();
        void side_list();
        void list();
        void columns();
        void list_row(int row, const t_rect& rect);
        void bottom();
        void questions();

        const std::shared_ptr<t_pick> pick;
        std::string folder;               // the one that shows
        std::vector<std::string> before;  // and those it came from
        std::string next, came_from;      // the one that's being read, and what's picked in it once it's there
        bool returns = false;             // to one of those
        std::optional<t_loading<t_folder>> reading;
        std::optional<t_loading<std::vector<t_place>>> places;
        t_folder all;
        std::vector<int> rows;            // the entries that fit, in the order they show
        std::vector<char> picked;         // by entry
        int at = -1, from = -1;           // the row the keys are on, and the one shift+click starts from
        bool show_at = false;             // it has to come into view
        std::string find, name;
        t_id find_box = 0, name_box = 0;  // one of them has the keyboard to begin with
        int kind = 0, clicks = 0;
        e_column sorted_by = by_name;
        bool backwards = false, hidden_too = false, first_frame = true, had_focus = true, asks_name = false;
        std::string new_folder, to_replace; // while it's asked about
    };
}

// texts and paths

static char low(char c) { return c >= 'A' && c <= 'Z' ? (char)(c | 0x20) : c; }
static bool contains(std::string_view text, std::string_view part) {
    return std::search(text.begin(), text.end(), part.begin(), part.end(), [](char a, char b) { return low(a) == low(b); }) != text.end() || part.empty();
}

static std::string size_text(uint64_t bytes) {
    static constexpr const char* units[] = { "B", "kB", "MB", "GB", "TB", "PB", "EB" };
    double size = (double)bytes;
    int unit = 0;
    for (; size >= 999.5; unit++)
        size /= 1000.0;
    char text[32];
    snprintf(text, sizeof(text), unit > 0 && size < 9.95 ? "%.1f %s" : "%.0f %s", size, units[unit]);
    return text;
}

static std::string time_text(std::time_t time) {
    std::tm parts = {};
#ifdef _WIN32
    localtime_s(&parts, &time);
#else
    localtime_r(&time, &parts);
#endif
    char text[32] = "";
    if (time > 0)
        strftime(text, sizeof(text), words.time, &parts);
    return text;
}

#ifdef _WIN32
static bool at_home(std::string_view typed) { return typed == "~" || typed.starts_with("~/") || typed.starts_with("~\\"); }
static bool is_path(std::string_view typed) { return at_home(typed) || typed.starts_with('/') || typed.starts_with('\\') || (typed.size() > 1 && typed[1] == ':'); }
#else
static bool at_home(std::string_view typed) { return typed == "~" || typed.starts_with("~/"); }
static bool is_path(std::string_view typed) { return at_home(typed) || typed.starts_with('/'); }
#endif

static fs::path full_path(const std::string& typed, const std::string& folder) { // "~/a", "/a", or "a" in the folder
    return at_home(typed) ? path_of(home_folder() + typed.substr(1)) : path_of(folder) / path_of(typed);
}

// what it does

t_browser::t_browser(const std::shared_ptr<t_pick>& pick) : pick(pick), name(pick->options.name) {
    places.emplace([home_name = words.home, computer_name = words.computer] { return find_places(home_name, computer_name); });
    fs::path start = path_of(pick->options.folder);
    std::error_code error;
    while (!start.empty() && !fs::is_directory(start, error)) // it may be gone
        start = start.has_relative_path() ? start.parent_path() : fs::path();
    go(start.empty() ? home_folder() : utf8_of(start));
}

void t_browser::read() {
    reading.emplace([to = next] { return read_folder(to); });
}

void t_browser::go(const std::string& to) {
    next = tidy(path_of(to));
    came_from.clear();
    returns = false;
    if (is_path(find))
        find.clear();
    read();
}

void t_browser::go_up() {
    const fs::path here = path_of(folder);
    if (!here.has_relative_path())
        return;
    go(utf8_of(here.parent_path()));
    came_from = utf8_of(here.filename());
}

void t_browser::go_back() {
    if (before.empty())
        return;
    go(std::string(before.back()));
    before.pop_back();
    returns = true;
    if (const fs::path here = path_of(folder); here.parent_path() == path_of(next))
        came_from = utf8_of(here.filename());
}

bool t_browser::fits(const t_file_entry& entry) const {
    if ((!hidden_too && entry.hidden) || (!is_path(find) && !contains(entry.name, find)))
        return false;
    if (entry.folder || pick->what == t_pick::folder)
        return entry.folder;
    const std::vector<dialog::t_file_kind>& kinds = pick->options.kinds;
    bool fits = kinds.empty() || kinds[kind].endings.empty();
    if (!fits)
        dialog::each_ending(kinds[kind].endings, [&](std::string_view ending) {
            const std::string_view text = entry.name;
            fits |= text.size() > ending.size() && text[text.size() - ending.size() - 1] == '.' && contains(text.substr(text.size() - ending.size()), ending);
        });
    return fits;
}

void t_browser::fit() {
    const int entry_at = at >= 0 && at < (int)rows.size() ? rows[at] : -1;
    rows.clear();
    for (int i = 0; i < (int)all.entries.size(); i++)
        if (fits(all.entries[i]))
            rows.push_back(i);
        else
            picked[i] = false;
    if (sorted_by != by_name || backwards) // that's how they come
        std::sort(rows.begin(), rows.end(), [this](int a, int b) {
            const t_file_entry& one = all.entries[a], & other = all.entries[b];
            if (one.folder != other.folder)
                return one.folder;
            if (sorted_by == by_size && one.size != other.size)
                return (one.size < other.size) != backwards;
            if (sorted_by == by_time && one.changed != other.changed)
                return (one.changed < other.changed) != backwards;
            return sorted_by == by_name ? a > b : a < b;
        });
    at = from = (int)(std::find(rows.begin(), rows.end(), entry_at) - rows.begin());
    if (at == (int)rows.size())
        at = from = -1;
}

void t_browser::pick_one(int row, bool add, bool up_to) {
    if (row < 0 || row >= (int)rows.size())
        return;
    const bool several = pick->options.several && pick->what == t_pick::files;
    if (!several || !add)
        std::fill(picked.begin(), picked.end(), (char)false);
    if (several && up_to && from >= 0)
        for (int i = smaller(from, row); i <= larger(from, row); i++)
            picked[rows[i]] = true;
    else {
        picked[rows[row]] = !(several && add && picked[rows[row]]);
        from = row;
    }
    at = row;
    show_at = true;
    if (const t_file_entry& entry = all.entries[rows[row]]; pick->what == t_pick::save && !entry.folder)
        name = entry.name;
}

void t_browser::press(int row) { // a double click, or enter
    const t_file_entry& entry = all.entries[rows[row]];
    if (entry.folder)
        go(utf8_of(path_of(folder) / path_of(entry.name)));
    else
        accept();
}

void t_browser::save_as(const std::string& path) {
    std::error_code error;
    const std::vector<dialog::t_file_kind>& kinds = pick->options.kinds;
    const std::string full = kinds.empty() ? path : dialog::with_ending(path, kinds[kind].endings);
    if (fs::is_directory(path_of(path), error))
        go(path);
    else if (!fs::is_directory(path_of(path).parent_path(), error))
        widgets::toast(words.missing, widgets::toast_warning);
    else if (fs::exists(path_of(full), error)) {
        to_replace = full;
        dialog::open(words.replace_title);
    }
    else
        finish({ full });
}

void t_browser::accept() {
    if (pick->what == t_pick::save) {
        if (!name.empty())
            save_as(tidy(full_path(name, folder)));
        return;
    }
    std::vector<std::string> paths;
    for (const int row : rows)
        if (picked[row])
            paths.push_back(utf8_of(path_of(folder) / path_of(all.entries[row].name)));
    if (pick->what == t_pick::folder)
        finish({ paths.empty() ? folder : paths.front() });
    else if (paths.size() == 1 && at >= 0 && all.entries[rows[at]].folder)
        go(paths.front());
    else {
        std::error_code error;
        std::erase_if(paths, [&](const std::string& path) { return fs::is_directory(path_of(path), error); });
        if (!paths.empty())
            finish(paths);
    }
}

void t_browser::go_to_typed() { // a path in the box to find something with
    const fs::path to = full_path(find, folder);
    std::error_code error;
    if (fs::is_directory(to, error))
        go(utf8_of(to));
    else if (fs::exists(to, error) && pick->what == t_pick::files)
        finish({ tidy(to) });
    else
        widgets::toast(words.missing, widgets::toast_warning);
}

void t_browser::move(int by, bool more) {
    if (rows.empty())
        return;
    const int last = (int)rows.size() - 1;
    pick_one(at < 0 ? (by > 0 ? 0 : last) : clamp(at + by, 0, last), more, more);
    accessibility::announce(all.entries[rows[at]].name.c_str(), true);
}

void t_browser::take_keys() {
    if (core::popup_count() > 0 || core::trial)
        return;
    const bool alt = input::key_down(keys::alt), control = input::key_down(keys::control), shift = input::key_down(keys::shift);
    if (alt && input::key_pressed(keys::up, false))
        go_up();
    else if (alt && input::key_pressed(core::arrow(keys::left), false))
        go_back();
    else if (control && input::key_pressed('H', false)) {
        hidden_too = !hidden_too;
        fit();
    }
    else if (input::key_pressed(keys::f1 + 4, false))
        read();
    if (alt)
        return;
    const t_id main_box = name_box ? name_box : find_box;
    for (const input::t_typed& typed : input::typed()) // what's typed goes there, wherever the keyboard is
        if (!core::edited() && !control && typed.character > ' ')
            core::edit(main_box);
    const t_id typed_in = core::edited();
    if (typed_in && (typed_in == find_box || typed_in == name_box)) {
        for (; input::take(keys::up); move(-1, false));
        for (; input::take(keys::down); move(1, false));
        for (const int key : { keys::up, keys::down }) // with shift it's more of them
            if (shift && input::key_pressed(key))
                move(key == keys::up ? -1 : 1, true);
        const int page = larger((int)(ui::size.y / core::frame_height()) - 6, 1);
        for (const int key : { keys::page_up, keys::page_down })
            if (input::key_pressed(key))
                move(key == keys::page_up ? -page : page, shift);
        if (typed_in == find_box && find.empty()) {
            for (const input::t_typed& typed : input::typed())
                if (typed.key == keys::backspace) {
                    go_up();
                    break;
                }
            if (control && input::key_pressed('A', false) && pick->options.several)
                for (const int row : rows)
                    picked[row] = !all.entries[row].folder;
        }
    }
    if (input::take(keys::escape)) {
        if (find.empty())
            platform::close();
        find.clear();
        fit();
    }
}

// how it looks

static void draw_icon(t_vec2 center, bool folder) {
    const style::t_look::t_files& look = style::themes::active.files;
    const style::themes::t_icons& icons = style::themes::active.icons;
    t_drawlist* const list = core::drawlist();
    const float size = core::font_size(), line = larger(1.f, rounded(size * 0.08f)), round = size * 0.12f;
    if (render::icon(list, folder ? icons.folder : icons.file, center, size, folder ? look.folder : look.file))
        return;
    const auto rect = [&](float left, float top, float right, float bottom) { return t_rect(whole(center + t_vec2(left, top) * size), whole(center + t_vec2(right, bottom) * size)); };
    if (folder) {
        const t_rect tab = rect(-0.48f, -0.4f, 0.f, -0.2f), body = rect(-0.48f, -0.2f, 0.48f, 0.4f);
        list->fill_rect(tab.min, tab.max, look.folder, round, corners::top);
        list->fill_rect(body.min, body.max, look.folder, round, corners::right | corners::bottom_left);
    }
    else {
        const t_rect page = rect(-0.34f, -0.46f, 0.34f, 0.46f);
        list->rect(page.min, page.max, look.file, round, line);
        for (const float y : { -0.12f, 0.12f }) {
            const t_rect text = rect(-0.16f, y, 0.16f, y);
            list->fill_rect(text.min, t_vec2(text.max.x, text.min.y + line), look.file);
        }
    }
}

static bool row_back(const t_rect& rect, t_id id, bool picked) { // what's behind one, true when it's pressed
    const style::t_look::t_files& look = style::themes::active.files;
    bool hovered = false, held = false;
    const bool pressed = core::button(rect, id, &hovered, &held, core::item_no_focus);
    widgets::render_frame_animated(id, rect.min, rect.max, picked ? look.row_picked : look.row.get(hovered, held), (float)style::general::rounding * 0.5f);
    return pressed;
}

static void draw_text(const t_rect& rect, const style::t_tone& color, std::string_view text, float align = 0.f) { // as much of it as there's room for
    const std::string_view fits = render::text::fitting(text, rect.width());
    const float width = align > 0.f ? render::text::size(fits.data(), fits.data() + fits.size()).x : 0.f;
    render::text::draw(core::drawlist(), t_vec2(whole(rect.min.x + (rect.width() - width) * align), whole(rect.center().y - core::font_size() * 0.5f)), color, fits.data(), fits.data() + fits.size());
}

void t_browser::crumbs() { // the folders it's in, a click goes there. those that there's no room for are left out at the beginning
    const style::t_look::t_files& look = style::themes::active.files;
    struct t_crumb { std::string name, path; };
    std::vector<t_crumb> all;
    const fs::path here = path_of(folder.empty() ? next : folder), own = path_of(home_folder());
    for (fs::path path = here; ; path = path.parent_path()) {
        const bool root = !path.has_relative_path(), at_home = path == own;
        all.push_back({ at_home ? words.home : root ? (path == "/" ? words.computer : utf8_of(path)) : utf8_of(path.filename()), utf8_of(path) });
        if (root || at_home)
            break;
    }
    std::reverse(all.begin(), all.end());
    const t_vec2 pos = core::cursor();
    const float height = core::frame_height(), side = whole(style::frame::size_padding.x * 0.6f), between = whole(core::font_size() * 0.6f), room = core::room().x;
    const auto width_of = [&](const t_crumb& crumb) { return smaller(render::text::size(crumb.name.c_str()).x + side * 2.f, room); };
    float width = -between;
    int first = (int)all.size();
    while (first > 0 && (width + between + width_of(all[first - 1]) <= room || first == (int)all.size()))
        width += between + width_of(all[--first]);
    core::layout(t_vec2(room, height), whole((height - core::font_size()) * 0.5f));
    core::push_id("crumbs");
    float x = pos.x;
    for (int i = first; i < (int)all.size(); i++) {
        const t_rect rect(x, pos.y, x + width_of(all[i]), pos.y + height);
        const bool last = i + 1 == (int)all.size();
        const t_id id = core::id(i);
        const bool visible = core::add(rect, id);
        accessibility::item(accessibility::e_role::button, all[i].name.c_str());
        if (visible) {
            bool hovered = false, held = false;
            if (core::button(rect, id, &hovered, &held) && !last)
                go(all[i].path);
            widgets::render_frame_animated(id, rect.min, rect.max, look.row.get(hovered, held), (float)style::general::rounding);
            draw_text(t_rect(rect.min.x + side, rect.min.y, rect.max.x - side, rect.max.y), last || hovered ? look.text : look.about, all[i].name);
            if (!last)
                render::arrow(core::drawlist(), t_vec2(rect.max.x + between * 0.5f, rect.center().y), core::font_size() * 0.22f, look.about, true);
        }
        x = rect.max.x + between;
    }
    core::pop_id();
}

void t_browser::top() {
    const float height = core::frame_height() / style::scale;
    layout::row({ layout::fixed(height), layout::fixed(height), layout::grow(), layout::grow(0.45f, 90.f, 200.f) },
        [&] {
            const widgets::disabled off(before.empty());
            if (widgets::icon_button(core::mirrored() ? "\xE2\x86\x92##back" : "\xE2\x86\x90##back", words.back))
                go_back();
        },
        [&] {
            const widgets::disabled off(!path_of(folder).has_relative_path());
            if (widgets::icon_button("\xE2\x86\x91##up", words.up))
                go_up();
        },
        [&] { crumbs(); },
        [&] {
            const widgets::t_text_result typed = widgets::text_box("##find", &find, { .hint = words.find });
            find_box = core::last.id;
            accessibility::name(words.find);
            if (typed.changed) {
                fit();
                if (!find.empty() && !is_path(find) && pick->what != t_pick::save) // enter opens what's found first
                    pick_one(0, false, false);
            }
            if (typed.submitted && is_path(find))
                go_to_typed();
            else if (typed.submitted && at >= 0)
                press(at);
        });
}

void t_browser::side_list() {
    const style::t_look::t_files& look = style::themes::active.files;
    if (!places->ready() && platform::on_screen()) {
        ui::animate_in(0.05f);
        return;
    }
    scroll_area::begin("places", core::available());
    accessibility::begin(core::id("##places"), accessibility::e_role::list, words.places);
    const float height = whole(core::font_size() * 1.9f), side = whole(style::frame::size_padding.x * 0.8f), width = core::room().x;
    int i = 0;
    for (const t_place& place : places->get()) {
        if (place.apart)
            core::layout(t_vec2(0.f, whole(height * 0.25f)));
        const t_vec2 pos = core::cursor();
        const t_rect rect(pos, pos + t_vec2(width, height));
        const style::scoped close_together(style::general::spacing, t_vec2(style::general::spacing.x, 1.f));
        core::layout(rect);
        const t_id id = core::id(i++);
        const bool here = place.path == folder, visible = core::add(rect, id, core::item_no_focus);
        accessibility::item(accessibility::e_role::option, nullptr, { .help = place.path.c_str(), .state = here ? accessibility::state_picked : 0u });
        accessibility::name(place.name.c_str());
        if (!visible)
            continue;
        if (row_back(rect, id, here))
            go(place.path);
        draw_text(t_rect(rect.min.x + side, rect.min.y, rect.max.x - side, rect.max.y), look.text, place.name);
    }
    accessibility::end();
    scroll_area::end();
}

static void places_of_columns(const t_rect& rect, float (&ends)[column_count]) { // where each one ends, those that there's no room for are as wide as nothing
    const float line = core::font_size(), size = whole(line * 5.f), time = whole(line * 9.f);
    ends[by_time] = rect.max.x;
    ends[by_size] = rect.width() > size + time + line * 12.f ? rect.max.x - time : rect.max.x;
    ends[by_name] = rect.width() > size + line * 12.f ? ends[by_size] - size : ends[by_size];
}

void t_browser::columns() { // their names, a click sorts by one
    const style::t_look::t_files& look = style::themes::active.files;
    const char* const names[] = { words.name, words.size, words.changed };
    const float side = whole(style::frame::size_padding.x * 0.8f), height = whole(core::font_size() * 1.9f);
    const t_rect all(core::cursor(), core::cursor() + t_vec2(core::room().x - style::scrollbar::width, height)); // as wide as the rows
    core::layout(all);
    float ends[column_count], x = all.min.x;
    places_of_columns(all, ends);
    for (int i = 0; i < column_count; i++) {
        const t_rect rect(x, all.min.y, ends[i], all.max.y);
        x = ends[i];
        if (rect.width() <= 0.f)
            continue;
        const t_id id = core::id(names[i]);
        const bool visible = core::add(rect, id, core::item_no_focus);
        accessibility::item(accessibility::e_role::button, names[i]);
        if (!visible)
            continue;
        if (row_back(rect, id, false)) {
            backwards = sorted_by == i ? !backwards : i != by_name; // the largest and the newest first
            sorted_by = (e_column)i;
            fit();
        }
        const t_rect text(rect.min.x + side + (i == by_name ? whole(core::font_size() * 1.7f) : 0.f), rect.min.y, rect.max.x - side, rect.max.y);
        const bool on_the_right = i == by_size; // like the numbers under it
        draw_text(text, look.about, names[i], on_the_right ? 1.f : 0.f);
        if (sorted_by != i)
            continue;
        const float width = render::text::size(names[i]).x, radius = core::font_size() * 0.22f;
        const t_vec2 center(on_the_right ? text.max.x - width - radius * 3.f : text.min.x + width + radius * 3.f, text.center().y);
        if (center.x + radius > rect.max.x || center.x - radius < rect.min.x)
            continue;
        if (backwards)
            render::arrow(core::drawlist(), center, radius, look.about);
        else
            core::drawlist()->fill_triangle(center + t_vec2(0.f, -radius * 0.75f), center + t_vec2(radius * 0.866f, radius * 0.75f), center + t_vec2(-radius * 0.866f, radius * 0.75f), look.about);
    }
}

void t_browser::list_row(int row, const t_rect& rect) {
    const style::t_look::t_files& look = style::themes::active.files;
    const t_file_entry& entry = all.entries[rows[row]];
    const t_id id = core::id(row);
    const bool visible = core::add(rect, id, core::item_no_focus);
    std::string size, time;
    if (visible || accessibility::active) {
        size = entry.folder ? "" : size_text(entry.size);
        time = time_text(entry.changed);
    }
    accessibility::item(accessibility::e_role::option, nullptr, { .help = size.c_str(), .state = picked[rows[row]] ? accessibility::state_picked : 0u, .position = row + 1, .count = (int)rows.size() });
    accessibility::name(entry.name.c_str());
    if (!visible)
        return;
    if (row_back(rect, id, picked[rows[row]])) {
        const bool twice = at == row && clicks > 1;
        pick_one(row, input::key_down(keys::control), input::key_down(keys::shift));
        core::edit(name_box ? name_box : find_box); // the keys stay with it
        if (twice)
            press(row);
    }
    float ends[column_count];
    places_of_columns(rect, ends);
    const float side = whole(style::frame::size_padding.x * 0.8f), line = core::font_size();
    draw_icon(t_vec2(rect.min.x + side + line * 0.5f, rect.center().y), entry.folder);
    draw_text(t_rect(rect.min.x + side + whole(line * 1.7f), rect.min.y, ends[by_name] - side, rect.max.y), look.text, entry.name);
    if (ends[by_size] > ends[by_name])
        draw_text(t_rect(ends[by_name], rect.min.y, ends[by_size] - side, rect.max.y), look.about, size, 1.f);
    if (ends[by_time] > ends[by_size])
        draw_text(t_rect(ends[by_size] + side, rect.min.y, ends[by_time] - side, rect.max.y), look.about, time);
}

void t_browser::list() {
    const style::t_look::t_files& look = style::themes::active.files;
    columns();
    scroll_area::begin(hash(folder), core::available()); // each folder stays where it was scrolled to
    core::t_surface* const surface = core::surface();
    const float height = whole(core::font_size() * 1.9f), top = surface->cursor.y, view = surface->inner.height();
    accessibility::begin(core::id("##files"), accessibility::e_role::list, words.files, { .count = (int)rows.size() });
    const int first = clamp((int)((surface->clip.min.y - top) / height), 0, (int)rows.size()), end = clamp((int)((surface->clip.max.y - top) / height) + 1, first, (int)rows.size());
    for (int i = first; i < end; i++)
        list_row(i, t_rect(surface->pos.x, top + height * i, surface->pos.x + surface->size.x - style::scrollbar::width, top + height * (i + 1)));
    accessibility::end();
    if (rows.empty()) {
        const char* const text = !all.readable ? words.unreadable : all.entries.empty() ? words.empty : words.none;
        const t_rect rect(surface->work.min.x, top, surface->work.max.x, top + smaller(view, height * 5.f));
        core::layout(t_vec2(1.f, rect.height()));
        core::add(rect, 0);
        accessibility::item(accessibility::e_role::text, text);
        draw_text(rect, look.about, text, 0.5f);
    }
    else
        core::layout(t_vec2(1.f, height * rows.size()));
    if (show_at && at >= 0)
        surface->scroll_target = clamp(surface->scroll_target, larger(height * (at + 1) - view, 0.f), height * at);
    show_at = false;
    scroll_area::end();
}

void t_browser::bottom() {
    const std::vector<dialog::t_file_kind>& kinds = pick->options.kinds;
    const bool save = pick->what == t_pick::save, folders = pick->what == t_pick::folder;
    if (save) {
        const widgets::t_text_result typed = widgets::text_box("##name", &name, { .hint = words.name });
        name_box = core::last.id;
        accessibility::name(words.name);
        if (typed.changed) { // it's another file now
            std::fill(picked.begin(), picked.end(), (char)false);
            at = from = -1;
        }
        if (typed.submitted)
            at >= 0 && all.entries[rows[at]].folder ? press(at) : accept();
    }
    std::vector<const char*> names;
    for (const dialog::t_file_kind& kind : kinds)
        names.push_back(kind.name.c_str());
    const auto pick_kind = [&] {
        if (names.size() < 2)
            return;
        if (widgets::combo("##kind", &kind, names.data(), (int)names.size()))
            fit();
        accessibility::name(words.kind);
    };
    const char* const button = !pick->options.button.empty() ? pick->options.button.c_str() : save ? words.save : words.open;
    const auto as_wide_as = [](const char* label) { return layout::fixed(larger(render::text::size(label).x / style::scale + style::frame::size_padding.x / style::scale * 2.f, 80.f)); };
    layout::row({ layout::grow(1.f, 0.f, 180.f), layout::grow(1.f, 0.f, 180.f), layout::grow(0.01f), as_wide_as(words.cancel), as_wide_as(button) },
        [&] {
            if (save || folders) {
                if (widgets::button(words.new_folder)) {
                    new_folder.clear();
                    asks_name = true;
                    dialog::open(words.new_folder);
                }
            }
            else
                pick_kind();
        },
        [&] {
            if (save)
                pick_kind();
        },
        [] {},
        [&] {
            if (widgets::button(words.cancel))
                platform::close();
        },
        [&] {
            const widgets::disabled off(save ? name.empty() : !folders && std::find(picked.begin(), picked.end(), (char)true) == picked.end());
            if (widgets::button((std::string(button) + "##pick").c_str()))
                accept();
        });
}

void t_browser::questions() {
    if (!to_replace.empty()) {
        char text[1024];
        snprintf(text, sizeof(text), words.replace_text, utf8_of(path_of(to_replace).filename()).c_str());
        if (dialog::confirm(words.replace_title, text, words.replace, words.cancel))
            finish({ to_replace });
    }
    if (!dialog::begin(words.new_folder))
        return;
    const widgets::t_text_result typed = widgets::text_box("##new", &new_folder, { .hint = words.name, .width = core::room().x / style::scale });
    accessibility::name(words.name);
    if (std::exchange(asks_name, false))
        core::edit(core::last.id);
    bool create = typed.submitted;
    layout::row({ layout::grow(), layout::grow() },
        [&] {
            if (widgets::button(words.cancel))
                dialog::close();
        },
        [&] {
            const widgets::disabled off(new_folder.empty());
            create |= widgets::button(words.create);
        });
    if (create && !new_folder.empty()) {
        const fs::path to = path_of(folder) / path_of(new_folder);
        std::error_code error;
        if (fs::create_directory(to, error) || fs::is_directory(to, error)) {
            go(utf8_of(to));
            dialog::close();
        }
        else
            widgets::toast(words.not_created, widgets::toast_error);
    }
    dialog::end();
}

void t_browser::draw() {
    if (pick->state == t_pick::answered) {
        platform::close();
        return;
    }
    if (reading && (reading->ready() || !platform::on_screen())) { // nobody waits off-screen
        std::string back = std::move(came_from);
        const std::string was_at = at >= 0 ? all.entries[rows[at]].name : "";
        std::vector<std::string> names; // that are picked, when it's the same folder again
        for (size_t i = 0; i < picked.size(); i++)
            if (picked[i])
                names.push_back(all.entries[i].name);
        std::sort(names.begin(), names.end());
        all = std::move(reading->get());
        reading.reset();
        if (next != folder) {
            if (!folder.empty() && !returns)
                before.push_back(folder);
            folder = next;
            find.clear();
            names.clear();
        }
        else if (at >= 0)
            back = was_at;
        picked.assign(all.entries.size(), (char)false);
        at = from = -1;
        fit();
        for (int i = 0; i < (int)rows.size(); i++) {
            const std::string& entry = all.entries[rows[i]].name;
            picked[rows[i]] = std::binary_search(names.begin(), names.end(), entry);
            if (!back.empty() && entry == back) {
                at = from = i;
                show_at = picked[rows[i]] = true;
            }
        }
    }
    else if (reading)
        ui::animate_in(0.02f);
    else if (input::focused() && !had_focus) // something may have changed
        read();
    had_focus = input::focused();

    window::begin("files", t_vec2(0.f, 0.f), ui::size);
    if (input::mouse_clicked(input::left))
        clicks = input::mouse_clicks(input::left);
    take_keys();
    render::background();
    render::titlebar();
    const float side = whole(style::frame::size_padding.x), gap = rounded(style::layout::gap), row = core::frame_height();
    const t_rect room(side, style::titlebar::height + gap, ui::size.x - side, ui::size.y - side);
    const auto in = [](const t_rect& rect, const auto& fill) {
        const core::t_cell_before before = core::begin_cell(rect, true);
        fill();
        core::end_cell(before);
    };
    const float bottom_height = pick->what == t_pick::save ? row * 2.f + gap : row, middle = room.min.y + row + gap, end = room.max.y - bottom_height - gap;
    const float places_width = room.width() > 480.f * style::scale ? whole(150.f * style::scale) : 0.f;
    in(t_rect(room.min.x, room.min.y, room.max.x, room.min.y + row), [&] { top(); });
    const auto in_panel = [&in](t_rect rect, const auto& fill) {
        render::panel(core::drawlist(), rect.min, rect.max, style::themes::active.groupbox.fill, (float)style::general::rounding);
        const float inside = whole(5.f * style::scale);
        rect.expand(t_vec2(-inside, -inside));
        in(rect, fill);
    };
    if (places_width > 0.f)
        in_panel(t_rect(room.min.x, middle, room.min.x + places_width, end), [&] { side_list(); });
    in_panel(t_rect(room.min.x + (places_width > 0.f ? places_width + gap : 0.f), middle, room.max.x, end), [&] { list(); });
    in(t_rect(room.min.x, room.max.y - bottom_height, room.max.x, room.max.y), [&] { bottom(); });
    if (std::exchange(first_frame, false))
        core::edit(name_box ? name_box : find_box);
    questions();
    window::end();
}

namespace celosia::dialog { void show_own(const std::shared_ptr<t_pick>& pick); }

void celosia::dialog::show_own(const std::shared_ptr<t_pick>& pick) {
    const auto browser = std::make_shared<t_browser>(pick);
    windows::open(title_of(*pick) + "##" + pick->name, { 720.f, 490.f }, [browser] { browser->draw(); }, { .resizable = true, .min_size = { 380.f, 280.f } });
}
