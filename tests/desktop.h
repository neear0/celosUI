#pragma once
#include "screen_reader.h"

// a desktop for the window test, on the same bus as the screen reader, and the test is its user. its portal has a window to pick
// files in, its file manager shows where they are, there's a program that shows notifications, and a panel with room for icons

class t_desktop : public t_screen_reader {
public:
    ~t_desktop() { stop(); } // the thread needs what's in here until then
    std::string asked_for; // the last thing, like OpenFile("x11:1a" "Open a file" [multiple=1])
    std::atomic<bool> has_portal = true, silent = false; // silent: it takes a while to answer
    std::atomic<bool> has_file_manager = true, has_notices = true, has_panel = true;
    std::atomic<bool> plain_notices = false; // they have no buttons, and tags in the text show
    std::string closed; // the window that the app closed
    // keys that work while another program is in front
    std::atomic<bool> has_keys = false; // it gives some away
    std::string refuses;                // the user doesn't want the one that's called that
    bool broken_session = false;        // it was asked in a way that the real ones refuse

    void end_silence() {
        const std::lock_guard lock(mutex);
        silent = false;
        t_writer values;
        values.text(request);
        answer(asker, call, "o", values);
    }
    void pick(const std::vector<std::string>& addresses, const char* kind = nullptr) { // nothing is closing it
        const std::lock_guard lock(mutex);
        t_writer values;
        values.number(addresses.empty() ? 1u : 0u);
        const t_writer::t_array all = values.begin_array(8);
        const auto entry = [&values](const char* name, const char* type) {
            values.align(8);
            values.text(name);
            values.signature(type);
        };
        entry("choices", "a(ss)"); // it knows nothing of that
        values.end_array(values.begin_array(8));
        entry("uris", "as");
        const t_writer::t_array uris = values.begin_array(4);
        for (const std::string& address : addresses)
            values.text(address);
        values.end_array(uris);
        if (kind) {
            entry("current_filter", "(sa(us))");
            values.align(8);
            values.text(kind);
            values.end_array(values.begin_array(8));
        }
        values.end_array(all);
        signal(user, request, "org.freedesktop.portal.Request", "Response", "ua{sv}", values);
    }
    bool asks(const std::string& what) {
        const std::lock_guard lock(mutex);
        return asked_for == what;
    }

    // the last notification. it goes, whatever is clicked
    void click_notice(const char* button) {
        const std::lock_guard lock(mutex);
        tell_notice("ActivationToken", "us", "a click");
        tell_notice("ActionInvoked", "us", button);
        close_last();
    }
    void close_notice() {
        const std::lock_guard lock(mutex);
        close_last();
    }
    // somebody else shows them or has the panel from now on, or nobody when it doesn't come
    void change(const char* name, bool comes) {
        const std::lock_guard lock(mutex);
        if (name == std::string_view("org.freedesktop.portal.Desktop")) { // whoever comes knows nothing of what was
            keys_session.clear();
            given.clear();
            named.clear();
        }
        t_writer values;
        for (const char* const text : { name, comes ? "" : ":1.50", comes ? ":1.51" : "" })
            values.text(text);
        for (const auto& [socket, rule] : watched)
            if (rule.find(std::string("'") + name + "'") != std::string::npos)
                signal(socket, "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameOwnerChanged", "sss", values);
    }

    std::string app() { // that said who it is, and what it asked for before it did
        const std::lock_guard lock(mutex);
        return named + before_that;
    }
    std::string keys() { // that the app has, "CTRL+k (Do it), F9 (Another)"
        const std::lock_guard lock(mutex);
        return given;
    }
    void press_keys(const char* name) {
        const std::lock_guard lock(mutex);
        t_writer values;
        values.text(keys_session);
        values.text(name);
        values.number((uint64_t)1000);
        const t_writer::t_array all = values.begin_array(8);
        values.align(8);
        values.text("activation_token");
        values.signature("s");
        values.text("");
        values.end_array(all);
        signal(keys_of, "/org/freedesktop/portal/desktop", "org.freedesktop.portal.GlobalShortcuts", "Activated", "osta{sv}", values);
    }
    void change_keys(const std::vector<std::string>& to) { // the user gives them others in the desktop's own settings, or none to those that aren't in here
        const std::lock_guard lock(mutex);
        t_writer values;
        values.text(keys_session);
        write_keys(values, to);
        signal(keys_of, "/org/freedesktop/portal/desktop", "org.freedesktop.portal.GlobalShortcuts", "ShortcutsChanged", "oa(sa{sv})", values);
    }

