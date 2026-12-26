#include "view.h"
#include <algorithm>

// what's done with a document that shows: its links and buttons are pressed, its text is selected and copied, and a screen reader is
// told what's in it. a view stays for as long as it's drawn. what's selected is by places in t_document::text, of one view at a time

using namespace celosia;
using namespace celosia::markdown;

namespace {
    std::unordered_map<t_id, t_view> views;
    const double keep = 10.0; // seconds one that isn't drawn stays, a list has many of them
    double checked = 0.0;

    struct t_selection {
        t_id view = 0;
        int cursor = 0, anchor = 0;
        int unit = 1;                   // dragging selects letters, words (2) or paragraphs (3)
        int unit_from = 0, unit_to = 0; // the one that was clicked
        size_t says = 0;                // its hash, another text that comes in its place isn't selected
        bool new_one = false;           // platform::selected() isn't told of it yet
        int from() const { return smaller(cursor, anchor); }
        int to() const { return larger(cursor, anchor); }
        size_t hash(const t_document& in) const { return std::hash<std::string_view>()(std::string_view(in.text).substr(from(), to() - from())); }
    } selection;
    std::string said; // only for as long as it's being put together

    void forget() {
        if (ui::time - checked < 1.0)
            return;
        checked = ui::time;
        std::erase_if(views, [](const auto& entry) { return ui::time - entry.second.last_used > (entry.first == selection.view ? 600.0 : keep); });
    }

    std::string marker_of(const t_place& place, bool to_copy) { // what's before it, the way it's typed or the way it's read out loud
        std::string out = place.quote ? to_copy ? ">" : "" : place.marker == '.' || place.marker == ')' ? std::to_string(place.number) + place.marker : to_copy ? "-" : "\xE2\x80\xA2"; // a bullet
        if (to_copy && place.task != t_place::no_task)
            out += place.task == t_place::done ? " [x]" : " [ ]";
        if (!out.empty())
            out += ' ';
        return out;
    }

    // what's selected the way it would be typed: with the bullets and numbers of what begins in it, and tabs between the cells of a table
    std::string copy(const t_document& document, int from, int to) {
        std::string out;
        int block = (int)(std::partition_point(document.blocks.begin(), document.blocks.end(), [from](const t_block& b) { return b.end < from; }) - document.blocks.begin());
        const bool several = block < (int)document.blocks.size() && document.blocks[block].end < to;
        int places = 0;
        for (int i = 0; i < block; i++) // these began before it
            places = larger(places, document.blocks[i].place + 1);
        for (bool more = false; block < (int)document.blocks.size() && document.blocks[block].begin <= to; block++) {
            const t_block& b = document.blocks[block];
            if (b.kind == e_block::fold)
                continue;
            if (more)
                out += b.gap ? "\n\n" : "\n";
            more = true;
            std::string before, further; // of its first line, and the ones after that
            if (several && from <= b.begin)
                for (int p = b.place; p >= 0; p = document.places[p].parent) {
                    const t_place& place = document.places[p];
                    const std::string marker = marker_of(place, true);
                    further.insert(0, place.quote ? marker : std::string(marker.size(), ' '));
                    before.insert(0, place.quote || p >= places ? marker : std::string(marker.size(), ' '));
                }
            places = larger(places, b.place + 1);
            out += before;
            std::string_view says = std::string_view(document.text).substr(larger(from, b.begin), smaller(to, b.end) - larger(from, b.begin));
            for (; !says.empty(); ) { // line by line, without what stands for pictures
                const size_t end = smaller(says.find('\n'), says.size());
                const std::string_view line = says.substr(0, end);
                for (size_t i = 0; i < line.size(); i++)
                    if (line.substr(i, no_description.size()) == no_description)
                        i += no_description.size() - 1;
                    else
                        out += line[i];
                if (end == says.size())
                    break;
                out += '\n';
                out += further;
                says.remove_prefix(end + 1);
            }
            if (b.kind == e_block::rule && b.begin < to && from <= b.begin)
                out += "---";
        }
        return out;
    }

