#include "desktop.h"
#include "../system/paths.h"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>

// notifications on linux: every desktop has a program that shows them, small ones have dunst or the like. it's asked over the user's
// d-bus, and says there when one is clicked. what can't be shown there comes up in the app's window

using namespace celosia;
using namespace celosia_glfw::dbus;

static const char* const shows_them = "org.freedesktop.Notifications", * const its_path = "/org/freedesktop/Notifications";

namespace {
    struct t_known { // one that it was told about
        std::shared_ptr<platform::t_shown> shown, next; // next takes its place once its number is known
        uint32_t serial = 0;    // of the call that isn't answered yet
        uint32_t number = 0;    // what the other side calls it, 0 until then
        bool goes = false;      // it was taken back meanwhile
    };
}
static std::mutex& guard = *new std::mutex; // of all of these. the desktop's connection may outlive this file's
static std::condition_variable& heard = *new std::condition_variable; // something came in
static std::vector<t_known>& known = *new std::vector<t_known>;
static std::vector<std::shared_ptr<platform::t_shown>>& waiting = *new std::vector<std::shared_ptr<platform::t_shown>>; // until it's known what can be shown
static std::string& token = *new std::string; // of a click that's told about next, see x11::user_asked()
static uint32_t asked = 0;              // the call that asks for that
static bool listens = false, looked = false; // looked: that is known
static bool has_markup = false, has_buttons = false, has_text = false;

static std::string plain(const std::string& text) { // the other side reads tags in there
    std::string out;
    for (const char c : text)
        if (c == '&' || c == '<' || c == '>')
            out += c == '&' ? "&amp;" : c == '<' ? "&lt;" : "&gt;";
        else
            out += c;
    return out;
}

static bool installed() { // the desktop has the app's icon then
    std::string folders = getenv("XDG_DATA_DIRS") ? getenv("XDG_DATA_DIRS") : "/usr/local/share:/usr/share";
    const char* const home = getenv("HOME"), * const own = getenv("XDG_DATA_HOME");
    folders += ":" + (own && *own ? std::string(own) : std::string(home ? home : "") + "/.local/share");
    for (size_t at = 0; at < folders.size(); ) {
        const size_t end = smaller(folders.find(':', at), folders.size());
        std::error_code error;
        if (end > at && std::filesystem::exists(path_of(folders.substr(at, end - at) + "/applications/" + platform::app_id + ".desktop"), error))
            return true;
        at = end + 1;
    }
    return false;
}

static t_writer as_values(const platform::t_shown& shown, uint32_t in_place_of) {
    const platform::t_notice& notice = shown.notice;
    const platform::t_icon& icon = shown.icon;
    t_writer out;
    out.text(platform::name_of_app());
    out.number(in_place_of);
    out.text(""); // an icon by its name in the desktop's theme
    const std::string text = has_markup ? plain(notice.text) : notice.text;
    out.text(has_text || text.empty() ? notice.title : notice.title + (notice.title.empty() ? "" : ": ") + text);
    out.text(has_text ? text : "");
    const t_writer::t_array buttons = out.begin_array(4);
    if (has_buttons) {
        out.text("default"); // a click on the rest of it
        out.text(platform::notice_opens);
        for (size_t i = 0; i < notice.buttons.size(); i++) {
            out.text(std::to_string(i));
            out.text(notice.buttons[i]);
        }
    }
    out.end_array(buttons);

    const t_writer::t_array hints = out.begin_array(8);
    const auto hint = [&out](const char* name, const char* type) {
        out.align(8);
        out.text(name);
        out.signature(type);
    };
    hint("urgency", "y");
    out.number((uint8_t)(notice.urgent ? 2 : 1));
    if (notice.silent) {
        hint("suppress-sound", "b");
        out.number(1u);
    }
    if (!platform::app_id.empty()) {
        hint("desktop-entry", "s");
        out.text(platform::app_id);
    }
    if (!notice.picture.empty()) {
        std::error_code error;
        hint("image-path", "s");
        out.text(platform::address_of(utf8_of(std::filesystem::absolute(path_of(notice.picture), error))));
    }
    else if (!icon.rgba.empty()) {
        hint("image-data", "(iiibiiay)");
        out.align(8);
        for (const int number : { icon.width, icon.height, icon.width * 4 })
            out.number(number);
        out.number(1u); // it has an alpha
        out.number(8);
        out.number(4);
        const t_writer::t_array bytes = out.begin_array(1);
        out.bytes.append((const char*)icon.rgba.data(), icon.rgba.size());
        out.end_array(bytes);
    }
    out.end_array(hints);
    out.number(notice.urgent ? 0 : -1); // milliseconds: until it's clicked, or what the user wants
    return out;
}

// these are called with the guard
static void send(t_connection& desktop, t_known& one) { one.serial = desktop.send(call_to(shows_them, its_path, shows_them, "Notify", "susssasa{sv}i", as_values(*one.shown, one.number))); }

static void close_one(t_connection& desktop, uint32_t number) {
    t_writer values;
    values.number(number);
    desktop.send(call_to(shows_them, its_path, shows_them, "CloseNotification", "u", values));
}

static void show(t_connection& desktop, const std::shared_ptr<platform::t_shown>& shown) {
    auto one = std::find_if(known.begin(), known.end(), [&shown](const t_known& other) { return other.shown->name == shown->name; });
    if (one != known.end() && one->serial) {
        one->next = shown;
        one->goes = false;
        return;
    }
    if (one == known.end())
        one = known.emplace(known.end());
    else
        one->shown->over = true;
    one->shown = shown;
    send(desktop, *one);
}

