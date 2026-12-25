#include "pages.h"
#include <algorithm>
#include <charconv>

// the shaders in the app's window with what the app gives them. other values can be tried out, which go over the app's until
// it's closed, and copied as code. what's wrong in one that was saved while the app runs shows here too, see effects/reload.cpp

using namespace celosia;
using effects::t_fill, effects::t_shader;
using style::t_tone;

namespace {
    struct t_row { // a parameter
        const effects::t_parameter* parameter;
        std::string start, now; // as text, see effects::value(): what the app gives it, and what it's drawn with
        std::string typed;      // what's in its text box, that isn't right until all of it is there
        bool wrong = false;
        t_vec4 color;
        float numbers[2] = {};
        float from = 0.f, to = 1.f; // of its slider
        int digits = 2;             // after the point that it goes by
    };

    struct t_group { // a shader that has its parameters from one line of the app's code
        const t_shader* shader;
        t_fill given;
        std::string place;         // which line that is
        std::vector<t_rect> where; // in the window, none while it isn't there
        std::vector<t_row> rows;
        int version = -1;          // the t_shader::reloaded they're from
    };

    struct t_shown { // all that have their parameters from the same line of code, in a release build all of a shader
        const t_shader* shader;
        const t_fill* from;         // which of style::fills it's from, or something else
        t_fill given;               // the first one's. empty for one with its own main()
        std::vector<t_rect> places; // in the window
    };

    struct t_tried { // other values
        t_fill values;                  // for the ones from the same line as this is
        std::vector<std::string> which; // the names of its parameters that have another one
    };

    struct t_put { // on a kind of widget with this page
        int kind;
        t_fill before;
    };

    class t_shaders final : public tools::t_page {
    public:
        void draw() override;
        void leave() override;
    private:
        std::vector<t_group> groups;      // in the order they came
        std::vector<t_shown> library;     // the ones without parameters
        struct t_kind {
            int given = 0;                   // in how many frames in a row the app put one on it
            const t_shader* taken = nullptr; // the one it has in every frame, another one would be gone right away
        } of_kinds[8];
        int frame = -1; // the app's last one that was looked at
        const std::vector<t_rect>* held = nullptr; // where the one is whose name is held down
        bool showing = false;

        void look();
        void look_at_kinds();
        void find_rows(t_group& group);
        void change(t_group& group, t_row& row, const std::string& to);
        void show_where();

        void draw_mistake(const effects::t_mistake& mistake);
        void draw_time();
        void draw_group(int index);
        void draw_row(t_group& group, t_row& row);
        void value(t_group& group, t_row& row);
        void color(t_group& group, t_row& row);
        void text(t_group& group, t_row& row);
        void picture(t_group& group, t_row& row);
        void draw_kind(int kind);
    };

    const struct { const char* name, * code, * about; t_fill* fill; } kinds[] = { // of widgets
        { "window", "style::fills::window", "What render::background() draws", &style::fills::window },
        { "panels", "style::fills::panel", "The groupboxes, the titlebar and render::panel()", &style::fills::panel },
        { "popups", "style::fills::popup", "Of combos, menus and dialogs", &style::fills::popup },
        { "titles", "style::fills::title", "Of the groupboxes", &style::fills::title },
        { "buttons", "style::fills::button", "", &style::fills::button },
        { "tabs", "style::fills::tab", "", &style::fills::tab },
        { "frames", "style::fills::frame", "Of combos, text boxes and choices", &style::fills::frame },
        { "accent", "style::fills::accent", "What's filled in it: a toggle that's on, a slider up to its knob, the picked choice", &style::fills::accent },
    };
}

static std::vector<t_put> put;
static std::vector<t_tried> tried;
static const ui::t_kept kept(ui::of_app, put, tried);
static std::vector<t_shown> shown; // in the app's window
static int shown_in = -1;          // in which frame
static const ui::t_kept window_kept(shown, shown_in);

static bool same_line(const t_fill& a, const t_fill& b) {
    return a.shader == b.shader && a.line == b.line && (a.file == b.file || (a.file && b.file && !strcmp(a.file, b.file)));
}

