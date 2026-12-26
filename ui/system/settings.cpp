#include "../ui.h"
#include "saved.h"
#include "settings.h"
#include <algorithm>
#include <utility>

// variables::keep(). after every frame the values are compared to what they were, that's all it costs while nothing changes

using namespace celosia;

namespace {
    struct t_named {
        std::string name;
        std::unique_ptr<variables::t_saved> value;
    };
    struct t_any_config {
        virtual ~t_any_config() = default;
        virtual void look() = 0;
        virtual void reset() = 0;
    };
    template<class T> struct t_config final : t_any_config { // one of the maps in variables::config
        const std::string prefix;
        t_by_name<T>& all;
        t_by_name<T> first, last; // before keep_config(), and what's saved
        uint64_t sum = 0;

        t_config(const char* prefix, t_by_name<T>& all) : prefix(prefix), all(all), first(all) {
            saved::each(saved::settings, [&](const std::string& name, const std::string& text) {
                if (T value{}; name.starts_with(this->prefix) && as_text::is(text, &value))
                    all[std::string_view(name).substr(this->prefix.size())] = std::move(value);
            });
            last = all;
            sum = sum_of_all();
        }
        uint64_t sum_of_all() const { // tells in a moment that nothing changed. a value and where it is go into it together, so two that change places are something new
            uint64_t out = all.size();
            for (const auto& [name, value] : all) {
                uint64_t one = (uint64_t)&value * 31;
                if constexpr (std::is_same_v<T, std::string>)
                    one += std::hash<std::string>()(value);
                else
                    one += hash_bytes(&value, sizeof(value));
                one = (one ^ one >> 30) * 0xBF58476D1CE4E5B9u;
                one = (one ^ one >> 27) * 0x94D049BB133111EBu;
                out += one ^ one >> 31;
            }
            return out;
        }
        void look() override {
            if (const uint64_t now = sum_of_all(); std::exchange(sum, now) == now)
                return;
            for (const auto& [name, value] : all) {
                const auto was = last.find(name), before = first.find(name);
                if (was != last.end() && variables::same(was->second, value))
                    continue;
                const std::string text = as_text::of(value);
                saved::set(saved::settings, prefix + name, variables::same(value, before != first.end() ? before->second : T()) ? nullptr : &text);
            }
            for (const auto& [name, value] : last)
                if (!all.contains(name))
                    saved::set(saved::settings, prefix + name, nullptr);
            last = all;
        }
        void reset() override { all = first; }
    };
}
static std::vector<t_named> all;
static std::vector<std::unique_ptr<t_any_config>> maps;

static auto find(std::string_view name) {
    return std::find_if(all.begin(), all.end(), [name](const t_named& one) { return one.name == name; });
}

static void look_at(const t_named& one) {
    if (!one.value->changed())
        return;
    const std::string text = one.value->is_first() ? "" : one.value->text();
    saved::set(saved::settings, one.name, one.value->is_first() ? nullptr : &text);
}

static void look() { // what's in style can be another window's own at times. what's set in one shows in all, so the first one has a frame too then
    if (core::trial || !windows::is_first())
        return;
    for (const t_named& one : all)
        look_at(one);
    for (const auto& map : maps)
        map->look();
}

static void begin() {
    ui::after_frames([] {
        look();
        platform::at_end(variables::save); // what changes after the last frame, too
    });
}

bool celosia::variables::is_kept(std::string_view name, const void* value) {
    const auto it = find(name);
    return it != all.end() && it->value->at == value;
}

void celosia::variables::keep(std::string_view name, std::unique_ptr<t_saved> value) {
    begin();
    std::erase_if(all, [name](const t_named& one) { return one.name == name; }); // it's somewhere else now
    if (const std::string* const text = saved::find(saved::settings, name); text && !value->read(*text))
        std::cerr << "[settings] " << name << " can't be " << *text << std::endl;
    all.push_back({ std::string(name), std::move(value) });
}

void celosia::variables::keep_config() {
    if (!maps.empty())
        return;
    begin();
    maps.push_back(std::make_unique<t_config<int>>("ints.", config::ints));
    maps.push_back(std::make_unique<t_config<float>>("floats.", config::floats));
    maps.push_back(std::make_unique<t_config<bool>>("bools.", config::bools));
    maps.push_back(std::make_unique<t_config<t_vec2>>("vec2.", config::vec2));
    maps.push_back(std::make_unique<t_config<std::string>>("strings.", config::strings));
}

void celosia::variables::reset(std::string_view name) {
    for (const t_named& one : all)
        if (name.empty() || one.name == name)
            one.value->reset();
    if (name.empty())
        for (const auto& map : maps)
            map->reset();
}

void celosia::variables::forget(std::string_view name) {
    if (const auto it = find(name); it != all.end()) {
        look_at(*it);
        all.erase(it);
    }
}

void celosia::variables::save() {
    look();
    saved::write_now();
}

std::string celosia::variables::settings_file() { return saved::path(saved::settings); }

static const ui::t_kept kept(ui::of_app, all, maps);
