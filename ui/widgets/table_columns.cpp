#include "../ui.h"
#include "../system/as_text.h"
#include "table_columns.h"
#include <algorithm>

using namespace celosia;
using namespace celosia::widgets;

static std::string_view written_name(const t_table_column& column) {
    const std::string_view name = column.name;
    const size_t end = name.rfind("###"); // only that makes its id, for an app in several languages
    return end == name.npos ? name : name.substr(end);
}
static t_id name_of(const t_table_column& column) { return hash(column.name); }

bool t_shown_columns::follow(const t_table_source& source) {
    bool same = (int)all.size() == source.column_count;
    for (size_t i = 0; same && i < all.size(); i++)
        same = all[i].column < source.column_count && all[i].name == name_of(source.column(source.columns, all[i].column));
    if (same)
        return false;
    for (auto it = all.begin(); it != all.end(); ++it) {
        const auto is_it = [&](int column) { // two of them may have the same name
            return name_of(source.column(source.columns, column)) == it->name && std::none_of(all.begin(), it, [column](const t_one& one) { return one.column == column; });
        };
        int column = source.column_count - 1;
        while (column >= 0 && !is_it(column))
            column--;
        it->column = column;
    }
    std::erase_if(all, [](const t_one& one) { return one.column < 0; });
    add_missing(source);
    return true;
}

void t_shown_columns::add_missing(const t_table_source& source) {
    const auto place_of = [&](int column) { return std::find_if(all.begin(), all.end(), [column](const t_one& one) { return one.column == column; }); };
    for (int i = 0; i < source.column_count; i++) {
        if (place_of(i) != all.end())
            continue;
        const t_table_column& column = source.column(source.columns, i);
        all.insert(i > 0 ? place_of(i - 1) + 1 : all.begin(), { .column = i, .name = name_of(column), .hidden = column.hidden });
    }
}

static layout::t_size size_of(const t_table_source& source, const t_shown_columns::t_one& one) {
    if (one.hidden || one.width > 0.f)
        return layout::fixed(one.hidden ? 0.f : one.width);
    const t_table_column& column = source.column(source.columns, one.column);
    if (column.width.size > 0.f || column.width.grows > 0.f || column.width.fits)
        return column.width;
    const bool number = column.show.kind == t_table_value::number || column.show.kind == t_table_value::flag;
    return number ? layout::fit() : layout::grow(1.f, core::font_size() / style::scale * 6.f);
}

bool t_shown_columns::fits(const t_table_source& source, const t_one& one) const { return size_of(source, one).fits; }

void t_shown_columns::place(const t_table_source& source, float room) {
    sizes.clear();
    widths.clear();
    for (const t_one& one : all) {
        const layout::t_size size = size_of(source, one);
        const float least = rounded(size.min * style::scale), most = size.max == FLT_MAX ? FLT_MAX : rounded(size.max * style::scale);
        widths.push_back(size.fits ? clamp(one.widest, least, larger(least, most)) : rounded(size.size * style::scale));
        sizes.push_back(size);
    }
    layout::share(sizes.data(), (int)sizes.size(), room, widths.data());
    float x = 0.f;
    for (size_t i = 0; i < all.size(); i++) {
        all[i].left = x;
        all[i].right = x += widths[i];
    }
}

float t_shown_columns::width() const { return all.empty() ? 0.f : all.back().right; }

void t_shown_columns::forget_sizes() {
    for (t_one& one : all) {
        one.widest = one.tallest = 0.f;
        one.measured = one.cut = false;
    }
}

const t_shown_columns::t_one* t_shown_columns::sorted() const {
    const auto it = std::find_if(all.begin(), all.end(), [this](const t_one& one) { return one.name == sorted_name; });
    return sorted_name && it != all.end() ? &*it : nullptr;
}

void t_shown_columns::sort_by(t_id name, bool largest_first) {
    sorted_name = name;
    down = largest_first;
}

void t_shown_columns::move(int from, int to) {
    const auto begin = all.begin();
    if (from < to)
        std::rotate(begin + from, begin + from + 1, begin + to + 1);
    else
        std::rotate(begin + to, begin + from, begin + from + 1);
}

void t_shown_columns::reset(const t_table_source& source) {
    std::sort(all.begin(), all.end(), [](const t_one& a, const t_one& b) { return a.column < b.column; });
    for (t_one& one : all) {
        one.width = 0.f;
        one.hidden = source.column(source.columns, one.column).hidden;
    }
    sort_by(0, false);
}

std::string t_shown_columns::text(const t_table_source& source) const {
    std::string out;
    bool different = sorted() != nullptr;
    for (size_t i = 0; i < all.size(); i++) {
        const t_table_column& column = source.column(source.columns, all[i].column);
        different |= all[i].column != (int)i || all[i].width > 0.f || all[i].hidden != column.hidden;
        out.append(i > 0 ? 1 : 0, ' ');
        as_text::write(out, std::string(written_name(column)));
        if (all[i].width > 0.f)
            as_text::write(out += ' ', all[i].width);
        if (all[i].hidden != column.hidden)
            out += all[i].hidden ? " hidden" : " shown";
        if (&all[i] == sorted())
            out += down ? " down" : " up";
    }
    return different ? out : "";
}

void t_shown_columns::read(const t_table_source& source, std::string_view text) {
    reset(source);
    std::vector<t_one> before = std::exchange(all, {});
    bool known = false;
    while (!as_text::done(text)) {
        if (std::string name; as_text::read(text, &name)) {
            const auto it = std::find_if(before.begin(), before.end(), [id = hash(name)](const t_one& one) { return one.name == id; });
            known = it != before.end(); // the app may not have that one anymore, then what's said about it is skipped
            if (known) {
                all.push_back(*it);
                before.erase(it);
            }
            continue;
        }
        float width = 0.f;
        const bool number = as_text::read(text, &width);
        const std::string_view word = number ? "" : as_text::take_word(text);
        if (!known)
            continue;
        t_one& one = all.back();
        if (number)
            one.width = clamp(width, 0.f, 10000.f);
        else if (word == "hidden" || word == "shown")
            one.hidden = word == "hidden";
        else if (word == "up" || word == "down")
            sort_by(one.name, word == "down");
    }
    add_missing(source);
}