static void watch(const t_shader& shader, const t_fill* fill, const t_rect& place) { // effects::watch
    if (shown_in != core::frame())
        shown.clear(), shown_in = core::frame();
    const auto same = std::find_if(shown.begin(), shown.end(), [&](const t_shown& other) { return other.shader == &shader && (!fill || same_line(other.given, *fill)); });
    t_shown& all = same != shown.end() ? *same : shown.emplace_back(t_shown{ &shader, fill, fill ? *fill : t_fill() });
    all.places.push_back(place);
}

static std::vector<t_tried>::iterator find_tried(const t_fill& given) {
    return std::find_if(tried.begin(), tried.end(), [&](const t_tried& other) { return same_line(other.values, given); });
}

static const t_fill& with_tried(const t_fill& fill) { // effects::instead, up to the next call
    const auto other = find_tried(fill);
    if (other == tried.end())
        return fill;
    static t_fill changed;
    changed = fill;
    if (other->values.version != fill.version)
        other->values = effects::up_to_date(other->values);
    for (const effects::t_parameter& parameter : fill.shader->parameters)
        if (std::find(other->which.begin(), other->which.end(), parameter.name) != other->which.end())
            memcpy(changed.look + parameter.at, other->values.look + parameter.at, parameter.size());
    effects::look_changed(changed);
    return changed;
}

static void none_tried(std::vector<t_tried>::iterator which) { // anymore
    tried.erase(which);
    if (tried.empty())
        effects::instead = nullptr;
}

static const char* about_library(std::string_view name) {
    return name == "gradient" ? "The titles of the groupboxes" : name == "glow" ? "Around the active tab and what's hovered" : name == "blur" ? "The glass of popups and panels, as sharp as window::glass_blur"
        : name == "background" ? "The window's, when it's the shader one" : name == "noise" ? "Film grain, as strong as window::noise" : "";
}

static std::string times(size_t count) { return count == 0 ? "not now" : count == 1 ? "once" : std::to_string(count) + " times"; }

static bool read_number(std::string_view text, float* out) {
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), *out);
    return error == std::errc() && end == text.data() + text.size();
}

static bool read_range(std::string_view comment, float* from, float* to) { // "how bright it is, 0 to 1" or "up to 8"
    for (size_t at = comment.find(" to "); at != comment.npos; at = comment.find(" to ", at + 1)) {
        const size_t word = at > 0 ? comment.rfind(' ', at - 1) + 1 : 0;
        const std::string_view before = comment.substr(word, at - word), after = comment.substr(at + 4);
        float first = 0.f, last = 0.f;
        const bool ends = std::from_chars(after.data(), after.data() + after.size(), last).ec == std::errc();
        if (ends && (before == "up" || read_number(before, &first)) && first < last) {
            *from = first, *to = last;
            return true;
        }
    }
    return false;
}

static void set_range(t_row& row, const std::string& usual) { // of its slider
    using namespace effects;
    float values[2] = {};
    read_number(usual, &values[0]);
    read_number(row.start, &values[1]);
    const bool counts = row.parameter->type == parameter_int;
    if (!read_range(row.parameter->comment, &row.from, &row.to)) {
        const float most = larger(fabsf(values[0]), fabsf(values[1]));
        row.to = !strcmp(row.parameter->name, "fps") ? 60.f : most > 0.f ? tools::scale_end(most * 2.5f) : row.parameter->type == parameter_pixels ? 20.f : counts ? 10.f : 1.f;
        row.from = values[0] < 0.f || values[1] < 0.f ? -row.to : 0.f;
    }
    row.digits = counts ? 0 : tools::digits_for(larger(row.to, -row.from));
}

static void wake() { // the app's windows, they may be resting
    const tools::t_there there;
    windows::each([] { ui::redraw(); windows::happened(); });
}

static std::vector<t_put>::iterator put_on(int kind) {
    return std::find_if(put.begin(), put.end(), [&](const t_put& one) { return one.kind == kind; });
}

