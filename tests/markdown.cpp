#include <ui/testing/testing.h>
#include <ui/markdown/markdown.h>

// how a text that's written in markdown is read

using namespace celosia;
using namespace celosia::markdown;
using testing::check;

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

int main() {
    if (!testing::start({ 800.f, 600.f }))
        return 1;
    reading();
    reading_on();
    return testing::finish();
}
