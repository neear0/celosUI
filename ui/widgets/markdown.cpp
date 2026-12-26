#include "../ui.h"
#include "../markdown/view.h"

// markdown(): reads the text (markdown/read.cpp), colors the code in it (code/read_code.cpp), says where all of it goes
// (markdown/document_layout.cpp) and shows it (markdown/view.cpp). all of that is kept, so a frame in which nothing changed only
// draws, and a text that got longer goes on where it was

using namespace celosia;

static std::string slug(std::string_view heading) { // what github calls it in a link
    std::string out;
    for (const char c : heading) {
        if (c >= 'A' && c <= 'Z')
            out += (char)(c + 32);
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || (unsigned char)c >= 0x80)
            out += c;
        else if (c == ' ')
            out += '-';
    }
    return out;
}

static void go_to(std::string_view heading, const markdown::t_document& document, const markdown::t_layout& all, t_vec2 pos) {
    for (int b = 0; b < (int)document.blocks.size(); b++) {
        const markdown::t_block& block = document.blocks[b];
        if (block.kind != markdown::e_block::heading || slug(std::string_view(document.text).substr(block.begin, block.end - block.begin)) != heading)
            continue;
        const markdown::t_box& box = all.boxes[b];
        core::show(core::surface()->id, t_rect(pos.x, pos.y + box.y, pos.x + all.width, pos.y + box.y + box.height));
        return;
    }
}

std::string_view celosia::widgets::markdown(const char* label, std::string_view text, const t_markdown_options& options) {
    const t_id id = core::id(label);
    markdown::t_view& view = markdown::view(id, markdown::e_shows::text);
    const int block = view.document.read(text, options.growing);
    markdown::changed(view, id, block);
    markdown::read_code(view, block);
    markdown::t_layout& all = view.layout();
    if (all.read != options.pictures.get || all.folder != options.pictures.folder) {
        all.read = options.pictures.get;
        all.folder = options.pictures.folder;
        all.changed(0);
    }
    all.update(view.document, whole(larger(core::room().x, core::font_size() * 4.f)), core::mirrored());
    const t_vec2 pos = whole(core::cursor());
    core::layout(t_vec2(core::measuring() ? all.used() : all.width, all.height()), 0.f);
    if (core::measuring())
        return {};

    core::push_id(label);
    accessibility::begin(id, accessibility::e_role::group, label);
    const int pressed = markdown::show(view, id, pos);
    accessibility::end();
    core::pop_id();
    markdown::menu(view, id);
    if (pressed < 0)
        return {};
    const std::string_view clicked = view.document.address(all.stops[pressed].link);
    if (!clicked.empty() && clicked[0] == '#')
        go_to(clicked.substr(1), view.document, all, pos);
    else if (!clicked.empty() && options.opens_links)
        platform::open_link(clicked);
    return clicked;
}

std::string celosia::widgets::selected_text() { return markdown::selected_text(); }
