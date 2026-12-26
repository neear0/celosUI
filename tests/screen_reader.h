#pragma once
#include "bus.h"
#include <algorithm>
#include <chrono>
#include <condition_variable>

// a screen reader for the window test. everybody it takes is on one bus: who knows whether readers are on (org.a11y.Bus), the
// list of all apps (the registry), and the reader itself, which asks an app what orca does. the desktop's settings are there too

class t_screen_reader : public t_test_bus {
public:
    enum e_role { push_button = 43, slider = 51, toggle_button = 62, entry = 79, frame = 23, table = 55, column_header = 10, table_row = 90, table_cell = 56 };
    enum e_state { focused = 12, pressed = 20 };
    static constexpr const char* root = "/org/a11y/atspi/accessible/root", * nobody = "/org/a11y/atspi/null";

    t_screen_reader() {
        setenv("DBUS_SESSION_BUS_ADDRESS", address().c_str(), 1);
        unsetenv("AT_SPI_BUS_ADDRESS");
        start();
    }
    ~t_screen_reader() { stop(); }

    void turn(bool to) { // what the user does in the system's settings
        const std::lock_guard lock(mutex);
        on = to;
        t_writer values;
        values.text("org.a11y.Status");
        write_status(values);
        values.end_array(values.begin_array(4));
        signal(user, "/org/a11y/bus", "org.freedesktop.DBus.Properties", "PropertiesChanged", "sa{sv}as", values);
    }
    struct t_setting { const char* space, * name, * type; int value; }; // s: the number as a text
    void set(const std::vector<t_setting>& all) { // what the user picked in the desktop
        const std::lock_guard lock(mutex);
        chosen = all;
        t_writer values;
        for (const char* const text : { "org.freedesktop.appearance", "color-scheme" })
            values.text(text);
        write_value(values, { "", "", "u", 1 });
        signal(user, "/org/freedesktop/portal/desktop", "org.freedesktop.portal.Settings", "SettingChanged", "ssv", values);
    }
    bool knows_app() { // it said that it's there
        const std::lock_guard lock(mutex);
        return app >= 0;
    }
    void listen() { // from now on it's told what changes
        const std::lock_guard lock(mutex);
        t_writer values;
        for (const char* const text : { ":1.99", "Object:", "" })
            values.text(text);
        signal(app, "/org/a11y/atspi/registry", registry, "EventListenerRegistered", "sss", values);
    }

    // the answer's values, empty when it's an error or there's none
    std::string ask(const std::string& path, const std::string& interface, const char* member, const char* signature = "", const t_writer& values = {}, std::string* error = nullptr) {
        std::unique_lock lock(mutex);
        return ask(app, lock, path, interface, member, signature, values, error);
    }

