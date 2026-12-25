#include "code.h"
#include "../basics.h"
#include <algorithm>
#include <cstring>

// one reader goes through nearly all languages. it doesn't understand them, it knows their words and how a comment or a text begins and
// ends. what's a type or a function shows in what's next to a name: t_vec2 size, vector<int>, draw(). pages, css, yaml and settings
// have a reader each

using namespace celosia;
using namespace celosia::code;

namespace {
    enum e_how : unsigned char { // t_state::how. the first ones are about the text or comment it's in
        raw = 1 << 0,       // a backslash is just a character
        own_line = 1 << 1,  // it goes up to a line that begins with its end
        names_in = 1 << 2,  // $names in it are special
        one_line = 1 << 3,  // it only goes on when there's a backslash at the end of the line
        nests = 1 << 4,     // it can have others like it in it
        goes_on = 1 << 5,   // there's a backslash at the end of a line that isn't in one
        command = 1 << 6,   // and what's run comes after it
        braces_in = 1 << 7, // {code} in it is special
        brackets = goes_on, // it ends with ]===], as many = as t_state::depth says
    };
    enum e_in : unsigned char { in_code, in_template, in_quotes, in_tag, in_tags }; // t_level::in. in_quotes: a shell's, in_tags: between the tags

    bool is_letter(unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 0x80; }
    bool is_digit(unsigned char c) { return c >= '0' && c <= '9'; }
    bool is_blank(unsigned char c) { return c == ' ' || c == '\t' || c == '\r'; }
    bool is_capital(unsigned char c) { return c >= 'A' && c <= 'Z'; }
    bool is_one_of(unsigned char c, std::string_view of) { return c != 0 && of.find((char)c) != of.npos; }
    bool is_one_of(std::string_view word, std::string_view of) { // of: with a space before and after each
        for (size_t at = 0; (at = of.find(word, at)) != of.npos; at++)
            if (at > 0 && of[at - 1] == ' ' && at + word.size() < of.size() && of[at + word.size()] == ' ')
                return true;
        return false;
    }

    int number_of(std::string_view language) {
        static int script = -1, typed = -1, css = -1, page = -1, shell = -1; // of ours, they stay the same
        int& number = language == "js" ? script : language == "ts" ? typed : language == "css" ? css : language == "html" ? page : shell;
        if (number < 0)
            number = find(language);
        return number;
    }

    struct t_reader {
        const std::string_view line;
        const t_words& words;
        t_state& state;
        const int offset;
        std::vector<t_part>& to;
        const unsigned long long rules = words.of.rules;
        const int size = (int)line.size();
        int i = 0;
        bool operand = false;     // there's one right before it: a slash divides then, and < is smaller than
        bool command_next = true; // in a shell
        bool in_make = false;     // that's in a makefile, $(name) is one of its names
        e_kind expected = e_kind::plain; // what the next name is, after class or def
        std::string_view here;    // what the text ends with that begins in the next line
        unsigned char here_how = 0;

        bool has(unsigned long long rule) const { return (rules & rule) != 0; }
        unsigned char at(int k) const { return k >= 0 && k < size ? (unsigned char)line[k] : 0; }
        bool says(int k, std::string_view what) const { return line.compare(k, what.size(), what) == 0; }
        static constexpr int nearby = 400; // a line can be a whole file, and what's never closed in it is only looked for this far
        int find_near(std::string_view what, int from) const { // -1 when it isn't there
            const size_t found = line.substr(smaller(from, size), nearby).find(what);
            return found == line.npos ? -1 : from + (int)found;
        }
        int after_blanks(int k) const {
            while (k < size && is_blank(line[k]))
                k++;
            return k;
        }
        bool in_word(unsigned char c) const { return words.in_names[c]; }
        int after_name(int k) const {
            while (k < size && in_word(line[k]))
                k++;
            if (has(end_marks) && (at(k) == '?' || at(k) == '!') && at(k + 1) != '=')
                k++;
            return k;
        }

        void add(int begin, int end, e_kind kind) {
            if (kind == e_kind::plain || end <= begin)
                return;
            if (!to.empty() && to.back().kind == kind && to.back().end == offset + begin)
                to.back().end = offset + end;
            else
                to.push_back({ offset + begin, offset + end, kind });
        }

        // texts and comments

        int after_brackets(int k, int opens) const { // the end of what's in the ones that begin at opens, k when they don't end here
            const char open = line[opens], close = open == '{' ? '}' : open == '(' ? ')' : open == '[' ? ']' : '>';
            int count = 0;
            for (int e = opens; e < smaller(size, opens + nearby); e++)
                if (line[e] == open)
                    count++;
                else if (line[e] == close && --count == 0)
                    return e + 1;
            return k;
        }
        int after_dollar(int k) const { // the end of the name that begins with the $ there, k when it's just one
            const unsigned char next = at(k + 1);
            if (next == '{' || (next == '(' && (in_make || has(code_after_dollar))))
                return after_brackets(k, k + 1);
            int end = k + 1;
            while (is_letter(at(end)) || is_digit(at(end)))
                end++;
            return end > k + 1 ? end : is_one_of(next, "@?#$!*<^") && !has(any_case) ? k + 2 : k;
        }

        int after_percent(int k) const { // the end of %name%, %1, %~dp0 or %%i, k when it's just one
            if (at(k + 1) == '%')
                return is_letter(at(k + 2)) ? k + 3 : k + 2;
            if (is_digit(at(k + 1)) || at(k + 1) == '*')
                return k + 2;
            int end = k + 1;
            if (at(end) == '~') {
                while (is_letter(at(end + 1)) && !is_digit(at(end)))
                    end++;
                return end + 1 + is_digit(at(end + 1));
            }
            while (is_letter(at(end)) || is_digit(at(end)) || is_one_of(at(end), ":~,-=()"))
                end++;
            return at(end) == '%' && end > k + 1 ? end + 1 : k;
        }

        int after_code(int k, unsigned char how) const { // the end of the $name or the {code} in a text that begins at k, k when there's none
            return words.in_texts[(unsigned char)line[k]] ? after_special(k, how) : k;
        }
        int after_special(int k, unsigned char how) const {
            const char c = line[k], next = (char)at(k + 1);
            if (c == '$' && how & names_in && has(dollar_names | dollar_in_texts))
                return after_dollar(k);
            if (c == '%' && has(percent_names))
                return after_percent(k);
            if ((c == '#' && next == '{' && how & names_in && has(hash_in_texts)) || (c == '\\' && next == '(' && has(slash_in_texts)))
                return after_brackets(k, k + 1);
            return c == '{' && how & braces_in && next != '{' ? after_brackets(k, k) : k;
        }

        void add_text(int begin, int end, e_kind kind, unsigned char how) {
            for (int k = kind == e_kind::text ? begin : end; k < end; k++)
                if (const int after = after_code(k, how); after > k && after <= end) {
                    add(begin, k, kind);
                    add(k, after, e_kind::special);
                    begin = after;
                    k = after - 1;
                }
                else if (line[k] == '\\' || (line[k] == '{' && at(k + 1) == '{'))
                    k++;
            add(begin, end, kind);
        }
        unsigned char names(char quote, int begin) const { // what's special in a text that begins with this one
            const unsigned char before = at(begin), dollar = at(begin - 1);
            const bool code = (is_one_of(before, "fF") || is_one_of(at(begin + 1), "fF")) && begin < i && words.of.comments == "#"; // f"{code}" in python
            return (unsigned char)((quote == '"' || has(dollar_in_texts) ? names_in : 0) | (code || (dollar == '$' && !has(dollar_names)) ? braces_in : 0)); // $"{code}" in c#
        }

        void start(std::string_view ends, e_kind kind, unsigned char how) {
            const size_t length = smaller(ends.size(), sizeof(state.ends) - 1);
            memset(state.ends, 0, sizeof(state.ends));
            memcpy(state.ends, ends.data(), length);
            state.kind = kind;
            state.how = how;
            state.depth = 0;
        }
        void finish() {
            memset(state.ends, 0, sizeof(state.ends));
            state.kind = e_kind::plain;
            state.how = 0;
            state.depth = 0;
        }

