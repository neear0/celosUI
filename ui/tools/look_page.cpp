#include "pages.h"
#include <algorithm>
#include <charconv>
#include <filesystem>

// every value of the theme of the app's window, to change while it runs. that shows right away, and stays until the app is
// closed or as a theme file, see "Themes in files" in the README

using namespace celosia;
namespace themes = style::themes;
using style::t_tone;
using themes::t_theme;

namespace {
    struct t_known { // a theme the app had since the tools were opened first
        t_theme start, now; // as it was, and with what's changed here
        t_color main;       // the accent the user picked, for one that has none
    };

    struct t_row { // a value of it
        const themes::t_value* value;
        std::string_view group, name; // of what it's called, "button" and "fill.hovered"
        std::string start, now;       // as text
        std::string typed;            // what's in its text box, that isn't right until all of it is there
        bool wrong = false;
        t_tone tone;                  // of a color or a tone
        t_vec4 color;                 // what that is in the app's window
        float numbers[2] = {};
        float most = 0.f;             // where the slider ends
        int digits = 0;               // after the point that it goes by

        bool colored() const { return value->kind == themes::value_color || value->kind == themes::value_tone; }
    };

    class t_look final : public tools::t_page {
    public:
        t_look();
        void top() override;
        void draw() override;
        void leave() override;
    private:
        std::vector<t_row> rows;
        std::vector<std::pair<int, int>> groups; // the first of each, and one after its last
        std::vector<int> found;                  // the ones that are searched for
        std::string search, name, path;          // the last two for save()
        bool only_changed = false, own_path = false;
        int changed = 0;
        int held = -1, blinking = -1;            // the one whose name is held down, and that shows where it is meanwhile
        bool lit = false;                        // right now
        double since = 0.0;

        void look();
        void read(t_row& row);
        void change(t_row& row, const std::string& to);
        void pick(const t_theme& theme);
        void put_all_back();
        void set(const t_theme& theme, bool keep = true);
        void show_where(int row);
        void find();

        void draw_row(int index, bool full_name);
        void draw_name(t_row& row, bool full_name);
        void color(t_row& row);
        void text(t_row& row);
        void number(t_row& row, int index);
        void font(t_row& row);
        void colors_to_pick(t_row& row);
        void put_back(t_row& row);
        std::string as_text(const t_theme& theme) const;
        void save(const std::string& to, const t_theme& theme);
        void ask_where();
    };
}

static t_theme* const own[] = { &themes::dark, &themes::light, &themes::graphite };
static std::vector<t_theme> built_in; // what these were before anything was changed here
static std::vector<t_known> known;
static int current = -1;              // the one the app has now
static int seen = -1;                 // themes::version
static const ui::t_kept kept(ui::of_app, built_in, known, current, seen);

static std::string text_of(const t_theme& theme, const std::string& name) {
    return name == "accent" && theme.accent.value.w <= 0.f ? "" : themes::value(theme, name); // see-through is the one the user picked
}

static bool same(const t_theme& a, const t_theme& b) {
    const auto& values = themes::values();
    return a.name == b.name && std::all_of(values.begin(), values.end(), [&](const themes::t_value& value) { return themes::value(a, value.name) == themes::value(b, value.name); });
}

static float nice(float value) { // the next one a scale could end at
    const float below = powf(10.f, floorf(log10f(value)));
    for (const float step : { 1.f, 1.5f, 2.f, 3.f, 4.f, 5.f, 6.f, 8.f })
        if (value <= below * step * 1.0001f)
            return below * step;
    return below * 10.f;
}

static int read_numbers(std::string_view text, float (&numbers)[2]) { // how many there are, the words between them are left out
    int found = 0;
    while (!text.empty() && found < 2) {
        const std::string_view word = text.substr(0, text.find(' '));
        const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), numbers[found]);
        found += error == std::errc() && end == word.data() + word.size();
        text.remove_prefix(smaller(word.size() + 1, text.size()));
    }
    return found;
}

static std::string hex(const t_vec4& color, bool alpha) {
    const t_rgba c = packed(color);
    char text[16];
    snprintf(text, sizeof(text), alpha ? "#%02X%02X%02X%02X" : "#%02X%02X%02X", c & 0xFF, c >> 8 & 0xFF, c >> 16 & 0xFF, c >> 24);
    return text;
}

