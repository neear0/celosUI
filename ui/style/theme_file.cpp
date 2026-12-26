#include "../ui.h"
#include "../system/paths.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <fstream>

// themes as text, a value a line: "button.fill.hovered = accent alpha 0.3". see "Themes in files" in the README

using namespace celosia;
using namespace celosia::style;
using effects::t_fill, effects::t_shader, effects::t_parameter;
using themes::t_theme;

namespace {
    enum e_kind { number, tone, states };
    template<class T> constexpr e_kind kind_of = number;
    template<> constexpr e_kind kind_of<t_tone> = tone;
    template<> constexpr e_kind kind_of<t_states> = states;
    struct t_field { const char* name; size_t offset; e_kind kind; };
#define FIELD(name) { #name, offsetof(t_look, name), kind_of<decltype(t_look().name)> }
#define FIELD_AS(name, as) { as, offsetof(t_look, name), kind_of<std::remove_reference_t<decltype(t_look().name)>> }
    constexpr t_field fields[] = { // all of t_look, in its order
        FIELD(button.fill), FIELD(button.border), FIELD(button.text), FIELD(button.glow), FIELD(button.glow_size),
        FIELD(tab.border), FIELD(tab.border_active), FIELD(tab.text), FIELD(tab.glow), FIELD(tab.glow_size),
        FIELD(checkbox.border), FIELD(checkbox.border_on), FIELD(checkbox.mark), FIELD(checkbox.text), FIELD(checkbox.size),
        FIELD(toggle.track), FIELD(toggle.track_on), FIELD(toggle.knob), FIELD(toggle.knob_on), FIELD(toggle.text), FIELD(toggle.glow), FIELD(toggle.glow_hovered),
        FIELD(toggle.glow_size), FIELD(toggle.height), FIELD(toggle.width), FIELD(toggle.knob_gap), FIELD(toggle.knob_held), FIELD(toggle.speed),
        FIELD(slider.track), FIELD(slider.fill), FIELD(slider.knob), FIELD(slider.knob_border), FIELD(slider.text), FIELD(slider.value), FIELD(slider.glow),
        FIELD(slider.glow_size), FIELD(slider.track_height), FIELD(slider.knob_size), FIELD(slider.knob_size_held), FIELD(slider.knob_border_size),
        FIELD(segmented.fill), FIELD(segmented.border), FIELD(segmented.hover), FIELD(segmented.pill), FIELD(segmented.text), FIELD(segmented.text_on), FIELD(segmented.glow),
        FIELD(segmented.glow_size), FIELD(segmented.pill_gap), FIELD(segmented.speed),
        FIELD(combo.fill), FIELD(combo.border), FIELD(combo.border_open), FIELD(combo.arrow), FIELD(combo.arrow_open), FIELD(combo.text), FIELD(combo.row), FIELD(combo.row_picked),
        FIELD(text_box.fill), FIELD(text_box.border), FIELD(text_box.border_editing), FIELD(text_box.text), FIELD(text_box.hint), FIELD(text_box.selection), FIELD(text_box.cursor),
        FIELD(text_box.scrollbar), FIELD(text_box.cursor_width), FIELD(text_box.blink),
        FIELD(swatch.ring), FIELD(swatch.text), FIELD(swatch.ring_size), FIELD(swatch.ring_gap), FIELD(swatch.glow), FIELD(swatch.glow_size),
        FIELD(picker.square), FIELD(picker.bar), FIELD(picker.gap),
        FIELD(popup.tint), FIELD(popup.border), FIELD(popup.border_size),
        FIELD(tooltip.text), FIELD(tooltip.delay), FIELD(tooltip.width),
        FIELD(menu.row), FIELD(menu.text), FIELD(menu.shortcut), FIELD(menu.check), FIELD(menu.separator), FIELD(menu.delay),
        FIELD(dialog.behind), FIELD(dialog.title),
        FIELD(toast.text), FIELD_AS(toast.kinds[0], "toast.info"), FIELD_AS(toast.kinds[1], "toast.success"), FIELD_AS(toast.kinds[2], "toast.warning"), FIELD_AS(toast.kinds[3], "toast.error"),
        FIELD(toast.width), FIELD(toast.bar), FIELD(toast.gap), FIELD(toast.speed),
        FIELD(progress.track), FIELD(progress.fill), FIELD(progress.text), FIELD(progress.height), FIELD(progress.speed),
        FIELD(spinner.track), FIELD(spinner.arc), FIELD(spinner.text), FIELD(spinner.thickness), FIELD(spinner.speed),
        FIELD(underline_tabs.text), FIELD(underline_tabs.text_active), FIELD(underline_tabs.line), FIELD(underline_tabs.track), FIELD(underline_tabs.thickness), FIELD(underline_tabs.gap), FIELD(underline_tabs.speed),
        FIELD(icon_button.fill), FIELD(icon_button.icon),
        FIELD(fold.fill), FIELD(fold.text), FIELD(fold.about), FIELD(fold.arrow), FIELD(fold.done), FIELD(fold.failed), FIELD(fold.speed),
        FIELD(card.fill), FIELD(card.border), FIELD(card.border_size), FIELD(card.padding), FIELD(ask.border), FIELD(ask.question), FIELD(ask.fill), FIELD(ask.text), FIELD(ask.wait),
        FIELD(markdown.text), FIELD(markdown.heading), FIELD(markdown.link), FIELD(markdown.link_line), FIELD(markdown.code), FIELD(markdown.code_fill), FIELD(markdown.block), FIELD(markdown.block_fill),
        FIELD(markdown.block_border), FIELD(markdown.language), FIELD(markdown.quote), FIELD(markdown.quote_bar), FIELD(markdown.marker), FIELD(markdown.line), FIELD(markdown.selection),
        FIELD_AS(markdown.headings[0], "markdown.heading_1"), FIELD_AS(markdown.headings[1], "markdown.heading_2"), FIELD_AS(markdown.headings[2], "markdown.heading_3"),
        FIELD_AS(markdown.headings[3], "markdown.heading_4"), FIELD_AS(markdown.headings[4], "markdown.heading_5"), FIELD_AS(markdown.headings[5], "markdown.heading_6"),
        FIELD(markdown.code_size), FIELD(markdown.line_gap), FIELD(markdown.code_line_gap), FIELD(markdown.gap), FIELD(markdown.gap_items), FIELD(markdown.gap_heading), FIELD(markdown.indent), FIELD(markdown.quote_indent),
        FIELD(markdown.quote_width), FIELD(markdown.code_gap), FIELD(markdown.block_padding), FIELD(markdown.cell_padding), FIELD(markdown.cell_gap),
        FIELD(code.keyword), FIELD(code.type), FIELD(code.function), FIELD(code.text), FIELD(code.value), FIELD(code.comment), FIELD(code.special),
        FIELD(diff.added), FIELD(diff.removed), FIELD(diff.added_words), FIELD(diff.removed_words), FIELD(diff.plus), FIELD(diff.minus), FIELD(diff.number), FIELD(diff.name), FIELD(diff.fold), FIELD(diff.fold_text),
        FIELD(files.row), FIELD(files.row_picked), FIELD(files.text), FIELD(files.about), FIELD(files.folder), FIELD(files.file),
        FIELD(table.row), FIELD(table.row_picked), FIELD(table.stripe), FIELD(table.text), FIELD(table.faint), FIELD(table.check), FIELD(table.column), FIELD(table.column_moved), FIELD(table.name), FIELD(table.line), FIELD(table.edge),
        FIELD(drop.fill), FIELD(drop.border), FIELD(drop.fill_over), FIELD(drop.fill_here), FIELD(drop.border_over), FIELD(drop.text), FIELD(drop.faint), FIELD(drop.border_size), FIELD(drop.speed),
        FIELD(picture.fill), FIELD(picture.text), FIELD(picture.border), FIELD(picture.over), FIELD(picture.border_size), FIELD(picture.speed),
        FIELD(attachment.fill), FIELD(attachment.border), FIELD(attachment.text), FIELD(attachment.about), FIELD(attachment.remove), FIELD(attachment.cross), FIELD(attachment.track), FIELD(attachment.sent), FIELD(attachment.behind), FIELD(attachment.failed), FIELD(attachment.border_size), FIELD(attachment.size), FIELD(attachment.width),
        FIELD(scrollbar.track), FIELD(scrollbar.grab),
        FIELD(focus.color), FIELD(focus.gap), FIELD(focus.thickness), FIELD(focus.speed),
        FIELD(groupbox.fill), FIELD(groupbox.title_start), FIELD(groupbox.title_end), FIELD(groupbox.title_minimal), FIELD(groupbox.text), FIELD(groupbox.border), FIELD(groupbox.border_size), FIELD(groupbox.slide),
        FIELD(titlebar.fill), FIELD(titlebar.text), FIELD(titlebar.accent), FIELD(titlebar.button), FIELD(titlebar.close), FIELD(titlebar.icon), FIELD(titlebar.close_icon),
        FIELD(snap.fill), FIELD(snap.border), FIELD(snap.border_size), FIELD(snap.rounding), FIELD(snap.gap), FIELD(snap.speed),
        FIELD(effects.glow), FIELD(effects.glass), FIELD(effects.gradient), FIELD(effects.grain), FIELD(effects.background),
        FIELD(disabled), FIELD(color_speed),
    };
#undef FIELD
#undef FIELD_AS
    constexpr bool all_there() {
        size_t end = 0;
        for (const t_field& field : fields) {
            if (field.offset != end)
                return false;
            end += field.kind == number ? sizeof(float) : field.kind == tone ? sizeof(t_tone) : sizeof(t_states);
        }
        return end == sizeof(t_look);
    }
    static_assert(all_there(), "a value of t_look is missing in fields, or in another place");

