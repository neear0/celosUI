#include "../ui.h"
#include "paths.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <system_error>
#include <utility>
#ifndef _WIN32
#include <unistd.h>
#endif

// dialog::open_file() and the others. a window that was asked for is known by its name, until picked() was told what's the answer

using namespace celosia;

namespace {
    struct t_asked {
        std::string name;
        std::shared_ptr<dialog::t_pick> pick;
        std::chrono::steady_clock::time_point since = std::chrono::steady_clock::now();
        bool own = false; // celosui's window shows
    };
}
static constexpr std::chrono::seconds patience(5); // with a system that doesn't say anything
static std::vector<t_asked> all;
static t_by_name<std::string> folders; // where something was picked the last time

static t_asked* find(std::string_view name) {
    const auto it = std::find_if(all.begin(), all.end(), [name](const t_asked& one) { return one.name == name; });
    return it != all.end() ? &*it : nullptr;
}

static void ask(dialog::t_pick::e_what what, std::string_view name, const dialog::t_file_options& options) {
    t_asked* one = find(name);
    if (one && one->pick->state != dialog::t_pick::answered) // it's open already
        return;
    if (!one)
        one = &all.emplace_back();
    *one = { .name = std::string(name), .pick = std::make_shared<dialog::t_pick>() };
    one->pick->what = what;
    one->pick->name = name;
    one->pick->options = options;
    std::string& folder = one->pick->options.folder;
    if (const auto last = folders.find(name); last != folders.end() && folder.empty())
        folder = last->second;
    std::error_code error;
    if (std::filesystem::path all_of_it = std::filesystem::absolute(path_of(folder), error); !folder.empty() && !error) // it goes to another program
        folder = tidy(all_of_it);
    one->pick->shows = !platform::on_screen(); // a test is the user then
    if (dialog::own_file_window)
        one->pick->state = dialog::t_pick::missing;
    else if (platform::on_screen()) {
        platform::pick_files(one->pick);
        ui::animate_in(std::chrono::duration<float>(patience).count() + 0.1f);
    }
}

namespace celosia::dialog { void show_own(const std::shared_ptr<t_pick>& pick); } // see file_window.cpp

static t_asked* look_for(std::string_view name) { // the app asks for it
    t_asked* const one = all.empty() ? nullptr : find(name);
    if (!one)
        return nullptr;
    int state = dialog::t_pick::waits;
    if (one->pick->state == state && !one->pick->shows && std::chrono::steady_clock::now() - one->since > patience)
        one->pick->state.compare_exchange_strong(state, dialog::t_pick::missing);
    if (one->pick->state == dialog::t_pick::missing && !std::exchange(one->own, true))
        dialog::show_own(one->pick);
    return one;
}

void celosia::dialog::open_file(std::string_view name, const t_file_options& options) { ask(t_pick::files, name, options); }
void celosia::dialog::open_folder(std::string_view name, const t_file_options& options) { ask(t_pick::folder, name, options); }
void celosia::dialog::save_file(std::string_view name, const t_file_options& options) { ask(t_pick::save, name, options); }

std::vector<std::string> celosia::dialog::picked(std::string_view name) {
    const t_asked* const one = look_for(name);
    if (!one || one->pick->state != t_pick::answered)
        return {};
    std::vector<std::string> out = std::move(one->pick->paths);
    if (!out.empty())
        folders[name] = one->pick->what == t_pick::folder ? out.front() : utf8_of(path_of(out.front()).parent_path());
    all.erase(all.begin() + (one - all.data()));
    return out;
}

bool celosia::dialog::picking(std::string_view name) {
    const t_asked* const one = look_for(name);
    return one && one->pick->state != t_pick::answered;
}

std::shared_ptr<dialog::t_pick> celosia::dialog::pick_of(std::string_view name) {
    const t_asked* const one = find(name);
    return one && one->pick->state != t_pick::answered ? one->pick : nullptr;
}