    std::string name(const std::string& path) {
        const std::string out = get(path, "Accessible", "Name");
        t_reader in = { .bytes = out };
        in.signature();
        return std::string(in.text());
    }
    double value(const std::string& path) {
        const std::string out = get(path, "Value", "CurrentValue");
        t_reader in = { .bytes = out };
        in.signature();
        return in.number<double>();
    }
    uint32_t role(const std::string& path) {
        const std::string out = ask(path, family + "Accessible", "GetRole");
        return t_reader{ .bytes = out }.number<uint32_t>();
    }
    bool is(const std::string& path, e_state state) {
        const std::string out = ask(path, family + "Accessible", "GetState");
        t_reader in = { .bytes = out };
        in.array(4);
        return in.number<uint32_t>() >> state & 1;
    }
    std::vector<std::string> children(const std::string& path) {
        std::vector<std::string> all;
        const std::string out = ask(path, family + "Accessible", "GetChildren");
        t_reader in = { .bytes = out };
        for (const size_t end = in.array(8); in.at < end && !in.broken; ) {
            in.align(8);
            in.text();
            all.emplace_back(in.text());
        }
        return all;
    }
    std::string find(std::string_view called, const std::string& in = root) { // "" when there's nothing with that name
        for (const std::string& child : children(in)) {
            if (name(child) == called)
                return child;
            if (std::string found = find(called, child); !found.empty())
                return found;
        }
        return "";
    }
    bool press(const std::string& path) { return does(path, "Action", "DoAction", "i", number((int32_t)0)); }
    bool focus(const std::string& path) { return does(path, "Component", "GrabFocus", "", {}); }
    bool write(const std::string& path, const char* text) {
        t_writer values;
        values.text(text);
        return does(path, "EditableText", "SetTextContents", "s", values);
    }
    bool set(const std::string& path, double to) { // false for an error, which libatspi doesn't survive
        t_writer values;
        values.text(family + "Value");
        values.text("CurrentValue");
        values.signature("d");
        values.number(to);
        std::string error;
        ask(path, properties, "Set", "ssv", values, &error);
        return error.empty();
    }
    std::string text(const std::string& path, int from, int to) {
        t_writer values = number((int32_t)from);
        values.number((int32_t)to);
        const std::string out = ask(path, family + "Text", "GetText", "ii", values);
        return std::string(t_reader{ .bytes = out }.text());
    }
    std::string part(const std::string& path, int at, uint32_t kind) { // 0: the letter there, 1: the word, 2: the sentence, 3: the line. "text from to"
        t_writer values = number((int32_t)at);
        values.number(kind);
        const std::string out = ask(path, family + "Text", "GetStringAtOffset", "iu", values);
        t_reader in = { .bytes = out };
        std::string all(in.text());
        for (int i = 0; i < 2; i++)
            all += " " + std::to_string(in.number<int32_t>());
        return all;
    }
    celosia::t_rect place(const std::string& path) { // on the screen
        const std::string out = ask(path, family + "Component", "GetExtents", "u", number((uint32_t)0));
        t_reader in = { .bytes = out };
        in.align(8);
        int at[4];
        for (int& value : at)
            value = in.number<int32_t>();
        return celosia::t_rect((float)at[0], (float)at[1], (float)(at[0] + at[2]), (float)(at[1] + at[3]));
    }
    std::string at(celosia::t_vec2 pos) { // what's there on the screen
        t_writer values = number((int32_t)pos.x);
        values.number((int32_t)pos.y);
        values.number((uint32_t)0);
        const std::string window = children(root).empty() ? "" : children(root)[0], out = ask(window, family + "Component", "GetAccessibleAtPoint", "iiu", values);
        t_reader in = { .bytes = out };
        in.align(8);
        in.text();
        return std::string(in.text());
    }

    // a table
    int number(const std::string& path, const char* interface, const char* property) {
        const std::string out = get(path, interface, property);
        t_reader in = { .bytes = out };
        in.signature();
        return in.number<int32_t>();
    }
    std::string cell(const std::string& table, int row, int column) { return object(ask(table, family + "Table", "GetAccessibleAt", "ii", numbers(row, column))); }
    int number_of(const std::string& table, int row, int column) {
        const std::string out = ask(table, family + "Table", "GetIndexAt", "ii", numbers(row, column));
        return t_reader{ .bytes = out }.number<int32_t>();
    }
    int row_at(const std::string& table, int number_of_cell, std::string* error = nullptr) {
        const std::string out = ask(table, family + "Table", "GetRowAtIndex", "i", number((int32_t)number_of_cell), error);
        return t_reader{ .bytes = out }.number<int32_t>();
    }
    std::string place_in_table(const std::string& cell) { // "table row column"
        const std::string in_table = get(cell, "TableCell", "Table"), out = get(cell, "TableCell", "Position");
        t_reader first = { .bytes = in_table }, in = { .bytes = out };
        first.signature();
        first.align(8);
        first.text();
        std::string all(first.text());
        in.signature();
        in.align(8);
        for (int i = 0; i < 2; i++)
            all += " " + std::to_string(in.number<int32_t>());
        return all;
    }
    std::vector<std::string> columns_over(const std::string& cell) {
        const std::string out = ask(cell, family + "TableCell", "GetColumnHeaderCells");
        std::vector<std::string> all;
        t_reader in = { .bytes = out };
        for (const size_t end = in.array(8); in.at < end && !in.broken; ) {
            in.align(8);
            in.text();
            all.emplace_back(in.text());
        }
        return all;
    }
    std::vector<int> picked_rows(const std::string& table) {
        const std::string out = ask(table, family + "Table", "GetSelectedRows");
        std::vector<int> all;
        t_reader in = { .bytes = out };
        for (const size_t end = in.array(4); in.at < end && !in.broken; )
            all.push_back(in.number<int32_t>());
        return all;
    }
    bool pick_row(const std::string& table, int row, bool on) { return does(table, "Table", on ? "AddRowSelection" : "RemoveRowSelection", "i", number((int32_t)row)); }

    bool heard(const std::string& what) { // an event, like "/path Object StateChanged focused 1 0 ", since it was asked last
        const std::lock_guard lock(mutex);
        const auto found = std::find(events.begin(), events.end(), what);
        if (found == events.end())
            return false;
        events.erase(events.begin(), found + 1);
        return true;
    }
    std::vector<std::string> events;

protected:
    static inline const std::string family = "org.a11y.atspi.", properties = "org.freedesktop.DBus.Properties", registry = "org.a11y.atspi.Registry";