    struct t_named_color { const char* name; t_color t_theme::* at; };
    const t_named_color colors[] = {
        { "accent", &t_theme::accent }, { "background", &t_theme::background }, { "background_darker", &t_theme::background_darker }, { "frame_border", &t_theme::frame_border },
        { "frame_fill", &t_theme::frame_fill }, { "idle", &t_theme::idle }, { "held", &t_theme::held }, { "hovered", &t_theme::hovered }, { "active", &t_theme::active }, { "text", &t_theme::text },
    };
    struct t_size { const char* name; float themes::t_sizes::* x; float themes::t_sizes::* y; }; // y: it's two numbers
    using themes::t_sizes;
    const t_size sizes[] = {
        { "size.rounding", &t_sizes::rounding, nullptr }, { "size.rounding_window", &t_sizes::rounding_window, nullptr }, { "size.rounding_popup", &t_sizes::rounding_popup, nullptr },
        { "size.padding", &t_sizes::padding_x, &t_sizes::padding_y }, { "size.spacing", &t_sizes::spacing_x, &t_sizes::spacing_y }, { "size.inner_spacing", &t_sizes::inner_spacing_x, &t_sizes::inner_spacing_y },
        { "size.frame_padding", &t_sizes::frame_padding_x, &t_sizes::frame_padding_y }, { "size.border", &t_sizes::border, nullptr }, { "size.scrollbar", &t_sizes::scrollbar, nullptr },
        { "size.gap", &t_sizes::gap, nullptr }, { "size.titlebar", &t_sizes::titlebar, nullptr }, { "size.sidebar", &t_sizes::sidebar, nullptr }, { "size.groupbox_title", &t_sizes::groupbox_title, nullptr },
    };
    struct t_font_at { const char* name; themes::t_font themes::t_fonts::* at; };
    const t_font_at fonts[] = { { "font.text", &themes::t_fonts::text }, { "font.small", &themes::t_fonts::small_text }, { "font.title", &themes::t_fonts::title }, { "font.icons", &themes::t_fonts::icons },
        { "font.bold", &themes::t_fonts::bold }, { "font.italic", &themes::t_fonts::italic }, { "font.bold_italic", &themes::t_fonts::bold_italic }, { "font.code", &themes::t_fonts::code } };
    struct t_icon_at { const char* name; std::string themes::t_icons::* at; };
    const t_icon_at icons[] = {
        { "icon.check", &themes::t_icons::check }, { "icon.down", &themes::t_icons::down }, { "icon.right", &themes::t_icons::right }, { "icon.minimize", &themes::t_icons::minimize },
        { "icon.maximize", &themes::t_icons::maximize }, { "icon.restore", &themes::t_icons::restore }, { "icon.close", &themes::t_icons::close },
        { "icon.folder", &themes::t_icons::folder }, { "icon.file", &themes::t_icons::file },
    };
    const char* const state_names[] = { ".idle", ".hovered", ".held" };