    void say(const t_document& document, int begin, int end, bool lines, std::string* to) { // for a screen reader
        const std::string_view text = std::string_view(document.text).substr(begin, end - begin);
        for (size_t i = 0; i < text.size(); i++)
            if (text.substr(i, no_description.size()) == no_description)
                i += no_description.size() - 1;
            else
                *to += text[i] == '\n' && !lines ? ' ' : text[i];
    }

    std::pair<int, int> text_of(const t_document& document, const t_stop& stop) { // a link's
        const t_block& block = document.blocks[stop.block];
        const bool table = block.kind == e_block::table;
        const int cells = block.rows * (block.columns_end - block.columns), end = table ? document.cells[block.cells + cells - 1].runs_end : block.runs_end;
        int from = table ? document.cells[block.cells].runs : block.runs;
        const auto in = [&](int run) { return document.runs[run].link == stop.link || document.runs[run].picture == stop.link; };
        while (from < end && !in(from))
            from++;
        if (from == end)
            return { block.begin, block.begin };
        int to = from;
        while (to + 1 < end && in(to + 1))
            to++;
        return { document.runs[from].begin, document.runs[to].end };
    }

    void select_all(const t_document& document, t_id view) {
        if (document.blocks.empty())
            return;
        selection = { .view = view, .cursor = document.blocks.back().end, .new_one = true };
        selection.says = selection.hash(document);
    }

    void copy_selected(const t_document& document, t_id view) {
        if (selection.view == view && selection.from() != selection.to())
            platform::set_clipboard(copy(document, selection.from(), selection.to()));
    }

    struct t_in_use { // a view in this frame, and what the mouse and the keyboard do there
        t_view& view;
        const t_id id;
        const t_vec2 pos;
        const t_document& document = view.document;
        t_layout& all = view.shown;
        const int blocks = (int)document.blocks.size();
        t_drawlist* const drawlist = core::drawlist();
        const t_rect rect = t_rect(pos, pos + t_vec2(all.width, all.height())), clip = drawlist->clip();
        const bool visible = rect.overlaps(clip);
        const int first = visible ? all.block_at(clip.min.y - pos.y) : blocks, last = visible ? smaller(all.block_at(clip.max.y - pos.y) + 1, blocks) : blocks; // the blocks that show
        int hovered = -1, held = -1, pressed = -1, focused = -1, keyboard = -1; // stops, keyboard: where it is whether that shows or not
        core::t_last keyboard_on = {};

        t_rect on_screen(t_rect at) const {
            at.move(pos);
            return at;
        }

        void stop(int n) {
            const t_stop& stop = all.stops[n];
            const char* const button = stop.link == copy_code ? accessibility::words.copy : stop.link == open_fold ? fold_text(document.blocks[stop.block]) : nullptr;
            core::push_id(n);
            for (int k = stop.rects; k < stop.rects_end; k++) { // it can go on in another line
                const t_rect at = on_screen(all.rects[k]);
                const t_id item = core::id(k - stop.rects);
                const bool begins = k == stop.rects;
                const int flags = begins ? core::item_none : core::item_no_focus, before = core::item_count();
                const bool shows = core::add(at, item, flags);
                if (begins && accessibility::active) {
                    accessibility::item(button ? accessibility::e_role::button : accessibility::e_role::link, button ? button : "");
                    if (!button) {
                        const auto [from, to] = text_of(document, stop);
                        said.clear();
                        say(document, from, to, false, &said);
                        accessibility::name(said.empty() ? document.details.c_str() + document.links[stop.link].address : said.c_str());
                    }
                }
                if (core::keyboard_in(before)) {
                    keyboard = n;
                    keyboard_on = core::last;
                    keyboard_on.menu_at = at.bottom_left();
                }
                if (core::focused(item))
                    focused = n;
                bool is_hovered = false, is_held = false;
                if (shows && core::button(at, item, &is_hovered, &is_held, flags))
                    pressed = n;
                hovered = is_hovered ? n : hovered;
                held = is_held ? n : held;
                if (stop.link == copy_code)
                    widgets::tooltip(button);
                else if (!button && (is_hovered || is_held || core::focused(item) || accessibility::active)) { // where it goes, when it doesn't say so itself
                    const auto [from, to] = text_of(document, stop);
                    const std::string_view address = document.address(stop.link), title = document.title(stop.link);
                    said = title;
                    if (address != std::string_view(document.text).substr(from, to - from)) {
                        said += said.empty() ? "" : "\n";
                        said += address;
                    }
                    if (!said.empty())
                        widgets::tooltip(said.c_str());
                }
            }
            core::pop_id();
        }

