#include <ui/testing/testing.h>
#include <ui/markdown/document_layout.h>
#include <algorithm>
#include <cstring>
#include <random>

// what's written in markdown: how it's read, where it goes, and widgets::markdown(). --from-the-right runs all of it in a ui
// from right to left

using namespace celosia;
using namespace celosia::markdown;
using accessibility::e_role;
using testing::check;

static bool from_the_right = false;

// reading

static std::string says(const t_document& document, int runs, int runs_end) {
    std::string out;
    int link = -1;
    unsigned char style = 0;
    const auto marks = [&](unsigned char of, bool ends) {
        const std::pair<unsigned char, const char*> all[] = { { bold, "b>" }, { italic, "i>" }, { struck, "s>" }, { code, "c>" } };
        for (int i = 0; i < 4; i++)
            if (const auto& [mark, name] = all[ends ? 3 - i : i]; of & mark)
                out += (ends ? "</" : "<") + std::string(name);
    };
    const auto where = [&](const char* what, int to) {
        out += what + std::string(document.address(to));
        out += document.title(to).empty() ? "" : " \"" + std::string(document.title(to)) + "\"";
        out += '>';
    };
    for (int i = runs; i <= runs_end; i++) {
        const t_run run = i < runs_end ? document.runs[i] : t_run{ 0, 0, -1, -1, 0 };
        if (run.link != link || run.style != style) {
            marks(style, true);
            if (run.link != link) {
                out += link >= 0 ? "</a>" : "";
                if (run.link >= 0)
                    where("<a ", run.link);
            }
            marks(run.style, false);
            link = run.link, style = run.style;
        }
        if (run.picture >= 0)
            where("<img ", run.picture);
        for (int at = run.begin; at < run.end; at++)
            out += document.text[at] == '\n' ? "<br>" : std::string(1, document.text[at]);
        out += run.picture >= 0 ? "</img>" : "";
    }
    return out;
}

static std::string read_as(const t_document& document) { // a line for each block, what begins with it before it
    std::string out;
    int places = 0;
    for (const t_block& block : document.blocks) {
        out += block.gap ? "\n" : "";
        std::string before;
        for (int p = block.place; p >= 0; p = document.places[p].parent) {
            const t_place& place = document.places[p];
            std::string marker = place.quote ? "> " : (place.marker == '.' || place.marker == ')' ? std::to_string(place.number) : "") + place.marker + " ";
            marker += place.task == t_place::done ? "[x] " : place.task == t_place::to_do ? "[ ] " : "";
            before = (p >= places ? marker : std::string("  ")) + before;
        }
        places = ImMax(places, block.place + 1);
        out += before;
        const std::string_view text = std::string_view(document.text).substr(block.begin, block.end - block.begin);
        const auto lines = [&] {
            for (const char c : text)
                out += c == '\n' ? "<br>" : std::string(1, c);
        };
        switch (block.kind) {
        case e_block::paragraph: out += "p " + says(document, block.runs, block.runs_end); break;
        case e_block::heading: out += "h" + std::to_string(block.level) + " " + says(document, block.runs, block.runs_end); break;
        case e_block::rule: out += "rule"; break;
        case e_block::html: out += "html "; lines(); break;
        case e_block::code: out += "code"; out += block.language_end > block.language ? "(" + std::string(document.language(block)) + ") " : " "; lines(); break;
        case e_block::table:
            out += "table";
            const int columns = block.columns_end - block.columns;
            for (int row = 0; row < block.rows; row++)
                for (int column = 0; column < columns; column++) {
                    const t_cell& cell = document.cells[block.cells + row * columns + column];
                    const e_align align = document.columns[block.columns + column];
                    out += column == 0 ? " / " : " | ";
                    out += row > 0 ? "" : align == e_align::left ? "<" : align == e_align::middle ? "^" : align == e_align::right ? ">" : "";
                    out += says(document, cell.runs, cell.runs_end);
                }
            break;
        }
        out += '\n';
    }
    return out;
}

static std::string everything_read; // all that reads() was given, one after the other