        void go_on(int begin) { // with the text or comment in the state, on from i. begin: where it begins, for the color
            const std::string_view ends = state.ends;
            if (state.how & own_line) {
                const int first = after_blanks(0);
                if (says(first, ends) && !in_word(at(first + (int)ends.size()))) {
                    i = first + (int)ends.size();
                    add(first, i, state.kind);
                    finish();
                }
                else {
                    add_text(begin, size, state.kind, state.how);
                    i = size;
                }
                return;
            }
            if (state.how & brackets) {
                for (size_t ends_at = i; (ends_at = line.find(']', ends_at)) != line.npos; ends_at++) {
                    const int k = (int)ends_at + 1 + state.depth;
                    if (at(k) == ']' && std::all_of(line.begin() + ends_at + 1, line.begin() + k, [](char c) { return c == '='; })) {
                        i = k + 1;
                        add(begin, i, state.kind);
                        return finish();
                    }
                }
                i = size;
                return add(begin, size, state.kind);
            }
            const bool nested = state.how & nests;
            const std::string_view again = nested && !words.long_comments.empty() ? words.long_comments[0].begin : std::string_view();
            while (i < size) {
                if (line[i] == ends[0] && says(i, ends)) {
                    if (ends.size() == 1 && state.how & raw && at(i + 1) == ends[0] && ends[0] == '"') { // @"a "" in it"
                        i += 2;
                        continue;
                    }
                    i += (int)ends.size();
                    if (state.depth > 0) {
                        state.depth--;
                        continue;
                    }
                    add_text(begin, i, state.kind, state.how);
                    finish();
                    operand = true;
                    return;
                }
                if (nested && says(i, again)) {
                    state.depth += state.depth < 255;
                    i += (int)again.size();
                    continue;
                }
                if (const int after = state.kind == e_kind::text ? after_code(i, state.how) : i; after > i)
                    i = after;
                else
                    i += line[i] == '\\' && !(state.how & raw) ? 2 : 1;
            }
            i = size;
            add_text(begin, size, state.kind, state.how);
            if (state.how & one_line && !(size > 0 && line.back() == '\\'))
                finish();
        }

        bool long_or_comment() { // when one of them begins at i
            const unsigned char before = at(i - 1);
            if (const std::string_view with = words.of.characters; !with.empty() && says(i, with) && at(i + (int)with.size()) > ' ') { // ?a or ?\n
                const int begin = i;
                i += (int)with.size();
                i += at(i) == '\\' ? 2 : 1;
                while (i < size && ((line[i] & 0xC0) == 0x80 || (has(dash_letters) && is_letter(line[i]))))
                    i++;
                i = smaller(i, size);
                add(begin, i, e_kind::value);
                return operand = true;
            }
            if (has(bracket_texts)) {
                const std::string_view with = words.comments[0];
                const bool comment = says(i, with);
                const int opens = i + (comment ? (int)with.size() : 0);
                int k = opens + 1;
                while (at(k) == '=')
                    k++;
                if (at(opens) == '[' && at(k) == '[' && k - opens <= 256) { // [==[
                    start("]", comment ? e_kind::comment : e_kind::text, raw | brackets);
                    state.depth = (unsigned char)(k - opens - 1);
                    const int begin = i;
                    i = k + 1;
                    go_on(begin);
                    return true;
                }
            }
            for (const auto& pair : words.long_comments)
                if (says(i, pair.begin) && (pair.begin[0] != '=' || (i == 0 && is_letter(at(1))))) {
                    start(pair.end, e_kind::comment, (unsigned char)(raw | (has(nested_comments) ? nests : 0) | (pair.begin[0] == '=' ? own_line : 0)));
                    const int begin = i;
                    i = pair.begin[0] == '=' ? size : i + (int)pair.begin.size();
                    pair.begin[0] == '=' ? add(begin, size, e_kind::comment) : go_on(begin);
                    return true;
                }
            for (const std::string_view with : words.comments) {
                const bool word = is_letter(with[0]) || with[0] == '@'; // rem
                if (word ? !(line.size() - i >= with.size() && std::equal(with.begin(), with.end(), line.begin() + i, [](char a, char b) { return a == (b >= 'A' && b <= 'Z' ? b + 32 : b); }) && !in_word(at(i + (int)with.size()))) : !says(i, with))
                    continue;
                if (before && (word || has(spaced_comments)) && !is_blank(before) && !is_one_of(before, ";(&|"))
                    continue;
                if (with == "\"" && i != after_blanks(0)) // vim's
                    continue;
                if ((with == "//" && before == ':' && is_letter(at(i - 2))) || (with == "#" && has(hash_attributes) && at(i + 1) == '[')) // https://
                    continue;
                add(i, size, e_kind::comment);
                i = size;
                return true;
            }
            for (const auto& pair : words.long_texts)
                if (says(i, pair.begin)) {
                    if (pair.begin == "'" && is_letter(before) && is_letter(at(i + 1)) && line.find('\'', i + 1) == line.npos) // don't
                        continue;
                    if (has(commands) && pair.begin == "\"") {
                        const bool level_left = state.level < count(state.levels);
                        push(in_quotes);
                        if (level_left) {
                            add(i, i + 1, e_kind::text);
                            i++;
                            return true;
                        }
                    }
                    start(pair.end, e_kind::text, (unsigned char)(pair.raw ? (int)raw : names(pair.begin.back(), i)));
                    const int begin = i;
                    i += (int)pair.begin.size();
                    go_on(begin);
                    command_next = command_next && before && !is_blank(before); // name="value" command
                    return true;
                }
            return false;
        }

        int end_of_quote(int k, char quote, unsigned char how = 0) const { // after the one that closes it, from after the one that opened it. -1 when there's none
            for (; k < size; k++)
                if (line[k] == quote)
                    return k + 1;
                else if (const int after = after_code(k, how); after > k)
                    k = after - 1;
                else if (line[k] == '\\' && !has(doubled_quotes))
                    k++;
            return -1;
        }

        void read_quote(int begin) { // begin: with what's before it, like the L of L"text"
            const char quote = line[i];
            if (quote == '`' && has(code_in_texts)) {
                add(begin, ++i, e_kind::text);
                push(in_template);
                return;
            }
            const unsigned char how = names(quote, begin);
            const int end = end_of_quote(i + 1, quote, how);
            if (begin == i && in_word(at(i - 1)) && has(one_letter) && quote == '\'') { // the name goes on in haskell: foldl'
                i++;
                return;
            }
            if (begin == i && operand && quote == '\'' && words.of.comments == "%" && !is_blank(at(i - 1))) { // a' in matlab
                i++;
                return;
            }
            if (quote == '\'') {
                bool one = !has(one_letter);
                if (!one && end > 0) { // 'a', '\n' or 'abcd', but not <'a, 'b>
                    int k = i + 1;
                    if (at(k) != '\\')
                        for (k++; k < size && (line[k] & 0xC0) == 0x80; k++);
                    one = at(i + 1) == '\\' ? end - i <= 12 : k == end - 1 || (end - i <= 10 && std::all_of(line.begin() + i + 1, line.begin() + end - 1, [](char c) { return is_letter(c) || is_digit(c); }) && !in_word(at(end)));
                }
                if (!one || (end < 0 && is_letter(at(i - 1)) && is_letter(at(i + 1)))) { // don't
                    const int name = i++;
                    if (!one && has(hash_attributes) && is_letter(at(i))) { // a lifetime in rust
                        i = after_name(i);
                        add(name, i, e_kind::special);
                    }
                    return;
                }
            }
            operand = true;
            if (end > 0) {
                const int next = has(keys) ? after_blanks(end) : end;
                add_text(begin, end, has(keys) && at(next) == ':' ? e_kind::type : e_kind::text, how);
                i = end;
                return;
            }
            const bool lines = std::any_of(words.long_texts.begin(), words.long_texts.end(), [&](const auto& pair) { return pair.begin == std::string_view(&quote, 1); });
            start({ &quote, 1 }, e_kind::text, (unsigned char)((lines ? 0 : one_line) | how)); // it's still being written, or goes on after a backslash
            i++;
            go_on(begin);
        }

        // code

        void push(e_in in) {
            if (state.level < count(state.levels))
                state.levels[state.level++] = { in, 0 };
        }
        void pop() { state.levels[--state.level] = {}; } // nothing of it stays, so the state is the same as if it hadn't been in it
        t_state::t_level& level() { return state.levels[state.level - 1]; }
        bool is_in(e_in what) const { return state.level > 0 && state.levels[state.level - 1].in == what; }