static float hundredths(float value) { return rounded(value * 100.f) / 100.f; }

static std::filesystem::path path_of(const std::string& utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }

t_look::t_look() {
    for (const themes::t_value& value : themes::values()) {
        const std::string_view name = value.name;
        const size_t dot = name.find('.');
        t_row& row = rows.emplace_back(t_row{ &value, dot != std::string_view::npos ? name.substr(0, dot) : value.kind == themes::value_color || value.name == "glass_floor" ? "colors" : "everything", name.substr(dot + 1) });
        if (rows.size() == 1 || rows[rows.size() - 2].group != row.group)
            groups.push_back({ (int)rows.size() - 1, 0 });
        groups.back().second = (int)rows.size();
    }
}

// the app's theme

void t_look::read(t_row& row) {
    row.now = text_of(known[current].now, row.value->name);
    if (row.colored() && !style::tones::read(row.tone, row.now))
        row.tone = t_tone();
    if (row.value->kind == themes::value_font && !read_numbers(row.now, row.numbers))
        row.numbers[0] = 0.f;
    if (row.value->kind == themes::value_number || row.value->kind == themes::value_numbers)
        if (read_numbers(row.now, row.numbers) < 2)
            row.numbers[1] = row.numbers[0];
}

void t_look::look() { // at what the app's window has
    const tools::t_there there;
    if (built_in.empty())
        for (const t_theme* const theme : own) {
            built_in.push_back(*theme);
            known.push_back({ *theme, *theme });
        }
    const bool first = rows[0].start.empty() && rows[1].start.empty();
    if (seen != themes::version || first) { // it's another one
        const t_theme& theme = themes::chosen();
        const auto at = std::find_if(known.begin(), known.end(), [&](const t_known& other) { return other.now.name == theme.name; });
        current = (int)(at - known.begin());
        if (at == known.end())
            known.push_back({ theme, theme });
        else if (!same(at->now, theme)) // the app made it so
            at->start = at->now = theme;
        seen = themes::version;
        blinking = -1;
        for (t_row& row : rows) {
            row.start = text_of(known[current].start, row.value->name);
            read(row);
            if (row.value->kind != themes::value_number)
                continue;
            float before[2] = {}, usual[2] = {};
            read_numbers(row.start, before);
            read_numbers(themes::value(built_in[0], row.value->name), usual);
            const float most = larger(larger(before[0], usual[0]), row.numbers[0]);
            row.most = most > 0.f ? nice(most * 2.5f) : row.group == "size" ? 20.f : 1.f;
            row.digits = row.most > 50.f ? 0 : row.most > 5.f ? 1 : row.most > 0.5f ? 2 : 3;
        }
    }
    if (blinking < 0 && known[current].now.accent.value.w <= 0.f)
        known[current].main = style::general::main_color;
    changed = 0;
    for (t_row& row : rows) {
        changed += row.now != row.start;
        if (row.colored())
            row.color = row.value->name == "accent" && row.now.empty() ? style::general::main_color.value : row.tone.get();
    }
}

void t_look::set(const t_theme& theme, bool keep) {
    const tools::t_there there;
    themes::set(theme, true);
    seen = themes::version;
    if (keep) {
        known[current].now = theme;
        if (current < count(own)) // the app may set another one, and this one again
            *own[current] = theme;
    }
    windows::each([] { windows::happened(); }); // they may be resting
}

void t_look::change(t_row& row, const std::string& to) {
    t_theme theme = known[current].now;
    const bool users = row.value->name == "accent" && to.empty(); // the one the user picked
    if (users)
        theme.accent = t_color(0, 0, 0, 0);
    else if (!themes::set_value(theme, row.value->name, to)) {
        row.wrong = true;
        return;
    }
    row.wrong = false;
    blinking = -1;
    if (users) {
        const tools::t_there there;
        style::general::main_color = known[current].main;
    }
    set(theme);
    read(row);
}

void t_look::pick(const t_theme& theme) {
    const tools::t_there there;
    themes::set(theme, true);
    if (theme.accent.value.w <= 0.f)
        style::general::main_color = known[current].main;
    windows::each([] { windows::happened(); });
}

void t_look::put_all_back() {
    {
        const tools::t_there there;
        style::general::main_color = known[current].main;
    }
    set(known[current].start);
    for (t_row& row : rows)
        read(row);
    only_changed = false;
}