static void reads(const char* what, std::string_view source, std::string_view as, bool growing = false) {
    t_document document;
    document.read(source, growing);
    const std::string got = read_as(document);
    if (!check(got == as, what))
        printf("---- from\n%.*s\n---- it has to be\n%.*s---- it is\n%s----\n", (int)source.size(), source.data(), (int)as.size(), as.data(), got.c_str());
    everything_read.append(source).append("\n\n");
}

static void reading() {
    reads("two lines are one text", "one\ntwo", "p one two\n");
    reads("two spaces or a backslash break a line", "one  \ntwo\\\nthree", "p one<br>two<br>three\n");
    reads("an empty line starts another text", "one\n\n\ntwo", "p one\n\np two\n");
    reads("windows' line ends", "one\r\n\r\n- two\r\n- three\r\n", "p one\n\n- p two\n- p three\n");
    reads("headings", "# One\n## Two ##\n### Three *3*\n#### 4\n##### 5\n###### 6\n####### 7", "h1 One\nh2 Two\nh3 Three <i>3</i>\nh4 4\nh5 5\nh6 6\np ####### 7\n");
    reads("headings with a line under them", "One\n===\nTwo\nlines\n---", "h1 One\nh2 Two lines\n");
    reads("a heading needs a space", "#no", "p #no\n");

    reads("bold, italic and struck", "**bold** *italic* ***both*** __bold__ _italic_ ~~struck~~", "p <b>bold</b> <i>italic</i> <b><i>both</i></b> <b>bold</b> <i>italic</i> <s>struck</s>\n");
    reads("signs that aren't any", "snake_case_name, 2 * 3 * 4, ** and 5*", "p snake_case_name, 2 * 3 * 4, ** and 5*\n");
    reads("one in the other", "**bold *both* bold** *italic **both***", "p <b>bold </b><b><i>both</i></b><b> bold</b> <i>italic </i><b><i>both</i></b>\n");
    reads("a backslash takes the meaning away", "\\*not italic\\* \\# \\`no code\\`", "p *not italic* # `no code`\n");
    reads("characters by their name", "&amp; &lt; &copy; &#65; &#x42; &nope;", "p & < \xC2\xA9 A B &nope;\n");

    reads("code in a text", "`code` ``with ` in it`` ` a ` `**`", "p <c>code</c> <c>with ` in it</c> <c>a</c> <c>**</c>\n");
    reads("code on its own", "```cpp\nint x;\n\n  *y*\n```\nafter", "code(cpp) int x;<br><br>  *y*\np after\n");
    reads("with other signs around it", "~~~\n```\n~~~", "code ```\n");
    reads("that never ends", "```\na\nb", "code a<br>b\n");
    reads("that's further in", "    a\n      b\n\n    c\nd", "code a<br>  b<br><br>c\np d\n");

    reads("a list in a list", "- a\n- b\n  - c\n- d", "- p a\n- p b\n  - p c\n- p d\n");
    reads("numbers go on from the first one", "3. a\n4. b\n9. c", "3. p a\n4. p b\n5. p c\n");
    reads("another sign is another list", "- a\n* b", "- p a\n* p b\n");
    reads("more than a line in an item", "- a\n\n  b\n- c\nd", "- p a\n\n  p b\n- p c d\n");
    reads("code in an item", "1. a\n   ```\n   x\n   ```", "1. p a\n  code x\n");
    reads("tasks", "- [ ] a\n- [x] b\n- [X] c\n- [] d", "- [ ] p a\n- [x] p b\n- [x] p c\n- p [] d\n");
    reads("a list right after a text", "text\n- a\n1. b\n\ntext\n14. b", "p text\n- p a\n1. p b\n\np text 14. b\n");
    reads("quotes", "> a\nb\n> - c\n> > d", "> p a b\n  - p c\n  > p d\n");
    reads("lines across", "a\n\n---\n***\n_ _ _", "p a\n\nrule\nrule\nrule\n");
    reads("html is shown as it is", "<div>\n*x*\n</div>\n\na <u>b</u>", "html <div><br>*x*<br></div>\n\np a <u>b</u>\n");
    reads("only its line break is one", "one <br> two<br/>three", "p one <br>two<br>three\n");

    reads("a link", "[text](https://a.b/c \"title\") [**b** `c`](<d e>)", "p <a https://a.b/c \"title\">text</a> <a d e><b>b</b> <c>c</c></a>\n");
    reads("a link by its name", "[one][x] [X] [two][]\n\n[x]: /url 'T'\n[two]: b", "p <a /url \"T\">one</a> <a /url \"T\">X</a> <a b>two</a>\n");
    reads("an address is a link", "www.a.com, https://a.com/b_(c). <me@a.com>", "p <a http://www.a.com>www.a.com</a>, <a https://a.com/b_(c)>https://a.com/b_(c)</a>. <a mailto:me@a.com>me@a.com</a>\n");
    reads("what isn't one", "[a] [b](c d) `[e](f)`", "p [a] [b](c d) <c>[e](f)</c>\n");
    reads("pictures", "![a *b*](p.png \"t\") [![i](p)](l)", "p <img p.png \"t\">a b</img> <a l><img p>i</img></a>\n");

    reads("a table", "| a | b | c |\n|:--|:-:|--:|\n| 1 | *2* |\n| 3 | 4 | 5 | 6 |\n\ntext", "table / <a | ^b | >c / 1 | <i>2</i> |  / 3 | 4 | 5\n\np text\n");
    reads("a table without its sides", "a | b\n- | -\n1 \\| 2 | `x \\| y`", "table / a | b / 1 | 2 | <c>x | y</c>\n");
    reads("a table in a list", "- x\n\n  |a|\n  |-|\n  |b|", "- p x\n\n  table / a / b\n");

    // the end of one that's still being written
    reads("what's only begun is what it's going to be", "some **bo", "p some <b>bo</b>\n", true);
    reads("also in each other", "**bold and *it", "p <b>bold and </b><b><i>it</i></b>\n", true);
    reads("also code", "a `co", "p a <c>co</c>\n", true);
    reads("signs without anything after them don't show", "text **", "p text \n", true);
    reads("nor does a line that can still be anything", "text\n-", "p text\n", true);
    reads("nor the start of code", "text\n\n``", "p text\n", true);
    reads("a link without all of its address", "see [the text](https://exam", "p see <a >the text</a>\n", true);
    reads("a table's first line", "| a | b |\n|--", "table / a | b\n", true);
    reads("half a character", "ab \xE2\x82", "p ab\n", true);
    reads("none of that is so once it's all there", "some **bo\n-", "h2 some **bo\n");
}