    // the icon in the panel. what the app says about it: its values as text, or the error
    std::string icon(const char* path, const char* interface, const char* member, const char* signature = "", const t_writer& values = {}) {
        std::unique_lock lock(mutex);
        std::string error;
        const std::string body = ask(icon_of, lock, path, interface, member, signature, values, &error);
        t_reader in = { .bytes = body };
        std::string_view kind = said.signature;
        std::string out;
        while (error.empty() && !kind.empty() && !in.broken)
            out += (out.empty() ? "" : " ") + written(in, kind);
        return error.empty() ? out : error;
    }
    std::string icon_is(const char* what, bool menu = false) { // one of its properties
        t_writer values;
        values.text(menu ? "com.canonical.dbusmenu" : "org.kde.StatusNotifierItem");
        values.text(what);
        return icon(menu ? "/StatusNotifierItem/menu" : "/StatusNotifierItem", "org.freedesktop.DBus.Properties", "Get", "ss", values);
    }
    std::string menu(int below = 0, int deep = -1) {
        t_writer values = number((int32_t)below);
        values.number((int32_t)deep);
        values.end_array(values.begin_array(4)); // everything about them
        return icon("/StatusNotifierItem/menu", "com.canonical.dbusmenu", "GetLayout", "iias", values);
    }
    std::string pick_in_menu(int number) {
        t_writer values = t_screen_reader::number((int32_t)number);
        values.text("clicked");
        values.signature("s");
        values.text("");
        values.number((uint32_t)0);
        return icon("/StatusNotifierItem/menu", "com.canonical.dbusmenu", "Event", "isvu", values);
    }
    std::string click_icon() {
        t_writer values = number((int32_t)10);
        values.number((int32_t)10);
        return icon("/StatusNotifierItem", "org.kde.StatusNotifierItem", "Activate", "ii", values);
    }
    bool has_icon() {
        const std::lock_guard lock(mutex);
        return icon_of >= 0;
    }
    std::string news() { // what the app said about its icon since the last time
        const std::lock_guard lock(mutex);
        return std::exchange(said_about_icon, "");
    }

private:
    void hear(int from, const t_message& message) override {
        const bool shows = message.interface == "org.freedesktop.Notifications", panel = message.interface == "org.kde.StatusNotifierWatcher";
        const bool manager = message.interface == "org.freedesktop.FileManager1", picks = message.interface == "org.freedesktop.portal.FileChooser";
        t_reader in = { .bytes = message.body };
        if (message.interface == "org.freedesktop.portal.Request")
            closed = message.path;
        if (message.member == "Register")
            named = in.text();
        else if (named.empty() && message.interface.starts_with("org.freedesktop.portal."))
            before_that += " " + message.member;
        if (message.interface == "org.freedesktop.portal.GlobalShortcuts" || message.interface == "org.freedesktop.portal.Session")
            return hear_keys(from, message);
        if (message.member == "AddMatch")
            watched.emplace_back(from, in.text());
        if (message.type == t_message::signal && message.path.starts_with("/StatusNotifierItem")) {
            said_about_icon += message.member + " ";
            return;
        }
        if (message.member == "Get" && in.text() == "org.kde.StatusNotifierWatcher") { // whether there's room for icons
            t_writer values;
            values.signature("b");
            values.number(1u);
            return answer(from, message, "v", values);
        }
        if (!shows && !panel && !manager && !picks)
            return t_screen_reader::hear(from, message);
        if (shows ? !has_notices : panel ? !has_panel : manager ? !has_file_manager : !has_portal) {
            tell(from, celosia_glfw::dbus::answer_to(message, picks ? "UnknownMethod" : "ServiceUnknown"));
            return;
        }
        in = { .bytes = message.body };
        std::string_view signature = message.signature;
        asked_for = message.member + "(";
        while (!signature.empty() && !in.broken)
            asked_for += (asked_for.back() == '(' ? "" : " ") + written(in, signature);
        asked_for += ")";
        if (shows)
            return take_notice(from, message);
        if (panel)
            icon_of = from;
        if (panel || manager)
            return answer(from, message, "", {});
        const std::string_view named = "handle_token=\"";
        const size_t token = asked_for.find(named), end = asked_for.find("\", ", token + named.size());
        request = "/org/freedesktop/portal/desktop/request/1_1/" + asked_for.substr(token + named.size(), end - token - named.size());
        asked_for.erase(token, end + 3 - token);
        asker = from;
        call = message;
        if (silent)
            return;
        t_writer values;
        values.text(request);
        answer(from, message, "o", values);
    }
    void gone(int from) override {
        t_screen_reader::gone(from);
        icon_of = from == icon_of ? -1 : icon_of;
        std::erase_if(watched, [from](const auto& one) { return one.first == from; });
    }