        int after_angle(int k) const { // <...> that begins there, -1 when it's a smaller than
            if (is_blank(at(k + 1)) || at(k + 1) == '=' || at(k + 1) == '<')
                return -1;
            const std::string_view more = has(code_in_texts) ? "_:,*&[]()?. |{}\"'=;-" : "_:,*&[]()?. '";
            int open = 0;
            for (const int last = smaller(size, k + 160); k < last; k++) {
                const unsigned char c = line[k];
                if (c == '<')
                    open++;
                else if (c == '>') {
                    if (line[k - 1] != '=' && --open == 0) // =>
                        return k + 1;
                }
                else if ((!is_letter(c) && !is_digit(c) && !is_one_of(c, more)) || (c == '&' && line[k - 1] == '&' && at(k + 1) == ' '))
                    return -1;
            }
            return -1;
        }

        bool name_follows(int k, bool begins) const { // after a type: t_vec2 size, foo* a, foo &a, foo[] a
            if (at(k) == '<' && has(angle_types))
                k = larger(after_angle(k), k);
            while (at(k) == '[' && at(k + 1) == ']')
                k += 2;
            k += at(k) == '?' && has(big_types);
            const int symbols = k;
            while (at(k) == '*' || at(k) == '&')
                k++;
            int next = after_blanks(k);
            if (next == k) {
                if (k > symbols || next == size)
                    return false;
            }
            else if (k == symbols && begins && (at(next) == '*' || at(next) == '&')) { // foo *a. a * b has a space after it
                while (at(next) == '*' || at(next) == '&')
                    next++;
            }
            if (!is_letter(at(next)))
                return false;
            const int end = after_name(next);
            return words.kind_of(line.substr(next, end - next)) != e_kind::keyword;
        }

        bool used_like_a_name(int k) const { // a word like type or from, that's only a keyword in some places
            const unsigned char next = at(k), last = at(after_blanks(k));
            if (is_one_of(next, "(.,:)]=[<-+"))
                return true;
            return is_one_of(last, ",)].+") || (last == '=' && !is_one_of(at(after_blanks(k) + 1), "=>"));
        }

        void read_word() {
            const int begin = i;
            i = after_name(i);
            const std::string_view word = line.substr(begin, i - begin);
            const unsigned char next = at(i);
            const bool transposed = next == '\'' && words.of.comments == "%"; // x' in matlab
            if (word.size() <= 3 && (next == '"' || next == '\'' || next == '#') && !transposed && std::all_of(word.begin(), word.end(), [](char c) { return is_one_of(c, "bBcCfFlLrRuUnNeExX8sS"); })) {
                if (has(raw_prefix) && word.back() == 'R' && next == '"')
                    if (const size_t length = line.substr(i + 1, 17).find('('); length != line.npos) {
                        char ends[20] = { ')' };
                        memcpy(ends + 1, line.data() + i + 1, length);
                        ends[length + 1] = '"';
                        start({ ends, length + 2 }, e_kind::text, raw);
                        i += (int)length + 2;
                        return go_on(begin);
                    }
                if (next == '#' && has(hash_texts) && read_hash_text(begin))
                    return;
                if (next != '#') {
                    for (const auto& pair : words.long_texts)
                        if (says(i, pair.begin)) {
                            start(pair.end, e_kind::text, pair.raw ? raw : 0);
                            i += (int)pair.begin.size();
                            return go_on(begin);
                        }
                    if (words.letters[next] == t_words::quote)
                        return read_quote(begin);
                }
            }

            if (has(letter_quotes) && !has(hash_in_texts) && word.size() <= 2 && is_one_of(word, " q qq qw m qr s tr y ") && (!operand || word[0] == 'q'))
                if (const int k = is_one_of(at(after_blanks(i)), "({[<") ? after_blanks(i) : i; read_letter_quote(begin, k, is_one_of(word, " s tr y ") ? 2 : 1))
                    return;

            const bool member = (at(begin - 1) == '.' && at(begin - 2) != '.') || (at(begin - 1) == '>' && at(begin - 2) == '-'), scoped = at(begin - 1) == ':' && at(begin - 2) == ':';
            const t_words::t_entry* known = (member || scoped) && word != "await" && word != "self" && word != "operator" ? nullptr : words.look_up(word);
            if (known && known->loose && used_like_a_name(i))
                known = nullptr;
            e_kind kind = known ? known->kind : e_kind::plain;
            const e_kind wanted = expected;
            if (next != '.' && next != ':')
                expected = e_kind::plain;
            if (kind == e_kind::keyword) {
                expected = at(after_blanks(i)) == '(' ? e_kind::plain : known->next; // function (a, b)
                operand = is_one_of(word, " this super self ");
                add(begin, i, kind);
                return;
            }
            const bool was_operand = operand;
            operand = true;
            if (kind != e_kind::plain)
                return add(begin, i, kind);

            if (word.starts_with("SV_") && has(hash_lines)) // what a shader's value is for
                return add(begin, i, e_kind::special);
            const bool capital = is_capital(word[0]), caps = capital && std::none_of(word.begin(), word.end(), [](char c) { return c >= 'a' && c <= 'z'; });
            const bool constant = caps && word.size() > 1 && (has(big_types) || !has(dollar_names | any_case)) && (word.find('_') != word.npos || (has(big_types) && word.size() > 2 && !is_one_of(next, ".(<:")));
            if (wanted != e_kind::plain)
                kind = wanted;
            else if (has(dash_letters) && has(dollar_names) && word.find('-') != word.npos)
                kind = e_kind::function; // Get-Item
            else if (next == '(')
                kind = has(big_types) && capital ? e_kind::type : e_kind::function;
            else if (word.back() == '!' && has(hash_attributes))
                kind = e_kind::function; // println!
            else if (constant)
                kind = e_kind::value;
            else if ((next == ':' && at(i + 1) == ':' && has(path_types)) || (has(big_types) && capital))
                kind = e_kind::type;
            else if (const int after = next == '<' && has(angle_types) ? after_angle(i) : -1; after > 0)
                kind = at(after) == '(' ? e_kind::function : e_kind::type;
            else if (has(typed_names) && !member && ((word.size() > 2 && word.ends_with("_t")) || (!was_operand && name_follows(i, !operand_line))))
                kind = e_kind::type;
            add(begin, i, kind);
        }

        void read_number() {
            const int begin = i;
            const bool hex = at(i) == '0' && (at(i + 1) == 'x' || at(i + 1) == 'X');
            for (i++; i < size; i++) {
                const unsigned char c = line[i], next = at(i + 1);
                if (is_letter(c) && c < 0x80) {
                    if ((next == '+' || next == '-') && (hex ? c == 'p' || c == 'P' : c == 'e' || c == 'E') && is_digit(at(i + 2)))
                        i++;
                }
                else if (c == '.') { // not 0..10 or 5.times
                    if (at(i - 1) == '.' || !(is_digit(next) || next == 0 || (!is_letter(next) && next != '.') || (is_one_of(next, "fFlLe") && !is_letter(at(i + 2)))))
                        break;
                }
                else if (!is_digit(c) && !(c == '\'' && has(raw_prefix) && (is_digit(next) || is_letter(next))))
                    break;
            }
            if (at(i) == '%' && words.of.reader == e_reader::css)
                i++;
            add(begin, i, e_kind::value);
            operand = true;
        }

        bool read_hash_text(int begin) { // r#"..."#
            int hashes = 0;
            while (at(i + hashes) == '#')
                hashes++;
            if (at(i + hashes) != '"' || hashes > 16)
                return false;
            char ends[20] = { '"' };
            memset(ends + 1, '#', hashes);
            start({ ends, (size_t)hashes + 1 }, e_kind::text, raw);
            i += hashes + 1;
            go_on(begin);
            return true;
        }

        void read_hash() {
            const int begin = i;
            if (has(hash_texts) && read_hash_text(begin))
                return;
            if (has(hash_attributes) && (at(i + 1) == '[' || (at(i + 1) == '!' && at(i + 2) == '['))) {
                int open = 0;
                for (; i < size; i++)
                    if (line[i] == '[')
                        open++;
                    else if (line[i] == ']' && --open == 0) {
                        i++;
                        break;
                    }
                return add(begin, i, e_kind::special);
            }
            i++;
            if (has(hash_lines) && after_blanks(0) == begin) {
                const int name = after_blanks(i);
                i = after_name(name);
                add(begin, i, e_kind::special);
                const std::string_view what = line.substr(name, i - name);
                if (const int next = after_blanks(i); is_one_of(what, " include import include_next ") && at(next) == '<') {
                    const size_t end = line.find('>', next);
                    i = end == line.npos ? size : (int)end + 1;
                    add(next, i, e_kind::text);
                }
                else if (is_one_of(what, " region endregion error warning pragma "))
                    i = size;
            }
            else if (has(hash_lines) && is_letter(at(i))) { // #selector in swift
                i = after_name(i);
                add(begin, i, e_kind::special);
            }
        }

