#include "desktop.h"

#ifdef _WIN32 // windows says all of it by itself
void celosia_glfw::desktop::ask() {}
const celosia::platform::t_preferences& celosia_glfw::desktop::preferences() { static const celosia::platform::t_preferences none; return none; }
bool celosia_glfw::desktop::readers_moved(std::string*) { return false; }
void celosia_glfw::desktop::close() {}
celosia_glfw::dbus::t_connection* celosia_glfw::desktop::connection() { return nullptr; }
void celosia_glfw::desktop::hear(void (*)(dbus::t_message&)) {}
#else
#include <algorithm>
#include <cstdlib>

// programs ask for what the user set up over the user's d-bus, and hear there when it changes. nothing waits for the answers:
// without somebody who knows, everything stays as it is

using namespace celosia;
using namespace celosia_glfw::dbus;

static const char* const switches = "org.a11y.Bus", * const switches_path = "/org/a11y/bus", * const status = "org.a11y.Status"; // whether there's a screen reader

// for the connection's thread
static uint32_t status_asked = 0, address_asked = 0, settings_asked = 0;
static bool enabled = false, reads = false; // of the status
static bool direct = false;                 // it isn't needed, the address is known

static std::mutex guard;                    // of the next two
static std::string address;                 // of the bus that readers are on
static platform::t_preferences chosen;
static std::atomic<bool> moved = false;     // the address is another one
static std::mutex hearing;                  // of the next one
static std::vector<void (*)(t_message&)> others;
static std::atomic<bool> reached = false;   // somebody's on the other side
static t_connection session;                // last, so it's closed before the rest is gone

static void move_to(std::string_view where) {
    {
        const std::lock_guard lock(guard);
        if (address == where)
            return;
        address = where;
    }
    moved = true;
    platform::wake();
}

static void ask_status() {
    t_writer values;
    values.text(status);
    t_message call = call_to(switches, switches_path, "org.freedesktop.DBus.Properties", "GetAll", "s", values);
    call.starts = false; // whoever turns readers on does
    status_asked = session.send(std::move(call));
}

static void take_status(t_reader& in) {
    for (const size_t end = in.array(8); in.at < end && !in.broken; ) {
        in.align(8);
        const std::string_view name = in.text();
        std::string_view type = in.signature();
        if (type != "b")
            in.skip(type);
        else if (const bool on = in.number<uint32_t>() != 0; name == "IsEnabled")
            enabled = on;
        else if (name == "ScreenReaderEnabled")
            reads = on;
    }
    address_asked = 0;
    if (enabled || reads)
        address_asked = session.send(call_to(switches, switches_path, switches, "GetAddress"));
    else
        move_to("");
}

static void ask_settings() { // all desktops know the first, the others are what older ones have
    t_writer values;
    const t_writer::t_array all = values.begin_array(4);
    for (const char* const of : { "org.freedesktop.appearance", "org.gnome.desktop.interface", "org.gnome.desktop.a11y.interface", "org.kde.kdeglobals.KDE" })
        values.text(of);
    values.end_array(all);
    settings_asked = session.send(call_to("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.portal.Settings", "ReadAll", "as", values));
}

static void take_settings(t_reader& in) {
    platform::t_preferences now;
    for (const size_t end = in.array(8); in.at < end && !in.broken; ) {
        in.align(8);
        in.text();
        for (const size_t last = in.array(8); in.at < last && !in.broken; ) {
            in.align(8);
            const std::string_view name = in.text();
            std::string_view type = in.signature();
            double value = -1.0;
            if (type == "b" || type == "u")
                value = in.number<uint32_t>();
            else if (type == "s") {
                const std::string text(in.text()); // kde has a number in there
                char* after;
                value = strtod(text.c_str(), &after);
                if (after == text.c_str())
                    value = -1.0;
            }
            else
                in.skip(type);
            now.reduced_motion |= (name == "reduced-motion" && value == 1.0) || ((name == "enable-animations" || name == "AnimationDurationFactor") && value == 0.0);
            now.high_contrast |= (name == "contrast" || name == "high-contrast") && value == 1.0;
        }
    }
    {
        const std::lock_guard lock(guard);
        if (now.reduced_motion == chosen.reduced_motion && now.high_contrast == chosen.high_contrast)
            return;
        chosen = now;
    }
    ui::wake();
}

static void take(t_message& message) {
    if (message.type == t_message::gone)
        reached = false;
    {
        const std::lock_guard lock(hearing);
        for (const auto other : others)
            other(message);
    }
    t_reader in = { .bytes = message.body };
    if (message.type == t_message::gone)
        move_to("");
    else if (message.type == t_message::answer && message.answers == status_asked)
        take_status(in);
    else if (message.type == t_message::answer && message.answers == address_asked)
        move_to(in.text());
    else if (message.type == t_message::answer && message.answers == settings_asked)
        take_settings(in);
    else if (message.type != t_message::signal)
        return;
    else if (message.member == "SettingChanged")
        ask_settings();
    else if (message.member == "PropertiesChanged" && in.text() == status)
        take_status(in);
    else if (message.member == "NameOwnerChanged" && in.text() == switches) { // it came or went
        in.text();
        enabled = reads = false;
        if (in.text().empty())
            move_to("");
        else
            ask_status();
    }
}

static int rest() {
    if (settings_asked) // it isn't the first time
        return -1;
    session.watch("sender='org.freedesktop.portal.Desktop',member='SettingChanged'");
    ask_settings();
    if (!direct) {
        session.watch_name(switches);
        session.watch("sender='org.a11y.Bus',member='PropertiesChanged'");
        ask_status();
    }
    return -1;
}

void celosia_glfw::desktop::ask() {
    const char* const given = getenv("AT_SPI_BUS_ADDRESS"); // a sandbox says it like that
    direct = given && *given;
    if (direct)
        move_to(given);
    reached = true; // before the thread says otherwise
    if (!session.open(session_address(), take, rest))
        reached = false;
}

t_connection* celosia_glfw::desktop::connection() { return reached ? &session : nullptr; }

void celosia_glfw::desktop::hear(void (*take)(t_message&)) {
    const std::lock_guard lock(hearing);
    if (std::find(others.begin(), others.end(), take) == others.end())
        others.push_back(take);
}

const platform::t_preferences& celosia_glfw::desktop::preferences() {
    static platform::t_preferences now;
    const std::lock_guard lock(guard);
    return now = chosen;
}

bool celosia_glfw::desktop::readers_moved(std::string* to) {
    if (!moved.exchange(false))
        return false;
    const std::lock_guard lock(guard);
    *to = address;
    return true;
}

void celosia_glfw::desktop::close() {
    session.close();
    reached = false;
    status_asked = address_asked = settings_asked = 0;
    enabled = reads = moved = false;
    address.clear();
    chosen = {};
}
#endif
