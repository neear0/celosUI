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
        void color(t_row& row);
        void text(t_row& row);
        void number(t_row& row);
        void two_numbers(t_row& row, int index);
        void font(t_row& row);
        void colors_to_pick(t_row& row);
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
            row.most = most > 0.f ? tools::scale_end(most * 2.5f) : row.group == "size" ? 20.f : 1.f;
            row.digits = tools::digits_for(row.most);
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
        tools::t_swatch colors[style::tones::role_count];
        int picked = -1;
        for (int i = 0; i < count(colors); i++) {
            const t_tone role = style::tones::t_role{ i };
            const tools::t_there there;
            colors[i] = { style::tones::names[i], role.get() };
            if (memcmp(row.tone.color, role.color, sizeof(role.color)) == 0 && row.tone.add[0] == 0.f && row.tone.add[1] == 0.f && row.tone.add[2] == 0.f)
                picked = i;
        }
        if (const int clicked = tools::theme_colors(colors, picked); clicked >= 0) {
            const t_tone role = style::tones::t_role{ clicked };
            change(row, style::tones::write(own_alpha ? role.alpha(hundredths(row.tone.add[3])) : role));
        }
    }
    const bool of_palette = row.value->kind == themes::value_color, has_alpha = row.value->name != "accent";
    float color[4] = { row.color.x, row.color.y, row.color.z, has_alpha ? row.color.w : 1.f };
    if (!widgets::color_picker("##picker", color, has_alpha))
        return;
    const t_vec4 now(color[0], color[1], color[2], color[3]);
    if (!of_palette && tools::hex(now, false) == tools::hex(row.color, false)) // only how much it covers, it's still the theme's
        change(row, style::tones::write(row.tone.alpha(hundredths(now.w))));
    else
        change(row, tools::hex(now, has_alpha && now.w < 1.f));
}

void t_look::color(t_row& row) {
    if (!tools::begin_color(row.value->name, row.now, row.color))
        return;
    colors_to_pick(row);
    popup::end();
}

static std::string as_numbers(float a, const float* b = nullptr) {
    char text[96];
    snprintf(text, sizeof(text), b ? "%.9g %.9g" : "%.9g", a, b ? *b : 0.f);
    return text;
}

void t_look::number(t_row& row) {
    float value = row.numbers[0];
    if (tools::value_slider(row.value->name, &value, 0.f, row.most, row.digits, row.group == "size" ? 0.f : -FLT_MAX))
        change(row, as_numbers(value));
}

void t_look::two_numbers(t_row& row, int index) {
    float value = row.numbers[index];
    const bool given = widgets::number(index ? "##second" : "##number", &value, row.group == "size" ? 0.f : -FLT_MAX);
    accessibility::name((row.value->name + (index ? ", up and down" : ", sideways")).c_str());
    if (given)
        change(row, index ? as_numbers(row.numbers[0], &value) : as_numbers(value, &row.numbers[1]));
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

void t_look::draw_row(int index, bool full_name) {
    t_row& row = rows[index];
    tools::value_row(row.value->name.c_str(),
        [&] {
            const std::string_view name = full_name ? std::string_view(row.value->name) : row.name;
            if (tools::value_name(name, row.colored() ? "Hold it down to see where in the app this is" : nullptr, row.colored() ? ("Where " + row.value->name + " is").c_str() : nullptr))
                held = index;
        },
        [&] {
            const auto kind = row.value->kind;
            if (row.colored())
                layout::row({ layout::fixed(core::frame_height() / style::scale), layout::grow() }, [&] { color(row); }, [&] { text(row); });
            else if (kind == themes::value_number)
                number(row);
            else if (kind == themes::value_numbers)
                layout::row({ layout::grow(), layout::grow() }, [&] { two_numbers(row, 0); }, [&] { two_numbers(row, 1); });
            else if (kind == themes::value_font)
                font(row);
            else
                text(row);
        },
        [&] {
            if (tools::put_back(row.value->name, row.now != row.start, row.start.empty() ? "what the user picks" : row.start.c_str()))
                change(row, row.start);
        });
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