static void reading_on() { // letter by letter comes to the same as all of it at once
    const std::string all = everything_read;
    t_document grown;
    std::string differs;
    for (size_t at = 0; at <= all.size() && differs.empty(); at += 1 + at % 3) {
        const std::string_view so_far = std::string_view(all).substr(0, at);
        const std::vector<int> begins = [&] { std::vector<int> out; for (const t_block& block : grown.blocks) out.push_back(block.begin); return out; }();
        const std::string before = grown.text;
        const int changed = grown.read(so_far, true);
        t_document once;
        once.read(so_far, true);
        if (read_as(grown) != read_as(once) || grown.text != once.text)
            differs = so_far;
        for (int i = 0; i < ImMin(changed, (int)begins.size()) && differs.empty(); i++) // the ones before that are what they were
            if (grown.blocks[i].begin != begins[i] || grown.text.compare(0, grown.blocks[i].end, before, 0, grown.blocks[i].end) != 0)
                differs = so_far;
    }
    check(differs.empty(), "letter by letter it's read like all at once");
    check(grown.read(all, false) >= 0 && grown.read(all, false) == (int)grown.blocks.size(), "the same again changes nothing");
    t_document once;
    once.read(all);
    check(read_as(grown) == read_as(once), "and it ends as the same");
    grown.read("- another\n- text");
    check(read_as(grown) == "- p another\n- p text\n", "another text in its place");
}

// where it goes

static std::string text;
static bool growing = false;
static float width = 400.f;
static std::string laid_out_wrong; // what, and in which text