void t_look::show_where(int row) { // it blinks, up to three times a second is fine for everyone. -1 ends it
    if (row != blinking) {
        if (blinking >= 0 && lit)
            pick(known[current].now), seen = themes::version;
        blinking = row;
        lit = false;
        since = ui::time;
    }
    if (blinking < 0)
        return;
    const bool on = accessibility::less_motion || fmod(ui::time - since, 0.5) < 0.25;
    if (on != lit) {
        t_theme theme = known[current].now;
        if (on)
            themes::set_value(theme, rows[row].value->name, "#FF00FF");
        pick(theme);
        const tools::t_there there;
        seen = themes::version;
        lit = on;
    }
    ui::animate_in(0.02f);
}

void t_look::leave() { show_where(-1); }

// saving it

std::string t_look::as_text(const t_theme& theme) const { // from the one it's closest to
    std::string shortest;
    for (const t_theme& base : built_in)
        if (const std::string text = themes::write(theme, base); shortest.empty() || text.size() < shortest.size())
            shortest = text;
    return shortest;
}

void t_look::save(const std::string& to, const t_theme& theme) {
    const std::string text = as_text(theme);
    const auto closest = std::find_if(built_in.begin(), built_in.end(), [&](const t_theme& base) { return themes::write(theme, base) == text; });
    std::error_code error;
    const std::u8string full = std::filesystem::absolute(path_of(to), error).u8string();
    if (themes::save(to, theme, *closest))
        widgets::toast(("Saved as " + std::string(full.begin(), full.end())).c_str(), widgets::toast_success);
    else
        widgets::toast(("It can't be saved as " + std::string(full.begin(), full.end())).c_str(), widgets::toast_error);
}

void t_look::ask_where() {
    static constexpr const char* title = "Save the theme";
    if (!dialog::begin(title))
        return;
    if (!own_path)
        path = (name.empty() ? "my" : name) + ".theme";
    const auto labeled = [](const char* label, std::string* text) {
        bool typed = false;
        layout::row({ layout::fixed(50.f), layout::grow() }, [&] { widgets::text(label); }, [&] { typed = widgets::text_box(("##" + std::string(label)).c_str(), text); });
        return typed;
    };
    labeled("Name", &name);
    own_path |= labeled("File", &path);
    tools::explain(("style::themes::watch(\"" + path + "\") sets it when the app starts, and again each time it's saved").c_str());
    tools::space(4.f);
    layout::row({ layout::grow(), layout::fit(), layout::fit() }, [] {},
        [] {
            if (widgets::button("Cancel"))
                dialog::close();
        },
        [&] {
            const widgets::disabled off(path.empty());
            if (!widgets::button("Save"))
                return;
            t_theme theme = known[current].now;
            theme.name = name;
            save(path, theme);
            dialog::close();
        });
    dialog::end();
}

// a value

static void help_for_color(bool of_theme) { // about its text box
    widgets::tooltip(of_theme ? "#RRGGBB, #RRGGBBAA or one of the theme's colors: accent, 0.5 accent, 0.8 idle + 0.2 text. After that alpha 0.3, mix text 0.2 or brightness 0.5"
        : "#RRGGBB or #RRGGBBAA, the last two are how much of it covers what's behind");
}

void t_look::text(t_row& row) {
    static const struct { const char* word, * about; } words[] = {
        { "accent", "what the user picks" }, { "accent_end", "the other end of its gradient" }, { "on_accent", "dark or white, what can be read on it" }, { "text", "" },
        { "idle", "a frame" }, { "hovered", "with the mouse on it" }, { "held", "held down" }, { "active", "" }, { "panel", "background_darker" }, { "frame", "frame_fill" },
        { "background", "" }, { "window", "the background as the window has it" }, { "alpha", "alpha 0.3" }, { "mix", "mix text 0.2" }, { "brightness", "brightness 0.5" },
    };
    const t_id id = core::id("##text");
    if (core::edited() != id) {
        row.typed = row.now;
        row.wrong = false;
    }
    const style::scoped border(style::themes::active.text_box.border_editing, row.wrong ? t_tone(t_color(220, 70, 70)) : style::themes::active.text_box.border_editing);
    widgets::t_text_result typed = widgets::text_box("##text", &row.typed, { .hint = row.value->name == "accent" ? "what the user picks" : row.group == "icon" ? "a shape" : nullptr });
    accessibility::name(row.value->name.c_str());
    if (row.colored())
        help_for_color(row.value->kind == themes::value_tone);
    if (row.value->kind == themes::value_tone && core::editing(id)) {
        const char* fitting[count(words)], * about[count(words)];
        int fit = 0;
        for (const auto& [word, more] : words)
            if (!typed.word.empty() && std::string_view(word).starts_with(typed.word) && word != typed.word) {
                fitting[fit] = word;
                about[fit++] = more;
            }
        if (const int picked = widgets::suggestions("Colors", fitting, fit, 8, about); picked >= 0)
            widgets::complete(fitting[picked]); // the next frame has it
    }
    if (typed.changed)
        change(row, row.typed);
}

