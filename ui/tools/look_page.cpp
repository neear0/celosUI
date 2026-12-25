#include "theme_values.h"
#include <algorithm>
#include <filesystem>

// all values of the theme, by what they're for or searched for, and saving it as a file

using namespace celosia;
namespace themes = style::themes;
using themes::t_theme;

namespace {
    class t_look final : public tools::t_page {
    public:
        void top() override;
        void draw() override;
        void leave() override { values.leave(); }
    private:
        tools::t_theme_values values;
        std::vector<int> found;         // the ones that are searched for
        std::string search, name, path; // the last two for save()
        bool only_changed = false, own_path = false;

        const t_theme& now() const { return values.known()[values.current()].now; } // the app's
        void find();
        std::string as_text(const t_theme& theme) const;
        void save(const std::string& to, const t_theme& theme);
        void ask_where();
    };
}

static std::filesystem::path path_of(const std::string& utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }

// saving it

std::string t_look::as_text(const t_theme& theme) const { // from the one it's closest to
    std::string shortest;
    for (const t_theme& base : values.built_in())
        if (const std::string text = themes::write(theme, base); shortest.empty() || text.size() < shortest.size())
            shortest = text;
    return shortest;
}

void t_look::save(const std::string& to, const t_theme& theme) {
    const std::string text = as_text(theme);
    const auto closest = std::find_if(values.built_in().begin(), values.built_in().end(), [&](const t_theme& base) { return themes::write(theme, base) == text; });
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
            t_theme theme = now();
            theme.name = name;
            save(path, theme);
            dialog::close();
        });
    dialog::end();
}

// the page

void t_look::find() { // the ones with every word of what's searched for in their name. a color is searched for in what they are
    found.clear();
    for (int i = 0; i < (int)values.rows.size(); i++) {
        const tools::t_theme_values::t_row& row = values.rows[i];
        bool fits = !only_changed || row.now != row.start;
        for (std::string_view left = search; fits && !left.empty();) {
            const std::string_view word = left.substr(0, left.find(' '));
            left.remove_prefix(smaller(word.size() + 1, left.size()));
            fits = (word.starts_with('#') ? row.now : row.value->name).find(word) != std::string::npos;
        }
        if (fits)
            found.push_back(i);
    }
}

void t_look::top() {
    values.look();
    ask_where();
    const style::scoped aligned(style::layout::align, 0.f); // all of them are as tall
    std::vector<const char*> names;
    for (const tools::t_known_theme& theme : values.known())
        names.push_back(theme.now.name.empty() ? "without a name" : theme.now.name.c_str());
    layout::row({ layout::grow(), layout::fit(), layout::fit() },
        [&] {
            if (int to = values.current(); widgets::combo("##theme", &to, names.data(), (int)names.size()))
                values.pick(values.known()[to].now);
            accessibility::name("Theme");
        },
        [&] {
            const std::string& watched = [] { const tools::t_there there; return themes::watched(); }();
            const bool pressed = widgets::button("Save");
            widgets::tooltip(watched.empty() ? "As a file an app can have its theme from" : watched.c_str());
            if (!pressed)
                return;
            if (!watched.empty()) {
                save(watched, now());
                return;
            }
            name = now().name;
            own_path = false;
            dialog::open("Save the theme");
        },
        [&] {
            if (widgets::button("Copy as text")) {
                platform::set_clipboard(as_text(now()));
                widgets::toast("Copied", widgets::toast_success, 2.f);
            }
        });
    layout::row({ layout::grow(), layout::fit() },
        [&] {
            widgets::text_box("##search", &search, { .hint = "Search" });
            accessibility::name("Search");
        },
        [&] {
            const widgets::disabled off(values.changed == 0 && !only_changed);
            widgets::toggle((std::to_string(values.changed) + " changed##only").c_str(), &only_changed);
        });
}

void t_look::draw() {
    const style::scoped aligned(style::layout::align, 0.f);
    if (only_changed || !search.empty()) {
        find();
        if (found.empty())
            tools::explain(values.changed == 0 && only_changed ? "Nothing is changed" : "There's nothing by that name");
        widgets::list("Values", (int)found.size(), [&](int i) { values.draw_row(found[i], true); });
        if (only_changed && !found.empty())
            layout::row({ layout::fit() }, [&] {
                if (widgets::button("Put all back")) {
                    values.put_all_back();
                    only_changed = false;
                }
            });
    }
    else
        for (const auto& [first, end] : values.groups) {
            int different = 0;
            for (int i = first; i < end; i++)
                different += values.rows[i].now != values.rows[i].start;
            const std::string group(values.rows[first].group), value = different ? std::to_string(different) + " changed" : "";
            widgets::fold(group.c_str(), { .value = value.empty() ? nullptr : value.c_str(), .open = first == 0 }, [&, first = first, end = end] {
                for (int i = first; i < end; i++)
                    values.draw_row(i, false);
            });
        }
    values.show_where();
}

std::unique_ptr<tools::t_page> celosia::tools::look_page() { return std::make_unique<t_look>(); }