    const t_theme* built_in(std::string_view name) { // what a file can start from
        return name == "dark" ? &themes::dark : name == "light" ? &themes::light : name == "graphite" ? &themes::graphite : nullptr;
    }

    std::string_view trim(std::string_view text) {
        while (!text.empty() && (unsigned char)text.front() <= ' ') text.remove_prefix(1);
        while (!text.empty() && (unsigned char)text.back() <= ' ') text.remove_suffix(1);
        return text;
    }

    struct t_words { // of a value, one after the other
        std::string_view left;
        std::string_view peek() const {
            const std::string_view text = trim(left);
            return text.substr(0, smaller(text.find_first_of(" \t"), text.size()));
        }
        std::string_view take() {
            const std::string_view word = peek();
            left = trim(left).substr(word.size());
            return word;
        }
        bool done() const { return trim(left).empty(); }
        bool take_if(std::string_view word) {
            if (peek() != word)
                return false;
            take();
            return true;
        }
        bool take_number(float* out) {
            const std::string_view word = peek();
            const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), *out);
            if (word.empty() || error != std::errc() || end != word.data() + word.size() || !std::isfinite(*out))
                return false;
            take();
            return true;
        }
    };

    bool read_hex(std::string_view word, t_vec4* out) { // #RRGGBB or #RRGGBBAA
        unsigned int value = 0;
        if ((word.size() != 7 && word.size() != 9) || word[0] != '#')
            return false;
        const auto [end, error] = std::from_chars(word.data() + 1, word.data() + word.size(), value, 16);
        if (error != std::errc() || end != word.data() + word.size())
            return false;
        if (word.size() == 7)
            value = value << 8 | 0xFF;
        *out = t_color((int)(value >> 24), (int)(value >> 16 & 0xFF), (int)(value >> 8 & 0xFF), (int)(value & 0xFF));
        return true;
    }

    int role_of(std::string_view word) {
        for (int i = 0; i < tones::role_count; i++)
            if (word == tones::names[i])
                return i;
        return -1;
    }

    // a role or a color, some of it when there's a number before it: "accent", "0.5 text", "#FF8000", "rgb 0.1 0.2 0.3"
    bool read_term(t_words& words, t_tone* out) {
        float amount = 1.f;
        words.take_number(&amount);
        t_vec4 own;
        if (const int role = role_of(words.peek()); role >= 0) {
            *out = tones::t_role{ role };
            words.take();
        }
        else if (read_hex(words.peek(), &own)) {
            *out = own;
            words.take();
        }
        else if (words.take_if("rgb")) {
            own.w = 1.f;
            if (!words.take_number(&own.x) || !words.take_number(&own.y) || !words.take_number(&own.z))
                return false;
            *out = own;
        }
        else
            return false;
        *out = out->brightness(amount);
        return true;
    }

    // terms put together with +, then what's done to them one after the other: "alpha 0.3", "mix text 0.2", "brightness 0.5".
    // the alpha can be put together too, "alpha 0.5 text + 0.2"
    bool read_tone(std::string_view text, t_tone* out) {
        t_words words{ text };
        t_tone tone;
        if (!read_term(words, &tone))
            return false;
        while (words.take_if("+")) {
            t_tone more;
            if (!read_term(words, &more))
                return false;
            for (int i = 0; i < tones::role_count; i++)
                tone.color[i] += more.color[i];
            for (int i = 0; i < 3; i++)
                tone.add[i] += more.add[i];
        }
        while (!words.done()) {
            float amount;
            if (words.take_if("alpha")) {
                tone = tone.alpha(0.f);
                do {
                    const bool has_amount = words.take_number(&amount);
                    if (const int role = role_of(words.peek()); role >= 0) {
                        tone.opacity[role] += has_amount ? amount : 1.f;
                        words.take();
                    }
                    else if (has_amount)
                        tone.add[3] += amount;
                    else
                        return false;
                } while (words.take_if("+"));
            }
            else if (words.take_if("mix")) {
                t_tone other;
                if (!read_term(words, &other) || !words.take_number(&amount))
                    return false;
                tone = tone.mix(other, amount);
            }
            else if (words.take_if("brightness")) {
                if (!words.take_number(&amount))
                    return false;
                tone = tone.brightness(amount);
            }
            else
                return false;
        }
        *out = tone;
        return true;
    }

    void put(std::string& out, float value) { // as short as reads back the same
        char text[32];
        out.append(text, std::to_chars(text, text + sizeof(text), value).ptr);
    }

    std::string text_of(float number) {
        std::string out;
        put(out, number);
        return out;
    }

    std::string hex(const t_vec4& color, bool alpha) {
        const t_rgba c = packed(color);
        char text[16];
        snprintf(text, sizeof(text), alpha ? "#%02X%02X%02X%02X" : "#%02X%02X%02X", c & 0xFF, c >> 8 & 0xFF, c >> 16 & 0xFF, c >> 24);
        return text;
    }

    bool same(const t_tone& a, const t_tone& b) { return memcmp(&a, &b, sizeof(t_tone)) == 0; }

    std::string write_tone(const t_tone& tone) {
        const auto reads_back = [&](const std::string& text) { t_tone read; return read_tone(text, &read) && same(read, tone); };
        const t_vec4 own(tone.add[0], tone.add[1], tone.add[2], tone.add[3]);
        for (const bool alpha : { false, true })
            if (const std::string text = hex(own, alpha); reads_back(text))
                return text;
        std::string out;
        const auto term = [&](float amount, const char* name) {
            if (!out.empty() && out.back() != ' ')
                out += " + ";
            if (amount != 1.f || !name)
                put(out, amount);
            if (name)
                out += amount != 1.f ? std::string(" ") + name : name;
        };
        // the ways to say what color it is, the first one that comes out as the same is taken
        std::vector<std::string> ways;
        int roles = 0;
        for (const float share : tone.color)
            roles += share != 0.f;
        const bool has_own = own.x != 0.f || own.y != 0.f || own.z != 0.f;
        if (roles + has_own == 2) // one with some of another: "idle mix text 0.12"
            for (int other = 0; other < tones::role_count; other++) {
                const float amount = tone.color[other];
                if (amount <= 0.f || amount >= 1.f)
                    continue;
                const std::string mixed = std::string(" mix ") + tones::names[other] + " " + text_of(amount);
                if (has_own)
                    ways.push_back(hex(t_vec4(own.x / (1.f - amount), own.y / (1.f - amount), own.z / (1.f - amount), 1.f), false) + mixed);
                for (int i = 0; i < tones::role_count; i++)
                    if (i != other && tone.color[i] != 0.f)
                        ways.push_back(tones::names[i] + mixed);
            }
        for (int i = 0; i < tones::role_count; i++)
            if (tone.color[i] != 0.f)
                term(tone.color[i], tones::names[i]);
        if (has_own || out.empty()) {
            out += out.empty() ? "rgb " : " + rgb ";
            put(out, own.x), out += ' ', put(out, own.y), out += ' ', put(out, own.z);
        }
        ways.push_back(out);
        for (const std::string& way : ways)
            if (reads_back(way))
                return way;
        out = " alpha ";
        for (int i = 0; i < tones::role_count; i++)
            if (tone.opacity[i] != 0.f)
                term(tone.opacity[i], tones::names[i]);
        if (own.w != 0.f || out.back() == ' ')
            term(own.w, nullptr);
        for (const std::string& way : ways)
            if (reads_back(way + out))
                return way + out;
        return ways.back() + out;
    }

    // a value as text
    std::string text_of(const t_theme& theme, const t_named_color& color) {
        const t_vec4& value = (theme.*color.at).value;
        return hex(value, packed(value) >> 24 != 0xFF);
    }
    std::string text_of(const t_theme& theme, const t_size& size) { return text_of(theme.sizes.*size.x) + (size.y ? " " + text_of(theme.sizes.*size.y) : ""); }
    std::string text_of(const t_theme& theme, const t_font_at& at) {
        const themes::t_font& font = theme.fonts.*at.at;
        return font.name + (font.size > 0.f ? " " + text_of(font.size) : "");
    }
    const char* place_of(const t_theme& theme, const t_field& field) { return (const char*)static_cast<const t_look*>(&theme) + field.offset; }
    std::string text_of(const t_theme& theme, const t_field& field, int state) {
        const char* const at = place_of(theme, field);
        return field.kind == number ? text_of(*(const float*)at) : write_tone(((const t_tone*)at)[state]);
    }

    std::string text_of(const std::optional<t_fill>& fill) { return !fill ? "" : *fill ? fill->shader->name : "none"; }

    bool of_fill(std::string_view key, const char* fill, std::string_view* parameter) { // "fill.window.speed" is speed
        if (!key.starts_with(fill) || key.size() < strlen(fill) + 2 || key[strlen(fill)] != '.')
            return false;
        *parameter = key.substr(strlen(fill) + 1);
        return true;
    }

    // true when there's a value by that name, and it's set if it can be that. why is what's wrong with it otherwise
    bool read_fill(t_theme& theme, std::string_view key, std::string_view value, std::string* why) {
        for (const auto& [name, at, used] : themes::all_fills) {
            std::optional<t_fill>& fill = theme.fills.*at;
            if (std::string_view parameter; of_fill(key, name, &parameter)) {
                if (!fill || !*fill)
                    *why = std::string(name) + " needs a shader before its " + std::string(parameter);
                else if (const auto& all = fill->shader->parameters; std::none_of(all.begin(), all.end(), [&](const t_parameter& one) { return one.name == parameter; }))
                    *why = text_of(fill) + " has no " + std::string(parameter);
                else if (!effects::set_value(*fill, parameter, value))
                    *why = "\"" + std::string(value) + "\" isn't something its " + std::string(parameter) + " can be";
                return true;
            }
            if (key != name)
                continue;
            const t_shader* const shader = effects::find(value);
            if (value.empty()) // what the app has there
                fill.reset();
            else if (value == "none")
                fill.emplace();
            else if (shader && shader->make)
                fill.emplace(*shader, name, 0);
            else {
                *why = "there's no shader \"" + std::string(value) + "\"";
                const char* before = ", there's ";
                for (const t_shader* const other : effects::all())
                    if (other->make) // it can fill something
                        *why += std::exchange(before, ", ") + std::string(other->name);
            }
            return true;
        }
        return false;
    }

    // true when there's a value by that name. right: it could be read. why: what's wrong with it, when there's more to say than that
    bool read_value(t_theme& theme, std::string_view key, std::string_view value, bool* right, std::string* why) {
        if (read_fill(theme, key, value, why)) {
            *right = why->empty();
            return true;
        }
        t_words words{ value };
        for (const t_field& field : fields) {
            const std::string_view name = field.name;
            if (!key.starts_with(name))
                continue;
            char* const at = (char*)static_cast<t_look*>(&theme) + field.offset;
            if (key.size() == name.size()) {
                if (field.kind == number)
                    *right = words.take_number((float*)at) && words.done();
                else if (t_tone all; (*right = read_tone(value, &all)))
                    for (size_t i = 0; i < (field.kind == states ? 3u : 1u); i++)
                        ((t_tone*)at)[i] = all;
                return true;
            }
            for (int i = 0; field.kind == states && i < 3; i++)
                if (key.substr(name.size()) == state_names[i]) {
                    *right = read_tone(value, (t_tone*)at + i);
                    return true;
                }
        }
        for (const t_named_color& color : colors)
            if (key == color.name) {
                *right = read_hex(value, &(theme.*color.at).value);
                return true;
            }
        for (const t_size& size : sizes)
            if (key == size.name) {
                float x, y;
                *right = words.take_number(&x) && x >= 0.f && (words.done() || (size.y && words.take_number(&y) && y >= 0.f && words.done()));
                if (*right) {
                    theme.sizes.*size.x = x;
                    if (size.y)
                        theme.sizes.*size.y = trim(value).find_first_of(" \t") == std::string_view::npos ? x : y; // one number is both
                }
                return true;
            }
        for (const t_font_at& font : fonts)
            if (key == font.name) { // the name it was added with, and a size
                themes::t_font read;
                read.name = words.take();
                *right = !read.name.empty() && (words.done() || (words.take_number(&read.size) && read.size > 0.f && words.done()));
                if (*right)
                    theme.fonts.*font.at = read;
                return true;
            }
        for (const t_icon_at& icon : icons)
            if (key == icon.name) {
                theme.icons.*icon.at = value;
                return true;
            }
        if (key == "name")
            theme.name = value;
        else if (key == "glass_floor")
            *right = words.take_number(&theme.glass_floor) && words.done();
        else if (key == "base") {
            const t_theme* const base = built_in(value);
            *right = base != nullptr;
            if (base) {
                const std::string name = theme.name;
                theme = *base;
                theme.name = name;
            }
        }
        else
            return false;
        return true;
    }

    struct t_file {
        std::string path;
        std::filesystem::file_time_type saved; // when it was
        bool on = false;
        std::chrono::steady_clock::time_point looked = {};
    } file_watched;
}