void t_look::colors_to_pick(t_row& row) { // in a popup: the theme's own, which follow it, and any other
    if (row.value->kind == themes::value_tone) {
        const bool own_alpha = row.color.w < 0.995f && std::all_of(std::begin(row.tone.opacity), std::end(row.tone.opacity), [](float share) { return share == 0.f; });
        const float gap = whole(7.f * style::scale);
        for (int i = 0; i < style::tones::role_count; i++) {
            const t_tone role = (style::tones::e_role)i;
            if (i % 6 > 0)
                core::same_line(gap);
            const bool picked = memcmp(row.tone.color, role.color, sizeof(role.color)) == 0 && row.tone.add[0] == 0.f && row.tone.add[1] == 0.f && row.tone.add[2] == 0.f;
            const widgets::t_custom w = widgets::custom(style::tones::names[i], { .size = { 28.f, 28.f }, .role = accessibility::e_role::choice, .about = { .state = picked ? accessibility::state_picked : 0u }, .label = false });
            if (w.visible) {
                t_vec4 color;
                {
                    const tools::t_there there;
                    color = role.get();
                }
                const float rounding = (float)style::general::rounding;
                render::checkered(w.drawlist, w.frame, packed(color), whole(w.frame.width() * 0.25f), rounding);
                w.drawlist->rect(w.frame.min, w.frame.max, t_tone(style::tones::text).alpha(picked ? 1.f : 0.2f + 0.4f * w.hovered), rounding, picked ? 2.f * style::scale : 1.f);
            }
            widgets::tooltip(style::tones::names[i]);
            if (w.pressed)
                change(row, style::tones::write(own_alpha ? role.alpha(hundredths(row.tone.add[3])) : role));
        }
        tools::space(2.f);
    }
    const bool of_palette = row.value->kind == themes::value_color, has_alpha = row.value->name != "accent";
    float color[4] = { row.color.x, row.color.y, row.color.z, has_alpha ? row.color.w : 1.f };
    if (!widgets::color_picker("##picker", color, has_alpha))
        return;
    const t_vec4 now(color[0], color[1], color[2], color[3]);
    if (!of_palette && hex(now, false) == hex(row.color, false)) // only how much it covers, it's still the theme's
        change(row, style::tones::write(row.tone.alpha(hundredths(now.w))));
    else
        change(row, hex(now, has_alpha && now.w < 1.f));
}

void t_look::color(t_row& row) {
    const t_id popup_id = core::id("##colors");
    const float size = core::frame_height();
    const widgets::t_custom w = widgets::custom("##color", { .size = { size / style::scale, 0.f }, .role = accessibility::e_role::color,
        .about = { .value = row.now.c_str(), .state = accessibility::state_opens | (popup::is_open(popup_id) ? accessibility::state_open : 0u) }, .label = false });
    accessibility::name(("Pick " + row.value->name).c_str());
    if (w.visible) {
        const float rounding = (float)style::general::rounding;
        render::checkered(w.drawlist, w.frame, packed(row.color), whole(size * 0.25f), rounding);
        w.drawlist->rect(w.frame.min, w.frame.max, t_tone(style::tones::text).alpha(0.2f + 0.4f * w.hovered), rounding);
    }
    if (w.pressed)
        popup::open(popup_id);
    if (popup::begin(popup_id, w.frame, style::general::padding)) {
        colors_to_pick(row);
        popup::end();
    }
}

