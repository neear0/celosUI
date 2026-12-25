#include "ibus.h"
#include "../resources/emoji.h"

// input methods on x11 (chinese, japanese, korean). what one is putting together shows in the ui, where it's typed, and its list
// to pick from opens next to that. glfw alone only passes on what it finished, and also reports the keys it used for that: the
// backspace that takes back a part of a letter would delete the one before it too. external/glfw_patch has what's missing, an app
// that brings its own glfw has it the way that one does it
//
// ibus and fcitx are asked directly, see ibus.h. x11's own way (xim) is here, for others and when an app runs on another computer
// than its window or closed off from the rest of the system. it tells less: fcitx shows what it's putting together in a window of
// its own then, and ibus doesn't always say when that's gone
//
// a key that comes while it isn't known where it goes, right after tab for example, is held back until the ui showed that. an
// input method shouldn't see any of a password

#ifdef _WIN32
void celosia_glfw::x11::follow_input_method() {}
void celosia_glfw::x11::open_input_method() {}
bool celosia_glfw::x11::asks_about_keys() { return false; }
void celosia_glfw::x11::settle_keys(int) {}
void celosia_glfw::x11::set_text_input(GLFWwindow*, const ImRect*) {}
void celosia_glfw::x11::focus_changed(GLFWwindow*, bool) {}
void celosia_glfw::x11::end_composition() {}
void celosia_glfw::x11::forget_input_method(GLFWwindow*) {}
#else
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <utility>

extern "C" {
    __attribute__((weak)) extern int celosui_x11_input_method_later;
    __attribute__((weak)) void celosui_x11_open_input_method(const char* modifiers);
    __attribute__((weak)) extern int (*celosui_x11_key)(GLFWwindow* window, XEvent* event, int* filtered);
    __attribute__((weak)) void celosui_x11_process(XEvent* event);
    __attribute__((weak)) extern XIC (*celosui_x11_create_ic)(GLFWwindow* window, XIM method, XIMCallback* destroyed);
    __attribute__((weak)) XIC celosui_x11_ic(GLFWwindow* window); // null without a method
}

namespace {
    struct t_place { // where text is typed
        XIC method = nullptr; // the one that knows
        ImVec2 window;
        XPoint at{}; // in there
        bool operator==(const t_place& other) const { return method == other.method && window.x == other.window.x && window.y == other.window.y && at.x == other.at.x && at.y == other.at.y; }
    };
    struct t_held {
        GLFWwindow* window;
        XEvent event;
    };
    struct t_sent {
        int type;
        unsigned int code;
        Time time;
    };
}
static bool opened = false;          // x11's own way
static bool direct = false;          // see ibus.h, that only puts accents on letters then
static bool runs = false;            // there's one. otherwise x11 only puts accents on letters
static GLFWwindow* typing = nullptr; // the window that text is typed in
static t_place spot, told;
static XIC method = nullptr;         // the window's
static bool on = false;              // it gets the window's keys
static std::u32string composed;      // what it's putting together, it only says what changes
static int composed_cursor = 0;
static bool told_since = false;      // about it, since the last key
static XIC dropped = nullptr;        // what it was putting together, some type it then all the same
static std::deque<t_sent> sent;      // the keys that were given to it, one it has no use for comes again
static std::chrono::steady_clock::time_point leads_until; // one of those may lead somewhere, it has that long to come again. it doesn't say when it uses one
static std::deque<t_held> held;      // the keys that it isn't known of yet where they go
static bool passes = false;          // one of those goes on
static unsigned int led_by = 0;      // the key that's down and may have led somewhere. it's not held back when it repeats, or it would go on after it's let go of

static void answers() { // to a key, the one that may lead somewhere can still come
    const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    if (now < leads_until)
        leads_until = now + std::chrono::milliseconds(100);
}

static celosia::ui::t_state* state_of(XPointer window) { return (celosia::ui::t_state*)glfwGetWindowUserPointer((GLFWwindow*)window); }

static std::u32string decoded(const XIMText& text) {
    std::u32string out;
    if (text.encoding_is_wchar)
        out.assign(text.string.wide_char, text.string.wide_char + text.length);
    else if (const char* const bytes = text.string.multi_byte) { // in the locale's encoding, which nearly always is utf-8
        std::mbstate_t state = {};
        const size_t length = strlen(bytes);
        for (size_t i = 0; i < length; ) {
            wchar_t c;
            const size_t used = std::mbrtowc(&c, bytes + i, length - i, &state);
            if (used == 0 || used > length - i)
                break;
            out += (char32_t)c;
            i += used;
        }
    }
    return out;
}

static void show() {
    std::string text;
    int cursor = 0;
    char bytes[4];
    for (int i = 0; i < (int)composed.size(); i++) {
        text += celosia::resources::emoji::utf8(composed[i], bytes);
        if (i + 1 == composed_cursor)
            cursor = (int)text.size();
    }
    celosia::input::add_composition(text, cursor);
    celosia::windows::happened();
}