    void write_keys(t_writer& out, const std::vector<std::string>& names) { // a(sa{sv})
        const t_writer::t_array all = out.begin_array(8);
        for (const std::string& name : names) {
            out.align(8);
            out.text(name);
            const t_writer::t_array entries = out.begin_array(8);
            for (const char* const what : { "description", "trigger_description" }) {
                out.align(8);
                out.text(what);
                out.signature("s");
                out.text(name == refuses ? "" : "press " + name);
            }
            out.end_array(entries);
        }
        out.end_array(all);
    }
    void hear_keys(int from, const t_message& message) {
        if (message.member == "Close") {
            broken_session |= message.path != keys_session;
            keys_session.clear();
            given.clear();
            return answer(from, message, "", {});
        }
        if (!has_keys) {
            tell(from, celosia_glfw::dbus::answer_to(message, "UnknownMethod"));
            return;
        }
        t_reader in = { .bytes = message.body };
        std::vector<std::string> names;
        std::string token, app;
        const auto options = [&](t_reader& in) {
            for (const size_t end = in.array(8); in.at < end && !in.broken; ) {
                in.align(8);
                const std::string_view name = in.text();
                in.signature();
                (name == "handle_token" ? token : app) = in.text();
            }
        };
        const bool opens = message.member == "CreateSession";
        if (opens) {
            broken_session |= !keys_session.empty(); // the last one has to be closed
            options(in);
            keys_session = "/org/freedesktop/portal/desktop/session/1_1/" + app;
            keys_of = from;
        }
        else {
            broken_session |= in.text() != keys_session || !given.empty(); // they're only given once for each
            for (const size_t end = in.array(8); in.at < end && !in.broken; ) {
                in.align(8);
                names.emplace_back(in.text());
                given += (given.empty() ? "" : ", ") + names.back();
                for (const size_t last = in.array(8); in.at < last && !in.broken; ) {
                    in.align(8);
                    const std::string_view name = in.text();
                    in.signature();
                    const std::string_view value = in.text();
                    if (name == "description")
                        given += " (" + std::string(value) + ")";
                    else
                        broken_session |= value != names.back();
                }
            }
            in.text(); // the window
            options(in);
        }
        t_writer path, values;
        path.text("/org/freedesktop/portal/desktop/request/1_1/" + token);
        answer(from, message, "o", path);
        values.number(0u);
        const t_writer::t_array all = values.begin_array(8);
        values.align(8);
        values.text(opens ? "session_handle" : "shortcuts");
        values.signature(opens ? "s" : "a(sa{sv})");
        if (opens)
            values.text(keys_session);
        else
            write_keys(values, names);
        values.end_array(all);
        signal(from, "/org/freedesktop/portal/desktop/request/1_1/" + token, "org.freedesktop.portal.Request", "Response", "ua{sv}", values);
    }

    void take_notice(int from, const t_message& message) {
        t_writer values;
        if (message.member == "GetCapabilities") {
            const t_writer::t_array all = values.begin_array(4);
            values.text("body");
            for (const char* const more : { "body-markup", "actions" })
                if (!plain_notices)
                    values.text(more);
            values.end_array(all);
            return answer(from, message, "as", values);
        }
        if (message.member != "Notify")
            return answer(from, message, "", {});
        t_reader in = { .bytes = message.body };
        in.text();
        const uint32_t before = in.number<uint32_t>();
        notice = before ? before : ++notices;
        noticed = from;
        answer(from, message, "u", number(notice));
    }
    void tell_notice(const char* member, const char* signature, const char* text) {
        t_writer values = number(notice);
        if (text)
            values.text(text);
        else
            values.number(2u); // the user closed it
        signal(noticed, "/org/freedesktop/Notifications", "org.freedesktop.Notifications", member, signature, values);
    }
    void close_last() { tell_notice("NotificationClosed", "uu", nullptr); }

    std::string named, before_that;
    int keys_of = -1;
    std::string keys_session, given;
    std::string request; // its path
    int asker = -1;
    t_message call;
    uint32_t notices = 6, notice = 0; // how many there were, and the last one
    int noticed = -1, icon_of = -1;   // whose they are
    std::string said_about_icon;
    std::vector<std::pair<int, std::string>> watched; // who wants to hear about what
};