void t_shaders::look_at_kinds() { // which of them the app gives a shader in every frame, on its own or in a style::scoped
    static_assert(count(kinds) == std::extent_v<decltype(of_kinds)>);
    if (frame == core::frame())
        return;
    frame = core::frame();
    bool again = false;
    for (int i = 0; i < count(kinds); i++) {
        t_fill& fill = *kinds[i].fill;
        t_kind& kind = of_kinds[i];
        kind.given = fill.known ? 0 : kind.given + 1;
        if (const auto mine = put_on(i); !fill.known && mine != put.end())
            put.erase(mine); // that was the app's turn
        fill.known = true;
        kind.taken = kind.given > 1 ? fill.shader : nullptr;
        again |= kind.given == 1;
        for (const t_shown& one : shown)
            if (one.from == &fill && one.given && !kind.taken && !same_line(fill, one.given))
                kind.taken = one.shader;
    }
    if (again) { // its next frame says whether that was for once
        ui::redraw();
        windows::happened();
    }
}

void t_shaders::look() { // at what the app's window has
    const tools::t_there there;
    if (!effects::watch) { // its next frame says
        effects::watch = watch;
        ui::redraw();
        windows::happened();
    }
    if (shown_in != core::frame()) // there's none in it
        shown.clear();
    for (t_group& group : groups)
        group.where.clear();
    library.clear();
    look_at_kinds();
    for (const t_shown& one : shown) {
        if (!one.given) {
            library.push_back(one);
            continue;
        }
        auto at = std::find_if(groups.begin(), groups.end(), [&](const t_group& group) { return same_line(group.given, one.given); });
        if (at == groups.end()) {
            at = groups.insert(at, t_group{ one.shader });
            const std::string_view file = one.given.file ? one.given.file : "";
            at->place = one.given.line > 0 ? std::string(file.substr(file.find_last_of("/\\") + 1)) + ", line " + std::to_string(one.given.line) : "";
            for (const auto& kind : kinds)
                if (file == kind.code)
                    at->place = std::string("put on ") + (kind.fill == &style::fills::accent ? "the accent" : kind.fill == &style::fills::window ? "the window" : kind.name) + " here";
        }
        at->given = one.given;
        at->where = one.places;
    }
    for (t_group& group : groups) {
        if (group.version != group.shader->reloaded)
            find_rows(group);
        const auto other = find_tried(group.given);
        for (t_row& row : group.rows) {
            const char* const name = row.parameter->name;
            row.start = effects::value(group.given, name);
            row.now = other != tried.end() && std::find(other->which.begin(), other->which.end(), name) != other->which.end() ? effects::value(other->values, name) : row.start;
            if (t_tone tone; row.parameter->type == effects::parameter_color && style::tones::read(tone, row.now))
                row.color = tone.get();
            else if (const size_t second = row.now.find(' '); second != row.now.npos)
                read_number(std::string_view(row.now).substr(0, second), &row.numbers[0]), read_number(std::string_view(row.now).substr(second + 1), &row.numbers[1]);
            else
                read_number(row.now, &row.numbers[0]);
        }
    }
}

void t_shaders::find_rows(t_group& group) { // its file may have been saved with others
    group.version = group.shader->reloaded;
    group.rows.clear();
    const t_fill usual(*group.shader);
    for (const effects::t_parameter& parameter : group.shader->parameters) {
        t_row& row = group.rows.emplace_back(t_row{ &parameter });
        row.start = effects::value(group.given, parameter.name);
        set_range(row, effects::value(usual, parameter.name));
    }
}

void t_shaders::leave() {
    const tools::t_there there;
    effects::watch = nullptr;
    shown.clear();
    effects::time_speed = 1.f;
    core::over = nullptr;
    showing = false;
    ui::redraw();
    windows::happened();
}

void t_shaders::change(t_group& group, t_row& row, const std::string& to) {
    auto at = find_tried(group.given);
    t_fill values = at != tried.end() ? at->values : group.given;
    row.wrong = !effects::set_value(values, row.parameter->name, to);
    if (row.wrong)
        return;
    if (at == tried.end())
        at = tried.insert(at, { values, {} });
    effects::instead = with_tried;
    at->values = values;
    std::erase(at->which, row.parameter->name);
    if (effects::value(values, row.parameter->name) != row.start)
        at->which.push_back(row.parameter->name);
    else if (at->which.empty())
        none_tried(at);
    wake();
}