void t_look::number(t_row& row, int index) {
    const bool two = row.value->kind == themes::value_numbers;
    float value = row.numbers[index];
    const float step = powf(10.f, (float)-row.digits);
    const bool given = widgets::number(index ? "##second" : "##number", &value, row.group == "size" ? 0.f : -FLT_MAX, FLT_MAX, two ? 1.f : step);
    accessibility::name((row.value->name + (!two ? "" : index ? ", up and down" : ", sideways")).c_str());
    if (!given)
        return;
    char text[96];
    snprintf(text, sizeof(text), two ? "%.9g %.9g" : "%.9g", index ? row.numbers[0] : value, index ? value : row.numbers[1]);
    change(row, text);
}

void t_look::font(t_row& row) { // which one, and how large
    std::vector<const char*> names;
    const std::string_view now = std::string_view(row.now).substr(0, row.now.find(' '));
    int picked = -1;
    for (const std::string_view name : resources::fonts::names())
        if (name.find(' ') == std::string_view::npos) { // it couldn't be read from a file
            if (name == now)
                picked = (int)names.size();
            names.push_back(name.data());
        }
    const std::string size = row.numbers[0] > 0.f ? " " + row.now.substr(now.size() + 1) : "";
    layout::row({ layout::grow(), layout::fixed(64.f) },
        [&] {
            if (widgets::combo("##font", &picked, names.data(), (int)names.size()))
                change(row, names[picked] + size);
            accessibility::name(row.value->name.c_str());
        },
        [&] {
            float value = row.numbers[0] > 0.f ? row.numbers[0] : resources::fonts::size_of(resources::fonts::get(now));
            const bool given = widgets::number("##size", &value, 1.f, 200.f);
            accessibility::name((row.value->name + ", size").c_str());
            if (given)
                change(row, std::string(now) + " " + tools::number(value, value == whole(value) ? 0 : 2));
        });
}

void t_look::put_back(t_row& row) { // to what it was, a button that's only there once it's something else
    const float size = 20.f;
    if (row.now == row.start) {
        core::layout(t_vec2(rounded(size * style::scale), core::frame_height()));
        return;
    }
    const widgets::t_custom w = widgets::custom("##back", { .size = { size, 0.f }, .label = false });
    accessibility::name(("Put " + row.value->name + " back").c_str());
    if (w.visible) { // an arrow that goes back
        const t_vec2 center = w.frame.center();
        const float radius = 5.f * style::scale, thick = 1.5f * style::scale, begin = pi * -0.75f, tip = 3.5f * style::scale;
        const t_rgba color = t_tone(style::tones::accent).mix(style::tones::text, w.hovered);
        w.drawlist->path_arc(center, radius, begin, pi * 0.75f);
        w.drawlist->stroke(color, thick);
        const t_vec2 end = center + t_vec2(cosf(begin), sinf(begin)) * radius;
        w.drawlist->fill_triangle(end + t_vec2(-tip, tip), end + t_vec2(-tip, -tip), end + t_vec2(tip, tip), color);
    }
    widgets::tooltip(("It was " + (row.start.empty() ? "what the user picks" : row.start)).c_str());
    if (w.pressed)
        change(row, row.start);
}

void t_look::draw_name(t_row& row, bool full_name) {
    t_rect rect(core::cursor(), core::cursor() + t_vec2(core::room().x, core::frame_height()));
    float hovered = 0.f;
    bool visible;
    if (row.colored()) { // held down it shows where it is
        const widgets::t_custom w = widgets::custom("##name", { .label = false });
        accessibility::name(("Where " + row.value->name + " is").c_str());
        widgets::tooltip("Hold it down to see where in the app this is");
        if (w.id && core::active() == w.id)
            held = (int)(&row - rows.data());
        rect = w.frame, hovered = w.hovered, visible = w.visible;
    }
    else {
        core::layout(rect, style::frame::size_padding.y);
        visible = core::add(rect, 0);
    }
    if (!visible)
        return;
    const std::string_view fits = render::text::fitting(full_name && row.name != row.value->name ? std::string_view(row.value->name) : row.name, rect.width(), nullptr, true);
    const t_vec2 pos(rect.min.x, whole(rect.center().y - core::font_size() * 0.5f));
    render::text::draw(core::drawlist(), pos, t_tone(style::tones::text).alpha(lerp(0.8f, 1.f, hovered)), fits.data(), fits.data() + fits.size());
}