static void take_abilities(t_reader in) {
    has_markup = has_buttons = has_text = false;
    for (const size_t end = in.array(4); in.at < end && !in.broken; ) {
        const std::string_view one = in.text();
        has_markup |= one == "body-markup";
        has_buttons |= one == "actions";
        has_text |= one == "body";
    }
}

static void take_number(t_connection& desktop, size_t i, uint32_t number) { // it shows
    t_known& one = known[i];
    one.serial = 0;
    one.number = number;
    if (const std::shared_ptr<platform::t_shown> next = std::exchange(one.next, nullptr))
        show(desktop, next);
    else if (one.goes) {
        close_one(desktop, number);
        known.erase(known.begin() + (std::ptrdiff_t)i);
    }
}

static void take_click(const t_known& one, std::string_view button) {
    const std::shared_ptr<platform::t_shown> shown = one.shown;
    const bool on_it = button == "default";
    const int index = on_it ? platform::the_notice : atoi(std::string(button).c_str());
    if (!on_it && index >= (int)shown->notice.buttons.size())
        return;
    ui::call([shown, index, on_it, by = std::exchange(token, "")] {
        celosia_glfw::x11::user_asked(by);
        platform::answer(*shown, index);
        if (on_it && shown->notice.to_front)
            platform::focus();
    });
}

static void take(t_message& message) {
    std::vector<std::shared_ptr<platform::t_shown>> missed;
    {
        const std::lock_guard lock(guard);
        t_connection* const desktop = celosia_glfw::desktop::connection();
        t_reader in = { .bytes = message.body };
        const bool answers = message.type == t_message::answer || message.type == t_message::error;
        const bool comes_or_goes = message.type == t_message::signal && message.member == "NameOwnerChanged" && in.text() == shows_them;
        if (message.type == t_message::gone || !desktop || comes_or_goes) { // it's another one from now on, or none
            for (const t_known& one : known) {
                one.shown->over = true;
                if (one.serial && !comes_or_goes)
                    missed.push_back(one.next ? one.next : one.shown);
            }
            if (!comes_or_goes) {
                missed.insert(missed.end(), waiting.begin(), waiting.end());
                waiting.clear();
                listens = false;
                asked = 0;
            }
            std::erase_if(known, [comes_or_goes](const t_known& one) { return !comes_or_goes || !one.serial; });
            looked = false;
        }
        else if (answers && asked && message.answers == asked) {
            asked = 0;
            looked = message.type == t_message::answer;
            if (looked)
                take_abilities(in);
            for (const auto& shown : std::exchange(waiting, {}))
                if (looked)
                    show(*desktop, shown);
                else
                    missed.push_back(shown);
        }
        else if (answers) {
            const auto one = std::find_if(known.begin(), known.end(), [&message](const t_known& one) { return one.serial == message.answers; });
            if (one == known.end())
                return;
            if (message.type == t_message::answer)
                take_number(*desktop, (size_t)(one - known.begin()), in.number<uint32_t>());
            else {
                missed.push_back(one->next ? one->next : one->shown);
                known.erase(one);
            }
        }
        else if (message.type == t_message::signal && message.interface == shows_them) {
            const uint32_t number = in.number<uint32_t>();
            const auto one = std::find_if(known.begin(), known.end(), [number](const t_known& one) { return one.number == number; }); // others' are told as well
            if (one == known.end())
                return;
            if (message.member == "ActivationToken")
                token = in.text();
            else if (message.member == "ActionInvoked")
                take_click(*one, in.text());
            else if (message.member == "NotificationClosed") {
                if (one->serial) // the next one is on its way, and comes up as a new one
                    one->number = 0;
                else {
                    ui::call([shown = one->shown] { shown->over = true; }); // after the click that did it
                    known.erase(one);
                }
            }
        }
    }
    heard.notify_all();
    for (const auto& shown : missed)
        platform::miss(shown);
}

static void end() { // one that was sent right before the app ends still shows
    std::unique_lock lock(guard);
    heard.wait_for(lock, std::chrono::milliseconds(500), [] {
        return waiting.empty() && std::none_of(known.begin(), known.end(), [](const t_known& one) { return one.serial != 0; });
    });
}

void celosia::platform::show_notice(const std::shared_ptr<t_shown>& shown) {
    if (shown->notice.picture.empty() && !icon.rgba.empty() && (app_id.empty() || !installed()))
        shown->icon = icon.sized(128);
    t_connection* desktop = celosia_glfw::desktop::connection();
    if (desktop) {
        at_end(end);
        celosia_glfw::desktop::hear(take);
        const std::lock_guard lock(guard); // the answer can be faster
        desktop = celosia_glfw::desktop::connection(); // when it went meanwhile nobody says so again
        if (desktop && !std::exchange(listens, true)) {
            desktop->watch("interface='org.freedesktop.Notifications'");
            desktop->watch_name(shows_them);
        }
        if (desktop && !looked) {
            std::erase_if(waiting, [&shown](const auto& other) { return other->name == shown->name; });
            waiting.push_back(shown);
            if (!asked)
                asked = desktop->send(call_to(shows_them, its_path, shows_them, "GetCapabilities"));
        }
        else if (desktop)
            ::show(*desktop, shown);
    }
    if (!desktop)
        miss(shown);
}

void celosia::platform::hide_notice(std::string_view name) {
    const std::lock_guard lock(guard);
    t_connection* const desktop = celosia_glfw::desktop::connection();
    std::erase_if(waiting, [name](const auto& one) { return one->name == name; });
    const auto one = std::find_if(known.begin(), known.end(), [name](const t_known& one) { return one.shown->name == name; });
    if (one == known.end() || !desktop)
        return;
    if (one->serial) {
        one->goes = true;
        one->next = nullptr;
        return;
    }
    close_one(*desktop, one->number);
    known.erase(one);
}