static bool same(const t_layout& a, const t_layout& b) {
    const auto all = [](const auto& x, const auto& y, const auto& same) { return std::equal(x.begin(), x.end(), y.begin(), y.end(), same); };
    return all(a.boxes, b.boxes, [](const t_box& x, const t_box& y) { return x.x == y.x && x.y == y.y && x.width == y.width && x.height == y.height && x.used == y.used && x.back == y.back && x.lines == y.lines && x.lines_end == y.lines_end && x.stops == y.stops && x.stops_end == y.stops_end; })
        && all(a.lines, b.lines, [](const t_line& x, const t_line& y) { return x.begin == y.begin && x.end == y.end && x.x == y.x && x.y == y.y && x.width == y.width && x.height == y.height && x.baseline == y.baseline && x.pieces == y.pieces && x.pieces_end == y.pieces_end && x.shaped == y.shaped; })
        && all(a.pieces, b.pieces, [](const t_piece& x, const t_piece& y) { return x.begin == y.begin && x.end == y.end && x.x == y.x && x.width == y.width && x.run == y.run; })
        && all(a.stops, b.stops, [](const t_stop& x, const t_stop& y) { return x.link == y.link && x.block == y.block && x.rects == y.rects && x.rects_end == y.rects_end; })
        && all(a.rects, b.rects, [](const t_rect& x, const t_rect& y) { return x.Min == y.Min && x.Max == y.Max; });
}

static void wrong(const char* what) {
    if (laid_out_wrong.empty())
        laid_out_wrong = std::string(what) + ", " + std::to_string(width) + " wide:\n" + text;
}

static void look_at_lines(t_layout& all, const t_document& document, int from, int to, int begin, int end) { // of a text
    const std::string& says = document.text;
    const auto blank = [&](int i) { return says[i] == ' ' || says[i] == '\t' || says[i] == '\n'; };
    int at = begin;
    for (int n = from; n < to; n++) {
        const t_line& line = all.lines[n];
        for (int i = at; i < line.begin; i++)
            if (!blank(i))
                wrong("a letter isn't in any line");
        if (line.begin < at || line.end < line.begin || line.end > end)
            wrong("a line isn't where the one before ends");
        at = line.end;
        float x = line.x;
        for (int k = line.pieces; k < line.pieces_end; k++) {
            const t_piece& piece = all.pieces[k];
            if (piece.x < x - 0.6f)
                wrong("two pieces are over each other");
            x = piece.x + piece.width;
        }
        for (int i = line.begin; i < line.end && line.shaped < 0; ) {
            const int next = ImMin(accessibility::word_at(says, i, true).second, line.end);
            const float left = all.place(document, line, i), right = all.place(document, line, next);
            if (left < line.x - 0.6f || right > line.x + line.width + 0.6f || right < left)
                wrong("a letter is out of its line");
            int under = -1;
            const auto whole = [&] { // code has room around it, and a picture is one thing whatever it says
                for (int k = line.pieces; k < line.pieces_end; k++)
                    if (const t_piece& piece = all.pieces[k]; piece.run >= 0 && ((piece.begin <= i && piece.end > i) || piece.begin == next) && (document.runs[piece.run].picture >= 0 || document.runs[piece.run].style & code))
                        return true;
                return false;
            };
            if (right - left > 1.f && (all.at(document, line, (left + right) * 0.5f, &under), under != i) && !whole())
                wrong("the mouse finds another letter");
            i = next;
        }
    }
    for (int i = at; i < end; i++)
        if (!blank(i))
            wrong("the last letters aren't in any line");
}

static void look() { // what was laid out bit by bit has to be what's laid out at once, and nothing lost, cut or over each other
    static t_document grown_document;
    static t_layout grown, once;
    width = IM_TRUNC(ImMax(width, core::font_size() * 4.f));
    grown.changed(grown_document.read(text, growing));
    grown.update(grown_document, width, ui::right_to_left);
    t_document document;
    document.read(text, growing);
    once.changed(0);
    once.update(document, width, ui::right_to_left);
    if (!same(grown, once))
        wrong("bit by bit it's another one");

    float y = 0.f;
    for (int b = 0; b < (int)document.blocks.size(); b++) {
        const t_block& block = document.blocks[b];
        const t_box& box = once.boxes[b];
        if (box.y < y || box.height <= 0.f || box.x < 0.f || box.x + box.width > width || box.y != floorf(box.y) || box.x != floorf(box.x))
            wrong("a block is over another or out of the room");
        y = box.y + box.height;
        if (block.kind == e_block::table) {
            const int columns = block.columns_end - block.columns;
            for (int c = 0; c < block.rows * columns; c++) {
                const t_column& in = once.columns[box.columns + c];
                const t_cell& cell = document.cells[block.cells + c];
                look_at_lines(once, document, in.lines, in.lines_end, cell.begin, cell.end);
            }
        }
        else if (block.kind != e_block::rule)
            look_at_lines(once, document, box.lines, box.lines_end, block.begin, block.end);
    }
}