        void described(int b) {
            if (const t_id node = accessibility::last_described())
                view.nodes.push_back({ b, node });
        }

        void table(int b) { // for a screen reader, with the links in it
            const t_block& block = document.blocks[b];
            const t_box& box = all.boxes[b];
            const int columns = block.columns_end - block.columns;
            int next = box.stops;
            core::push_id(-1 - b);
            accessibility::begin(core::id("##table"), accessibility::e_role::list, accessibility::words.table, { .count = block.rows });
            described(b);
            for (int row = 0; row < block.rows; row++) {
                const t_row& at = all.rows[box.rows + row];
                accessibility::begin(core::id(row), accessibility::e_role::row, nullptr, { .position = row + 1, .count = block.rows });
                for (int column = 0; column < columns; column++) {
                    const t_column& in = all.columns[box.columns + row * columns + column];
                    const t_cell& cell = document.cells[block.cells + row * columns + column];
                    core::add(on_screen(t_rect(in.x, at.y, in.x + in.width, at.y + at.height)), 0);
                    accessibility::item(accessibility::e_role::text, "");
                    said.clear();
                    say(document, cell.begin, cell.end, false, &said);
                    accessibility::name(said.c_str());
                }
                accessibility::end();
                for (; next < box.stops_end && all.rects[all.stops[next].rects].min.y < at.y + at.height; next++)
                    stop(next);
            }
            accessibility::end();
            core::pop_id();
        }

        void block(int b) { // what's in it for a screen reader, and its links and buttons
            using accessibility::e_role;
            const t_block& block = document.blocks[b];
            const t_box& box = all.boxes[b];
            if (accessibility::active && block.kind == e_block::table)
                return table(b);
            if (accessibility::active && block.kind == e_block::fold && box.stops == box.stops_end) { // it can't be opened
                core::add(on_screen(t_rect(box.x, box.y, box.x + box.width, box.y + box.height)), 0);
                accessibility::item(e_role::text, fold_text(block));
                described(b);
            }
            else if (accessibility::active && block.kind != e_block::rule && block.kind != e_block::fold) {
                said.clear();
                const t_place* task = nullptr;
                for (int p = box.places; p <= block.place; p++) {
                    if (document.places[p].task != t_place::no_task)
                        task = &document.places[p];
                    else
                        said += marker_of(document.places[p], false);
                }
                if (const int sign = b < (int)view.about.size() ? view.about[b].sign : 0; sign != 0 && sign != t_about::by_line)
                    (said = sign < 0 ? accessibility::words.removed : sign == t_about::wrong ? accessibility::words.mistake : accessibility::words.added) += '\n';
                say(document, block.begin, block.end, block.kind == e_block::code || block.kind == e_block::html, &said);
                const unsigned int state = (task ? accessibility::state_disabled : 0) | (task && task->task == t_place::done ? accessibility::state_on : 0);
                core::add(on_screen(t_rect(box.x, box.y, box.x + box.width, box.y + box.height)), 0);
                accessibility::item(block.kind == e_block::heading ? e_role::heading : task ? e_role::checkbox : e_role::text, "", { .state = state, .position = block.kind == e_block::heading ? block.level : 0 });
                accessibility::name(said.c_str());
                described(b);
            }
            for (int n = box.stops; n < box.stops_end; n++)
                stop(n);
        }

