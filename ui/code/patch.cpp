#include "patch.h"
#include "../basics.h"

// a file begins with "diff --git", or with "--- " and "+++ " when there's no such line, and its parts with "@@ -8,7 +8,9 @@". the
// numbers there say how many lines a part has, but one that was written by hand or by an assistant often has others. so a line that
// can only be one of the part belongs to it either way

using namespace celosia;
using namespace celosia::code;

namespace {
    struct t_reader {
        std::string_view patch;
        std::vector<t_patched>& to;
        int files = 0;
        size_t at = 0;
        t_patched* file = nullptr;
        bool named = false;       // by a line that's sure of it
        int left[2] = { 0, 0 };   // lines the part still has to have, before and after
        bool in_part = false;

        std::string_view line() const { // the one at at, without what ends it
            std::string_view out = patch.substr(at, smaller(patch.find('\n', at), patch.size()) - at);
            if (out.ends_with('\r'))
                out.remove_suffix(1);
            return out;
        }
        void next() { at = smaller(smaller(patch.find('\n', at), patch.size()) + 1, patch.size()); }

        void begin() {
            end();
            if (files == (int)to.size())
                to.emplace_back();
            file = &to[files++];
            file->name.clear(), file->name_before.clear(), file->before.clear(), file->after.clear();
            file->what = t_patched::changed;
            file->compared.before.clear(), file->compared.after.clear(), file->compared.changes.clear();
            file->parts.clear();
            file->all = patch.substr(at);
            named = in_part = false;
        }
        void end() {
            if (!file)
                return;
            file->all = file->all.substr(0, patch.data() + at - file->all.data());
            file->compared.before.push_back((int)file->before.size());
            file->compared.after.push_back((int)file->after.size());
            file->compared.until = file->compared.lines(false);
            if (file->name_before == file->name)
                file->name_before.clear();
            file = nullptr;
        }

        // names with characters that aren't in ascii are in quotes, and have \303\244 for those
        static std::string name_in(std::string_view text) {
            text = text.substr(0, text.find('\t')); // there can be a date after it
            if (!text.starts_with('"'))
                return std::string(text);
            std::string out;
            for (size_t i = 1; i < text.size() && text[i] != '"'; i++) {
                if (text[i] != '\\' || i + 1 == text.size()) {
                    out += text[i];
                    continue;
                }
                const char c = text[++i];
                if (c < '0' || c > '7') {
                    out += c == 't' ? '\t' : c == 'n' ? '\n' : c;
                    continue;
                }
                int code = 0;
                size_t digits = 0;
                for (; digits < 3 && i + digits < text.size() && text[i + digits] >= '0' && text[i + digits] <= '7'; digits++)
                    code = code * 8 + text[i + digits] - '0';
                out += (char)code;
                i += digits - 1;
            }
            return out;
        }
        static std::string path_in(std::string_view text) { // without git's a/ or b/
            std::string out = name_in(text);
            return out.size() > 2 && out[1] == '/' && std::string_view("abciow").find(out[0]) != std::string_view::npos ? out.substr(2) : out;
        }
        void both_names(std::string_view text) { // "a/name b/name", there can be spaces in it
            std::string_view second = text.starts_with('"') ? text.substr(smaller(text.find("\" ") + 2, text.size())) : text;
            if (second.size() == text.size()) { // mostly both are the same, then it's in the middle
                const size_t middle = text.size() / 2;
                const size_t space = text.size() % 2 == 1 && text[middle] == ' ' ? middle : smaller(text.find(" b/"), text.rfind(' '));
                second = space == text.npos ? text : text.substr(space + 1);
            }
            file->name = path_in(second);
        }

        void about(std::string_view text) { // a line before the parts
            const auto after = [&](std::string_view begin) { return text.starts_with(begin) ? text.substr(begin.size()) : std::string_view(); };
            if (const std::string_view name = after("--- "); !name.empty()) {
                if (name.starts_with("/dev/null"))
                    file->what = t_patched::created;
                else if (!named)
                    file->name_before = path_in(name);
            }
            else if (const std::string_view name = after("+++ "); !name.empty()) {
                if (name.starts_with("/dev/null")) {
                    file->what = t_patched::deleted;
                    file->name = file->name_before.empty() ? file->name : file->name_before;
                }
                else if (!named)
                    file->name = path_in(name);
            }
            else if (const std::string_view name = after("rename from "); !name.empty())
                file->name_before = name_in(name), named = true;
            else if (const std::string_view name = after("rename to "); !name.empty())
                file->name = name_in(name), named = true;
            else if (text.starts_with("new file"))
                file->what = t_patched::created;
            else if (text.starts_with("deleted file"))
                file->what = t_patched::deleted;
            else if (text.starts_with("Binary files ") || text.starts_with("GIT binary patch"))
                file->what = t_patched::binary;
        }