static void page() {
    window::begin("page", t_vec2(0.f, 0.f), ui::size);
    scroll_area::begin("all", t_vec2(width + 40.f, ui::size.y - 20.f));
    look();
    widgets::markdown("text", text, { .growing = growing });
    scroll_area::end();
    window::end();
}

static std::mt19937 dice(7);
static int roll(int sides) { return (int)(dice() % (unsigned)sides); }

static std::string any_text() {
    static const char* const plain[] = { "word", "a", "it's", "12.5", "(see)", "Donaudampfschifffahrtsgesellschaft", "\xC3\xA4\xC3\xB6\xC3\xBC", "\xE2\x80\x94", "e\xCC\x81", "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E", "https://a.com/b?c=d", "\t", "\\*", "&amp;", "<b>" };
    static const char* const others[] = { "\xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7", "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D", "\xE0\xA4\xB9\xE0\xA4\xBF\xE0\xA4\xA8\xE0\xA5\x8D\xE0\xA4\xA6\xE0\xA5\x80" };
    const bool with_others = roll(4) == 0;
    const auto word = [&]() -> std::string { return with_others && roll(3) == 0 ? others[roll(IM_ARRAYSIZE(others))] : plain[roll(IM_ARRAYSIZE(plain))]; };
    const auto line = [&](int most) {
        std::string out;
        for (int i = roll(most) + 1; i > 0; i--) {
            switch (roll(14)) {
            case 0: out += "**" + word() + " " + word() + "**"; break;
            case 1: out += "*" + word() + "*"; break;
            case 2: out += "`" + word() + " " + word() + "`"; break;
            case 3: out += "~~" + word() + "~~"; break;
            case 4: out += "[" + word() + " " + word() + "](https://a.com/" + std::to_string(roll(9)) + ")"; break;
            case 5: out += "![" + word() + "](logo)"; break;
            default: out += word(); break;
            }
            out += roll(12) == 0 ? "  \n" : roll(5) ? " " : "";
        }
        return out;
    };
    std::string out;
    for (int blocks = roll(7) + 1; blocks > 0; blocks--) {
        switch (roll(8)) {
        case 0: out += std::string(roll(6) + 1, '#') + " " + line(6); break;
        case 1:
            out += "```cpp\n";
            for (int i = roll(5); i > 0; i--)
                out += std::string(roll(3) * 4, ' ') + line(12) + "\n";
            out += "```";
            break;
        case 2: {
            const int columns = roll(4) + 1, rows = roll(3) + 2;
            for (int row = 0; row < rows; row++) {
                for (int column = 0; column < columns; column++)
                    out += "|" + (row == 1 ? roll(2) ? std::string(":-:") : "---" : line(4));
                out += "|\n";
            }
            break;
        }
        case 3: case 4:
            for (int i = roll(5) + 1; i > 0; i--)
                out += std::string(roll(3) * 2, ' ') + (roll(2) ? "- " : roll(2) ? "1. " : "- [x] ") + line(12) + "\n";
            break;
        case 5: out += std::string(roll(2) + 1, '>') + " " + line(12); break;
        case 6: out += "---"; break;
        default: out += line(40); break;
        }
        out += roll(5) ? "\n\n" : "\n";
    }
    return out;
}