bool celosia::style::themes::read(t_theme& theme, std::string_view text, std::string* error) {
    t_theme out = theme;
    bool started = false; // something was set, base would take it back
    if (text.starts_with("\xEF\xBB\xBF")) // some editors start a file with it
        text.remove_prefix(3);
    for (int line = 1; !text.empty(); line++) {
        const size_t end = smaller(text.find('\n'), text.size());
        const std::string_view all = trim(text.substr(0, end));
        text.remove_prefix(smaller(end + 1, text.size()));
        if (all.empty() || all[0] == '#') // a comment
            continue;
        const size_t equals = all.find('=');
        const std::string_view key = trim(all.substr(0, smaller(equals, all.size()))), value = equals < all.size() ? trim(all.substr(equals + 1)) : std::string_view();
        bool right = true;
        std::string why;
        const bool late = key == "base" && started;
        const bool known = equals < all.size() && read_value(out, key, value, &right, &why);
        started |= key != "name";
        if (known && right && !late)
            continue;
        if (error)
            *error = "line " + std::to_string(line) + ": " + (!why.empty() ? why : equals >= all.size() ? "there's no = in it" : late ? "base has to come before the rest" : !known ? "there's no \"" + std::string(key) + "\"" : "\"" + std::string(value) + "\" isn't something " + std::string(key) + " can be");
        return false;
    }
    theme = std::move(out);
    return true;
}