void t_look::draw_row(int index, bool full_name) {
    t_row& row = rows[index];
    core::push_id(row.value->name.c_str());
    layout::row({ layout::grow(4.f), layout::grow(6.f), layout::fixed(20.f) },
        [&] { draw_name(row, full_name); },
        [&] {
            const auto kind = row.value->kind;
            if (row.colored())
                layout::row({ layout::fixed(core::frame_height() / style::scale), layout::grow() }, [&] { color(row); }, [&] { text(row); });
            else if (kind == themes::value_number)
                layout::row({ layout::grow(), layout::fixed(64.f) },
                    [&] {
                        float value = row.numbers[0];
                        const bool moved = widgets::slider_float("##slider", &value, 0.f, larger(row.most, value), "");
                        accessibility::name(row.value->name.c_str());
                        if (moved)
                            change(row, tools::number(value, row.digits));
                    },
                    [&] { number(row, 0); });
            else if (kind == themes::value_numbers)
                layout::row({ layout::grow(), layout::grow() }, [&] { number(row, 0); }, [&] { number(row, 1); });
            else if (kind == themes::value_font)
                font(row);
            else
                text(row);
        },
        [&] { put_back(row); });
    core::pop_id();
}

// the page

void t_look::find() { // the ones with every word of what's searched for in their name. a color is searched for in what they are
    found.clear();
    for (int i = 0; i < (int)rows.size(); i++) {
        bool fits = !only_changed || rows[i].now != rows[i].start;
        for (std::string_view left = search; fits && !left.empty();) {
            const std::string_view word = left.substr(0, left.find(' '));
            left.remove_prefix(smaller(word.size() + 1, left.size()));
            fits = (word.starts_with('#') ? rows[i].now : rows[i].value->name).find(word) != std::string::npos;
        }
        if (fits)
            found.push_back(i);
    }
}

void t_look::top() {
    held = -1;
    look();
    ask_where();
    const style::scoped aligned(style::layout::align, 0.f); // all of them are as tall
    std::vector<const char*> names;
    for (const t_known& theme : known)
        names.push_back(theme.now.name.empty() ? "without a name" : theme.now.name.c_str());
    layout::row({ layout::grow(), layout::fit(), layout::fit() },
        [&] {
            if (int to = current; widgets::combo("##theme", &to, names.data(), (int)names.size()))
                pick(known[to].now);
            accessibility::name("Theme");
        },
        [&] {
            const std::string& watched = [] { const tools::t_there there; return themes::watched(); }();
            const bool pressed = widgets::button("Save");
            widgets::tooltip(watched.empty() ? "As a file an app can have its theme from" : watched.c_str());
            if (!pressed)
                return;
            if (!watched.empty()) {
                save(watched, known[current].now);
                return;
            }
            name = known[current].now.name;
            own_path = false;
            dialog::open("Save the theme");
        },
        [&] {
            if (widgets::button("Copy as text")) {
                platform::set_clipboard(as_text(known[current].now));
                widgets::toast("Copied", widgets::toast_success, 2.f);
            }
        });
    layout::row({ layout::grow(), layout::fit() },
        [&] {
            widgets::text_box("##search", &search, { .hint = "Search" });
            accessibility::name("Search");
        },
        [&] {
            const widgets::disabled off(changed == 0 && !only_changed);
            widgets::toggle((std::to_string(changed) + " changed##only").c_str(), &only_changed);
        });
}

void t_look::draw() {
    const style::scoped aligned(style::layout::align, 0.f);
    if (only_changed || !search.empty()) {
        find();
        if (found.empty())
            tools::explain(changed == 0 && only_changed ? "Nothing is changed" : "There's nothing by that name");
        widgets::list("Values", (int)found.size(), [&](int i) { draw_row(found[i], true); });
        if (only_changed && !found.empty())
            layout::row({ layout::fit() }, [&] {
                if (widgets::button("Put all back"))
                    put_all_back();
            });
    }
    else
        for (const auto& [first, end] : groups) {
            int different = 0;
            for (int i = first; i < end; i++)
                different += rows[i].now != rows[i].start;
            const std::string group(rows[first].group), value = different ? std::to_string(different) + " changed" : "";
            widgets::fold(group.c_str(), { .value = value.empty() ? nullptr : value.c_str(), .open = first == 0 }, [&, first = first, end = end] {
                for (int i = first; i < end; i++)
                    draw_row(i, false);
            });
        }
    show_where(held);
}

std::unique_ptr<tools::t_page> celosia::tools::look_page() { return std::make_unique<t_look>(); }