static void laying_out() {
    testing::t_app app(page);
    for (int n = 0; n < 40; n++) {
        const std::string all = any_text();
        width = 60.f + roll(500);
        app.use([&] {
            ui::right_to_left = from_the_right;
            style::set_scale(roll(3) ? 1.f : 1.5f);
        });
        growing = true;
        for (size_t at = roll((int)all.size()); at < all.size(); at += roll(12) + 1) {
            text = all.substr(0, at);
            app.frames();
        }
        growing = false;
        text = all;
        app.frames();
        for (int i = 0; i < 6; i++) { // and it's used, in any way
            app.use([] {
                input::add_mouse_pos(t_vec2((float)roll(800), (float)roll(600)));
                input::add_mouse_button(0, roll(2) == 0);
                input::add_wheel((float)(roll(5) - 2));
                const int key = roll(3) == 0 ? keys::tab : roll(2) ? keys::page_down : keys::home;
                input::add_key(key, true);
                input::add_key(key, false);
            });
            app.frames();
        }
        app.use([] { input::add_mouse_button(0, false); });
        app.frames();
    }
    if (!check(laid_out_wrong.empty(), "forty texts, bit by bit and in any width"))
        printf("%s\n", laid_out_wrong.c_str());
}

// using it

static std::string shown, clicked, typed;
static bool opens = true, still_comes = false;

static void answer() {
    window::begin("answer", t_vec2(0.f, 0.f), ui::size);
    widgets::text_box("Message", &typed);
    scroll_area::begin("all", core::available());
    if (const std::string_view link = widgets::markdown("Answer", shown, { .growing = still_comes, .opens_links = opens }); !link.empty())
        clicked = link;
    scroll_area::end();
    window::end();
}

struct t_answer : testing::t_app { // one with that text in it
    explicit t_answer(std::string text) : t_app(answer) {
        shown = std::move(text);
        clicked = typed = platform::opened_link = "";
        opens = true, still_comes = false;
        use([] { ui::right_to_left = from_the_right; });
        settle();
    }
    std::string selected() {
        std::string out;
        use([&] { out = widgets::selected_text(); });
        return out;
    }
    std::string copied() {
        press('C', { keys::control });
        std::string out;
        use([&] { out = platform::clipboard(); });
        return out;
    }
    t_vec2 in(const testing::t_what& what, float x, float y = 8.f) { // from the left and the top of it
        const accessibility::t_node* node = find(what);
        return node ? node->rect.Min + t_vec2(x, y) : t_vec2();
    }
    void drag_to(t_vec2 from, t_vec2 to, bool lets_go = true) {
        use([&] { input::add_mouse_pos(from); });
        frames(2);
        use([] { input::add_mouse_button(0, true); });
        frames(2);
        use([&] { input::add_mouse_pos(to); });
        frames(2);
        if (lets_go)
            use([] { input::add_mouse_button(0, false); });
        settle();
    }
};

static void links() {
    {
        t_answer app("See [the guide](https://example.com/guide \"All of it\") or [write](mailto:me@example.com).");
        app.click("the guide");
        check(clicked == "https://example.com/guide" && platform::opened_link == clicked, "a click opens a link and says which one");
        const accessibility::t_node* const link = app.find({ "the guide", e_role::link });
        check(link && link->help == "All of it\nhttps://example.com/guide", "it says where it goes");
        app.press(keys::tab);
        app.press(keys::tab);
        app.press(keys::enter);
        check(clicked == "mailto:me@example.com", "the keyboard opens one, too");
        opens = false;
        app.click("the guide");
        check(clicked == "https://example.com/guide" && platform::opened_link == "mailto:me@example.com", "the app can open them itself");
    }
    {
        std::string all = "[down](#the-end-of-it)\n\n";
        for (int i = 0; i < 60; i++)
            all += "Paragraph " + std::to_string(i) + "\n\n";
        t_answer app(all + "## The end of it!\n\n[up](#nowhere)");
        app.click("down");
        const accessibility::t_node* const heading = app.find({ "The end of it!", e_role::heading });
        check(heading && !(heading->state & accessibility::state_hidden) && platform::opened_link.empty(), "a link to a heading goes there");
        app.click("up");
        check(clicked == "#nowhere", "one to nowhere does nothing");
    }
    check(!platform::open_link("javascript:alert(1)") && !platform::open_link("file:///etc/passwd") && !platform::open_link("/etc/passwd") && !platform::open_link("https://") && !platform::open_link(""), "only the web and mail are opened");
    check(platform::open_link("HTTPS://example.com/a b\"\n?c=\xC3\xA4&d='e'#f") && platform::opened_link == "HTTPS://example.com/a%20b%22%0A?c=%C3%A4&d=%27e%27#f", "nothing in an address means anything on the way to the browser");
}