void t_shaders::show_where() { // it blinks, up to three times a second is fine for everyone
    const bool show = held && !held->empty();
    if (show == showing)
        return;
    showing = show;
    const tools::t_there there;
    if (show)
        core::over = [places = *held, since = ui::time] {
            const core::from_left window(0.f, ui::display_size.x);
            if (accessibility::less_motion || fmod(ui::time - since, 0.5) < 0.25)
                for (const t_rect& place : places)
                    core::drawlist()->fill_rect(place.min, place.max, rgba(255, 0, 255, 160));
            ui::animate_in(0.05f);
        };
    else
        core::over = nullptr;
    windows::happened();
}

// a parameter

void t_shaders::color(t_group& group, t_row& row) {
    if (!tools::begin_color(row.parameter->name, row.now, row.color))
        return;
    tools::t_swatch colors[count(effects::theme::all)];
    int picked = -1;
    for (int i = 0; i < count(colors); i++) {
        const tools::t_there there;
        colors[i] = { effects::theme::all[i].name, effects::theme::all[i].color() };
        picked = row.now == colors[i].name ? i : picked;
    }
    if (const int clicked = tools::theme_colors(colors, picked); clicked >= 0)
        change(group, row, colors[clicked].name);
    float color[4] = { row.color.x, row.color.y, row.color.z, row.color.w };
    if (widgets::color_picker("##picker", color))
        change(group, row, tools::hex(t_vec4(color[0], color[1], color[2], color[3]), color[3] < 1.f));
    popup::end();
}

void t_shaders::text(t_group& group, t_row& row) {
    if (core::edited() != core::id("##text")) {
        row.typed = row.now;
        row.wrong = false;
    }
    const style::scoped border(style::themes::active.text_box.border_editing, row.wrong ? t_tone(t_color(220, 70, 70)) : style::themes::active.text_box.border_editing);
    const bool typed = widgets::text_box("##text", &row.typed);
    accessibility::name(row.parameter->name);
    if (row.parameter->type == effects::parameter_color)
        widgets::tooltip("#RRGGBB, #RRGGBBAA or one of the theme's: accent, accent_end, background, panel or text");
    if (typed)
        change(group, row, row.typed);
}

void t_shaders::picture(t_group& group, t_row& row) { // one of resources::images
    std::vector<const char*> names;
    if (row.start.empty())
        names.push_back("the app's");
    for (const auto& [name, image] : resources::images::map)
        names.push_back(name.c_str());
    std::sort(names.begin() + row.start.empty(), names.end(), [](const char* a, const char* b) { return strcmp(a, b) < 0; });
    int picked = 0;
    while (picked < (int)names.size() && row.now != names[picked])
        picked++;
    if (row.now.empty())
        picked = 0;
    if (widgets::combo("##picture", &picked, names.data(), (int)names.size()))
        change(group, row, picked == 0 && row.start.empty() ? "" : names[picked]);
    accessibility::name(row.parameter->name);
}