static void drop() {
    if (composed.empty())
        return;
    composed.clear();
    composed_cursor = 0;
    show();
}

static int begins(XIC, XPointer, XPointer) { return -1; } // as long as it likes

static void ends(XIC, XPointer window, XPointer) {
    const celosia::ui::meanwhile in(state_of(window));
    answers();
    drop();
}

static void changes(XIC, XPointer window, XPointer data) {
    const celosia::ui::meanwhile in(state_of(window));
    const XIMPreeditDrawCallbackStruct& what = *(const XIMPreeditDrawCallbackStruct*)data;
    const int from = ImClamp(what.chg_first, 0, (int)composed.size());
    if (!what.text || what.text->string.multi_byte) // or only its look does
        composed.replace(from, ImClamp(what.chg_length, 0, (int)composed.size() - from), what.text ? decoded(*what.text) : std::u32string());
    composed_cursor = ImClamp(what.caret, 0, (int)composed.size());
    told_since = true;
    answers();
    show();
}

static void moves(XIC, XPointer window, XPointer data) { // the cursor in it
    const celosia::ui::meanwhile in(state_of(window));
    XIMPreeditCaretCallbackStruct& how = *(XIMPreeditCaretCallbackStruct*)data;
    const int to = how.direction == XIMAbsolutePosition ? how.position : how.direction == XIMForwardChar ? composed_cursor + 1 : how.direction == XIMBackwardChar ? composed_cursor - 1
        : how.direction == XIMLineStart ? 0 : how.direction == XIMLineEnd ? (int)composed.size() : composed_cursor;
    how.position = composed_cursor = ImClamp(to, 0, (int)composed.size());
    show();
}

static XIC create(GLFWwindow* window, XIM server, XIMCallback* destroyed) {
    bool tells = false; // what it's putting together
    runs = false;
    if (XIMStyles* styles = nullptr; !XGetIMValues(server, XNQueryInputStyle, &styles, nullptr) && styles) {
        for (int i = 0; i < styles->count_styles; i++) {
            const XIMStyle style = styles->supported_styles[i];
            runs |= (style & (XIMPreeditCallbacks | XIMPreeditPosition)) != 0;
            tells |= style == (XIMPreeditCallbacks | XIMStatusNothing);
        }
        XFree(styles);
    }
    if (!tells) // it has a window for it that goes next to the text cursor, see tell()
        return nullptr;
    const auto call = [window](auto* function) { return XIMCallback{ (XPointer)window, (XIMProc)function }; };
    XIMCallback start = call(begins), done = call(ends), draw = call(changes), caret = call(moves);
    const XVaNestedList calls = XVaCreateNestedList(0, XNPreeditStartCallback, &start, XNPreeditDoneCallback, &done, XNPreeditDrawCallback, &draw, XNPreeditCaretCallback, &caret, nullptr);
    const Window handle = glfwGetX11Window(window);
    const XIC made = XCreateIC(server, XNInputStyle, XIMPreeditCallbacks | XIMStatusNothing, XNClientWindow, handle, XNFocusWindow, handle, XNDestroyCallback, destroyed, XNPreeditAttributes, calls, nullptr);
    XFree(calls);
    return made;
}

static void tell(XIC to) { // where text is typed. it waits for the answer, so only when a key may open the list
    const celosia::ui::meanwhile in(state_of((XPointer)typing));
    spot.method = to;
    spot.window = celosia::platform::window_rect().Min;
    if (spot == told)
        return;
    told = spot;
    const XVaNestedList values = XVaCreateNestedList(0, XNSpotLocation, &told.at, nullptr);
    XSetICValues(to, XNPreeditAttributes, values, nullptr);
    XFree(values);
}

static bool settled(GLFWwindow* window) { // it's known where its next key goes
    const celosia::ui::meanwhile in(state_of((XPointer)window));
    return celosia::input::settled() && (direct ? !celosia_glfw::ibus::may_lead() : std::chrono::steady_clock::now() >= leads_until);
}

static bool comes_again(const XEvent& event) {
    const auto it = std::find_if(sent.begin(), sent.end(), [&](const t_sent& key) { return key.type == event.type && key.code == event.xkey.keycode && key.time == event.xkey.time; });
    if (it == sent.end())
        return false;
    sent.erase(sent.begin(), it + 1); // it used the ones before
    return true;
}

static void pass_on() { // the ones that were held back, until it isn't known again. x11 can't tell keys apart while one that comes again is still in its queue
    while (!held.empty() && settled(held.front().window) && (direct || !XEventsQueued(glfwGetX11Display(), QueuedAlready))) {
        t_held next = held.front();
        held.pop_front();
        passes = true;
        celosui_x11_process(&next.event);
        passes = false;
    }
}

