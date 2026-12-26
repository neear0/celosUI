#ifndef _WIN32 // see hotkeys_win32.cpp
#include "desktop.h"
#include "hotkeys.h"
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <X11/XKBlib.h>
#include <algorithm>
#include <cctype>
#include <cstdlib>

// keys that work while another program is in front, in a wayland session. x11 only hears of those that are pressed in one of its own windows
// there, so the desktop is asked for them at its portal. it may ask the user, who can give them other keys as well. not every desktop has that,
// and plasma 5 only opens its settings each time, without giving any away

using namespace celosia;
using namespace celosia_glfw::dbus;

static const char* const portal = "org.freedesktop.portal.Desktop", * const portal_path = "/org/freedesktop/portal/desktop", * const gives_keys = "org.freedesktop.portal.GlobalShortcuts";

namespace {
    struct t_wanted {
        t_id id;
        std::string name, about; // the desktop remembers them by the name, that's what they are for the app: "CTRL+ALT+k"
        bool operator==(const t_wanted&) const = default;
    };
    struct t_session { // the desktop gives the keys away for one of these, all at once. for others there has to be another one
        enum e_step { rests, closes, opens, asks } step = rests; // what isn't answered yet
        std::vector<t_wanted> wanted, has;
        std::string app, window; // that it belongs to. the desktop knows an app without a .desktop file by the first one, so it's the same every time
        std::string path;   // empty when there's none
        std::string token;  // what the path of an answer ends with
        uint32_t serial = 0; // of the last call
        bool missing = false; // the desktop knows nothing of it
    };
}
static std::mutex& guard = *new std::mutex; // of the next one
static t_session& session = *new t_session;
static int last_token = 0;

static std::string name_of(const t_shortcut& keys) { // empty when the user's keyboard has no such key
    bool shift = false;
    const int key = keys.key ? keys.key : platform::key_with(keys.sign, &shift);
    std::string out;
    for (const auto& [held, name] : { std::pair(keys.super, "LOGO+"), std::pair(keys.control, "CTRL+"), std::pair(keys.alt, "ALT+"), std::pair(keys.shift || shift, "SHIFT+") })
        if (held)
            out += name;
    if ((key >= '0' && key <= '9') || (key >= 'A' && key <= 'Z'))
        return out += key >= 'A' ? (char)(key + 0x20) : (char)key;
    const int glfw = key ? celosia_glfw::key_of(key) : -1, code = glfw != -1 ? glfwGetKeyScancode(glfw) : 0;
    if (code <= 0)
        return {};
    XkbStateRec now = {};
    XkbGetState(glfwGetX11Display(), XkbUseCoreKbd, &now);
    const bool pad = key >= keys::pad_0 && key < keys::pad_0 + 16; // it has the digits with num lock
    const char* const name = XKeysymToString(XkbKeycodeToKeysym(glfwGetX11Display(), (KeyCode)code, now.group, pad ? 1 : 0));
    return name ? out + name : std::string();
}

static void call(t_connection& desktop, t_session::e_step step, const std::string& path, const char* interface, const char* member, const char* signature = "", const t_writer& values = {}) {
    session.step = step;
    session.serial = desktop.send(call_to(portal, path, interface, member, signature, values));
}

static void write_text(t_writer& out, const char* name, std::string_view value) { // an entry of a{sv}
    out.align(8);
    out.text(name);
    out.signature("s");
    out.text(value);
}

static void go_on(t_connection& desktop) { // with the mutex, like the next ones
    if (session.step != t_session::rests || session.missing || session.wanted == session.has)
        return;
    if (!session.path.empty())
        return call(desktop, t_session::closes, session.path, "org.freedesktop.portal.Session", "Close");
    session.has = session.wanted;
    if (session.has.empty())
        return;
    session.token = "celosui_keys" + std::to_string(++last_token);
    t_writer values;
    const t_writer::t_array all = values.begin_array(8);
    write_text(values, "handle_token", session.token);
    write_text(values, "session_handle_token", session.app);
    values.end_array(all);
    call(desktop, t_session::opens, portal_path, gives_keys, "CreateSession", "a{sv}", values);
}

static void ask(t_connection& desktop) {
    session.token = "celosui_keys" + std::to_string(++last_token);
    t_writer values;
    values.text(session.path);
    const t_writer::t_array all = values.begin_array(8);
    for (const t_wanted& one : session.has) {
        if (one.name.empty())
            continue;
        values.align(8);
        values.text(one.name);
        const t_writer::t_array entries = values.begin_array(8);
        write_text(values, "description", one.about.empty() ? one.name : one.about);
        write_text(values, "preferred_trigger", one.name);
        values.end_array(entries);
    }
    values.end_array(all);
    values.text(session.window);
    const t_writer::t_array options = values.begin_array(8);
    write_text(values, "handle_token", session.token);
    values.end_array(options);
    call(desktop, t_session::asks, portal_path, gives_keys, "BindShortcuts", "oa(sa{sv})sa{sv}", values);
}

static void none_there() { // for that session
    for (const t_wanted& one : session.has)
        ui::call([id = one.id] { platform::hotkey_works(id, false); });
}

static void start_over() {
    session.step = t_session::rests;
    session.path.clear();
    session.has.clear();
}

