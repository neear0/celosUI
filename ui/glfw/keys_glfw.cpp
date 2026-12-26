#include "../glfw/ui_glfw.h"
#ifdef _WIN32
#include <windows.h>
#else
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <X11/XKBlib.h>
#endif

// celosia::keys and glfw's. glfw names a key by where it is on a keyboard from the united states, here ctrl+a is the key that types an a. the
// signs' keys have the codes of the places the letters went to, so there's never one code for two keys

using namespace celosia;

static constexpr struct { int code, glfw; } places[] = {
    { keys::backspace, GLFW_KEY_BACKSPACE }, { keys::tab, GLFW_KEY_TAB }, { keys::enter, GLFW_KEY_ENTER }, { keys::escape, GLFW_KEY_ESCAPE }, { keys::space, GLFW_KEY_SPACE },
    { keys::left, GLFW_KEY_LEFT }, { keys::up, GLFW_KEY_UP }, { keys::right, GLFW_KEY_RIGHT }, { keys::down, GLFW_KEY_DOWN }, { keys::insert, GLFW_KEY_INSERT }, { keys::del, GLFW_KEY_DELETE },
    { keys::home, GLFW_KEY_HOME }, { keys::end, GLFW_KEY_END }, { keys::page_up, GLFW_KEY_PAGE_UP }, { keys::page_down, GLFW_KEY_PAGE_DOWN },
    { keys::menu, GLFW_KEY_MENU }, { keys::print, GLFW_KEY_PRINT_SCREEN }, { keys::pause, GLFW_KEY_PAUSE }, { keys::super, GLFW_KEY_LEFT_SUPER }, { keys::super + 1, GLFW_KEY_RIGHT_SUPER },
    { 0x14, GLFW_KEY_CAPS_LOCK }, { 0x90, GLFW_KEY_NUM_LOCK }, { 0x91, GLFW_KEY_SCROLL_LOCK },
    { keys::pad_0 + 10, GLFW_KEY_KP_MULTIPLY }, { keys::pad_0 + 11, GLFW_KEY_KP_ADD }, { keys::pad_0 + 13, GLFW_KEY_KP_SUBTRACT }, { keys::pad_0 + 14, GLFW_KEY_KP_DECIMAL }, { keys::pad_0 + 15, GLFW_KEY_KP_DIVIDE },
    { 0xBA, GLFW_KEY_SEMICOLON }, { 0xBB, GLFW_KEY_EQUAL }, { 0xBC, GLFW_KEY_COMMA }, { 0xBD, GLFW_KEY_MINUS }, { 0xBE, GLFW_KEY_PERIOD }, { 0xBF, GLFW_KEY_SLASH }, { 0xC0, GLFW_KEY_GRAVE_ACCENT },
    { 0xDB, GLFW_KEY_LEFT_BRACKET }, { 0xDC, GLFW_KEY_BACKSLASH }, { 0xDD, GLFW_KEY_RIGHT_BRACKET }, { 0xDE, GLFW_KEY_APOSTROPHE }, { 0xE2, GLFW_KEY_WORLD_1 }, { 0xE1, GLFW_KEY_WORLD_2 },
};

static int at_place(int code) { // glfw's key there, -1 when there's no match
    if ((code >= '0' && code <= '9') || (code >= 'A' && code <= 'Z'))
        return code; // glfw uses ascii for these as well
    if (code >= keys::f1 && code < keys::f1 + 24)
        return GLFW_KEY_F1 + (code - keys::f1);
    if (code >= keys::pad_0 && code < keys::pad_0 + 10)
        return GLFW_KEY_KP_0 + (code - keys::pad_0);
    for (const auto& place : places)
        if (place.code == code)
            return place.glfw;
    return -1;
}

static int code_at(int glfw) {
    if ((glfw >= '0' && glfw <= '9') || (glfw >= 'A' && glfw <= 'Z'))
        return glfw;
    if (glfw >= GLFW_KEY_F1 && glfw < GLFW_KEY_F1 + 24)
        return keys::f1 + (glfw - GLFW_KEY_F1);
    if (glfw >= GLFW_KEY_KP_0 && glfw <= GLFW_KEY_KP_9)
        return keys::pad_0 + (glfw - GLFW_KEY_KP_0);
    for (const auto& place : places)
        if (place.glfw == glfw)
            return place.code;
    return -1;
}