        void read_at() {
            const int begin = i++;
            while (at(i) == '@')
                i++;
            if (at(i) == '"')
                return read_quote(begin);
            const bool dots = !has(letter_quotes | hash_in_texts); // @app.route
            while (in_word(at(i)) || (at(i) == '.' && is_letter(at(i + 1)) && dots))
                i++;
            const e_kind kind = words.kind_of(line.substr(begin, i - begin));
            if (i > begin + 1)
                add(begin, i, kind != e_kind::plain ? kind : e_kind::special);
            expected = kind == e_kind::keyword ? e_kind::type : e_kind::plain;
            operand = kind == e_kind::plain;
        }

        void read_dollar() {
            const int begin = i;
            int end = after_dollar(i);
            if (end == begin && has(letter_quotes) && is_one_of(at(i + 1), "\"'/\\|,;.&`+")) // perl's own
                end += 2;
            if (end == begin) {
                i++;
                if (has(commands)) {
                    if (at(i) == '(') { // $(command)
                        i++;
                        command_next = true;
                        if (state.level > 0)
                            level().open += level().open < 255;
                    }
                    else if (begin == after_blanks(0) && is_blank(at(i))) { // what's typed after a prompt
                        add(begin, i, e_kind::comment);
                        command_next = true;
                    }
                }
                return;
            }
            i = end;
            const e_kind kind = words.kind_of(line.substr(begin, end - begin)); // $true
            add(begin, end, kind != e_kind::plain ? kind : e_kind::special);
            operand = true;
            command_next = command_next && at(begin - 1) == '=';
        }

        void read_slash() { // it divides, or begins a regular expression
            const int begin = i++;
            if (operand && !(has(end_marks | dollar_names) && is_blank(at(begin - 1)) && !is_blank(at(i)))) { // split /,/
                operand = false;
                return;
            }
            bool in_brackets = false;
            for (int k = i; k < size; k++) {
                if (line[k] == '\\')
                    k++;
                else if (line[k] == '[')
                    in_brackets = true;
                else if (line[k] == ']')
                    in_brackets = false;
                else if (line[k] == '/' && !in_brackets) {
                    i = k + 1;
                    while (is_letter(at(i)))
                        i++;
                    add_text(begin, i, e_kind::text, has(hash_in_texts) ? names_in : 0);
                    operand = true;
                    return;
                }
            }
            operand = false;
        }

        bool read_here() { // <<END, the text begins in the next line
            int k = i + 2;
            const bool php = at(k) == '<';
            k += php;
            const bool sure = at(k) == '-' || at(k) == '~';
            k += sure;
            k = php ? after_blanks(k) : k;
            const unsigned char quote = at(k) == '\'' || at(k) == '"' ? at(k) : 0;
            const int name = k + (quote != 0), end = after_name(name);
            if (end == name || !is_letter(at(name)) || (quote && at(end) != quote) || (!sure && !quote && !has(commands) && !php && !is_capital(at(name))) || (php && has(commands)))
                return false;
            here = line.substr(name, end - name);
            here_how = (unsigned char)(own_line | (quote == '\'' ? raw : has(commands | dollar_names) ? names_in : 0));
            const int begin = i;
            i = end + (quote != 0);
            add(begin, i, e_kind::text);
            operand = true;
            return true;
        }

        bool tag_begins(int k) const { // <div or </div or <>, but not a smaller than or a <T>(value: T)
            const unsigned char next = at(k + 1);
            if (next == '>' || (next == '/' && (at(k + 2) == '>' || is_letter(at(k + 2)))))
                return true;
            if (!is_letter(next))
                return false;
            const int end = after_name(k + 1), last = after_blanks(end);
            return at(end) != ',' && !(at(end) == '>' && at(end + 1) == '(') && !says(last, "extends ") && (at(last) == 0 || is_one_of(at(last), "/>.:-{") || is_letter(at(last)));
        }

        void read_tag_name() { // from its <
            const bool closes = at(i + 1) == '/';
            i += closes ? 2 : 1;
            const int begin = i;
            while (in_word(at(i)) || is_one_of(at(i), ".-:"))
                i++;
            add(begin, i, is_capital(at(begin)) ? e_kind::type : e_kind::keyword);
            if (closes && is_in(in_tags) && level().open > 0)
                level().open--;
            push(in_tag);
            level().open = closes;
        }

        void read_tag() { // what's in one, up to its >
            while (i < size) {
                const unsigned char c = line[i];
                if (c == '>') {
                    const bool closed = level().open != 0 || at(i - 1) == '/';
                    i++;
                    pop();
                    if (is_in(in_tags)) {
                        if (!closed)
                            level().open += level().open < 255;
                        if (level().open == 0) {
                            pop();
                            operand = true;
                        }
                    }
                    return;
                }
                if (c == '{') {
                    i++;
                    push(in_code);
                    operand = false;
                    return;
                }
                if (c == '"' || c == '\'') {
                    start({ &line[i], 1 }, e_kind::text, raw);
                    const int begin = i++;
                    go_on(begin);
                    if (state.ends[0])
                        return;
                }
                else if (is_letter(c)) {
                    const int begin = i;
                    while (in_word(at(i)) || is_one_of(at(i), "-:"))
                        i++;
                    add(begin, i, e_kind::type);
                }
                else
                    i++;
            }
        }

        void read_between_tags() {
            while (i < size) {
                const unsigned char c = line[i];
                if (c == '{') {
                    i++;
                    push(in_code);
                    operand = false;
                    return;
                }
                if (c == '<' && (is_letter(at(i + 1)) || at(i + 1) == '/' || at(i + 1) == '>'))
                    return read_tag_name();
                if (c == '}') { // can't be, so it wasn't a tag
                    while (state.level > 0 && !is_in(in_code) && !is_in(in_template))
                        pop();
                    return;
                }
                i++;
            }
        }

        void read_quotes() { // "...$(command)..." in a shell
            const int begin = i;
            for (; i < size; i++) {
                if (line[i] == '\\')
                    i++;
                else if (line[i] == '"') {
                    add_text(begin, ++i, e_kind::text, names_in);
                    pop();
                    operand = true;
                    return;
                }
                else if (line[i] == '$' && at(i + 1) == '(' && !in_make) {
                    add_text(begin, i, e_kind::text, names_in);
                    i += 2;
                    push(in_code);
                    command_next = true;
                    return;
                }
            }
            i = size;
            add_text(begin, size, e_kind::text, names_in);
        }

        bool read_letter_quote(int begin, int k, int parts) { // qw(...), s/.../.../ or %w[...], k is where the first bracket or slash is
            const unsigned char opens = at(k);
            if (opens <= ' ' || opens >= 127 || is_letter(opens) || is_digit(opens) || is_one_of(opens, "=,;)}>") || (opens == '#' && k > begin && is_blank(at(k - 1))))
                return false;
            const char closes = opens == '(' ? ')' : opens == '[' ? ']' : opens == '{' ? '}' : opens == '<' ? '>' : (char)opens;
            i = k;
            for (; parts > 0; parts--) {
                int open = 0;
                for (i++; i < size && (line[i] != closes || open > 0); i++) {
                    if (line[i] == '\\')
                        i++;
                    else if (closes != (char)opens)
                        open += line[i] == (char)opens ? 1 : line[i] == closes ? -1 : 0;
                }
                if (i >= size) { // on to a line that has the other one
                    i = size;
                    add(begin, size, e_kind::text);
                    start({ &closes, 1 }, e_kind::text, 0);
                    return true;
                }
                if (parts > 1 && closes != (char)opens) {
                    const int next = after_blanks(i + 1);
                    if (at(next) != opens)
                        break;
                    i = next;
                }
            }
            for (i++; is_letter(at(i)); i++);
            add(begin, i, e_kind::text);
            operand = true;
            return true;
        }

        bool read_sigil() { // ~s(...) or ~S""" in elixir
            const int begin = i;
            for (const auto& pair : words.long_texts)
                if (pair.begin.size() == 3 && says(i + 2, pair.begin)) {
                    start(pair.end, e_kind::text, is_capital(at(i + 1)) ? raw : names_in);
                    i += 5;
                    go_on(begin);
                    return true;
                }
            return read_letter_quote(begin, i + 2, 1);
        }