std::string celosia::dialog::title_of(const t_pick& pick) {
    const char* const own = pick.what == t_pick::save ? words.save_file : pick.what == t_pick::folder ? words.open_folder : pick.options.several ? words.open_files : words.open_file;
    return pick.options.title.empty() ? own : pick.options.title;
}

std::string celosia::dialog::with_ending(const std::string& path, const std::string& endings) {
    const std::string ending = utf8_of(path_of(path).extension()), first = endings.substr(0, endings.find(' '));
    const bool has_one = std::any_of(ending.begin(), ending.end(), [](char c) { return (c | 0x20) >= 'a' && (c | 0x20) <= 'z'; }); // "drawing 1.2" doesn't
    return first.empty() || has_one ? path : path + "." + first;
}

void celosia::dialog::answer(t_pick& pick, std::vector<std::string> paths, int kind) {
    const std::vector<t_file_kind>& kinds = pick.options.kinds;
    if (pick.what == t_pick::save && !paths.empty() && !kinds.empty()) {
        std::error_code error;
        if (std::string path = with_ending(paths.front(), kinds[kind >= 0 && kind < (int)kinds.size() ? kind : 0].endings); !std::filesystem::exists(path_of(path), error)) // otherwise nobody asked about that one
            paths.front() = std::move(path);
    }
    pick.paths = std::move(paths);
    pick.state = t_pick::answered;
    ui::wake();
}

void celosia::dialog::miss(t_pick& pick) {
    pick.state = t_pick::missing;
    ui::wake();
}

void celosia::dialog::each_ending(std::string_view endings, const std::function<void(std::string_view)>& f) {
    while (!endings.empty()) {
        const std::string_view ending = endings.substr(0, endings.find(' '));
        endings.remove_prefix(smaller(ending.size() + 1, endings.size()));
        if (!ending.empty())
            f(ending);
    }
}

static std::string this_computer() {
    char name[256] = "";
#ifndef _WIN32
    gethostname(name, sizeof(name) - 1);
#endif
    return name;
}

std::string celosia::platform::file_at(std::string_view address) {
    constexpr std::string_view begins = "file:";
    if (!address.starts_with(begins))
        return "";
    address.remove_prefix(begins.size());
    if (address.starts_with("//")) { // the computer it's on comes first
        const size_t path = address.find('/', 2);
        const std::string_view computer = address.substr(2, path == std::string_view::npos ? path : path - 2);
        if (path == std::string_view::npos || (!computer.empty() && computer != "localhost" && computer != this_computer()))
            return "";
        address.remove_prefix(path);
    }
    std::string out;
    const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 0x20) >= 'a' && (c | 0x20) <= 'f' ? (c | 0x20) - 'a' + 10 : -1; };
    for (size_t i = 0; i < address.size(); i++) {
        const int high = address[i] == '%' && i + 2 < address.size() ? digit(address[i + 1]) : -1, low = high >= 0 ? digit(address[i + 2]) : -1;
        out += low >= 0 ? (char)(high * 16 + low) : address[i];
        i += low >= 0 ? 2 : 0;
    }
    if (out.find('\0') != std::string::npos)
        return "";
#ifdef _WIN32
    if (out.size() > 2 && out[0] == '/' && out[2] == ':') // /C:/
        out.erase(0, 1);
#endif
    return out;
}

std::string celosia::platform::address_of(std::string_view path) {
    std::string out = "file://";
#ifdef _WIN32
    out += '/';
#endif
    for (const char c : path) {
        const bool plain = (c >= '0' && c <= '9') || ((c | 0x20) >= 'a' && (c | 0x20) <= 'z') || (c != '\0' && strchr("/-._~", c));
        if (plain)
            out += c;
#ifdef _WIN32
        else if (c == '\\' || c == ':')
            out += c == ':' ? ':' : '/';
#endif
        else {
            char byte[4];
            snprintf(byte, sizeof(byte), "%%%02X", (unsigned char)c);
            out += byte;
        }
    }
    return out;
}

static const ui::t_kept kept(ui::of_app, all, folders);