static bool is_letter(int code) { return code >= 'A' && code <= 'Z'; }
static bool types(int glfw) { return glfw > GLFW_KEY_SPACE && glfw <= GLFW_KEY_WORLD_2; } // something that depends on the layout
static unsigned int typed_by(int glfw, int scancode = 0) { // without shift, 0 for nothing
    if (glfwGetKeyScancode(glfw) < 0) // this keyboard has no such key
        return 0;
    const char* const name = glfwGetKeyName(glfw, scancode);
    unsigned int c = 0;
    return name && read_character(&c, name, name + strlen(name)) == (int)strlen(name) ? c : 0;
}
static int letter_on(int glfw, int scancode = 0) {
    const unsigned int c = typed_by(glfw, scancode);
    return c >= 'a' && c <= 'z' ? (int)c - 'a' + 'A' : 0;
}
template<class F> static int typing_key(const F& f) { // the first one f is true for, -1 for none
    for (int glfw = GLFW_KEY_SPACE + 1; glfw <= GLFW_KEY_WORLD_2; glfw++)
        if (code_at(glfw) != -1 && f(glfw))
            return glfw;
    return -1;
}

int celosia_glfw::code_of(int glfw, int scancode) {
    switch (glfw) {
    case GLFW_KEY_LEFT_SHIFT: case GLFW_KEY_RIGHT_SHIFT: return keys::shift;
    case GLFW_KEY_LEFT_CONTROL: case GLFW_KEY_RIGHT_CONTROL: return keys::control;
    case GLFW_KEY_LEFT_ALT: case GLFW_KEY_RIGHT_ALT: return keys::alt;
    case GLFW_KEY_KP_ENTER: return keys::enter;
    }
    int code = code_at(glfw);
    if (!types(glfw))
        return code;
    if (const int letter = letter_on(glfw, scancode))
        return letter;
    while (is_letter(code)) { // that one is on another key, which may be another letter's place
        const int its = typing_key([code](int other) { return letter_on(other) == code; });
        if (its == -1) // the layout has none of these, a russian one for example
            break;
        code = code_at(its);
    }
    return code;
}

int celosia_glfw::key_of(int code) {
    const int there = at_place(code);
    if (there == -1 || !types(there) || code_of(there) == code)
        return there;
    const int other = typing_key([code](int glfw) { return code_of(glfw) == code; });
    return other != -1 ? other : there;
}

static int with_shift(unsigned int sign) { // the scancode of the key that types it then, glfw only knows what they type without. 0 for none
#ifdef _WIN32
    const SHORT found = sign < 0x10000 ? VkKeyScanW((wchar_t)sign) : -1;
    return found != -1 && HIBYTE(found) == 1 ? (int)MapVirtualKeyW(LOBYTE(found), MAPVK_VK_TO_VSC) : 0;
#else
    if (glfwGetPlatform() != GLFW_PLATFORM_X11)
        return 0;
    Display* const display = glfwGetX11Display();
    XkbStateRec now = {};
    XkbGetState(display, XkbUseCoreKbd, &now);
    int first = 0, last = 0;
    XDisplayKeycodes(display, &first, &last);
    for (int code = first; code <= last; code++)
        if (const KeySym typed = XkbKeycodeToKeysym(display, (KeyCode)code, now.group, 1); typed == sign || typed == (0x1000000 | sign)) // up to 255 they're the same, the others have a number in front
            return code;
    return 0;
#endif
}

int celosia::platform::key_with(unsigned int sign, bool* shift) {
    int found = typing_key([sign](int glfw) { return typed_by(glfw) == sign; });
    *shift = found == -1;
    if (found == -1)
        if (const int scancode = with_shift(sign))
            found = typing_key([scancode](int glfw) { return glfwGetKeyScancode(glfw) == scancode; });
    return found == -1 ? 0 : celosia_glfw::code_of(found);
}

unsigned int celosia::platform::sign_on(int key) {
    const int glfw = celosia_glfw::key_of(key);
    return glfw != -1 ? typed_by(glfw) : 0;
}
