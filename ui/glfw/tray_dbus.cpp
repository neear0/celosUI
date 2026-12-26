#include "desktop.h"
#include "tray.h"
#include <algorithm>
#include <mutex>

// an icon next to the clock on linux. the desktop asks the app about it, over a connection of its own: it's gone when that is closed.
// what it looks like and what's done with it is a StatusNotifierItem, and its menu a com.canonical.dbusmenu, which the desktop draws.
// panels that only know the older way get it by x11, see tray_x11.cpp

using namespace celosia;
using namespace celosia_glfw::dbus;

static const char* const watcher = "org.kde.StatusNotifierWatcher", * const watcher_path = "/StatusNotifierWatcher";
static const char* const item = "org.kde.StatusNotifierItem", * const item_path = "/StatusNotifierItem";
static const char* const menu_of_it = "com.canonical.dbusmenu", * const menu_path = "/StatusNotifierItem/menu";
static const char* const properties = "org.freedesktop.DBus.Properties";

static std::mutex& guard = *new std::mutex; // of the next ones
static std::shared_ptr<const platform::t_tray_look>& look = *new std::shared_ptr<const platform::t_tray_look>;
static uint32_t registering = 0, looking = 0; // calls that aren't answered yet
static uint32_t version = 1;                  // of the menu
static bool known = false;                    // whoever keeps the icons of the panels has it
static bool shows = false, docks = false;     // and there's a panel that shows it, or none, so it's for an older one
static bool in_older = false;                 // and that has it
static t_connection& bus = *new t_connection;

static int number_of(const menu::t_entry& entry) { return larger((int)(entry.id & 0x7FFFFFFF), 1); } // in the menu, 0 is all of it

static void write_icon(t_writer& out, const platform::t_icon& icon) { // a(iiay), in the sizes that panels have
    const t_writer::t_array all = out.begin_array(8);
    int last = 0;
    for (const int size : { 16, 22, 24, 32, 48, 64, 128 }) {
        const platform::t_icon small = icon.sized(size);
        if (small.width <= last)
            break;
        last = small.width;
        out.align(8);
        out.number(small.width);
        out.number(small.height);
        const t_writer::t_array bytes = out.begin_array(1);
        for (size_t i = 0; i < small.rgba.size(); i += 4)
            for (const int channel : { 3, 0, 1, 2 }) // the alpha first
                out.bytes += (char)small.rgba[i + channel];
        out.end_array(bytes);
    }
    out.end_array(all);
}

// a value with its type in front, for what's called that. false when there's no such thing
static bool write_property(t_writer& out, std::string_view name, const platform::t_tray_look& of) {
    const auto text = [&out](std::string_view value, const char* type = "s") {
        out.signature(type);
        out.text(value);
        return true;
    };
    if (name == "Category") return text("ApplicationStatus");
    if (name == "Id") return text(platform::id_of_app());
    if (name == "Title") return text(platform::name_of_app());
    if (name == "Status") return text("Active");
    if (name == "IconName" || name == "OverlayIconName" || name == "AttentionIconName" || name == "AttentionMovieName" || name == "IconThemePath") return text("");
    if (name == "Menu" && !of.entries.empty()) return text(menu_path, "o");
    if (name == "WindowId" || name == "ItemIsMenu") {
        out.signature(name == "WindowId" ? "i" : "b");
        out.number(0u);
        return true;
    }
    if (name == "IconPixmap" || name == "OverlayIconPixmap" || name == "AttentionIconPixmap") {
        out.signature("a(iiay)");
        write_icon(out, name == "IconPixmap" ? of.icon : platform::t_icon());
        return true;
    }
    if (name == "ToolTip") {
        out.signature("(sa(iiay)ss)");
        out.align(8);
        out.text("");
        write_icon(out, {});
        out.text(of.tip);
        out.text("");
        return true;
    }
    return false;
}

