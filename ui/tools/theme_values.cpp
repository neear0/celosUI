#include "theme_values.h"
#include <algorithm>
#include <charconv>

using namespace celosia;
namespace themes = style::themes;
using style::t_tone;
using themes::t_theme;
using tools::t_theme_values, tools::t_known_theme;

static t_theme* const own[] = { &themes::dark, &themes::light, &themes::graphite };
static std::vector<t_theme> originals; // what these were before anything was changed here
static std::vector<t_known_theme> known_themes;
static int current_theme = -1; // the one the app has now
static int seen = -1;          // themes::version
static const ui::t_kept kept(ui::of_app, originals, known_themes, current_theme, seen);

static int fill_of(const std::string& name) { // which of all_fills that is
    int i = 0;
    while (i < count(themes::all_fills) && name != themes::all_fills[i].name)
        i++;
    return i;
}

static std::string text_of(const t_theme& theme, const themes::t_value& value) {
    if (value.kind == themes::value_shader)
        if (const auto& fill = theme.fills.*themes::all_fills[fill_of(value.name)].at; fill && *fill)
            return effects::as_code(*fill);
    return value.name == "accent" && theme.accent.value.w <= 0.f ? "" : themes::value(theme, value.name); // see-through is the one the user picked
}

static bool same(const t_theme& a, const t_theme& b) {
    const auto& values = themes::values();
    return a.name == b.name && std::all_of(values.begin(), values.end(), [&](const themes::t_value& value) { return text_of(a, value) == text_of(b, value); });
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

// the app's theme

void t_theme_values::read(t_row& row) {
    row.now = text_of(known_themes[current_theme].now, *row.value);
    if (row.colored() && !style::tones::read(row.tone, row.now))
        row.tone = t_tone();
    if (row.value->kind == themes::value_font && !read_numbers(row.now, row.numbers))
        row.numbers[0] = 0.f;
    if (row.value->kind == themes::value_number || row.value->kind == themes::value_numbers)
        if (read_numbers(row.now, row.numbers) < 2)
            row.numbers[1] = row.numbers[0];
}

t_theme_values::t_theme_values() {
    for (const themes::t_value& value : themes::values()) {
        const std::string_view name = value.name;
        const size_t dot = name.find('.');
        t_row& row = rows.emplace_back(t_row{ &value, dot != std::string_view::npos ? name.substr(0, dot) : value.kind == themes::value_color || value.name == "glass_floor" ? "colors" : "everything", name.substr(dot + 1) });
        if (rows.size() == 1 || rows[rows.size() - 2].group != row.group)
            groups.push_back({ (int)rows.size() - 1, 0 });
        groups.back().second = (int)rows.size();
    }
}

const std::vector<t_known_theme>& t_theme_values::known() { return known_themes; }
int t_theme_values::current() { return current_theme; }
const std::vector<t_theme>& t_theme_values::built_in() { return originals; }

void t_theme_values::look() {
    held = -1;
    const tools::t_there there;
    if (originals.empty())
        for (const t_theme* const theme : own) {
            originals.push_back(*theme);
            known_themes.push_back({ *theme, *theme });
        }
    if (seen != themes::version) { // it's another one
        const t_theme& theme = themes::chosen();
        const auto at = std::find_if(known_themes.begin(), known_themes.end(), [&](const t_known_theme& other) { return other.now.name == theme.name; });
        current_theme = (int)(at - known_themes.begin());
        if (at == known_themes.end())
            known_themes.push_back({ theme, theme });
        else if (!same(at->now, theme)) // the app made it so
            at->start = at->now = theme;
        seen = themes::version;
        blinking = -1;
    }
    if (read_at != seen) {
        read_at = seen;
        for (t_row& row : rows) {
            row.start = text_of(known_themes[current_theme].start, *row.value);
            read(row);
            if (row.value->kind != themes::value_number)
                continue;
            float before[2] = {}, usual[2] = {};
            read_numbers(row.start, before);
            read_numbers(themes::value(originals[0], row.value->name), usual);
            const float most = larger(larger(before[0], usual[0]), row.numbers[0]);
            row.most = most > 0.f ? tools::scale_end(most * 2.5f) : row.group == "size" ? 20.f : 1.f;
            row.digits = tools::digits_for(row.most);
        }
    }
    if (blinking < 0 && known_themes[current_theme].now.accent.value.w <= 0.f)
        known_themes[current_theme].main = style::general::main_color;
    changed = 0;
    for (t_row& row : rows) {
        changed += row.now != row.start;
        if (row.colored())
            row.color = row.value->name == "accent" && row.now.empty() ? style::general::main_color.value : row.tone.get();
    }
}

void t_theme_values::set(const t_theme& theme, bool keep) {
    const tools::t_there there;
    themes::set(theme, true);
    seen = read_at = themes::version;
    for (const auto& fill : themes::all_fills)
        fill.used->known = true; // it isn't the app that has put it there
    if (keep) {
        known_themes[current_theme].now = theme;
        if (current_theme < count(own)) // the app may set another one, and this one again
            *own[current_theme] = theme;
    }
    windows::each([] { windows::happened(); }); // they may be resting
}

bool t_theme_values::change(const std::string& name, const std::string& to) {
    t_theme theme = known_themes[current_theme].now;
    const bool users = name == "accent" && to.empty(); // the one the user picked
    if (users)
        theme.accent = t_color(0, 0, 0, 0);
    else if (!themes::set_value(theme, name, to))
        return false;
    blinking = -1;
    if (users) {
        const tools::t_there there;
        style::general::main_color = known_themes[current_theme].main;
    }
    set(theme);
    for (t_row& row : rows)
        if (name.starts_with(row.value->name))
            read(row);
    return true;
}

void t_theme_values::change(t_row& row, const std::string& to) { row.wrong = !change(row.value->name, to); }

void t_theme_values::pick(const t_theme& theme) {
    const tools::t_there there;
    themes::set(theme, true);
    if (theme.accent.value.w <= 0.f)
        style::general::main_color = known_themes[current_theme].main;
    windows::each([] { windows::happened(); });
}

void t_theme_values::put_all_back() {
    {
        const tools::t_there there;
        style::general::main_color = known_themes[current_theme].main;
    }
    set(known_themes[current_theme].start);
    for (t_row& row : rows)
        read(row);
}

void t_theme_values::blink(int row) { // up to three times a second is fine for everyone. -1 ends it
    if (row != blinking) {
        if (blinking >= 0 && lit)
            pick(known_themes[current_theme].now), seen = read_at = themes::version;
        blinking = row;
        lit = false;
        since = ui::time;
    }
    if (blinking < 0)
        return;
    const bool on = accessibility::less_motion || fmod(ui::time - since, 0.5) < 0.25;
    if (on != lit) {
        t_theme theme = known_themes[current_theme].now;
        if (on)
            themes::set_value(theme, rows[row].value->name, "#FF00FF");
        pick(theme);
        const tools::t_there there;
        seen = read_at = themes::version;
        lit = on;
    }
    ui::animate_in(0.02f);
}

void t_theme_values::show_where() { blink(held); }
void t_theme_values::leave() { blink(-1); }

// a value

static void help_for_color(bool of_theme) { // about its text box
    widgets::tooltip(of_theme ? "#RRGGBB, #RRGGBBAA or one of the theme's colors: accent, 0.5 accent, 0.8 idle + 0.2 text. After that alpha 0.3, mix text 0.2 or brightness 0.5"
        : "#RRGGBB or #RRGGBBAA, the last two are how much of it covers what's behind");
}

void t_theme_values::text(t_row& row) {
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

void t_theme_values::colors_to_pick(t_row& row) { // in a popup: the theme's own, which follow it, and any other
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

void t_theme_values::color(t_row& row) {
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

void t_theme_values::number(t_row& row) {
    float value = row.numbers[0];
    if (tools::value_slider(row.value->name, &value, 0.f, row.most, row.digits, row.group == "size" ? 0.f : -FLT_MAX))
        change(row, as_numbers(value));
}

void t_theme_values::two_numbers(t_row& row, int index) {
    float value = row.numbers[index];
    const bool given = widgets::number(index ? "##second" : "##number", &value, row.group == "size" ? 0.f : -FLT_MAX);
    accessibility::name((row.value->name + (index ? ", up and down" : ", sideways")).c_str());
    if (given)
        change(row, index ? as_numbers(row.numbers[0], &value) : as_numbers(value, &row.numbers[1]));
}

void t_theme_values::font(t_row& row) { // which one, and how large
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

void t_theme_values::shader(t_row& row) { // which one all widgets of a kind have
    const int fill = fill_of(row.value->name);
    const effects::t_shader* now = taken[fill];
    if (!now) {
        const tools::t_there there;
        now = themes::all_fills[fill].used->shader;
    }
    std::vector<const char*> names = { "no shader" };
    int picked = 0;
    for (const effects::t_shader* const shader : effects::all())
        if (shader->make) {
            picked = shader == now ? (int)names.size() : picked;
            names.push_back(shader->name);
        }
    {
        const widgets::disabled off(taken[fill]);
        if (widgets::combo("##shader", &picked, names.data(), (int)names.size())) {
            change(row, picked > 0 ? names[picked] : "");
            const tools::t_there there;
            if (picked == 0 && *themes::all_fills[fill].used) // the app has one of its own there
                change(row, "none");
        }
        accessibility::name(row.value->name.c_str());
    }
    if (taken[fill])
        widgets::tooltip("The app sets this one in every frame");
}

static const char* about_fill(int fill) {
    static constexpr const char* about[] = { "What render::background() draws", "The groupboxes, the titlebar and render::panel()", "Of combos, menus and dialogs", "Of the groupboxes", "", "", "Of combos, text boxes and choices",
        "What's filled in it: a toggle that's on, a slider up to its knob, the picked choice" };
    static_assert(count(about) == count(themes::all_fills));
    return about[fill];
}

void t_theme_values::draw_row(int index, bool full_name) {
    t_row& row = rows[index];
    const bool is_shader = row.value->kind == themes::value_shader;
    tools::value_row(row.value->name.c_str(),
        [&] {
            const std::string_view name = full_name ? std::string_view(row.value->name) : row.name;
            if (tools::value_name(name, row.colored() ? "Hold it down to see where in the app this is" : is_shader ? about_fill(fill_of(row.value->name)) : nullptr, row.colored() ? ("Where " + row.value->name + " is").c_str() : nullptr))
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
            else if (is_shader)
                shader(row);
            else
                text(row);
        },
        [&] {
            const char* const was = !row.start.empty() ? row.start.c_str() : is_shader ? "what the app has" : row.group == "icon" ? "a shape" : "what the user picks";
            if (!tools::put_back(row.value->name, row.now != row.start, was))
                return;
            if (!is_shader) {
                change(row, row.start);
                return;
            }
            t_theme theme = known_themes[current_theme].now;
            theme.fills.*themes::all_fills[fill_of(row.value->name)].at = known_themes[current_theme].start.fills.*themes::all_fills[fill_of(row.value->name)].at;
            set(theme);
            read(row);
        });
}

void t_theme_values::draw_shaders() {
    for (int i = 0; i < (int)rows.size(); i++)
        if (rows[i].value->kind == themes::value_shader)
            draw_row(i, false);
}