void t_shaders::value(t_group& group, t_row& row) {
    using namespace effects;
    const char* const name = row.parameter->name;
    const auto numbers = [](float a, const float* b = nullptr) {
        char text[96];
        snprintf(text, sizeof(text), b ? "%.9g %.9g" : "%.9g", a, b ? *b : 0.f);
        return std::string(text);
    };
    if (!strcmp(name, "reach")) { // the less the cheaper
        const char* steps[] = { "all", "0", "4", "8", "16", "32", "64", "128", row.now.c_str() };
        int picked = 0;
        while (row.now != steps[picked])
            picked++;
        if (widgets::combo("##reach", &picked, steps, count(steps) - (picked < count(steps) - 1)))
            change(group, row, steps[picked]);
        accessibility::name(name);
        return;
    }
    switch (row.parameter->type) {
    case parameter_color:
        layout::row({ layout::fixed(core::frame_height() / style::scale), layout::grow() }, [&] { color(group, row); }, [&] { text(group, row); });
        break;
    case parameter_bool: {
        bool on = row.now == "true";
        if (widgets::toggle("##on", &on))
            change(group, row, on ? "true" : "false");
        accessibility::name(name);
        break;
    }
    case parameter_float2: {
        const auto one = [&](int i) {
            float value = row.numbers[i];
            const bool given = widgets::number(i ? "##second" : "##first", &value, -FLT_MAX, FLT_MAX, 0.1f);
            accessibility::name((std::string(name) + (i ? ", y" : ", x")).c_str());
            if (given)
                change(group, row, i ? numbers(row.numbers[0], &value) : numbers(value, &row.numbers[1]));
        };
        layout::row({ layout::grow(), layout::grow() }, [&] { one(0); }, [&] { one(1); });
        break;
    }
    case parameter_float4: text(group, row); break;
    case parameter_image: picture(group, row); break;
    default:
        if (float value = row.numbers[0]; tools::value_slider(name, &value, row.from, row.to, row.digits, row.parameter->type == parameter_pixels || !strcmp(name, "fps") ? 0.f : -FLT_MAX))
            change(group, row, row.parameter->type == parameter_int ? tools::number(value, 0) : numbers(value));
    }
}

void t_shaders::draw_row(t_group& group, t_row& row) {
    tools::value_row(row.parameter->name,
        [&] { tools::value_name(row.parameter->name, row.parameter->comment); },
        [&] {
            value(group, row);
            if (*row.parameter->comment)
                accessibility::help(row.parameter->comment);
        },
        [&] {
            if (tools::put_back(row.parameter->name, row.now != row.start, row.start.empty() ? "the app's" : row.start.c_str()))
                change(group, row, row.start);
        });
}

// the page

void t_shaders::draw_group(int index) {
    t_group& group = groups[index];
    const int others = (int)std::count_if(group.rows.begin(), group.rows.end(), [](const t_row& row) { return row.now != row.start; });
    const std::string value = others > 0 ? std::to_string(others) + " changed" : times(group.where.size());
    core::push_id(index);
    widgets::fold(group.shader->name, { .about = group.place.empty() ? nullptr : group.place.c_str(), .value = value.c_str(), .open = index == 0 }, [&] {
        if (std::any_of(group.given.image, group.given.image + group.given.images, [](t_texture image) { return !image; }))
            tools::explain("Nothing is drawn while it has no picture");
        for (t_row& row : group.rows)
            draw_row(group, row);
        if (group.rows.empty())
            tools::explain("It has no parameters");
        layout::row({ layout::fit(), layout::fit(), layout::fit() },
            [&] {
                if (!widgets::button("Copy as code"))
                    return;
                const std::string code = effects::as_code(with_tried(effects::up_to_date(group.given)));
                platform::set_clipboard(group.given.line > 0 || !group.given.file ? code : std::string(group.given.file) + " = " + code + ";");
                widgets::toast("Copied", widgets::toast_success, 2.f);
            },
            [&] {
                widgets::button("Where it is");
                if (core::last.id && core::active() == core::last.id)
                    held = &group.where;
                widgets::tooltip("Hold it down to see where in the app this is");
            },
            [&] {
                if (others > 0 && widgets::button("Put all back")) {
                    none_tried(find_tried(group.given));
                    wake();
                }
            });
    });
    core::pop_id();
}

void t_shaders::draw_time() {
    float speed;
    {
        const tools::t_there there;
        speed = effects::time_speed;
    }
    const float before = speed;
    tools::value_row("time",
        [] { tools::value_name("time", "How fast it goes for the shaders. At 0 they stand still"); },
        [&] { tools::value_slider("time", &speed, 0.f, 2.f, 2, 0.f); },
        [&] {
            if (tools::put_back("time", speed != 1.f, "1"))
                speed = 1.f;
        });
    if (speed == before)
        return;
    const tools::t_there there;
    effects::time_speed = speed;
    ui::redraw();
    windows::happened();
}