static bool hold(GLFWwindow* window, const XEvent& event) {
    if (!window || (!direct && !runs) || passes || celosia_glfw::ibus::gives)
        return false;
    XKeyEvent pressed = event.xkey;
    const bool types = event.type == KeyPress && pressed.keycode != led_by && !IsModifierKey(XLookupKeysym(&pressed, 0));
    if (held.empty() && (!types || settled(window)))
        return false;
    held.push_back({ window, event });
    return true;
}

static int key(GLFWwindow* window, XEvent* event, int* filtered) {
    using namespace celosia_glfw;
    x11::open_input_method();
    const bool text = event->xkey.keycode == 0; // no key, it's what the method finished
    const bool again = !text && comes_again(*event), leads = event->type == KeyPress && ibus::leads(event->xkey);
    if (text || again)
        answers();
    else if (hold(window, *event))
        return true;
    if (leads)
        led_by = event->xkey.keycode;
    else if (event->type == KeyRelease && event->xkey.keycode == led_by)
        led_by = 0;
    const bool types = window && window == typing;
    if (direct && types && !text && ibus::ask(window, *event))
        return true;
    const XIC to = runs && types ? celosui_x11_ic(window) : nullptr;
    const t_sent given = { event->type, event->xkey.keycode, event->xkey.time };
    if (to && !text) {
        told_since &= event->type != KeyPress;
        tell(to);
    }
    *filtered = XFilterEvent(event, None);
    if (to && !text && *filtered) {
        sent.push_back(given);
        if (sent.size() > 64) // it never gives one back
            sent.pop_front();
    }
    if (to && leads)
        leads_until = *filtered ? std::chrono::steady_clock::now() + std::chrono::milliseconds(100) : std::chrono::steady_clock::time_point();
    if (event->type == KeyRelease)
        return false;
    if (dropped && text && to == dropped) {
        char bytes[64];
        Status status;
        Xutf8LookupString(to, &event->xkey, bytes, sizeof(bytes), nullptr, &status);
        return true;
    }
    if (!text)
        dropped = nullptr;
    else if (!told_since) // ibus doesn't say when what it was putting together is gone
        drop();
    return *filtered && runs; // it comes again when the method doesn't want it
}

void celosia_glfw::x11::follow_input_method() {
    if (!&celosui_x11_key)
        return;
    direct = ibus::runs();
    opened = false;
    celosui_x11_input_method_later = true;
    celosui_x11_create_ic = direct ? nullptr : create;
    celosui_x11_key = key;
}

void celosia_glfw::x11::open_input_method() {
    if (opened || !&celosui_x11_key || glfwGetPlatform() != GLFW_PLATFORM_X11)
        return;
    opened = true;
    celosui_x11_open_input_method(direct ? "@im=none" : "");
}

bool celosia_glfw::x11::asks_about_keys() { return !held.empty() || (direct && ibus::waits()); }

void celosia_glfw::x11::settle_keys(int milliseconds) {
    if (direct)
        ibus::listen(milliseconds);
    pass_on();
}

static void follow(GLFWwindow* window, bool wanted) { // off, the letters an app uses as shortcuts don't start something
    const XIC now = runs ? celosui_x11_ic(window) : nullptr;
    if (now == method && wanted == on)
        return;
    if (now != method) // it was started again, or it's gone
        drop();
    method = now;
    on = wanted;
    if (method)
        (on ? XSetICFocus : XUnsetICFocus)(method);
}

void celosia_glfw::x11::set_text_input(GLFWwindow* window, const ImRect* cursor) {
    if (glfwGetPlatform() != GLFW_PLATFORM_X11)
        return;
    if (cursor) {
        typing = window;
        spot.at = { (short)cursor->Min.x, (short)cursor->Max.y };
    }
    else if (typing == window)
        typing = nullptr;
    if (direct)
        ibus::set_text_input(cursor);
    else
        follow(window, cursor != nullptr);
    pass_on();
}

void celosia_glfw::x11::focus_changed(GLFWwindow* window, bool focused) {
    on = focused; // glfw switches it along with the window's focus
    if (focused)
        return;
    if (direct) { // what was typed before that
        ibus::listen(20);
        ibus::forget(window);
    }
    const bool asks = std::exchange(ibus::gives, true); // nobody any more
    for (; !held.empty(); held.pop_front())
        celosui_x11_process(&held.front().event);
    ibus::gives = asks;
}

void celosia_glfw::x11::end_composition() {
    if (direct)
        return ibus::end_composition();
    composed.clear();
    composed_cursor = 0;
    dropped = method;
    if (char* const text = method ? Xutf8ResetIC(method) : nullptr)
        XFree(text);
}

void celosia_glfw::x11::forget_input_method(GLFWwindow* window) {
    held.clear();
    if (window)
        set_text_input(window, nullptr);
    if (direct)
        window ? ibus::close_window(window) : ibus::close();
}

static const celosia::ui::t_kept kept(celosia::ui::of_window, method, on, composed, composed_cursor, told_since);
static const celosia::ui::t_kept shared(celosia::ui::of_app, opened, direct, runs, typing, spot, told, dropped, sent, leads_until, held, led_by);
#endif