static void take_keys_given(t_reader& in) { // a(sa{sv}), and how each of them is pressed. nothing for one that the user doesn't want
    std::vector<std::string_view> given;
    for (const size_t end = in.array(8); in.at < end && !in.broken; ) {
        in.align(8);
        const std::string_view name = in.text();
        for (const size_t last = in.array(8); in.at < last && !in.broken; ) {
            in.align(8);
            const bool how = in.text() == "trigger_description";
            std::string_view type = in.signature();
            if (!how || type != "s")
                in.skip(type);
            else if (!in.text().empty())
                given.push_back(name);
        }
    }
    for (const t_wanted& one : session.has)
        ui::call([id = one.id, works = std::find(given.begin(), given.end(), one.name) != given.end()] { platform::hotkey_works(id, works); });
}

static void take_answer(t_reader in, t_connection& desktop) { // to what's asked for, ua{sv}
    const bool opened = session.step == t_session::opens;
    session.step = t_session::rests;
    session.token.clear();
    t_reader keys;
    const bool agreed = in.number<uint32_t>() == 0;
    for (const size_t end = in.array(8); in.at < end && !in.broken; ) {
        in.align(8);
        const std::string_view name = in.text();
        std::string_view type = in.signature();
        if (name == "session_handle" && (type == "s" || type == "o"))
            session.path = in.text();
        else {
            if (name == "shortcuts" && type == "a(sa{sv})")
                keys = in;
            in.skip(type);
        }
    }
    if (opened && agreed && !session.path.empty() && session.wanted == session.has)
        return ask(desktop);
    if (!opened || !agreed)
        take_keys_given(keys);
    go_on(desktop);
}

static void take_press(t_reader& in) { // the name is next
    const std::string_view name = in.text();
    const auto one = std::find_if(session.has.begin(), session.has.end(), [name](const t_wanted& one) { return one.name == name; });
    if (one == session.has.end())
        return;
    in.number<uint64_t>(); // when, but nobody says since when
    std::string token;
    for (const size_t end = in.array(8); in.at < end && !in.broken; ) {
        in.align(8);
        const bool its = in.text() == "activation_token";
        std::string_view type = in.signature();
        if (its && type == "s")
            token = in.text();
        else
            in.skip(type);
    }
    ui::call([id = one->id, token = std::move(token)] {
        celosia_glfw::x11::user_asked(token);
        platform::hotkey_works(id, true);
        platform::hotkey_pressed(id);
    });
}

static void take(t_message& message) { // on the connection's thread
    const std::lock_guard lock(guard);
    t_connection* const desktop = celosia_glfw::desktop::connection();
    t_reader in = { .bytes = message.body };
    if (message.type == t_message::gone || !desktop) {
        none_there();
        start_over();
    }
    else if (message.type != t_message::signal) {
        if (message.answers != session.serial || session.step == t_session::rests)
            return;
        if (session.step == t_session::closes) { // however it went
            start_over();
            go_on(*desktop);
        }
        else if (message.type == t_message::error) {
            const bool opens = session.step == t_session::opens;
            none_there();
            if (opens) { // the desktop has no such thing
                start_over();
                session.missing = true;
                ui::call(celosia_glfw::hotkeys::again);
            }
            session.step = t_session::rests;
        }
    }
    else if (message.member == "Response" && !session.token.empty() && message.path.ends_with("/" + session.token))
        take_answer(in, *desktop);
    else if (message.member == "NameOwnerChanged" && in.text() == portal) {
        if (!in.text().empty()) { // whoever comes next knows nothing of what was
            none_there();
            start_over();
            session.missing = false;
        }
        if (!in.text().empty() && session.has.empty()) // otherwise it was started for what's asked for now
            ui::call(celosia_glfw::hotkeys::again);
    }
    else if (session.path.empty())
        return;
    else if (message.member == "Closed" && message.path == session.path) { // the desktop did that
        none_there();
        session.step = t_session::rests;
        session.path.clear(); // it isn't asked again for the same ones
    }
    else if (message.member == "Activated" && in.text() == session.path)
        take_press(in);
    else if (message.member == "ShortcutsChanged" && in.text() == session.path)
        take_keys_given(in);
}

static void end() {
    const std::lock_guard lock(guard);
    session = {};
}

bool celosia_glfw::hotkeys::in_wayland() {
    const char* const other = getenv("WAYLAND_DISPLAY");
    int code, events, errors;
    return (other && *other) || (glfwGetPlatform() == GLFW_PLATFORM_X11 && XQueryExtension(glfwGetX11Display(), "XWAYLAND", &code, &events, &errors));
}

bool celosia_glfw::hotkeys::by_portal(const std::vector<platform::t_asked_keys>& all) {
    t_connection* const desktop = in_wayland() ? celosia_glfw::desktop::connection() : nullptr;
    if (!desktop)
        return false;
    std::vector<t_wanted> wanted;
    for (const platform::t_asked_keys& one : all)
        wanted.push_back({ one.id, name_of(one.keys), one.about });
    std::sort(wanted.begin(), wanted.end(), [](const t_wanted& a, const t_wanted& b) { return a.name < b.name; }); // whichever was asked for first
    static bool watched = false;
    if (!wanted.empty() && !std::exchange(watched, true)) {
        platform::at_end([] { end(); watched = false; });
        celosia_glfw::desktop::hear(take);
        desktop->watch_name(portal);
    }
    const std::lock_guard lock(guard);
    const char* const plasma = getenv("KDE_SESSION_VERSION");
    if (session.missing || (plasma && std::string_view(plasma) == "5"))
        return false;
    char window[32];
    snprintf(window, sizeof(window), "x11:%llx", (unsigned long long)(uintptr_t)platform::native_window());
    session.window = window;
    session.app = platform::id_of_app();
    std::replace_if(session.app.begin(), session.app.end(), [](unsigned char c) { return !isalnum(c); }, '_');
    session.wanted = std::move(wanted);
    go_on(*desktop);
    return true;
}
#endif