        void read_template() { // `...${code}...`
            const int begin = i;
            for (; i < size; i++) {
                if (line[i] == '\\')
                    i++;
                else if (line[i] == '`') {
                    add(begin, ++i, e_kind::text);
                    pop();
                    operand = true;
                    return;
                }
                else if (line[i] == '$' && at(i + 1) == '{') {
                    add(begin, i, e_kind::text);
                    i += 2;
                    push(in_code);
                    operand = false;
                    return;
                }
            }
            i = size;
            add(begin, size, e_kind::text);
        }

        void read_command_word() { // in a shell most of it is just text
            const int begin = i;
            while (i < size && !is_blank(line[i]) && !is_one_of(line[i], "\"'$`;|&()<>")) {
                if (line[i] == '=' && command_next && i > begin)
                    break;
                i += line[i] == '\\' ? 2 : 1;
            }
            i = smaller(i, size);
            if (i == begin) { // $ or the like, that isn't anything
                i++;
                return;
            }
            const std::string_view word = line.substr(begin, i - begin);
            if (command_next) {
                if (at(i) == '=') { // name=value before the command
                    add(begin, i, e_kind::special);
                    i++;
                    while (i < size && !is_blank(line[i]) && !is_one_of(line[i], "\"'$`;|&()"))
                        i++;
                    return;
                }
                const e_kind kind = words.kind_of(word);
                if (kind == e_kind::keyword) {
                    command_next = is_one_of(word, " if then else elif do while until time exec eval ");
                    expected = word == "function" ? e_kind::function : e_kind::plain;
                }
                else if (word != "!" && word != "[" && word != "[[" && word != "sudo")
                    command_next = false;
                add(begin, i, kind != e_kind::plain ? kind : is_letter(word[0]) || word[0] == '.' || word[0] == '/' || word[0] == '~' ? e_kind::function : e_kind::plain);
                return;
            }
            const e_kind wanted = expected;
            expected = e_kind::plain;
            if (wanted != e_kind::plain || word == "in" || word == "do" || word == "then")
                add(begin, i, wanted != e_kind::plain ? wanted : word == "in" ? e_kind::keyword : e_kind::plain);
            else if (word[0] == '-' && word.size() > 1 && (is_letter(word[1]) || word[1] == '-')) // an option, with what it is after it
                add(begin, begin + (int)smaller(word.find('='), word.size()), e_kind::type);
            else if (std::all_of(word.begin(), word.end(), [](char c) { return is_digit(c) || c == '.'; }) && is_digit(word[0]))
                add(begin, i, e_kind::value);
        }

        void read_code() { // up to the end of the line, or of the code that's in something
            const int first = after_blanks(i);
            while (i < size) {
                const unsigned char c = line[i];
                if (words.may_begin[c] && long_or_comment()) {
                    if (state.ends[0] || is_in(in_quotes))
                        return;
                    continue;
                }
                const t_words::e_letter what = words.letters[c];
                if (what == t_words::blank) {
                    i = after_blanks(i + 1);
                    continue;
                }
                if (has(commands)) {
                    if (what == t_words::dollar)
                        read_dollar();
                    else if (c == '<' && at(i + 1) == '<' && read_here())
                        continue;
                    else if (is_one_of(c, ";|&(`") || ((c == '{' || c == '}') && (i + 1 == size || is_one_of(at(i + 1), " \t;")))) {
                        command_next = true;
                        i++;
                        if (c == '(' && state.level > 0)
                            level().open += level().open < 255;
                    }
                    else if (is_one_of(c, ")<>")) {
                        command_next = false;
                        i++;
                        if (c == ')' && state.level > 0 && level().open-- == 0) { // back in the text
                            pop();
                            return;
                        }
                    }
                    else
                        read_command_word();
                    continue;
                }
                if (has(first_names) && i == first && is_letter(c)) {
                    const int begin = i;
                    while (i < size && !is_blank(line[i]) && !is_one_of(line[i], ";:,"))
                        i++;
                    add(begin, i, at(i) == ':' ? e_kind::type : e_kind::keyword);
                    continue;
                }
                operand_line = i > first && operand_line;
                switch (what) {
                case t_words::letter: read_word(); operand_line = true; continue;
                case t_words::digit: read_number(); continue;
                case t_words::quote: read_quote(i); break;
                case t_words::hash: read_hash(); break;
                case t_words::at: read_at(); break;
                case t_words::dollar: read_dollar(); break;
                case t_words::slash: read_slash(); break;
                case t_words::backslash: {
                    const int begin = i++;
                    if (has(slash_lines)) {
                        i = at(i) == '\\' ? size : i;
                        add(begin, i, e_kind::text);
                        break;
                    }
                    while (is_letter(at(i)))
                        i++;
                    i += i == begin + 1 && i < size; // \{
                    add(begin, i, e_kind::keyword);
                    break;
                }
                case t_words::colon: {
                    const int begin = i++;
                    if (at(i) == ':')
                        i++;
                    else if ((is_letter(at(i)) || at(i) == '"') && !in_word(at(begin - 1)) && at(begin - 1) != ')') {
                        if (at(i) == '"')
                            read_quote(begin);
                        else {
                            i = after_name(i);
                            add(begin, i, e_kind::special);
                        }
                        operand = true;
                    }
                    break;
                }
                case t_words::less:
                    if (at(i + 1) == '<' && has(here_texts) && read_here())
                        break;
                    if (has(tags) && !operand && tag_begins(i)) {
                        push(in_tags);
                        read_tag_name();
                        break;
                    }
                    i++;
                    operand = false;
                    break;
                case t_words::opens:
                    if (c == '{' && state.level > 0)
                        level().open += level().open < 255;
                    i++;
                    operand = operand_line = false;
                    expected = c == '(' ? expected : e_kind::plain;
                    break;
                case t_words::closes:
                    i++;
                    operand = true;
                    if (c == '}' && state.level > 0) {
                        if (level().open == 0)
                            pop();
                        else
                            level().open--;
                    }
                    break;
                default: {
                    if (c == '%' && has(letter_quotes) && has(hash_in_texts) && !operand) {
                        const int begin = i;
                        if (read_letter_quote(begin, is_one_of(at(i + 1), "wWiIqQrs") ? i + 2 : i + 1, 1))
                            break;
                    }
                    if (c == '~' && has(hash_in_texts) && is_letter(at(i + 1)) && read_sigil())
                        break;
                    if (c == '-' && has(dash_letters) && has(dollar_names) && is_letter(at(i + 1)) && (is_blank(at(i - 1)) || at(i - 1) == '(')) { // -Path in powershell
                        const int begin = i;
                        i = after_name(i + 1);
                        add(begin, i, words.kind_of(line.substr(begin, i - begin)) == e_kind::keyword ? e_kind::keyword : e_kind::type);
                        operand = true;
                        break;
                    }
                    if (c == '%' && has(percent_names)) {
                        const int begin = i;
                        i = larger(after_percent(i), i + 1);
                        add(begin, i > begin + 1 ? i : begin, e_kind::special);
                        break;
                    }
                    if (c == ':' && has(percent_names) && i == after_blanks(0)) {
                        const int begin = i;
                        i = after_name(i + 1);
                        add(begin, i, e_kind::function);
                        break;
                    }
                    if (c == '.' && is_digit(at(i + 1)) && !operand) {
                        read_number();
                        break;
                    }
                    i++;
                    operand = false;
                    operand_line = operand_line && !is_one_of(c, ";,");
                    if (c != '.' && c != ':')
                        expected = e_kind::plain;
                }
                }
                if (state.ends[0] || (state.level > 0 && !is_in(in_code)) || i >= size)
                    return;
            }
        }
        bool operand_line = false; // there was something other than a type before it since the last ; ( or ,

        int after_prompt() const { // $ or >>> or name@computer:~$ or PS C:\>, 0 when the line doesn't begin with one
            const std::string_view longs[] = { ">>> ", "... ", "$ ", "# ", "% ", "> " };
            for (const std::string_view with : longs)
                if (says(0, with) || line == with.substr(0, with.size() - 1))
                    return smaller((int)with.size(), size);
            for (int k = 0; k + 1 < size; k++)
                if (is_one_of(line[k], "$#%>") && (line[k + 1] == ' ' || line[k] == '>')) {
                    const std::string_view name = line.substr(0, k);
                    const bool prompt = line[k] == '>' ? name.find(":\\") == 1 || name.starts_with("PS ") : name.find('@') != name.npos && (name[0] == '[' || name.find(':') != name.npos);
                    return prompt ? after_blanks(k + 1) : 0;
                }
            return 0;
        }