static bool write_menu_property(t_writer& out, std::string_view name, const platform::t_tray_look& of) {
    if (name == "Version") {
        out.signature("u");
        out.number(3u);
    }
    else if (name == "Status" || name == "TextDirection") {
        out.signature("s");
        out.text(name == "Status" ? "normal" : of.from_the_right ? "rtl" : "ltr");
    }
    else if (name == "IconThemePath") {
        out.signature("as");
        out.end_array(out.begin_array(4));
    }
    else
        return false;
    return true;
}

template<class F> static void write_all(t_writer& out, std::initializer_list<const char*> names, const F& value) { // a{sv}
    const t_writer::t_array all = out.begin_array(8);
    for (const char* const name : names) {
        t_writer tried;
        if (!value(tried, name))
            continue;
        out.align(8);
        out.text(name);
        value(out, name);
    }
    out.end_array(all);
}

static void write_entry(t_writer& out, const menu::t_entry* entry) { // what it's like, null is all of the menu
    const t_writer::t_array all = out.begin_array(8);
    const auto has = [&out](const char* name, const char* type) {
        out.align(8);
        out.text(name);
        out.signature(type);
    };
    if (!entry || entry->opens) {
        has("children-display", "s");
        out.text("submenu");
    }
    if (entry && entry->line) {
        has("type", "s");
        out.text("separator");
    }
    else if (entry) {
        std::string label; // an underscore is in front of the letter that's the key for it
        for (const char c : entry->label)
            label.append(c == '_' ? 2 : 1, c);
        has("label", "s");
        out.text(label);
        has("enabled", "b");
        out.number((uint32_t)entry->enabled);
        if (!entry->shortcut.empty()) {
            has("shortcut", "aas"); // one key press after the other, each a list of what's held down and the key
            const t_writer::t_array presses = out.begin_array(4), keys = out.begin_array(4);
            for (size_t at = 0; at <= entry->shortcut.size(); ) {
                const size_t end = smaller(entry->shortcut.find('+', at + 1), entry->shortcut.size()); // "Ctrl++" ends with one
                const std::string key = entry->shortcut.substr(at, end - at);
                out.text(key == "Ctrl" ? "Control" : key);
                at = end + 1;
            }
            out.end_array(keys);
            out.end_array(presses);
        }
        if (entry->checked) {
            has("toggle-type", "s");
            out.text("checkmark");
            has("toggle-state", "i");
            out.number(1);
        }
    }
    out.end_array(all);
}

static void write_menu(t_writer& out, const std::vector<menu::t_entry>& entries, int at, int depth) { // (ia{sv}av), with what's inside of it down to that depth. at -1 is all of it
    const int level = at < 0 ? 0 : entries[at].level + 1;
    out.align(8);
    out.number(at < 0 ? 0 : number_of(entries[at]));
    write_entry(out, at < 0 ? nullptr : &entries[at]);
    const t_writer::t_array inside = out.begin_array(1);
    for (int i = at + 1; depth != 0 && (at < 0 || entries[at].opens) && i < (int)entries.size() && entries[i].level >= level; i++)
        if (entries[i].level == level) {
            out.signature("(ia{sv}av)");
            write_menu(out, entries, i, depth - 1);
        }
    out.end_array(inside);
}

static void send_answer(const t_message& call, const char* signature, const t_writer& values) {
    if (!call.wants_answer)
        return;
    t_message out = answer_to(call);
    out.signature = signature;
    out.body = values.bytes;
    bus.send(std::move(out));
}

static void refuse(const t_message& call, const char* why) {
    if (call.wants_answer)
        bus.send(answer_to(call, why));
}

void celosia_glfw::tray::clicked_with(std::string token) {
    ui::call([token = std::move(token)] { x11::user_asked(token); });
}

static void menu_event(t_reader& in, const std::vector<menu::t_entry>& entries) { // isvu
    const int number = in.number<int32_t>();
    const std::string_view what = in.text();
    std::string_view type = "v";
    in.skip(type);
    const uint32_t time = in.number<uint32_t>();
    if (what == "opened")
        ui::wake(); // what's in it may be another by now
    if (what != "clicked")
        return;
    const auto one = std::find_if(entries.begin(), entries.end(), [number](const menu::t_entry& entry) { return number_of(entry) == number; });
    if (one == entries.end() || !one->enabled || one->line || one->opens)
        return;
    celosia_glfw::tray::clicked_with(time ? "_TIME" + std::to_string(time) : "");
    platform::tray_picked(one->id);
}