void t_shaders::draw_kind(int kind) { // which shader all of them have
    std::vector<const char*> names = { "no shader" };
    std::vector<const t_shader*> shaders = { nullptr };
    for (const t_shader* const shader : effects::all())
        if (shader->make)
            names.push_back(shader->name), shaders.push_back(shader);
    const t_shader* now;
    {
        const tools::t_there there;
        now = kinds[kind].fill->shader;
    }
    const t_shader* const taken = of_kinds[kind].taken;
    int picked = (int)(std::find(shaders.begin(), shaders.end(), taken ? taken : now) - shaders.begin());
    const auto set = [&](const t_shader* shader) {
        const tools::t_there there;
        t_fill& fill = *kinds[kind].fill;
        if (put_on(kind) == put.end())
            put.push_back({ kind, fill });
        fill = shader ? t_fill(*shader, kinds[kind].code, 0) : t_fill();
        fill.known = true;
        windows::each([] { ui::redraw(); windows::happened(); });
    };
    tools::value_row(kinds[kind].name,
        [&] { tools::value_name(kinds[kind].name, kinds[kind].about); },
        [&] {
            {
                const widgets::disabled off(taken);
                if (widgets::combo("##shader", &picked, names.data(), (int)names.size()))
                    set(shaders[picked]);
                accessibility::name((std::string("Shader of ") + kinds[kind].name).c_str());
            }
            if (taken)
                widgets::tooltip("The app sets this one in every frame");
        },
        [&] {
            const auto other = put_on(kind);
            const bool changed = !taken && other != put.end();
            if (!tools::put_back(kinds[kind].name, changed, changed && other->before.shader ? other->before.shader->name : "no shader"))
                return;
            const tools::t_there there;
            *kinds[kind].fill = other->before;
            put.erase(other);
            windows::each([] { ui::redraw(); windows::happened(); });
        });
}

void t_shaders::draw_mistake(const effects::t_mistake& mistake) {
    core::push_id(mistake.shader->name);
    const std::string file = mistake.file.substr(mistake.file.find_last_of("/\\") + 1);
    tools::heading(mistake.line > 0 ? ("A mistake in line " + std::to_string(mistake.line)).c_str() : "A mistake");
    tools::explain(mistake.text.c_str(), style::themes::active.toast.kinds[widgets::toast_error]);
    widgets::code((file + "##code").c_str(), mistake.code, { .language = "hlsl", .numbers = true, .first = mistake.first, .marked = mistake.line });
    tools::explain("The window has the last version that worked until it's saved without the mistake.");
    core::pop_id();
}

void t_shaders::draw() {
    look();
    held = nullptr;
    const style::scoped aligned(style::layout::align, 0.f);
    for (const effects::t_mistake& mistake : effects::mistakes)
        draw_mistake(mistake);

    tools::heading("The app's own");
    if (groups.empty())
        tools::explain("There's none in the window. One is a file that says what color a pixel is and a line of CMake, see \"A shader of your own\" in the README.");
    for (int i = 0; i < (int)groups.size(); i++)
        draw_group(i);
    draw_time();

    if (std::any_of(effects::all().begin(), effects::all().end(), [](const t_shader* shader) { return shader->make; })) {
        tools::heading("On all widgets of a kind");
        for (int i = 0; i < count(kinds); i++)
            draw_kind(i);
    }

    if (!library.empty()) {
        tools::heading("The library's");
        for (const t_shown& one : library)
            tools::value_row(one.shader->name,
                [&] {
                    if (tools::value_name(one.shader->name, about_library(one.shader->name), (std::string("Where ") + one.shader->name + " is").c_str()))
                        held = &one.places;
                },
                [&] { tools::value_name(times(one.places.size())); }, [] {});
        tools::explain("How strong they are is \"effects\" on the Look page.");
    }
    show_where();
    ui::animate_in(0.25f); // another one may show by then
}

std::unique_ptr<tools::t_page> celosia::tools::shaders_page() { return std::make_unique<t_shaders>(); }