        void stops() { // the ones that show, and a few that don't, for the keyboard to go to
            view.nodes.clear();
            const int count_all = (int)all.stops.size();
            // the ones before and after what shows, a screen reader reads on there and the keyboard goes there
            const int from = visible ? larger(first - 1, 0) : blocks, to = visible ? smaller(last + 1, blocks) : blocks;
            const int first_stop = from < blocks ? all.boxes[from].stops : count_all, last_stop = from < to ? all.boxes[to - 1].stops_end : count_all, at = view.keyboard < 0 ? 0 : view.keyboard;
            int sent_to = 0; // where page down or the like sends the keyboard
            if (float y = 0.f; count_all > 0 && core::keyboard_goes(core::surface()->id, &y))
                if (const int b = all.block_at(y - pos.y); b < blocks)
                    sent_to = smaller(all.boxes[b].stops, count_all - 1);
            int hidden[] = { 0, first_stop - 1, last_stop, at - 1, at, at + 1, sent_to, sent_to - 1, count_all - 1 };
            std::sort(std::begin(hidden), std::end(hidden));
            const auto use_hidden = [&](int begin, int end) {
                for (int k = 0; k < count(hidden); k++)
                    if (hidden[k] >= begin && hidden[k] < end && (k == 0 || hidden[k] != hidden[k - 1]))
                        stop(hidden[k]);
            };
            use_hidden(0, first_stop);
            for (int b = from; b < to; b++)
                block(b);
            use_hidden(last_stop, count_all);
            view.keyboard = keyboard;
        }

        int place_at(t_vec2 at, int* under) const {
            *under = 0;
            if (blocks == 0 || at.y < 0.f)
                return 0;
            int b = all.block_at(at.y);
            if (b == blocks)
                return *under = document.blocks[blocks - 1].end;
            if (b > 0 && at.y - all.boxes[b - 1].y - all.boxes[b - 1].height < all.boxes[b].y - at.y)
                b--;
            const auto [from, to] = all.lines_at(document, b, at);
            if (from == to)
                return *under = document.blocks[b].begin;
            int n = from;
            while (n + 1 < to && all.lines[n + 1].y <= at.y)
                n++;
            return all.at(document, all.lines[n], at.x, under);
        }

        void unit_at(int i, int* from, int* to) const { // the word or the paragraph it's in
            const auto ends = [](char c) { return c == '\n' || c == '\t'; };
            if (selection.unit == 2) {
                std::tie(*from, *to) = accessibility::word_at(document.text, i);
                while (*to > *from && (document.text[*to - 1] == ' ' || ends(document.text[*to - 1])))
                    --*to;
                return;
            }
            for (*from = i; *from > 0 && !ends(document.text[*from - 1]); --*from);
            for (*to = i; *to < (int)document.text.size() && !ends(document.text[*to]); ++*to);
        }

        void select() { // with the mouse. the text is under the links and buttons
            const t_id text = core::id("##text");
            bool over_text = false, dragged = false;
            if (core::add(rect, text, core::item_no_focus))
                core::button(rect, text, &over_text, &dragged, core::item_no_focus | core::item_moves);
            if (hovered >= 0 && !dragged)
                ui::cursor = ui::cursor_hand;
            else if (over_text || dragged)
                ui::cursor = ui::cursor_text;

            if (core::activated(text) || dragged) {
                const bool now = core::activated(text) && input::mouse_clicked(input::left);
                int under;
                const int at = place_at(input::mouse_pos() - pos, &under);
                if (now) {
                    core::edit(0); // nothing is typed into anymore, ctrl+c is for this
                    const bool on = input::key_down(keys::shift) && selection.view == id;
                    selection.view = id;
                    selection.unit = smaller(input::mouse_clicks(input::left), 3);
                    if (selection.unit == 1) {
                        selection.cursor = at;
                        selection.anchor = on ? selection.anchor : at;
                    }
                    else {
                        unit_at(under, &selection.unit_from, &selection.unit_to);
                        selection.anchor = selection.unit_from;
                        selection.cursor = selection.unit_to;
                    }
                }
                else if (selection.view == id && selection.unit == 1)
                    selection.cursor = at;
                else if (selection.view == id) { // on from the word that was clicked, whole words at a time
                    int from, to;
                    unit_at(under, &from, &to);
                    const bool back = from < selection.unit_from;
                    selection.cursor = back ? from : larger(to, selection.unit_to);
                    selection.anchor = back ? selection.unit_to : selection.unit_from;
                }
                selection.says = selection.hash(document);
                selection.new_one = true;
                core::t_surface* const s = core::surface();
                const float mouse = input::mouse_pos().y, over = mouse < clip.min.y ? mouse - clip.min.y : mouse > clip.max.y ? mouse - clip.max.y : 0.f;
                if (over != 0.f && s->scroll_max > 0.0) { // it goes on there, the faster the further away
                    s->scroll_target = clamp(s->scroll_target + over * 10.f * smaller(ui::delta_time, 0.1f), 0.0, s->scroll_max);
                    ui::animate();
                }
            }
            else if (selection.view == id && input::mouse_clicked(input::left) && core::popup_count() == core::popup_level())
                selection.anchor = selection.cursor;
            if (!dragged && !core::trial && selection.view == id && std::exchange(selection.new_one, false) && selection.from() != selection.to())
                platform::set_selected(copy(document, selection.from(), selection.to()));
            if ((over_text || hovered >= 0) && input::mouse_clicked(input::right)) { // on what's selected the menu is about that
                int under;
                place_at(input::mouse_pos() - pos, &under);
                if (selection.view != id || under < selection.from() || under >= selection.to())
                    selection = {};
                view.asked = hovered;
            }
            if (!input::mouse_clicked(input::right) && keyboard >= 0 && core::popup_count() == core::popup_level()) {
                view.asked = keyboard;
                core::last = keyboard_on; // the menu key is about that one
            }
        }

