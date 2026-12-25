#pragma once
#include "screen_reader.h"

// a desktop for the window test, on the same bus as the screen reader: its portal has a window to pick files in, for the test to
// be the user, and its file manager shows where they are

class t_desktop : public t_screen_reader {
public:
    std::string asked_for; // the last one, like OpenFile("x11:1a" "Open a file" [multiple=1])
    bool has_portal = true, silent = false; // silent: it takes a while to answer
    bool has_file_manager = true;
    std::string closed; // the window that the app closed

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

private:
    void hear(int from, const t_message& message) override {
        if (message.interface == "org.freedesktop.portal.Request")
            closed = message.path;
        const bool manager = message.interface == "org.freedesktop.FileManager1", picks = message.interface == "org.freedesktop.portal.FileChooser";
        if (!manager && !picks)
            return t_screen_reader::hear(from, message);
        if (manager ? !has_file_manager : !has_portal) {
            tell(from, celosia_glfw::dbus::answer_to(message, manager ? "ServiceUnknown" : "UnknownMethod"));
            return;
        }
        t_reader in = { .bytes = message.body };
        std::string_view signature = message.signature;
        asked_for = message.member + "(";
        while (!signature.empty() && !in.broken)
            asked_for += (asked_for.back() == '(' ? "" : " ") + written(in, signature);
        asked_for += ")";
        if (manager)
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

    std::string request; // its path
    int asker = -1;
    t_message call;
};