    std::string ask(int whom, std::unique_lock<std::mutex>& lock, const std::string& path, const std::string& interface, const char* member, const char* signature, const t_writer& values, std::string* error) {
        t_message call;
        call.sender = ":1.99";
        call.path = path;
        call.interface = interface;
        call.member = member;
        call.signature = signature;
        call.body = values.bytes;
        came = false;
        asked = tell(whom, call);
        if (!arrived.wait_for(lock, std::chrono::seconds(5), [this] { return came; }))
            said = {};
        if (error)
            *error = came ? said.error_name : "nothing";
        return said.type == t_message::answer ? said.body : "";
    }
    t_message said; // the last answer

    template<class T> static t_writer number(T value) {
        t_writer out;
        out.number(value);
        return out;
    }
    static t_writer numbers(int first, int second) {
        t_writer out = number((int32_t)first);
        out.number((int32_t)second);
        return out;
    }
    static std::string object(const std::string& answer) { // the path of the one in there
        t_reader in = { .bytes = answer };
        in.align(8);
        in.text();
        return std::string(in.text());
    }
    std::string get(const std::string& path, const char* interface, const char* property) {
        t_writer values;
        values.text(family + interface);
        values.text(property);
        return ask(path, properties, "Get", "ss", values);
    }
    bool does(const std::string& path, const char* interface, const char* member, const char* signature, const t_writer& values) {
        const std::string out = ask(path, family + interface, member, signature, values);
        return t_reader{ .bytes = out }.number<uint32_t>() != 0;
    }

    void write_status(t_writer& values) const {
        const t_writer::t_array all = values.begin_array(8);
        for (const char* const name : { "IsEnabled", "ScreenReaderEnabled" }) {
            values.align(8);
            values.text(name);
            values.signature("b");
            values.number((uint32_t)on);
        }
        values.end_array(all);
    }

    static void write_value(t_writer& values, const t_setting& setting) {
        values.signature(setting.type);
        if (*setting.type == 's')
            values.text(std::to_string(setting.value));
        else
            values.number((uint32_t)setting.value);
    }
    void write_settings(t_writer& values) const { // a{sa{sv}}
        const t_writer::t_array all = values.begin_array(8);
        for (const t_setting& setting : chosen) {
            values.align(8);
            values.text(setting.space);
            const t_writer::t_array in = values.begin_array(8);
            for (const t_setting& one : { t_setting{ "", "text-scaling", "i", 0 }, setting }) { // one that it doesn't know as well
                values.align(8);
                values.text(one.name);
                write_value(values, one);
            }
            values.end_array(in);
        }
        values.end_array(all);
    }

    void hear(int from, const t_message& message) override {
        t_reader in = { .bytes = message.body };
        if (message.type == t_message::answer || message.type == t_message::error) {
            if (message.answers == asked) {
                said = message;
                came = true;
                arrived.notify_all();
            }
            return;
        }
        if (message.type == t_message::signal) {
            std::string what = message.path + " " + message.interface.substr(message.interface.rfind('.') + 1) + " " + message.member + " " + std::string(in.text());
            for (int i = 0; i < 2; i++)
                what += " " + std::to_string(in.number<int32_t>());
            const std::string_view kind = in.signature();
            events.push_back(what + " " + std::string(kind == "s" ? in.text() : ""));
            return;
        }
        t_writer values;
        const char* kind = "";
        if (message.member == "GetAll") {
            user = from;
            write_status(values);
            kind = "a{sv}";
        }
        else if (message.member == "ReadAll") {
            write_settings(values);
            kind = "a{sa{sv}}";
        }
        else if (message.member == "GetAddress") {
            values.text(address());
            kind = "s";
        }
        else if (message.member == "GetRegisteredEvents") { // nobody listens so far
            values.end_array(values.begin_array(8));
            kind = "a(ss)";
        }
        else if (message.member == "Embed") {
            app = from;
            values.text(":1.0");
            values.text(root);
            kind = "(so)";
        }
        answer(from, message, kind, values);
    }
    void gone(int from) override {
        user = from == user ? -1 : user;
        app = from == app ? -1 : app;
    }

    int user = -1, app = -1; // its connection to the user's bus, and the one for readers
    bool on = false;
    std::vector<t_setting> chosen;
    std::condition_variable arrived; // the answer
    uint32_t asked = 0;
    bool came = false;
};