std::string celosia::style::themes::write(const t_theme& theme, const t_theme& base) {
    std::string out;
    const auto line = [&](std::string_view key, const std::string& value) { out.append(key).append(" = ").append(value) += '\n'; };
    if (!theme.name.empty())
        line("name", theme.name);
    if (built_in(base.name))
        line("base", base.name);
    for (const t_named_color& color : colors)
        if (memcmp(&(theme.*color.at).value, &(base.*color.at).value, sizeof(t_vec4)) != 0)
            line(color.name, text_of(theme, color));
    if (theme.glass_floor != base.glass_floor)
        line("glass_floor", text_of(theme.glass_floor));
    for (const t_size& size : sizes)
        if (theme.sizes.*size.x != base.sizes.*size.x || (size.y && theme.sizes.*size.y != base.sizes.*size.y))
            line(size.name, text_of(theme, size));
    for (const t_font_at& font : fonts)
        if (const t_font& now = theme.fonts.*font.at, & before = base.fonts.*font.at; now.name != before.name || now.size != before.size)
            line(font.name, text_of(theme, font));
    for (const t_icon_at& icon : icons)
        if (theme.icons.*icon.at != base.icons.*icon.at)
            line(icon.name, theme.icons.*icon.at);
    for (const auto& [name, at, used] : all_fills) {
        const std::optional<t_fill>& fill = theme.fills.*at, & before = base.fills.*at;
        if (fill ? before && effects::same(*fill, *before) : !before)
            continue;
        line(name, text_of(fill));
        if (!fill || !*fill)
            continue;
        const t_fill now = effects::up_to_date(*fill), usual = effects::up_to_date(*fill->shader);
        for (const t_parameter& parameter : now.shader->parameters)
            if (const std::string value = effects::value(now, parameter.name); !value.empty() && !parameter.same(now.look + parameter.at, usual.look + parameter.at))
                line(std::string(name) + "." + parameter.name, value);
    }
    for (const t_field& field : fields) {
        const char* const now = place_of(theme, field), * const before = place_of(base, field);
        for (int i = 0; i < (field.kind == states ? 3 : 1); i++)
            if (field.kind == number ? *(const float*)now != *(const float*)before : !same(((const t_tone*)now)[i], ((const t_tone*)before)[i]))
                line(std::string(field.name) + (field.kind == states ? state_names[i] : ""), text_of(theme, field, i));
    }
    return out;
}