        void read_usual() {
            const bool on = state.how & goes_on && !state.ends[0];
            if (on) {
                command_next = state.how & command;
                state.how = 0;
            }
            else if (has(prompts)) {
                const int prompt = after_prompt();
                if (prompt == 0 && !state.ends[0] && state.level == 0)
                    return; // what it printed
                add(0, prompt, e_kind::comment);
                i = prompt;
            }
            if (i == 0 && says(0, "#!/") && !state.ends[0])
                return add(0, size, e_kind::comment);
            while (i < size) {
                if (state.ends[0])
                    go_on(i);
                else if (is_in(in_template))
                    read_template();
                else if (is_in(in_quotes))
                    read_quotes();
                else if (is_in(in_tag))
                    read_tag();
                else if (is_in(in_tags))
                    read_between_tags();
                else
                    read_code();
            }
            if (state.ends[0])
                return;
            if (!here.empty())
                start(here, e_kind::text, here_how);
            else if (has(commands) && size > 0 && line.back() == '\\')
                state.how = (unsigned char)(goes_on | (command_next ? command : 0));
        }
    };

    // pages

    struct t_markup : t_reader {
        void read_page() {
            while (i < size) {
                if (state.inside >= 0)
                    read_inside();
                else if (state.ends[0])
                    go_on(i);
                else if (is_in(in_tag))
                    read_attributes();
                else
                    read_outside();
            }
            if (size == 0 && state.inside >= 0)
                read_inside();
        }

        void read_inside() { // a script or a style
            const bool style = state.inside == number_of("css");
            const std::string_view ends = style ? "</style" : "</script";
            int end = i;
            while (end < size && !(line[end] == '<' && size - end >= (int)ends.size() && std::equal(ends.begin(), ends.end(), line.begin() + end, [](char a, char b) { return a == (b >= 'A' && b <= 'Z' ? b + 32 : b); })))
                end++;
            const short inside = state.inside;
            state.inside = -1;
            code::read(line.substr(i, end - i), inside, &state, offset + i, &to);
            state.inside = inside;
            i = end;
            if (end < size)
                state = {};
        }

        void read_outside() {
            const size_t next = line.find_first_of("<&{", i);
            i = next == line.npos ? size : (int)next;
            if (i == size)
                return;
            const int begin = i;
            if (line[i] == '{' || says(i, "<%")) { // {{ name }}, {% if %} or <% code %>, for what fills the page in
                const char second = (char)at(i + 1), closes[] = { second == '{' ? '}' : second, line[i] == '{' ? '}' : '>' };
                const int end = second == '{' || second == '%' || second == '#' ? find_near({ closes, 2 }, i + 2) : -1;
                i = end < 0 ? i + 1 : end + 2;
                add(begin, i > begin + 1 ? i : begin, second == '#' ? e_kind::comment : e_kind::special);
            }
            else if (line[i] == '&') {
                for (i++; is_letter(at(i)) || is_digit(at(i)) || at(i) == '#'; i++);
                if (at(i) == ';')
                    add(begin, ++i, e_kind::value);
            }
            else if (says(i, "<!--")) {
                start("-->", e_kind::comment, raw);
                i += 4;
                go_on(begin);
            }
            else if (says(i, "<![CDATA[")) {
                start("]]>", e_kind::text, raw);
                i += 9;
                go_on(begin);
            }
            else if (at(i + 1) == '!' || at(i + 1) == '?') {
                const size_t end = line.find('>', i);
                i = end == line.npos ? size : (int)end + 1;
                add(begin, i, e_kind::special);
            }
            else if (is_letter(at(i + 1)) || at(i + 1) == '/') {
                const bool closes = at(i + 1) == '/';
                i += closes ? 2 : 1;
                const int name = i;
                while (i < size && !is_blank(line[i]) && !is_one_of(line[i], "/><"))
                    i++;
                add(name, i, e_kind::keyword);
                push(in_tag);
                const std::string_view tag = line.substr(name, i - name);
                level().open = closes ? 0 : tag == "script" ? 1 : tag == "style" ? 2 : 0;
            }
            else
                i++;
        }

        void read_attributes() {
            const unsigned char c = line[i];
            if (c == '>') {
                const unsigned char what = at(i - 1) == '/' ? 0 : level().open;
                i++;
                pop();
                if (what)
                    state.inside = (short)number_of(what == 2 ? "css" : what == 3 ? "ts" : "js");
            }
            else if (c == '"' || c == '\'') {
                start({ &line[i], 1 }, e_kind::text, raw);
                const int begin = i++;
                go_on(begin);
            }
            else if (c == '=') {
                i = after_blanks(i + 1);
                if (says(i, "\"ts\"") && level().open == 1)
                    level().open = 3;
                const int begin = i;
                while (i < size && !is_blank(line[i]) && !is_one_of(line[i], "\"'>"))
                    i++;
                add(begin, i, e_kind::text);
            }
            else if (is_blank(c) || c == '/')
                i++;
            else {
                const int begin = i;
                while (i < size && !is_blank(line[i]) && !is_one_of(line[i], "=>\"'") && !(line[i] == '/' && at(i + 1) == '>'))
                    i++;
                i += i == begin;
                add(begin, i, e_kind::type);
            }
        }
    };

    struct t_css : t_reader {
        bool value = false; // of a property, up to the ;

        void read_css() {
            unsigned char& depth = state.levels[0].open; // of its brackets
            bool begins = true;
            while (i < size) {
                if (state.ends[0]) {
                    go_on(i);
                    continue;
                }
                const unsigned char c = line[i];
                if (words.may_begin[c] && long_or_comment())
                    continue;
                if (is_blank(c)) {
                    i++;
                    continue;
                }
                if (begins && c != '}') {
                    const size_t next = line.find_first_of(";{}", i);
                    const char ends = next == line.npos ? 0 : line[next];
                    const size_t colon = line.substr(i, next == line.npos ? next : next - i).find(':');
                    property = colon != line.npos && (ends == ';' || ends == '}' || (!ends && depth > 0 && line[size - 1] != ','));
                    begins = value = false;
                }
                const int begin = i;
                if (c == '"' || c == '\'')
                    read_quote(i);
                else if (c == '{' || c == '}') {
                    depth = (unsigned char)(c == '{' ? smaller(depth + 1, 255) : larger(depth - 1, 0));
                    begins = true;
                    i++;
                }
                else if (c == ';') {
                    begins = true;
                    i++;
                }
                else if (c == ':') {
                    value = value || property;
                    i++;
                }
                else if (c == '@' || c == '!') {
                    i = after_name(i + 1);
                    add(begin, i, words.kind_of(line.substr(begin, i - begin)) != e_kind::plain ? e_kind::keyword : e_kind::special);
                }
                else if (c == '$' || (c == '-' && at(i + 1) == '-')) {
                    i = after_name(i + 1);
                    add(begin, i, e_kind::special);
                }
                else if (c == '#' && (value || !property)) {
                    i = after_name(i + 1);
                    add(begin, i, value ? e_kind::value : e_kind::keyword);
                }
                else if (c == '.' && is_letter(at(i + 1)) && !value) {
                    i = after_name(i + 1);
                    add(begin, i, e_kind::keyword);
                }
                else if (is_digit(c) || (c == '.' && is_digit(at(i + 1))))
                    read_number();
                else if (is_letter(c) || (c == '-' && is_letter(at(i + 1)))) {
                    i = after_name(i + 1);
                    add(begin, i, at(i) == '(' ? e_kind::function : value ? e_kind::plain : property ? e_kind::type : words.kind_of(line.substr(begin, i - begin)) != e_kind::plain ? e_kind::plain : e_kind::keyword);
                }
                else
                    i++;
            }
        }
        bool property = false; // what begins here is one with its value, not what the ones in the brackets are for
    };

