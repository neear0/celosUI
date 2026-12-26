#include "../basics.h"
#include "as_text.h"
#include <cstdio>

using namespace celosia;

static bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

static std::string_view trimmed(std::string_view text) {
    while (!text.empty() && is_space(text.front())) text.remove_prefix(1);
    while (!text.empty() && is_space(text.back())) text.remove_suffix(1);
    return text;
}

std::string_view as_text::take_word(std::string_view& left) {
    while (!left.empty() && is_space(left.front())) left.remove_prefix(1);
    size_t end = 0;
    if (left.starts_with('"')) {
        for (end = 1; end < left.size() && left[end] != '"'; end++)
            end += left[end] == '\\'; // what follows it isn't the end
        end = smaller(end + 1, left.size());
    }
    else
        while (end < left.size() && !is_space(left[end])) end++;
    const std::string_view word = left.substr(0, end);
    left.remove_prefix(end);
    return word;
}

bool as_text::done(std::string_view left) { return trimmed(left).empty(); }

void as_text::write(std::string& out, bool value) { out += value ? "true" : "false"; }

bool as_text::read(std::string_view& left, bool* value) {
    std::string_view after = left;
    const std::string_view word = take_word(after);
    if (word != "true" && word != "false")
        return false;
    *value = word == "true";
    left = after;
    return true;
}

void as_text::write(std::string& out, const std::string& value) {
    out += '"';
    for (const char c : value)
        if (c == '"' || c == '\\')
            (out += '\\') += c;
        else if (c == '\n' || c == '\t' || c == '\r')
            (out += '\\') += c == '\n' ? 'n' : c == '\t' ? 't' : 'r';
        else if ((unsigned char)c < ' ' || c == 0x7F) {
            char code[8];
            snprintf(code, sizeof(code), "\\x%02X", c);
            out += code;
        }
        else
            out += c;
    out += '"';
}

bool as_text::read(std::string_view& left, std::string* value) {
    std::string_view after = left, word = take_word(after);
    if (word.size() < 2 || word.front() != '"' || word.back() != '"')
        return false;
    word = word.substr(1, word.size() - 2);
    std::string out;
    for (size_t i = 0; i < word.size(); i++) {
        if (word[i] != '\\') {
            out += word[i];
            continue;
        }
        if (++i == word.size()) // the quote after it belongs to the text, so there's no end
            return false;
        unsigned char code = 0;
        if (word[i] == 'x' && i + 2 < word.size() && std::from_chars(word.data() + i + 1, word.data() + i + 3, code, 16).ptr == word.data() + i + 3) {
            out += (char)code;
            i += 2;
        }
        else
            out += word[i] == 'n' ? '\n' : word[i] == 't' ? '\t' : word[i] == 'r' ? '\r' : word[i];
    }
    *value = std::move(out);
    left = after;
    return true;
}

template<size_t N> static void write_all(std::string& out, const float (&values)[N]) {
    for (size_t i = 0; i < N; i++) {
        out.append(i > 0 ? 1 : 0, ' ');
        as_text::write(out, values[i]);
    }
}

template<size_t N> static bool read_all(std::string_view& left, float (&values)[N]) {
    std::string_view after = left;
    for (float& value : values)
        if (!as_text::read(after, &value))
            return false;
    left = after;
    return true;
}

void as_text::write(std::string& out, const t_vec2& value) { write_all(out, { value.x, value.y }); }

bool as_text::read(std::string_view& left, t_vec2* value) {
    float all[2];
    if (!read_all(left, all))
        return false;
    *value = t_vec2(all[0], all[1]);
    return true;
}

void as_text::write(std::string& out, const t_vec4& value) { write_all(out, { value.x, value.y, value.z, value.w }); }

bool as_text::read(std::string_view& left, t_vec4* value) {
    float all[4];
    if (!read_all(left, all))
        return false;
    *value = t_vec4(all[0], all[1], all[2], all[3]);
    return true;
}

void as_text::write(std::string& out, const t_color& value) { // #RRGGBB or #RRGGBBAA, or as numbers when that would be another color
    const t_rgba c = packed(value);
    if (!(t_color(c).value == value.value))
        return write(out, value.value);
    char text[16];
    snprintf(text, sizeof(text), c >> 24 == 0xFF ? "#%02X%02X%02X" : "#%02X%02X%02X%02X", c & 0xFF, c >> 8 & 0xFF, c >> 16 & 0xFF, c >> 24);
    out += text;
}

bool as_text::read(std::string_view& left, t_color* value) {
    std::string_view after = left;
    const std::string_view word = take_word(after);
    if (!word.starts_with('#'))
        return read(left, &value->value);
    unsigned int code = 0;
    const auto [end, error] = std::from_chars(word.data() + 1, word.data() + word.size(), code, 16);
    if ((word.size() != 7 && word.size() != 9) || error != std::errc() || end != word.data() + word.size())
        return false;
    if (word.size() == 7)
        code = code << 8 | 0xFF;
    *value = t_color((int)(code >> 24), (int)(code >> 16 & 0xFF), (int)(code >> 8 & 0xFF), (int)(code & 0xFF));
    left = after;
    return true;
}

void as_text::write_name(std::string& out, std::string_view name) {
    bool plain = !name.empty() && trimmed(name).size() == name.size() && name.front() != '#';
    for (const char c : name)
        plain = plain && c != '=' && c != '"' && c != '\\' && (unsigned char)c >= ' ' && c != 0x7F;
    if (plain)
        out += name;
    else
        write(out, std::string(name));
}

as_text::t_line as_text::read_line(std::string_view line) {
    line = trimmed(line);
    t_line out;
    if (line.starts_with('#'))
        return out;
    const bool quoted = line.starts_with('"');
    if (quoted && !read(line, &out.name))
        return out;
    const size_t equals = line.find('=');
    if (equals == line.npos || (quoted && !done(line.substr(0, equals))))
        return out;
    if (!quoted)
        out.name = trimmed(line.substr(0, equals));
    out.value = trimmed(line.substr(equals + 1));
    out.there = true;
    return out;
}

std::string_view as_text::take_line(std::string_view& left) {
    const std::string_view line = left.substr(0, smaller(left.find('\n'), left.size() - 1) + 1);
    left.remove_prefix(line.size());
    return line;
}