static void selecting() {
    const std::string all = "# Title\n\nSome words, and **more words** here.\n\n1. first\n2. second\n   - inner\n\n```cpp\nint x;\n\tint y;\n```\n\n| a | b |\n|---|---|\n| 1 | 2 |";
    t_answer app(all);
    const char* const words = "Some words, and more words here.";
    check(app.selected().empty(), "nothing is selected at first");
    app.click(app.in(words, 4.f), 0, 2);
    check(app.selected() == "Some" && app.copied() == "Some", "a double click selects a word, ctrl+c copies it");
    app.click(app.in(words, 4.f), 0, 3);
    check(app.selected() == words, "a triple click selects all of the text");
    app.wait(1.0); // or it's the fourth
    app.click(app.in(words, 1.f));
    check(app.selected().empty(), "a click selects nothing");
    app.use([] { input::add_key(keys::shift, true); });
    app.click(app.in(words, 500.f));
    app.use([] { input::add_key(keys::shift, false); });
    check(app.selected() == words, "a click with shift selects up to there");
    app.drag_to(app.in(words, 1.f), app.in("\xE2\x80\xA2 inner", 2000.f));
    check(app.selected() == std::string(words) + "\n\n1. first\n2. second\n   - inner", "over several blocks it's copied the way it's written");
    app.drag_to(app.in("1. first", 60.f), app.in("Title", 2.f));
    check(app.selected() == "Title\n\n" + std::string(words) + "\n\n1. first", "it can go backwards");
    app.press('A', { keys::control });
    check(app.selected() == "Title\n\n" + std::string(words) + "\n\n1. first\n2. second\n   - inner\n\nint x;\n\tint y;\n\na\tb\n1\t2", "ctrl+a selects all of it");

    app.click("Copy code");
    app.use([] { check(platform::clipboard() == "int x;\n\tint y;", "the button copies the code as it is"); });

    app.click(app.in(words, 4.f), 0, 2);
    shown += "\n\nThere's more.";
    app.settle();
    check(app.selected() == "Some", "what's selected stays when there's more text after it");
    shown.replace(shown.find("Some"), 4, "Many");
    app.settle();
    check(app.selected().empty(), "it doesn't when it's another text");
    app.click(app.in("Many words, and more words here.", 4.f), 0, 2);
    app.fill("Message", "typed");
    check(app.selected().empty(), "a click somewhere else ends it");
    app.press('A', { keys::control });
    check(app.selected().empty() && app.copied() == "typed", "ctrl+a and ctrl+c are for the text box that's typed into");

    std::string longer = "First words.\n\n";
    for (int i = 0; i < 80; i++)
        longer += "Paragraph " + std::to_string(i) + "\n\n";
    t_answer much(longer);
    much.drag_to(much.in("First words.", 1.f), t_vec2(200.f, 640.f), false);
    much.wait(1.0);
    much.use([] { input::add_mouse_button(0, false); });
    check(much.selected().size() > 700 && much.selected().starts_with("First words.\n\nParagraph 0\n\n"), "held under the window it scrolls and selects on");
}

static void described() {
    t_answer app("## Title\n\nText with `code`\nand [a link](https://a.com).\n\n- [x] done\n- [ ] to do\n- item\n\n| name | size |\n|---|---|\n| x | [12](https://b.com) |\n\n![a picture](nothing)");
    const accessibility::t_node* const title = app.find({ "Title", e_role::heading });
    check(title && title->position == 2, "a heading has its level");
    check(app.has("Text with code and a link.") && app.has({ "a link", e_role::link }), "a text is all of it, its links come after it");
    check(app.on("done") && !app.on("to do") && app.disabled("done"), "a task is a checkbox nobody can check");
    check(app.has("\xE2\x80\xA2 item"), "an item has its bullet");
    check(app.has({ "name, size", e_role::row }) && app.has({ "x, 12", e_role::row }) && app.has({ "12", e_role::link }), "a table has rows, and what's in them");
    check(app.has({ "a picture", e_role::link }), "a picture that isn't there is what it says and can be opened");
}