    struct t_yaml : t_reader {
        void read_yaml() {
            const int first = after_blanks(0);
            if (state.indent >= 0) { // in a text that goes on as long as its lines are further in
                if (first == size || first > state.indent) {
                    if (state.inside < 0)
                        return add(first, size, e_kind::text);
                    const short inside = state.inside, indent = state.indent;
                    state.inside = state.indent = -1;
                    code::read(line, inside, &state, offset, &to);
                    state.inside = inside, state.indent = indent;
                    return;
                }
                state = {};
            }
            if (state.ends[0])
                go_on(i);
            if (line == "---" || line == "...")
                return add(0, size, e_kind::comment);
            i = after_blanks(i);
            int key_at = i;
            while (at(i) == '-' && (is_blank(at(i + 1)) || i + 1 == size))
                key_at = i = after_blanks(i + 1);
            bool begins = true, flow = false; // a key or a value can begin here
            std::string_view key;
            while (i < size) {
                const unsigned char c = line[i];
                if (is_blank(c)) {
                    i++;
                    continue;
                }
                if (c == '#' && (i == 0 || is_blank(at(i - 1)))) {
                    add(i, size, e_kind::comment);
                    return;
                }
                const int begin = i;
                if (c == '{' && at(i + 1) == '{') { // helm and the like
                    const size_t end = line.find("}}", i);
                    i = end == line.npos ? size : (int)end + 2;
                    add(begin, i, e_kind::special);
                }
                else if (c == '{' || c == '[' || c == ',') {
                    flow = flow || c != ',';
                    begins = begins || flow;
                    i++;
                }
                else if (c == ':' || c == ']' || c == '}') {
                    i++;
                    begins = true;
                }
                else if (!begins)
                    i = next_blank(i, flow);
                else if (c == '"' || c == '\'') {
                    const int end = end_of_quote(i + 1, (char)c);
                    if (end < 0) {
                        start({ &line[i], 1 }, e_kind::text, c == '\'' ? raw : 0);
                        i++;
                        go_on(begin);
                        return;
                    }
                    i = end;
                    add(begin, end, at(end) == ':' ? e_kind::type : e_kind::text);
                    begins = false;
                }
                else if (c == '&' || c == '*' || c == '!') {
                    i = next_blank(i, flow);
                    add(begin, i, e_kind::special);
                }
                else if ((c == '|' || c == '>') && after_blanks(i + 1 + (is_one_of(at(i + 1), "+-0123456789") ? 1 : 0)) == size) {
                    i = size;
                    add(begin, begin + 1, e_kind::keyword);
                    state.indent = (short)smaller(key_at > 0 && at(key_at - 2) == '-' ? key_at - 1 : key_at, 30000);
                    if (key == "run" || key == "script")
                        state.inside = (short)number_of("sh");
                }
                else {
                    int end = i; // a key goes up to a colon with a space after it
                    while (end < size && !(line[end] == ':' && (end + 1 == size || is_blank(line[end + 1]))) && !(line[end] == '#' && is_blank(line[end - 1])) && !(flow && is_one_of(line[end], ",]}")))
                        end++;
                    if (at(end) == ':') {
                        add(begin, end, e_kind::type);
                        key = line.substr(begin, end - begin);
                        i = end;
                        continue;
                    }
                    while (end > begin && is_blank(line[end - 1]))
                        end--;
                    const std::string_view word = line.substr(begin, end - begin);
                    const bool number = is_digit(c) || (is_one_of(c, "-+.") && is_digit(at(i + 1)));
                    if (words.kind_of(word) == e_kind::value || word == "~" || (number && std::all_of(word.begin(), word.end(), [](char d) { return is_digit(d) || is_one_of(d, "+-._:eExXabcdfABCDFTZ"); })))
                        add(begin, end, e_kind::value);
                    i = larger(end, begin + 1);
                    begins = false;
                }
            }
        }
        int next_blank(int k, bool flow) const {
            while (k < size && !is_blank(line[k]) && !(flow && is_one_of(line[k], ",]}")))
                k++;
            return larger(k, i + 1);
        }
    };

    struct t_settings : t_reader {
        void read_settings() {
            const int first = after_blanks(0);
            if (state.ends[0] || state.levels[0].open) // a list that goes on
                return read_value();
            i = first;
            if (is_one_of(at(i), "#;!"))
                return add(i, size, e_kind::comment);
            if (at(i) == '[') {
                const size_t end = line.rfind(']');
                if (end != line.npos && line.find('=') == line.npos) {
                    add(i, (int)end + 1, e_kind::keyword);
                    i = (int)end + 1;
                    return read_value();
                }
            }
            if (says(i, "export "))
                add(i, i + 6, e_kind::keyword), i += 7;
            const size_t equals = line.find_first_of("=:", i);
            if (equals == line.npos)
                return read_value();
            int end = (int)equals;
            while (end > i && is_blank(line[end - 1]))
                end--;
            add(i, end, e_kind::type);
            i = (int)equals + 1;
            read_value();
        }
        void read_value() {
            while (i < size) {
                if (state.ends[0]) {
                    go_on(i);
                    continue;
                }
                const unsigned char c = line[i];
                if (words.may_begin[c] && long_or_comment())
                    continue;
                const int begin = i;
                if (c == '"' || c == '\'') {
                    const int end = end_of_quote(i + 1, (char)c);
                    i = end < 0 ? i + 1 : end;
                    add(begin, end < 0 ? begin : end, at(after_blanks(i)) == '=' ? e_kind::type : e_kind::text);
                }
                else if (c == '[' || c == ']') {
                    state.levels[0].open = (unsigned char)(c == '[' ? smaller(state.levels[0].open + 1, 255) : larger(state.levels[0].open - 1, 0));
                    i++;
                }
                else if (is_blank(c) || is_one_of(c, ",{}="))
                    i++;
                else { // all of a word, it's a number or true, or just a text
                    while (i < size && !is_blank(line[i]) && !is_one_of(line[i], ",]}\"'="))
                        i++;
                    i += i == begin;
                    const std::string_view word = line.substr(begin, i - begin);
                    const bool number = is_digit(word[0]) || (is_one_of(word[0], "+-.") && word.size() > 1 && is_digit(word[1]));
                    if (at(after_blanks(i)) == '=' && is_letter(word[0]))
                        add(begin, i, e_kind::type); // { name = "" }
                    else if (words.kind_of(word) == e_kind::value || (number && std::all_of(word.begin(), word.end(), [](char d) { return is_digit(d) || is_letter(d) || is_one_of(d, "+-._:%"); })))
                        add(begin, i, e_kind::value);
                }
            }
        }
    };

    struct t_make : t_reader {
        void read_make() {
            in_make = true;
            if (at(0) == '\t' || state.how & goes_on) { // what's run for the target
                const bool recipe = at(0) == '\t';
                state.how = 0;
                if (recipe) {
                    t_state now;
                    const int from = is_one_of(at(1), "@-+") ? 2 : 1;
                    t_reader shell{ line.substr(from), code::words(number_of("sh")), now, offset + from, to };
                    shell.in_make = true;
                    return shell.read_usual();
                }
                read_code();
            }
            else {
                const int first = i = after_blanks(0);
                const size_t assigns = line.find('='), colon = line.find(':');
                const int name = after_name(first);
                if (at(first) != '#' && words.kind_of(line.substr(first, name - first)) != e_kind::keyword) {
                    int end = first;
                    if (assigns != line.npos && (colon == line.npos || colon + 3 >= assigns)) {
                        for (end = (int)assigns; end > first && is_one_of(at(end - 1), " \t:?+!"); end--);
                        add(first, end, e_kind::type);
                    }
                    else if (colon != line.npos && line.find('$') > colon) {
                        end = (int)colon;
                        add(first, end, e_kind::function);
                    }
                    i = end;
                }
                read_code();
            }
            if (size > 0 && line.back() == '\\')
                state.how = goes_on;
        }
    };