        void keys() {
            if ((selection.view != id && focused < 0) || core::typing() || !input::focused() || !input::key_down(keys::control) || input::key_down(keys::alt) || core::popup_count() != core::popup_level())
                return;
            if (input::key_pressed('A', false))
                select_all(document, id);
            if (input::key_pressed('C', false) || input::key_pressed(keys::insert, false))
                copy_selected(document, id);
        }

        int code_under_mouse() const {
            if (core::hoverable(rect, 0))
                for (int b = first; b < last; b++)
                    if (const t_box& box = all.boxes[b]; document.blocks[b].kind == e_block::code && on_screen(t_rect(box.x, box.y, box.x + box.width, box.y + box.height)).contains(input::mouse_pos()))
                        return b;
            return -1;
        }

        void copy_buttons(int under_mouse) { // over the code, where the mouse or the keyboard is
            for (int b = first; b < last; b++) {
                if (document.blocks[b].kind != e_block::code)
                    continue;
                const int stop = all.boxes[b].stops;
                const double since = ui::time - view.copied_at;
                const bool copied = view.copied == b && since < 1.5;
                const bool wanted = under_mouse == b || focused == stop || held == stop || copied;
                const float shows = animations::set(animations::key("copy", core::id(b)), wanted ? 1.f : 0.f, style::themes::active.color_speed);
                if (copied)
                    ui::animate_in((float)(1.5 - since));
                if (shows > 0.01f)
                    draw_copy(drawlist, on_screen(all.rects[all.stops[stop].rects]), hovered == stop, held == stop, copied, shows);
            }
        }
    };
}

t_view& celosia::markdown::view(t_id id, e_shows shows) {
    forget();
    auto found = views.find(id);
    if (found != views.end() && found->second.shows != shows) { // an app can use the same label for code first and then for what changed in it
        views.erase(found);
        found = views.end();
    }
    if (found == views.end()) {
        found = views.try_emplace(id).first;
        found->second.shows = shows;
    }
    found->second.last_used = ui::time;
    return found->second;
}

void celosia::markdown::changed(t_view& view, t_id id, int block) {
    view.shown.changed(block);
    view.measured.changed(block);
    const t_document& document = view.document;
    const int same = block < (int)document.blocks.size() ? document.blocks[block].begin : (int)document.text.size();
    if (selection.view == id && selection.to() > same && (selection.to() > (int)document.text.size() || selection.hash(document) != selection.says))
        selection.cursor = selection.anchor = 0;
}