static void keyboard() { // tab goes through the links in the order they're read, also through the ones that don't show
    std::string all;
    for (int i = 0; i < 40; i++)
        all += "Text " + std::to_string(i) + " with [link " + std::to_string(i) + "](https://a.com/" + std::to_string(i) + ") in it.\n\nAnd another one.\n\n";
    t_answer app(all);
    app.press(keys::tab); // the text box
    std::string went;
    for (int i = 0; i < 40; i++) {
        app.press(keys::tab);
        app.press(keys::enter);
        went += clicked == "https://a.com/" + std::to_string(i) ? "" : " " + std::to_string(i) + ":" + clicked;
    }
    if (!check(went.empty(), "tab goes from link to link, further than what shows"))
        printf("%s\n", went.c_str());
    app.press(keys::home);
    app.press(keys::enter);
    check(clicked == "https://a.com/0", "home goes to the first one");
    app.press(keys::end);
    app.press(keys::enter);
    check(clicked == "https://a.com/39", "end to the last one");
    app.press(keys::page_up);
    app.press(keys::enter);
    const int at = atoi(clicked.c_str() + strlen("https://a.com/"));
    check(at > 20 && at < 39, "page up a page back");
}

static void in_a_popup() { // it's as large as what it says
    testing::t_app app([] {
        window::begin("window", t_vec2(0.f, 0.f), ui::size);
        if (widgets::button("Open"))
            menu::open("notes");
        if (menu::begin("notes")) {
            widgets::markdown("Notes", "- short\n- **longer** text");
            menu::end();
        }
        window::end();
    });
    app.use([] { ui::right_to_left = from_the_right; });
    app.click("Open");
    const accessibility::t_node* const item = app.find("\xE2\x80\xA2 longer text");
    check(item && item->rect.GetWidth() < 200.f && item->rect.GetWidth() > 60.f && !(item->state & accessibility::state_hidden), "a popup is as wide as the text in it");
}

static void other_fonts() {
    using namespace resources;
    const fonts::t_font usual = { font_data::poppins_regular, font_data::poppins_regular_size, 16.f }, wide = { font_data::jetbrains_mono, font_data::jetbrains_mono_size, 16.f };
    t_answer app("Some words, some **bold**, [and a link](https://a.com).");
    const float before = app.find("and a link")->rect.GetWidth();
    app.use([&] { fonts::add("default", wide); });
    app.settle();
    check(app.find("and a link")->rect.GetWidth() > before * 1.1f, "a font that's replaced shows at once");
    app.use([&] { fonts::add("default", usual); });
    app.settle();
    check(app.find("and a link")->rect.GetWidth() == before, "and the one before, too");
    app.use([] { style::themes::active.fonts.bold = { "a font of its own" }; });
    app.settle();
    const t_typeface* const made = fonts::styled(fonts::get("default"), 16.f, true, false);
    check(fonts::has("default##bold") && made == fonts::styled(fonts::get("default"), 16.f, true, false) && made->GetCharAdvance('m') > fonts::get("default")->GetCharAdvance('m'), "without a bold font it's the text's own one, thicker");
}

static void menu_of_the_app() {
    testing::t_app app([] {
        window::begin("window", t_vec2(0.f, 0.f), ui::size);
        widgets::markdown("Text", "Some words");
        if (menu::context("text")) {
            if (menu::item("Copy"))
                platform::set_clipboard(widgets::selected_text());
            menu::end();
        }
        window::end();
    });
    app.use([] { ui::right_to_left = from_the_right; });
    const t_vec2 at = app.find("Some words")->rect.Min + t_vec2(4.f, 8.f);
    app.click(at, 0, 2);
    app.click(at, 1);
    app.click("Copy");
    app.use([] { check(platform::clipboard() == "Some" && widgets::selected_text() == "Some", "a menu of the app can copy what's selected"); });
}

int main(int argc, char** argv) {
    from_the_right = argc > 1 && !strcmp(argv[1], "--from-the-right");
    if (!testing::start({ 800.f, 600.f }))
        return 1;
    reading();
    reading_on();
    laying_out();
    links();
    selecting();
    described();
    keyboard();
    in_a_popup();
    other_fonts();
    menu_of_the_app();
    return testing::finish();
}
