#include "ui.h"

using namespace celosia;
using shortcuts::t_words;

static constexpr struct { int key; const char* t_words::* word; const char* others; } names[] = { // others: how it's also written, one behind the other
    { keys::enter, &t_words::enter, "Enter Return" }, { keys::escape, &t_words::escape, "Esc Escape" }, { keys::space, &t_words::space, "Space" }, { keys::tab, &t_words::tab, "Tab" },
    { keys::backspace, &t_words::backspace, "Backspace" }, { keys::del, &t_words::del, "Del Delete" }, { keys::insert, &t_words::insert, "Ins Insert" },
    { keys::left, &t_words::left, "Left" }, { keys::right, &t_words::right, "Right" }, { keys::up, &t_words::up, "Up" }, { keys::down, &t_words::down, "Down" },
    { keys::home, &t_words::home, "Home" }, { keys::end, &t_words::end, "End" }, { keys::page_up, &t_words::page_up, "PageUp PgUp" }, { keys::page_down, &t_words::page_down, "PageDown PgDn PgDown" },
    { keys::menu, &t_words::menu, "Menu" }, { keys::print, &t_words::print, "Print PrintScreen PrtSc" }, { keys::pause, &t_words::pause, "Pause Break" },
};
static constexpr struct { int key; char sign; } pad[] = { { keys::pad_0 + 10, '*' }, { keys::pad_0 + 11, '+' }, { keys::pad_0 + 13, '-' }, { keys::pad_0 + 14, '.' }, { keys::pad_0 + 15, '/' } }; // next to its digits

// off-screen the keyboard is one from the united states, so a test comes out the same everywhere
static constexpr struct { int key; char sign, with_shift; } usual[] = {
    { '1', '1', '!' }, { '2', '2', '@' }, { '3', '3', '#' }, { '4', '4', '$' }, { '5', '5', '%' }, { '6', '6', '^' }, { '7', '7', '&' }, { '8', '8', '*' }, { '9', '9', '(' }, { '0', '0', ')' },
    { 0xBA, ';', ':' }, { 0xBB, '=', '+' }, { 0xBC, ',', '<' }, { 0xBD, '-', '_' }, { 0xBE, '.', '>' }, { 0xBF, '/', '?' }, { 0xC0, '`', '~' }, { 0xDB, '[', '{' }, { 0xDC, '\\', '|' }, { 0xDD, ']', '}' }, { 0xDE, '\'', '"' },
};

int shortcuts::key_with(unsigned int sign, bool* shift) {
    if (platform::on_screen())
        return platform::key_with(sign, shift);
    for (const auto& key : usual)
        if (sign == (unsigned int)key.sign || sign == (unsigned int)key.with_shift) {
            *shift = sign != (unsigned int)key.sign;
            return key.key;
        }
    return 0;
}

unsigned int shortcuts::sign_on(int key) {
    if (platform::on_screen())
        return small_letter(platform::sign_on(key));
    for (const auto& known : usual)
        if (known.key == key)
            return (unsigned int)known.sign;
    return 0;
}

static bool same(std::string_view a, std::string_view b) { // whether it's written large or small, and with a space in it
    size_t i = 0;
    for (size_t j = 0; j <= b.size(); j++) {
        if (j < b.size() && b[j] == ' ')
            continue;
        while (i < a.size() && a[i] == ' ')
            i++;
        if (j == b.size())
            break;
        if (i == a.size() || small_letter((unsigned char)a[i++]) != small_letter((unsigned char)b[j]))
            return false;
    }
    return i == a.size();
}

static bool one_of(std::string_view text, std::string_view those) {
    while (!those.empty()) {
        const std::string_view one = those.substr(0, those.find(' '));
        if (same(text, one))
            return true;
        those.remove_prefix(smaller(one.size() + 1, those.size()));
    }
    return false;
}

