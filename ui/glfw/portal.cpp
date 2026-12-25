#include "desktop.h"
#include <algorithm>

// what a desktop does for its programs, like a window to pick files in, is asked for at its portal, over the user's d-bus. that
// looks like the rest of the desktop, and works for a program in a sandbox too

using namespace celosia;
using namespace celosia_glfw::dbus;

static const char* const portal = "org.freedesktop.portal.Desktop", * const portal_path = "/org/freedesktop/portal/desktop";

namespace {
    struct t_request { // a window that's open
        uint32_t serial = 0; // of the call that asked for it
        std::string token;   // what its path ends with
        std::shared_ptr<dialog::t_pick> pick;
    };
}
static std::mutex& guard = *new std::mutex; // of the next one. the desktop's connection may outlive this file's
static std::vector<t_request>& requests = *new std::vector<t_request>;
static int last_token = 0;

static void take_answer(t_reader in, dialog::t_pick& pick) {
    const bool picked = in.number<uint32_t>() == 0;
    std::vector<std::string> paths;
    std::string_view kind;
    for (const size_t end = in.array(8); in.at < end && !in.broken; ) {
        in.align(8);
        const std::string_view name = in.text();
        std::string_view type = in.signature();
        if (name == "uris" && type == "as")
            for (const size_t last = in.array(4); in.at < last && !in.broken; ) {
                if (std::string path = platform::file_at(in.text()); !path.empty())
                    paths.push_back(std::move(path));
            }
        else if (name == "current_filter" && type == "(sa(us))") {
            in.align(8);
            kind = in.text();
            in.skip(type = "a(us)");
        }
        else
            in.skip(type);
    }
    if (!picked)
        paths.clear();
    const auto& kinds = pick.options.kinds;
    dialog::answer(pick, std::move(paths), (int)(std::find_if(kinds.begin(), kinds.end(), [kind](const dialog::t_file_kind& one) { return one.name == kind; }) - kinds.begin()));
}

static void opened(const t_message& message) { // the portal took the call, and says what its window is called
    std::string late;
    {
        const std::lock_guard lock(guard);
        const auto one = std::find_if(requests.begin(), requests.end(), [&message](const t_request& one) { return one.serial == message.answers; });
        if (one == requests.end())
            return;
        int state = dialog::t_pick::waits;
        one->pick->shows = true;
        if (one->pick->state == state)
            return;
        late = t_reader{ .bytes = message.body }.text(); // celosui's own is there instead
        requests.erase(one);
    }
    if (t_connection* const desktop = celosia_glfw::desktop::connection())
        desktop->send(call_to(portal, late, "org.freedesktop.portal.Request", "Close"));
}

static void take(t_message& message) {
    if (message.type == t_message::answer)
        opened(message);
    std::vector<t_request> over; // that are answered
    {
        const std::lock_guard lock(guard);
        for (size_t i = requests.size(); i-- > 0; ) {
            const t_request& one = requests[i];
            const bool answers = message.type == t_message::signal ? message.member == "Response" && message.path.ends_with("/" + one.token) : message.type == t_message::error && message.answers == one.serial;
            if (!answers && message.type != t_message::gone)
                continue;
            over.push_back(std::move(requests[i]));
            requests.erase(requests.begin() + (std::ptrdiff_t)i);
        }
    }
    for (const t_request& one : over)
        if (message.type == t_message::signal)
            take_answer({ .bytes = message.body }, *one.pick);
        else
            dialog::miss(*one.pick);
}

static std::string pattern(std::string_view ending) { // "*.[pP][nN][gG]", however it's written
    std::string out = "*.";
    for (const char c : ending)
        if (const char low = (char)(c | 0x20); low >= 'a' && low <= 'z')
            out += { '[', low, (char)(low - 0x20), ']' };
        else
            out += c;
    return out;
}

static t_writer as_values(const dialog::t_pick& pick, const std::string& token) {
    const dialog::t_file_options& options = pick.options;
    const bool folder = pick.what == dialog::t_pick::folder, save = pick.what == dialog::t_pick::save;
    char window[32];
    snprintf(window, sizeof(window), "x11:%llx", (unsigned long long)(uintptr_t)platform::native_window());

    t_writer out;
    out.text(window);
    out.text(dialog::title_of(pick));
    const t_writer::t_array all = out.begin_array(8);
    const auto entry = [&out](const char* name, const char* type) {
        out.align(8);
        out.text(name);
        out.signature(type);
    };
    entry("handle_token", "s");
    out.text(token);
    if (!options.button.empty()) {
        std::string label; // an underscore is in front of the letter that's the key for it
        for (const char c : options.button)
            label.append(c == '_' ? 2 : 1, c);
        entry("accept_label", "s");
        out.text(label);
    }
    if (options.several && !save) {
        entry("multiple", "b");
        out.number(1u);
    }
    if (folder) {
        entry("directory", "b");
        out.number(1u);
    }
    if (save && !options.name.empty()) {
        entry("current_name", "s");
        out.text(options.name);
    }
    if (!options.folder.empty()) {
        entry("current_folder", "ay");
        const t_writer::t_array bytes = out.begin_array(1);
        out.bytes.append(options.folder) += '\0';
        out.end_array(bytes);
    }
    if (!options.kinds.empty() && !folder) {
        entry("filters", "a(sa(us))");
        const t_writer::t_array kinds = out.begin_array(8);
        for (const dialog::t_file_kind& kind : options.kinds) {
            out.align(8);
            out.text(kind.name);
            const t_writer::t_array patterns = out.begin_array(8);
            const auto add = [&out](std::string_view text) {
                out.align(8);
                out.number(0u); // a pattern, 1 is a mime type
                out.text(text);
            };
            if (kind.endings.empty())
                add("*");
            dialog::each_ending(kind.endings, [&add](std::string_view ending) { add(pattern(ending)); });
            out.end_array(patterns);
        }
        out.end_array(kinds);
    }
    out.end_array(all);
    return out;
}

void celosia::platform::pick_files(const std::shared_ptr<dialog::t_pick>& pick) {
    t_connection* desktop = celosia_glfw::desktop::connection();
    if (desktop) {
        celosia_glfw::desktop::hear(take);
        const std::lock_guard lock(guard); // the answer can be faster
        t_request one = { .token = "celosui" + std::to_string(++last_token), .pick = pick };
        one.serial = desktop->send(call_to(portal, portal_path, "org.freedesktop.portal.FileChooser", pick->what == dialog::t_pick::save ? "SaveFile" : "OpenFile", "ssa{sv}", as_values(*pick, one.token)));
        desktop = celosia_glfw::desktop::connection(); // when it went meanwhile nobody says so again
        if (desktop)
            requests.push_back(std::move(one));
    }
    if (!desktop)
        dialog::miss(*pick);
}