const std::vector<themes::t_value>& celosia::style::themes::values() {
    static const std::vector<t_value> all = [] {
        std::vector<t_value> out;
        for (const t_named_color& color : colors)
            out.push_back({ color.name, value_color });
        out.push_back({ "glass_floor", value_number });
        for (const t_size& size : sizes)
            out.push_back({ size.name, size.y ? value_numbers : value_number });
        for (const t_font_at& font : fonts)
            out.push_back({ font.name, value_font });
        for (const t_icon_at& icon : icons)
            out.push_back({ icon.name, value_text });
        for (const auto& fill : all_fills)
            out.push_back({ fill.name, value_shader });
        for (const t_field& field : fields)
            for (int i = 0; i < (field.kind == states ? 3 : 1); i++)
                out.push_back({ std::string(field.name) + (field.kind == states ? state_names[i] : ""), field.kind == number ? value_number : value_tone });
        return out;
    }();
    return all;
}

std::string celosia::style::themes::value(const t_theme& theme, std::string_view name) {
    for (const t_named_color& color : colors)
        if (name == color.name)
            return text_of(theme, color);
    if (name == "glass_floor")
        return text_of(theme.glass_floor);
    for (const t_size& size : sizes)
        if (name == size.name)
            return text_of(theme, size);
    for (const t_font_at& font : fonts)
        if (name == font.name)
            return text_of(theme, font);
    for (const t_icon_at& icon : icons)
        if (name == icon.name)
            return theme.icons.*icon.at;
    for (const auto& [fill, at, used] : all_fills)
        if (std::string_view parameter; name == fill)
            return text_of(theme.fills.*at);
        else if (of_fill(name, fill, &parameter))
            return theme.fills.*at ? effects::value(*(theme.fills.*at), parameter) : "";
    for (const t_field& field : fields)
        if (name.starts_with(field.name)) {
            const std::string_view left = name.substr(strlen(field.name));
            if (left.empty())
                return text_of(theme, field, 0);
            for (int i = 0; field.kind == states && i < 3; i++)
                if (left == state_names[i])
                    return text_of(theme, field, i);
        }
    return "";
}