static bool read_key(std::string_view text, t_shortcut* out) {
    unsigned int c = 0;
    if (!text.empty() && read_character(&c, text.data(), text.data() + text.size()) == (int)text.size() && c != no_character && c > ' ') {
        c = small_letter(c);
        if (c < 0x80 && ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')))
            out->key = c >= 'a' ? (int)c - 'a' + 'A' : (int)c;
        else
            out->sign = c;
        return true;
    }
    for (const auto& name : names)
        if (one_of(text, name.others) || same(text, shortcuts::words.*name.word)) {
            out->key = name.key;
            return true;
        }
    const auto number = [](std::string_view digits) { // -1 when it's none
        int out = 0;
        for (const char c : digits)
            out = c >= '0' && c <= '9' && out < 100 ? out * 10 + c - '0' : 1000;
        return digits.empty() || out >= 100 ? -1 : out;
    };
    if ((text[0] | 0x20) == 'f')
        if (const int f = number(text.substr(1)); f >= 1 && f <= 24) {
            out->key = keys::f1 + f - 1;
            return true;
        }
    const char last = text.back();
    text.remove_suffix(1);
    if (one_of(text, "Num Numpad KP") || same(text, shortcuts::words.number)) {
        if (last >= '0' && last <= '9')
            out->key = keys::pad_0 + last - '0';
        for (const auto& key : pad)
            if (key.sign == last)
                out->key = key.key;
    }
    return out->key != 0;
}

t_shortcut celosia::shortcuts::read(std::string_view text) {
    t_shortcut out;
    while (true) {
        while (!text.empty() && text.front() == ' ')
            text.remove_prefix(1);
        while (!text.empty() && text.back() == ' ')
            text.remove_suffix(1);
        if (text.empty())
            return {};
        const size_t end = text.find('+', 1); // it may be the key itself
        std::string_view word = text.substr(0, end);
        while (word.size() > 1 && word.back() == ' ')
            word.remove_suffix(1);
        if (end == text.npos || (end + 1 == text.size() && (one_of(word, "Num Numpad KP") || same(word, words.number))))
            return read_key(text, &out) ? out : t_shortcut();
        if (one_of(word, "Ctrl Control") || same(word, words.control))
            out.control = true;
        else if (same(word, "Shift") || same(word, words.shift))
            out.shift = true;
        else if (same(word, "Alt") || same(word, words.alt))
            out.alt = true;
        else if (one_of(word, "Win Windows Super Meta") || same(word, words.super))
            out.super = true;
        else
            return {};
        text.remove_prefix(end + 1);
    }
}

std::string celosia::shortcuts::written(const t_shortcut& keys) {
    std::string out;
    if (keys.empty())
        return out;
    const auto add = [&out](bool held, const char* word) {
        if (held)
            (out += word) += '+';
    };
    add(keys.super, words.super);
    add(keys.control, words.control);
    add(keys.alt, words.alt);
    add(keys.shift, words.shift);
    if (keys.sign) {
        write_character(out, large_letter(keys.sign));
        return out;
    }
    const size_t before = out.size();
    if ((keys.key >= '0' && keys.key <= '9') || (keys.key >= 'A' && keys.key <= 'Z'))
        out += (char)keys.key;
    else if (keys.key >= keys::f1 && keys.key < keys::f1 + 24)
        out += 'F' + std::to_string(keys.key - keys::f1 + 1);
    else if (keys.key >= keys::pad_0 && keys.key < keys::pad_0 + 10)
        (((out += words.number) += ' ') += (char)('0' + keys.key - keys::pad_0));
    for (const auto& key : pad)
        if (key.key == keys.key)
            ((out += words.number) += ' ') += key.sign;
    for (const auto& name : names)
        if (name.key == keys.key)
            out += words.*name.word;
    return out.size() > before ? out : std::string();
}

bool celosia::shortcuts::picking() { return core::frame() - picked_in <= 1; }

bool celosia::shortcuts::fits(const t_shortcut& keys, const input::t_typed& typed) {
    if (keys.empty() || !typed.key || typed.control != keys.control || typed.alt != keys.alt || typed.super != keys.super)
        return false;
    if (typed.key >= keys::pad_0 && typed.key < keys::pad_0 + 16 && !keys.shift) { // the number pad has some of them too
        if (typed.key - keys::pad_0 < 10 && keys.key == '0' + typed.key - keys::pad_0)
            return !typed.shift;
        for (const auto& key : pad)
            if (key.key == typed.key && keys.sign == (unsigned int)key.sign)
                return !typed.shift;
    }
    bool shift = false;
    const int key = keys.key ? keys.key : key_with(keys.sign, &shift);
    return typed.key == key && typed.shift == (keys.shift || shift);
}

static const ui::t_kept kept(shortcuts::picked_in);