static void take_menu_call(const t_message& call, const platform::t_tray_look& of) {
    const std::vector<menu::t_entry>& entries = of.entries;
    const auto find = [&entries](int number) { // -1 is all of it, -2 when there's no such one
        if (number == 0)
            return -1;
        const auto one = std::find_if(entries.begin(), entries.end(), [number](const menu::t_entry& entry) { return number_of(entry) == number; });
        return one == entries.end() ? -2 : (int)(one - entries.begin());
    };
    t_reader in = { .bytes = call.body };
    t_writer out;
    if (call.member == "GetLayout") {
        const int at = find(in.number<int32_t>()), depth = in.number<int32_t>();
        if (at == -2 || in.broken)
            return refuse(call, "InvalidArgs");
        out.number(version);
        write_menu(out, entries, at, depth);
        send_answer(call, "u(ia{sv}av)", out);
    }
    else if (call.member == "GetGroupProperties") {
        const t_writer::t_array all = out.begin_array(8);
        std::vector<int> wanted;
        for (const size_t end = in.array(4); in.at < end && !in.broken; )
            wanted.push_back(find(in.number<int32_t>()));
        if (wanted.empty()) // all of them
            for (int i = -1; i < (int)entries.size(); i++)
                wanted.push_back(i);
        for (const int at : wanted) {
            if (at == -2)
                continue;
            out.align(8);
            out.number(at < 0 ? 0 : number_of(entries[at]));
            write_entry(out, at < 0 ? nullptr : &entries[at]);
        }
        out.end_array(all);
        send_answer(call, "a(ia{sv})", out);
    }
    else if (call.member == "Event") {
        menu_event(in, entries);
        send_answer(call, "", out);
    }
    else if (call.member == "EventGroup") {
        for (const size_t end = in.array(8); in.at < end && !in.broken; ) {
            in.align(8);
            menu_event(in, entries);
        }
        out.end_array(out.begin_array(4)); // none that it doesn't know
        send_answer(call, "ai", out);
    }
    else if (call.member == "AboutToShow") {
        ui::wake();
        out.number(0u); // it says so itself when something is another
        send_answer(call, "b", out);
    }
    else if (call.member == "AboutToShowGroup") {
        ui::wake();
        out.end_array(out.begin_array(4));
        out.end_array(out.begin_array(4));
        send_answer(call, "aiai", out);
    }
    else
        refuse(call, "UnknownMethod");
}

static void take_call(const t_message& call) {
    std::shared_ptr<const platform::t_tray_look> of;
    {
        const std::lock_guard lock(guard);
        of = look;
    }
    const bool in_menu = call.path == menu_path;
    if (!of || (!in_menu && call.path != item_path))
        return refuse(call, "UnknownObject");
    t_reader in = { .bytes = call.body };
    t_writer out;
    if (call.interface == properties && (call.member == "Get" || call.member == "GetAll")) {
        in.text();
        const auto value = [&](t_writer& to, std::string_view name) { return in_menu ? write_menu_property(to, name, *of) : write_property(to, name, *of); };
        if (call.member == "GetAll") {
            if (in_menu)
                write_all(out, { "Version", "Status", "TextDirection", "IconThemePath" }, value);
            else
                write_all(out, { "Category", "Id", "Title", "Status", "WindowId", "IconThemePath", "Menu", "ItemIsMenu", "IconName", "IconPixmap", "OverlayIconName", "OverlayIconPixmap", "AttentionIconName", "AttentionIconPixmap", "AttentionMovieName", "ToolTip" }, value);
            send_answer(call, "a{sv}", out);
        }
        else if (value(out, in.text()))
            send_answer(call, "v", out);
        else
            refuse(call, "InvalidArgs");
    }
    else if (in_menu)
        take_menu_call(call, *of);
    else if (call.member == "Activate") {
        celosia_glfw::tray::clicked_with("");
        platform::tray_clicked();
        send_answer(call, "", out);
    }
    else if (call.member == "ProvideXdgActivationToken") { // the click comes right after it
        celosia_glfw::tray::clicked_with(std::string(in.text()));
        send_answer(call, "", out);
    }
    else if (call.member == "ContextMenu" || call.member == "SecondaryActivate" || call.member == "Scroll")
        send_answer(call, "", out);
    else
        refuse(call, "UnknownMethod");
}