bool celosia::style::themes::set_value(t_theme& theme, std::string_view name, std::string_view value) {
    bool right = true;
    std::string why;
    return read_value(theme, name, trim(value), &right, &why) && right;
}

bool celosia::style::tones::read(t_tone& tone, std::string_view text) { return read_tone(text, &tone); }
std::string celosia::style::tones::write(const t_tone& tone) { return write_tone(tone); }

bool celosia::style::themes::load(const std::string& path, t_theme& theme, std::string* error) {
    std::string text;
    if (!celosia::read_file(path, &text)) {
        if (error)
            *error = "it can't be opened";
        return false;
    }
    return read(theme, text, error);
}

bool celosia::style::themes::save(const std::string& path, const t_theme& theme, const t_theme& base) {
    std::ofstream file(path_of(path), std::ios::binary);
    file << write(theme, base);
    return (bool)file.flush();
}

static bool load_watched(bool instant) {
    t_theme theme = themes::dark;
    std::string error;
    if (!themes::load(file_watched.path, theme, &error)) {
        std::cerr << "[themes] " << file_watched.path << ": " << error << std::endl;
        return false;
    }
    themes::set(theme, instant);
    return true;
}

bool celosia::style::themes::watch(const std::string& path) {
    std::error_code missing;
    file_watched = { path, std::filesystem::last_write_time(path_of(path), missing), !path.empty() };
    return file_watched.on && load_watched(true);
}

const std::string& celosia::style::themes::watched() { return file_watched.path; }

void celosia::style::themes::reload_changed() {
    if (!file_watched.on)
        return;
    const float every = 0.5f; // seconds
    const scoped who(core::costs::because, "the theme's file, see themes::watch()");
    ui::animate_in(every);
    const auto now = std::chrono::steady_clock::now();
    if (std::chrono::duration<float>(now - file_watched.looked).count() < every * 0.9f)
        return;
    file_watched.looked = now;
    std::error_code missing; // an editor may be replacing it right now
    const auto saved = std::filesystem::last_write_time(path_of(file_watched.path), missing);
    if (missing || saved == file_watched.saved)
        return;
    file_watched.saved = saved;
    load_watched(false);
}

static const celosia::ui::t_kept shared(celosia::ui::of_look, file_watched);