        static int number(std::string_view* text) {
            long long out = 0;
            while (!text->empty() && (*text)[0] >= '0' && (*text)[0] <= '9') {
                out = smaller(out * 10 + (*text)[0] - '0', 1000000000ll);
                text->remove_prefix(1);
            }
            return (int)out;
        }
        void begin_part(std::string_view text) { // @@ -8,7 +8,9 @@
            t_patched::t_from from = { (int)file->compared.before.size(), (int)file->compared.after.size(), 0, 0 };
            left[0] = left[1] = 0;
            text.remove_prefix(2);
            for (int side = 0; side < 2; side++) {
                text.remove_prefix(smaller(text.find_first_not_of(' '), text.size()));
                if (!text.starts_with(side == 0 ? '-' : '+'))
                    break;
                text.remove_prefix(1);
                (side == 0 ? from.number_before : from.number_after) = number(&text);
                left[side] = 1;
                if (text.starts_with(',')) {
                    text.remove_prefix(1);
                    left[side] = number(&text);
                }
            }
            file->parts.push_back(from);
            in_part = true;
        }

        bool goes_on(std::string_view text) const { // the part does
            if (text.starts_with("diff --git ") || text.starts_with("@@"))
                return false;
            if (left[0] > 0 || left[1] > 0)
                return text.empty() ? at < patch.size() : text[0] == ' ' || text[0] == '+' || text[0] == '-' || text[0] == '\\' || text[0] == '\t';
            if (text.starts_with("--- ") && patch.substr(at + text.size()).substr(0, 6).find("\n+++ ") != std::string_view::npos)
                return false; // the next file
            return text.starts_with(' ') || text.starts_with('+') || text.starts_with('-') || text.starts_with('\\');
        }

        void add(std::string_view text) { // a line of a part
            if (text.starts_with('\\')) // "\ No newline at end of file"
                return;
            const char sign = text.empty() || text[0] == '\t' ? ' ' : text[0]; // some leave out the space of an empty line
            if (!text.empty() && text[0] != '\t')
                text.remove_prefix(1);
            t_compared& compared = file->compared;
            const int before = (int)compared.before.size(), after = (int)compared.after.size();
            const bool new_part = file->parts.back().before == before && file->parts.back().after == after;
            const auto put = [&](std::string& in, std::vector<int>& begins, int side) {
                begins.push_back((int)in.size());
                (in += text) += '\n';
                left[side]--;
            };
            if (sign != '+')
                put(file->before, compared.before, 0);
            if (sign != '-')
                put(file->after, compared.after, 1);
            if (sign == ' ')
                return;
            std::vector<t_change>& changes = compared.changes;
            if (changes.empty() || changes.back().before_end != before || changes.back().after_end != after || new_part)
                changes.push_back({ before, before, after, after });
            (sign == '-' ? changes.back().before_end : changes.back().after_end)++;
        }

        void read() {
            for (; at < patch.size(); next()) {
                const std::string_view text = line();
                if (in_part && goes_on(text)) {
                    add(text);
                    continue;
                }
                in_part = false;
                if (text.starts_with("diff --git ")) {
                    begin();
                    both_names(text.substr(11));
                }
                else if (text.starts_with("--- ") && (!file || !file->parts.empty()) && patch.substr(at + text.size()).substr(0, 6).find("\n+++ ") != std::string_view::npos) {
                    begin();
                    about(text);
                }
                else if (text.starts_with("@@")) {
                    if (!file)
                        begin(); // a part alone
                    begin_part(text);
                }
                else if (file && file->parts.empty())
                    about(text);
            }
            at = patch.size();
            end();
        }
    };
}

int celosia::code::read_patch(std::string_view patch, std::vector<t_patched>* to) {
    t_reader reader{ patch, *to };
    reader.read();
    return reader.files;
}