    struct t_docker : t_reader {
        void read_docker() {
            const int first = after_blanks(0);
            if (at(first) == '#')
                return add(first, size, e_kind::comment);
            i = first;
            const bool on = state.how & goes_on && state.inside < 0;
            if (on)
                state.how = 0;
            while (state.inside < 0 && !on && is_letter(at(i))) { // ONBUILD COPY has two
                const int begin = i;
                i = after_name(i);
                std::string_view word = line.substr(begin, i - begin);
                char large[16];
                if (word.size() > sizeof(large))
                    break;
                std::transform(word.begin(), word.end(), large, [](char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; });
                word = { large, word.size() };
                if (words.kind_of(word) != e_kind::keyword) {
                    i = begin;
                    break;
                }
                add(begin, i, e_kind::keyword);
                i = after_blanks(i);
                if (is_one_of(word, " RUN CMD ENTRYPOINT SHELL ") && at(i) != '[')
                    state.inside = (short)number_of("sh");
            }
            if (state.inside >= 0) { // the rest is a shell's
                const short shell = state.inside;
                state.inside = -1;
                while (says(i, "--")) { // --mount=type=cache
                    const int begin = i;
                    while (i < size && !is_blank(line[i]))
                        i++;
                    add(begin, i, e_kind::type);
                    i = after_blanks(i);
                }
                code::read(line.substr(i), shell, &state, offset + i, &to);
                if (state != t_state())
                    state.inside = shell;
                return;
            }
            while (i < size) {
                const int begin = i;
                if (is_blank(line[i]) || is_one_of(line[i], "[],="))
                    i++;
                else if (line[i] == '"' || line[i] == '\'')
                    read_quote(i);
                else if (line[i] == '$')
                    read_dollar();
                else {
                    while (i < size && !is_blank(line[i]) && !is_one_of(line[i], "\"'$,]="))
                        i++;
                    const std::string_view word = line.substr(begin, i - begin);
                    if (word.starts_with("--"))
                        add(begin, i, e_kind::type);
                    else if (word == "AS" || word == "as")
                        add(begin, i, e_kind::keyword);
                    else if (at(i) == '=')
                        add(begin, i, e_kind::special); // name=value
                    else if (std::all_of(word.begin(), word.end(), [](char c) { return is_digit(c); }))
                        add(begin, i, e_kind::value);
                }
            }
            if (state.ends[0] == 0 && size > 0 && line.back() == '\\')
                state.how = goes_on;
        }
    };

    struct t_php : t_reader { // code, or a page with code in it
        void read_code_up_to(int end) { // like it was a line of its own
            t_reader{ line.substr(i, end - i), words, state, offset + i, to }.read_usual();
            i = end;
        }
        void read_php() {
            if (const int first = after_blanks(0); at(first) == '<' && (is_letter(at(first + 1)) || is_one_of(at(first + 1), "/!")) && state == t_state())
                state.page = true;
            while (i < size) {
                if (!state.page) {
                    const size_t ends = line.find("?>", i);
                    if (const int opens = after_blanks(i); says(opens, "<?"))
                        i = after_mark(opens);
                    read_code_up_to(ends == line.npos ? size : (int)ends);
                    if (ends == line.npos)
                        return;
                    i += 2;
                    add(i - 2, i, e_kind::special);
                    state = {};
                    state.page = true;
                    continue;
                }
                const int code = (int)smaller(line.find("<?", i), line.size());
                code::read(line.substr(i, code - i), number_of("html"), &state, offset + i, &to);
                state.page = true;
                i = code;
                if (i == size)
                    return;
                i = after_mark(i);
                const size_t ends = line.find("?>", i);
                if (ends == line.npos) {
                    state = {};
                    continue;
                }
                const t_state around = state; // <a href="<?= $link ?>"> goes on after it
                state = {};
                read_code_up_to((int)ends);
                state = around;
                i += 2;
                add(i - 2, i, e_kind::special);
            }
        }
        int after_mark(int begin) { // <?php
            const int end = begin + (says(begin, "<?php") ? 5 : says(begin, "<?=") ? 3 : 2);
            add(begin, end, e_kind::special);
            return end;
        }
    };

    struct t_markdown : t_reader {
        void read_markdown() {
            const int first = after_blanks(0);
            int marks = first;
            if (at(first) == '`' || at(first) == '~')
                while (at(marks) == at(first))
                    marks++;
            const int count = marks - first >= 3 ? (at(first) == '`' ? marks - first : first - marks) : 0;
            if (state.fence != 0) { // in code
                if (count != 0 && (count > 0) == (state.fence > 0) && std::abs(count) >= std::abs(state.fence) && after_blanks(marks) == size) {
                    add(first, size, e_kind::comment);
                    state = {};
                    return;
                }
                const short fence = state.fence, language = state.fenced;
                state.fence = 0, state.fenced = -1;
                code::read(line, language, &state, offset, &to);
                state.fence = fence, state.fenced = language;
                return;
            }
            if (state.ends[0])
                go_on(0);
            else if (count != 0) {
                add(first, size, e_kind::comment);
                state = {};
                state.fence = (short)larger(smaller(count, 30000), -30000);
                state.fenced = (short)find(line.substr(after_blanks(marks)));
                return;
            }
            else {
                i = first;
                while (at(i) == '>')
                    i = after_blanks(i + 1);
                add(first, i, e_kind::comment);
                const int begin = i;
                while (at(i) == '#')
                    i++;
                if (i > begin && i <= begin + 6 && (is_blank(at(i)) || i == size))
                    return add(begin, size, e_kind::keyword);
                i = begin;
                while (is_digit(at(i)))
                    i++;
                if ((i > begin ? at(i) == '.' || at(i) == ')' : is_one_of(at(i), "-*+")) && is_blank(at(i + 1))) {
                    add(begin, ++i, e_kind::special);
                    i = after_blanks(i);
                    if (at(i) == '[' && at(i + 2) == ']' && is_blank(at(i + 3))) {
                        add(i, i + 3, e_kind::value);
                        i += 3;
                    }
                }
                else
                    i = begin;
            }
            read_line();
        }
        void read_line() {
            int opened = -1; // after the last [
            while (i < size) {
                const unsigned char c = line[i];
                const int begin = i;
                if (words.may_begin[c] && long_or_comment())
                    continue;
                int marks = i + 1;
                while (marks < size && line[marks] == (char)c && c != '\\')
                    marks++;
                const std::string_view with = line.substr(i, marks - i);
                i = marks;
                if (c == '\\')
                    i = smaller(begin + 2, size);
                else if (c == '`') {
                    int end = marks;
                    while ((end = find_near(with, end)) >= 0 && at(end + (int)with.size()) == '`')
                        while (at(end) == '`')
                            end++;
                    if (end >= 0)
                        add(begin, i = end + (int)with.size(), e_kind::text);
                }
                else if ((c == '*' || c == '_') && with.size() == 2 && !is_blank(at(marks))) {
                    if (const int end = find_near(with, marks); end >= 0)
                        add(begin, i = end + 2, e_kind::type);
                }
                else if (c == '[')
                    opened = i;
                else if (c == ']' && at(i) == '(' && with.size() == 1)
                    if (const int end = find_near(")", i); end >= 0) {
                        if (opened >= 0 && (to.empty() || to.back().end <= offset + opened))
                            add(opened, begin, e_kind::function);
                        add(i + 1, end, e_kind::text);
                        i = end + 1;
                    }
            }
        }
    };

    void read_diff(std::string_view line, int offset, std::vector<t_part>* to) { // the lines themselves only get a fill, see markdown/draw_document.cpp
        const int size = (int)line.size();
        const auto begins = [&](std::string_view with) { return line.starts_with(with); };
        if (begins("@@")) {
            const size_t end = line.find("@@", 2);
            to->push_back({ offset, offset + (end == line.npos ? size : (int)end + 2), e_kind::special });
        }
        else if (size > 0 && (begins("diff ") || begins("index ") || begins("--- ") || begins("+++ ") || begins("new file") || begins("deleted file") || begins("rename ") || begins("similarity ") || begins("\\ ")))
            to->push_back({ offset, offset + size, e_kind::comment });
    }
}

void celosia::code::read(std::string_view line, int language, t_state* state, int offset, std::vector<t_part>* to) {
    if (language < 0)
        return;
    const t_words& known = words(language);
    if (!line.empty() && line.back() == '\r')
        line.remove_suffix(1);
    t_reader usual{ line, known, *state, offset, *to };
    switch (known.of.reader) {
    case e_reader::usual: usual.read_usual(); break;
    case e_reader::markup: t_markup{ usual }.read_page(); break;
    case e_reader::css: t_css{ usual }.read_css(); break;
    case e_reader::yaml: t_yaml{ usual }.read_yaml(); break;
    case e_reader::settings: t_settings{ usual }.read_settings(); break;
    case e_reader::make: t_make{ usual }.read_make(); break;
    case e_reader::docker: t_docker{ usual }.read_docker(); break;
    case e_reader::php: t_php{ usual }.read_php(); break;
    case e_reader::markdown: t_markdown{ usual }.read_markdown(); break;
    case e_reader::diff: read_diff(line, offset, to); break;
    }
}

void celosia::code::read_all(std::string_view text, int language, int offset, std::vector<t_part>* to) {
    t_state state;
    for (size_t at = 0; at <= text.size(); ) {
        const size_t end = smaller(text.find('\n', at), text.size());
        read(text.substr(at, end - at), language, &state, offset + (int)at, to);
        at = end + 1;
    }
}