static void has_it(bool now) { // with the guard. the panel does
    shows = now;
    docks = !now;
    celosia_glfw::tray::dock(now ? nullptr : look);
    platform::tray_there(shows || in_older);
}

void celosia_glfw::tray::docked(bool now) {
    const std::lock_guard lock(guard);
    in_older = now;
    platform::tray_there(shows || in_older);
}

static void enter() { // with the guard. the panel gets the icon
    t_writer path;
    path.text(item_path);
    registering = bus.send(call_to(watcher, watcher_path, watcher, "RegisterStatusNotifierItem", "s", path));
    t_writer which;
    which.text(watcher);
    which.text("IsStatusNotifierHostRegistered"); // there's somebody who shows them
    looking = bus.send(call_to(watcher, watcher_path, properties, "Get", "ss", which));
}

static void take(t_message& message) {
    if (message.type == t_message::call)
        return take_call(message);
    const std::lock_guard lock(guard);
    t_reader in = { .bytes = message.body };
    const bool answers = message.type == t_message::answer || message.type == t_message::error;
    if (message.type == t_message::gone)
        has_it(known = false);
    else if (answers && message.answers == registering) {
        registering = 0;
        known = message.type == t_message::answer;
        if (!known)
            has_it(false);
    }
    else if (answers && message.answers == looking) {
        looking = 0;
        std::string_view type = message.type == t_message::answer ? in.signature() : std::string_view();
        has_it(known && (type != "b" || in.number<uint32_t>()));
    }
    else if (message.type != t_message::signal)
        return;
    else if (message.member == "StatusNotifierHostRegistered")
        has_it(known);
    else if (message.member == "NameOwnerChanged" && in.text() == watcher) { // the panel started again, or it's gone
        in.text();
        if (!in.text().empty())
            enter();
        else
            has_it(known = false);
    }
}

static void tell(const char* path, const char* interface, const char* member, const char* signature = "", const t_writer& values = {}) { // everybody who listens
    t_message signal;
    signal.type = t_message::signal;
    signal.path = path;
    signal.interface = interface;
    signal.member = member;
    signal.signature = signature;
    signal.body = values.bytes;
    bus.send(std::move(signal));
}

static void end() {
    bus.close(); // the panel hears of it
    celosia_glfw::tray::undock();
    const std::lock_guard lock(guard);
    look = nullptr;
    known = shows = docks = in_older = false;
    registering = looking = 0;
    platform::tray_there(false);
}

void celosia::platform::show_tray(const std::shared_ptr<const t_tray_look>& now) {
    if (!now)
        return end();
    std::unique_lock lock(guard);
    const std::shared_ptr<const t_tray_look> before = std::exchange(look, now);
    const bool heard = known || registering;
    version++;
    if (docks)
        celosia_glfw::tray::dock(now);
    lock.unlock();
    if (!before) {
        at_end(end);
        if (!bus.open(session_address(), take)) {
            lock.lock();
            return has_it(false);
        }
        bus.watch_name(watcher);
        bus.watch(std::string("sender='") + watcher + "',member='StatusNotifierHostRegistered'");
        lock.lock();
        return enter();
    }
    if (!heard) // nobody's there
        return;
    if (before->icon.rgba != now->icon.rgba)
        tell(item_path, item, "NewIcon");
    if (before->tip != now->tip)
        tell(item_path, item, "NewToolTip");
    t_writer values;
    values.number(version);
    values.number(0); // all of it
    tell(menu_path, menu_of_it, "LayoutUpdated", "ui", values);
}