int celosia::markdown::show(t_view& view, t_id id, t_vec2 pos) {
    const core::from_left as_it_reads(pos.x, pos.x + view.shown.width); // what's in it is on the right where it begins there
    t_in_use use{ view, id, pos };
    use.stops();
    const bool copies = use.pressed >= 0 && use.all.stops[use.pressed].link == copy_code;
    if (copies) {
        const int b = use.all.stops[use.pressed].block;
        const t_block& block = view.document.blocks[b];
        platform::set_clipboard(view.document.text.substr(block.begin, block.end - block.begin));
        accessibility::announce(accessibility::words.copied);
        view.copied = b;
        view.copied_at = ui::time;
    }
    const int code = use.all.sheet.on ? -1 : use.code_under_mouse();
    use.select();
    use.keys();
    if (use.visible) {
        const bool selected = selection.view == id;
        draw(view, use.first, use.last, { use.drawlist, pos, use.clip, selected ? selection.from() : 0, selected ? selection.to() : 0, use.hovered, use.held });
        if (!use.all.sheet.on)
            use.copy_buttons(code);
    }
    return copies ? -1 : use.pressed;
}

void celosia::markdown::menu(t_view& view, t_id id) {
    if (core::disabled || !menu::built_in(hash("##menu", id), ""))
        return;
    const std::vector<t_stop>& stops = view.shown.stops;
    const std::string_view address = view.asked >= 0 && view.asked < (int)stops.size() && stops[view.asked].link >= 0 ? view.document.address(stops[view.asked].link) : std::string_view();
    const widgets::t_text_words& words = widgets::text_words;
    if (!address.empty() && menu::item(words.copy_link))
        platform::set_clipboard(std::string(address));
    if (menu::item(words.copy, shortcuts::written(shortcuts::read("Ctrl+C")).c_str(), false, selection.view == id && selection.from() != selection.to()))
        copy_selected(view.document, id);
    if (menu::item(words.select_all, shortcuts::written(shortcuts::read("Ctrl+A")).c_str(), false, !view.document.text.empty()))
        select_all(view.document, id);
    menu::end();
}

std::string celosia::markdown::selected_text() {
    const auto view = views.find(selection.view);
    return view == views.end() || selection.from() == selection.to() ? std::string() : copy(view->second.document, selection.from(), selection.to());
}

void celosia::markdown::t_words_of_code::read(std::string_view text, size_t same, int of, int at, size_t first, std::vector<code::t_part>* to) {
    if (of != language || at != begin || same < lines || to->size() < first + count) {
        state = {};
        lines = count = 0;
        language = of;
        begin = at;
    }
    to->resize(first + count);
    for (size_t end; (end = text.find('\n', lines)) != std::string_view::npos; lines = end + 1)
        code::read(text.substr(lines, end - lines), language, &state, begin + (int)lines, to);
    count = to->size() - first;
    code::t_state last = state; // more of that line can come
    code::read(text.substr(lines), language, &last, begin + (int)lines, to);
}

void celosia::markdown::read_code(t_view& view, int block) {
    const t_document& document = view.document;
    const int blocks = (int)document.blocks.size();
    size_t at = block < (int)view.first_part.size() ? view.first_part[block] : view.parts.size();
    int last = blocks - 1;
    while (last >= block && document.blocks[last].kind != e_block::code)
        last--;
    view.first_part.resize(block);
    view.about.resize(block);
    for (int b = block; b < blocks; b++) {
        const t_block& of = document.blocks[b];
        view.first_part.push_back(at);
        view.about.push_back({ .parts = &view.parts, .source = of.begin });
        const std::string_view name = of.kind == e_block::code ? document.language(of) : std::string_view();
        const int language = name.empty() ? -1 : code::find(name);
        if (language < 0)
            continue;
        if (code::words(language).of.reader == code::e_reader::diff)
            view.about.back().sign = t_about::by_line;
        const std::string_view text = std::string_view(document.text).substr(of.begin, of.end - of.begin);
        if (b == last) {
            const size_t same = text.starts_with(view.last_code) ? view.last_code.size() : 0;
            view.last_code.resize(same);
            view.last_code += text.substr(same);
            view.words.read(text, same, language, of.begin, at, &view.parts);
        }
        else {
            view.parts.resize(at);
            code::read_all(text, language, of.begin, &view.parts);
        }
        at = view.parts.size();
    }
    view.parts.resize(at);
}

static const celosia::ui::t_kept kept(views, checked, selection);
