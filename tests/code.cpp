#include <ui/testing/testing.h>
#include <ui/code/code.h>
#include <ui/code/patch.h>
#include <algorithm>
#include <cstring>
#include <random>

// code: what the reader takes its words for, and what it finds that changed between two texts. --from-the-right runs all of it in
// a ui from right to left

using namespace celosia;
using namespace celosia::code;
using testing::check;

static bool from_the_right = false;

// colors

static std::string says; // everything colors() was given, one after the other
static std::vector<std::pair<int, std::string>> samples; // with their languages

// marked: ~k int~ for each word that has a color. k: a keyword, t: a type, f: a function, s: a text, v: a value, c: a comment, x: special
static void colors(const char* name, std::string_view marked) {
    std::string text, got;
    bool in = false;
    for (size_t i = 0; i < marked.size(); i++)
        if (marked[i] != '~')
            text += marked[i];
        else if (in = !in; in)
            i += 2;
    std::vector<t_part> parts;
    const int language = find(name);
    if (language >= 0)
        read_all(text, language, 0, &parts);
    int at = 0;
    for (const t_part& part : parts) {
        got.append(text, at, part.begin - at).append("~").append(1, "?ktfsvcx"[(int)part.kind]).append(" ").append(text, part.begin, part.end - part.begin).append("~");
        at = part.end;
    }
    got.append(text, at);
    if (!check(got == marked, ("the colors of " + std::string(name)).c_str()))
        printf("---- it has to be\n%.*s\n---- it is\n%s\n----\n", (int)marked.size(), marked.data(), got.c_str());
    samples.push_back({ language, text });
}

static void languages() {
    colors("cpp",
           "~x #include~ ~s <vector>~\n"
           "~k static~ ~t int~ ~f add~(~k const~ ~t t_size~& a, ~t float~ b = ~v 1.5f~) { ~k return~ a.x + ~v 0x1F'FF~; } ~c // sum~\n"
           "~k auto~ s = ~s R\"x(a)b)x\"~ ~s \"\\n\\\"\"~, c = ~s '\\''~;\n"
           "~c /* one~\n"
           "~c two */~ ~k namespace~ ~t a~::~t b~ { ~k struct~ ~t t_new~ : ~t t_old~<~t int~> {}; }\n"
           "~x #define~ ~f LARGER~(a) \\\n"
           "\t((a) > ~v 0~)");
    colors("cs",
           "~k public~ ~t string~ ~t Name~ { ~k get~; ~k set~; } = $~s \"~~x {a}~~s  b\"~; ~c // c~\n"
           "[~t Serializable~] ~k record~ ~t Point~(~t int~ ~t X~); ~k var~ t = ~s @\"c:\\a\"\"b\"~;");
    colors("java",
           "~x @Override~ ~k public~ ~t List~<~t String~> ~f all~() { ~k return~ ~k new~ ~t ArrayList~<>(~v null~); } ~c /* c */~\n"
           "~t String~ s = ~s \"\"\"~\n"
           "~s   text~\n"
           "~s   \"\"\"~;");
    colors("js",
           "~k const~ f = ~k async~ (a) => ~s `x ~${a + ~v 1~}~s  y`~; ~c // c~\n"
           "~s /a\\/b[/]/g~.~f test~(s) && ~k new~ ~t Map~() ?? ~v undefined~\n"
           "~k return~ <~k div~ ~t className~=~s \"a\"~>{b} text</~k div~>;");
    colors("ts", "~k export~ ~k interface~ ~t A~<~t T~> { name?: ~t string~; of: ~t T~[] } ~k type~ ~t B~ = ~k keyof~ ~t A~;");
    colors("rs",
           "~x #[derive(Debug)]~ ~k pub~ ~k fn~ ~f f~<~x 'a~>(s: &~x 'a~ ~t str~) -> ~t Option~<~t u8~> { ~f println!~(~s \"{}\"~, ~s b'x'~); ~v None~ } ~c // c~\n"
           "~k let~ r = ~s r#\"a \"b\" c\"#~; ~c /* a /* b */ c */~ ~v 1_000u32~");
    colors("go",
           "~k func~ (s *Server) ~f Run~(n ~t int~) ~t error~ { ~k return~ fmt.~f Errorf~(~s `a~\n"
           "~s b`~, ~s 'x'~, ~v nil~) } ~c // c~");
    colors("ps1",
           "~k function~ ~f Get-It~([~t string~]~x $name~) { ~k if~ (~x $name~ ~k -eq~ ~s \"a ~~x $name~~s \"~) { ~f Write-Host~ ~s 'b'~ } } ~c # c~\n"
           "~c <# long~\n"
           "~c #>~ ~v $true~");
    colors("bat",
           "@~k echo~ ~k off~\n"
           "~c rem a~\n"
           "~k set~ name=~x %1~ & ~k if~ ~k exist~ ~s \"~~x %name%~~s \"~ ~k goto~ end\n"
           "~f :end~");
    colors("sql",
           "~k SELECT~ name, ~f count~(*) ~k FROM~ users ~k WHERE~ id = ~v 1~ ~k AND~ name <> ~s 'it''s'~ ~c -- c~\n"
           "~k CREATE~ ~k TABLE~ a (id ~t INTEGER~ ~k PRIMARY~ ~k KEY~, name ~t VARCHAR~(~v 20~) ~k DEFAULT~ ~v NULL~);");
    colors("json", "{ ~t \"name\"~: ~s \"a\\n\"~, ~t \"of\"~: [~v 1~, -~v 2.5e3~, ~v true~, ~v null~] }");
    colors("html",
           "~c <!-- c -->~<~k div~ ~t class~=~s \"a\"~ ~t hidden~>text ~v &amp;~ more</~k div~>\n"
           "<~k style~>~k a~:~k hover~ { ~t color~: ~v #fff~; }</~k style~><~k script~>~k let~ x = ~v 1~;</~k script~>\n"
           "~x {{ name }}~ ~x {% if a %}~");
    colors("xml", "~x <?xml version=\"1.0\"?>~<~k a:b~ ~t c~=~s \"d\"~/>~s <![CDATA[ x ]]>~");
    colors("css",
           "~k .a~ > ~k #b~:~k hover~, ~k a~[~k href~=~s \"x\"~] { ~t color~: ~v #ff0000~; ~t margin~: ~v 1.5em~ auto ~k !important~; } ~c /* c */~\n"
           "~k @media~ (~k min-width~: ~v 10px~) { :~k root~ { ~x --own~: ~f rgba~(~v 0~, ~v 0~, ~v 0~, ~v 0.5~); } }");
    colors("yaml",
           "~c # c~\n"
           "~t name~: value ~c # c~\n"
           "~t list~:\n"
           "  - ~t a~: ~v 1~\n"
           "    ~t b~: ~s \"x\"~\n"
           "  - ~x &one~ ~v true~\n"
           "~t text~: ~k |~\n"
           "  ~s as it is: 1~\n"
           "~t after~: ~v null~");
    colors("toml",
           "~k [part.name]~ ~c # c~\n"
           "~t key~ = ~s \"value\"~\n"
           "~t number~ = ~v 1.5~\n"
           "~t on~ = ~v true~");
    colors("php",
           "<~k p~>~x <?php~ ~k echo~ ~x $name~ . ~s \"a ~~x $name~~s  {~~x $b~~s ->c}\"~; ~c // c~\n"
           "~k function~ ~f f~(?~t int~ ~x $x~): ~t string~ { ~k return~ ~v null~; } ~x ?>~</~k p~>");
    colors("rb",
           "~k class~ ~t A~ < ~t B~; ~k def~ ~f go?~(x) = ~f puts~(~s \"a ~~x #{x + 1}~~s  b\"~) ~c # c~\n"
           "  ~x :name~, ~x @own~, ~s %w[a b]~, x == ~s /a.b/i~\n"
           "~k end~");
    colors("kt", "~k data~ ~k class~ ~t A~(~k val~ x: ~t Int~?) { ~k fun~ ~f f~() = ~s \"a ~~x $x~~s  ~~x ${x + 1}~~s \"~ } ~c // c~");
    colors("swift", "~x @State~ ~k private~ ~k var~ x: ~t Int~? = ~v nil~; ~k func~ ~f f~(_ a: ~t String~) -> ~t Bool~ { ~s \"a ~~x \\(x)~~s  b\"~ == a } ~c // c~");
    colors("dart", "~k final~ ~t List~<~t int~> a = [~v 1~]; ~t Widget~ ~f build~(~t BuildContext~ c) => ~t Text~(~s 'a ~~x $b~~s  ~~x ${c.d}~~s '~); ~c // c~");
    colors("scala", "~k case~ ~k class~ ~t A~(x: ~t Int~) ~k extends~ ~t B~ { ~k def~ ~f f~ = ~s s\"a ~~x $x~~s  ~~x ${x + 1}~~s \"~ } ~c // c~");
    colors("groovy", "~k def~ a = ~s \"x ~~x ${b}~~s \"~; ~t task~ ~f run~(type: ~t Copy~) { println ~s 'c'~ } ~c // c~");
    colors("lua",
           "~k local~ ~k function~ ~f f~(a, ...) ~k return~ a.b == ~v nil~ ~k and~ ~s [[x~\n"
           "~s y]]~ ~k end~ ~c -- c~\n"
           "~c --[[ long~\n"
           "~c ]]~ ~f print~(~s \"a\\n\"~)");
    colors("r", "f <- ~k function~(x, ...) { ~k if~ (is.~f null~(x)) ~v TRUE~ ~k else~ ~f paste~(~s \"a\"~, ~v 1L~) } ~c # c~");
    colors("jl", "~k function~ ~f f~(x::~t Int~)::~t Float64~ ~s \"a ~~x $x~~s  ~~x $(x + 1)~~s \"~ ~k end~ ~c # c~");
    colors("pl", "~k my~ ~x $x~ = shift; ~s s/a b/c/g~ ~k for~ %h; ~k print~ ~s \"a ~~x $x~~s \\n\"~ ~k if~ ~x @list~; ~c # c~");
    colors("hlsl", "~t float4~ ~f main~(~t float2~ uv : TEXCOORD0) : ~x SV_Target~ { ~k return~ tint.~f Sample~(s, uv) * ~v 0.5f~; } ~c // c~");
    colors("cmake",
           "~k if~(~k NOT~ WIN32) ~c # c~\n"
           "    ~f target_link_libraries~(app ~k PRIVATE~ ~x ${LIBS}~ ~s \"a\"~)\n"
           "~k endif~()");
    colors("make",
           "~t CC~ := gcc ~c # c~\n"
           "~f all~: ~x $(OBJ)~\n"
           "\t~x $(CC)~ ~t -o~ ~x $@~ ~x $^~");
    colors("dockerfile",
           "~k FROM~ alpine:3 ~k AS~ build\n"
           "~k RUN~ ~f apk~ add ~t --no-cache~ ~s \"~~x $NAME~~s \"~ && ~f echo~ a ~c # c~\n"
           "~k ENV~ ~x A~=~v 1~");
    colors("nginx", "~k server~ { listen ~v 80~; location / { return ~v 301~ https://~x $host~; } } ~c # c~");
    colors("tf", "~k resource~ ~s \"a\"~ ~s \"b\"~ { name = ~s \"~~x ${var.x}~~s -1\"~, on = ~v true~ } ~c # c~");
    colors("proto", "~k message~ ~t A~ { ~k repeated~ ~t string~ name = ~v 1~; } ~c // c~");
    colors("graphql", "~k query~ ~t Get~(~x $id~: ~t ID~!) { ~f user~(id: ~x $id~) { name } } ~c # c~");
    colors("zig", "~k const~ std = ~x @import~(~s \"std\"~); ~k pub~ ~k fn~ ~f f~(a: []~k const~ ~t u8~) !~t void~ { ~k return~ ~v null~; } ~c // c~");
    colors("sol", "~k contract~ ~t A~ { ~k mapping~(~t address~ => ~t uint256~) ~k public~ b; ~k function~ ~f f~() ~k external~ ~k view~ ~k returns~ (~t uint~) {} } ~c // c~");
    colors("hs",
           "main :: ~t IO~ ()\n"
           "main = ~k do~ { x <- f ~s \"a\"~ ~v 1~; return ~v Nothing~ } ~c -- c~\n"
           "~c {- long -}~");
    colors("ml", "~k let~ ~k rec~ f (x : ~t int~) = ~k match~ x ~k with~ | ~v 1~ -> ~s \"a\"~ | _ -> ~v None~ ~c (* c (* d *) *)~");
    colors("fs", "~k let~ f (x: ~t int~) = ~k async~ { ~k return~! ~t Some~ ~s \"a\"~ } ~c // c~");
    colors("ex",
           "~k defmodule~ ~t A~ ~k do~ ~k def~ ~f f~(x), ~k do~: ~s \"a ~~x #{x}~~s \"~ <> ~s 'b'~ ~c # c~\n"
           "  ~x @own~ ~x :name~\n"
           "~k end~");
    colors("erl",
           "-~f module~(a).\n"
           "~f f~(~t X~) ~k when~ ~t X~ > ~v 1~ -> {~v ok~, ~s \"a\"~, ~v $b~}; ~c % c~");
    colors("clj", "(~k defn~ ~f f~ [x] (~k let~ [a ~x :key~] (str ~s \"a\"~ ~v nil~ ~v 1.5~))) ~c ; c~");
    colors("lisp", "(~k define~ (f x) (~k if~ #~v t~ 'a ~s \"b\"~)) ~c ; c~");
    colors("vb",
           "~k Public~ ~k Function~ ~f F~(~k ByVal~ a ~k As~ ~t Integer~) ~k As~ ~t String~ ~c ' c~\n"
           "  ~k Return~ ~s \"a\"\"b\"~\n"
           "~k End~ ~k Function~");
    colors("pas", "~k function~ ~f F~(a: ~t Integer~): ~t string~; ~k begin~ Result := ~s 'it''s'~; ~k end~; ~c { c }~");
    colors("nim", "~k proc~ ~f f~(a: ~t int~): ~t string~ = echo ~s \"a\"~, ~s 'b'~, ~v nil~ ~c # c~");
    colors("nix", "{ pkgs, ... }: ~k let~ a = ~s \"x ~~x ${b}~~s \"~; ~k in~ ~k rec~ { c = [ ~v 1~ ]; } ~c # c~");
    colors("tex", "~k \\section~{A} $x^~v 2~$ ~k \\begin~{a} ~c % c~");
    colors("vim",
           "~k function~! ~f F~() ~k abort~ ~s \" c~\n"
           "  ~k let~ g:a = ~s 'b'~ | ~k if~ a:x == ~v 1~ | ~k endif~\n"
           "~k endfunction~");
    colors("asm",
           "~t main~: mov eax, ~v 0x1F~ ~c ; c~\n"
           "  ~k call~ printf");
    colors("matlab",
           "~k function~ y = ~f f~(x) ~c % c~\n"
           "  y = x' * [~v 1~, ~v 2~]; ~f disp~(~s 'a'~)\n"
           "~k end~");
    colors("f90",
           "~t integer~ :: a = ~v 1~ ~c ! c~\n"
           "~k if~ (a .eq. ~v 1~) ~k print~ *, ~s 'x'~");
    colors("sv", "~k module~ ~t a~(~k input~ ~t logic~ [~v 3~:~v 0~] b); ~k assign~ c = ~v 4'b0101~; ~k endmodule~ ~c // c~");
    colors("vhdl", "~k entity~ a ~k is~ ~k port~ (b : ~k in~ ~t std_logic~ := ~s '0'~); ~k end~; ~c -- c~");
    colors("ada", "~k procedure~ A ~k is~ X : ~t Integer~ := ~v 1~; ~k begin~ ~k null~; ~k end~ A; ~c -- c~");
    colors("d", "~k import~ std.stdio; ~t void~ ~f main~() { ~f writeln~(~s `a`~, ~s \"b\"~); } ~c /+ c /+ d +/~ +/");
    colors("coffee", "f = (x) -> ~s \"a ~~x #{x}~~s \"~ ~k if~ x ~k is~ ~v yes~ ~c # c~");
    colors("gd",
           "~k extends~ ~t Node~\n"
           "~x @export~ ~k var~ a: ~t int~ = ~v 1~ ~c # c~\n"
           "~k func~ ~f _ready~() -> ~t void~: ~f print~(~s \"a\"~, ~x $B~)");
    colors("awk", "~k BEGIN~ { FS = ~s \":\"~ } ~s /a/~ { ~k print~ ~x $1~, ~f length~(x) } ~c # c~");
    colors("prisma", "~k model~ ~t A~ { id ~t Int~ ~x @id~ name ~t String~? } ~c // c~");
    colors("mermaid",
           "~k graph~ ~v TD~\n"
           "  A[text] --> B ~c %% c~");
    colors("dot", "~k digraph~ a { b -> c [label=~s \"d\"~]; } ~c // c~");
    colors("md",
           "~k # Head *it*~\n"
           "Some ~t **bold**~ and ~s `code`~ [~f a~](~s b~)\n"
           "~c ```cpp~\n"
           "~t int~ x; ~c // c~\n"
           "~c ```~\n"
           "~x -~ one");
    colors("diff",
           "~c diff --git a/x b/x~\n"
           "~c --- a/x~\n"
           "~c +++ b/x~\n"
           "~x @@ -1,2 +1,2 @@~ f\n"
           "-old\n"
           "+new\n"
           " same");
    colors("sh",
           "~c #!/bin/sh~\n"
           "~k if~ [ -n ~s \"~~x $name~~s \"~ ]; ~k then~ ~f echo~ ~s 'a'~ | ~f grep~ ~t -v~ ~s \"x ~$(~f ls~ ~t -l~)~s  y\"~ > /tmp/a; ~k fi~ ~c # c~\n"
           "~f cat~ ~s <<END~\n"
           "~s a ~~x $name~\n"
           "~s END~\n"
           "~x name~=1 ~f make~ all");
    colors("console",
           "~c $ ~~f ls~ ~t -l~ ~s \"a\"~\n"
           "a file\n"
           "~c user@host:/a$ ~~f echo~ b");
    colors("pycon",
           "~c >>> ~x = ~v 1~\n"
           "~c >>> ~~f print~(~s \"a\"~)\n"
           "a");
    colors("py",
           "~x @cached~\n"
           "~k async~ ~k def~ ~f f~(~v self~, x: ~t int~ = ~v 1~) -> ~t str~:\n"
           "    ~s \"\"\"long~\n"
           "~s     text\"\"\"~\n"
           "    ~k return~ ~s f\"~~x {x!r:>5}~~s  y\"~ + ~s r'\\d'~ ~c # c~");
}

static void names() {
    const int cpp = find("cpp"), make = find("make");
    check(cpp >= 0 && find("C++") == cpp && find("src/main.cpp") == cpp && find("a\\b.HPP") == cpp && find("cpp title=\"a.py\"") == cpp && find("cpp,ignore") == cpp, "a language by its name, or by a file's");
    check(make >= 0 && make != cpp && find("Makefile") == make && find("/a/makefile") == make && find("a.mk") == make, "also a file without an ending");
    check(find("C:\\My project\\main window.cpp") == cpp && find("my files/Makefile") == make && find("main.cpp:12-40") == cpp && find("main.cpp (old)") == cpp && find("{.cpp .numberLines}") == cpp && find("{cpp}") == cpp &&
        find("title=\"a.cpp\"") == cpp && find("a.py \xE2\x86\x92 a.cpp") == cpp, "with whatever else is around it");
    check(find("") == -1 && find("nothing like it") == -1 && find("a.nope") == -1 && find(".") == -1 && find("cpp.") == -1 && find("{") == -1 && find("/") == -1 && find("C:\\nothing") == -1, "what isn't known has none");

    t_language own;
    own.names = "own cpp", own.keywords = "go", own.types = "place", own.comments = "--";
    const int added = add(own);
    std::vector<t_part> parts;
    read_all("go place 1 -- cpp", added, 100, &parts);
    check(find("a.own") == added && parts.size() == 4 && parts[0].kind == e_kind::keyword && parts[1].kind == e_kind::type && parts[2].kind == e_kind::value && parts[3].kind == e_kind::comment, "an app's own language");
    check(find("cpp") == added && find("cc") == cpp, "takes the names it has from ours");
    check(parts[0].begin == 100 && parts[3].begin == 111 && parts[3].end == 117, "and the parts are where they're said to be");
}

static void any_text() { // cut off anywhere, read as any other language or with some of its letters changed: it ends, and the parts are in order
    std::mt19937 random(1);
    std::string wrong;
    std::vector<t_part> parts;
    const int count = find("diff") + 1;
    const auto look = [&](std::string_view text, int language) {
        parts.clear();
        read_all(text, language, 0, &parts);
        int at = 0;
        for (const t_part& part : parts) {
            if (part.begin < at || part.end <= part.begin || part.end > (int)text.size() || part.kind == e_kind::plain || part.kind >= e_kind::count || text.substr(part.begin, part.end - part.begin).find('\n') != text.npos)
                wrong = std::to_string(language) + ": " + std::string(text);
            at = part.end;
        }
    };
    for (const auto& [language, text] : samples) {
        for (size_t size = 0; size < text.size(); size++)
            look(std::string_view(text).substr(0, size), language);
        for (int other = 0; other < count; other++)
            look(text, other);
        std::string changed = text;
        for (int i = 0; i < 200; i++) {
            const std::string& from = samples[random() % samples.size()].second;
            changed[random() % changed.size()] = from[random() % from.size()];
            look(changed, language);
        }
    }
    check(wrong.empty(), "every text comes to an end");
    if (!wrong.empty())
        printf("---- from language %s\n----\n", wrong.c_str());
}

static void line_after_line() { // the state at the end of a line is all that the next one has to know
    bool same = true, clean = true;
    for (const auto& [language, text] : samples) {
        std::vector<t_part> all, one;
        read_all(text, language, 0, &all);
        t_state state;
        for (size_t at = 0; at <= text.size(); ) {
            const size_t end = smaller(text.find('\n', at), text.size());
            read(std::string_view(text).substr(at, end - at), language, &state, (int)at, &one);
            at = end + 1;
        }
        same = same && std::equal(all.begin(), all.end(), one.begin(), one.end(), [](const t_part& a, const t_part& b) { return a.begin == b.begin && a.end == b.end && a.kind == b.kind; });
    }
    check(same, "line by line it's the same as all at once");
    for (const auto& [name, line] : std::initializer_list<std::pair<const char*, const char*>>{ { "cpp", "f(a[1], { \"b\", 'c' }); /* d */ // e" }, { "js", "`a ${b(`c ${d}`)}` + { a: { b } }" }, { "sh", "echo \"a $(b \"c\" $d) ${e}\" 'f' # g" }, { "html", "<a b=\"c\">d</a><!-- e --><script>let f = `${g}`;</script>" }, { "py", "f\"{a}\" + '''b''' # c" } }) {
        t_state state;
        std::vector<t_part> parts;
        if (const int language = find(name); language >= 0)
            read(line, language, &state, 0, &parts);
        clean = clean && state == t_state();
    }
    check(clean, "nothing of what ended on a line is left at its end");
}

// what changed

static std::string changes(std::string_view before, std::string_view after, bool growing) { // like a diff with all lines in it, and ~ around the words that changed
    t_compared compared;
    compare(before, after, &compared, growing);
    std::string out;
    std::vector<t_span> spans[2];
    int a = 0;
    const auto put = [&](char sign, bool of_after, int i) {
        const std::string_view text = of_after ? after : before, line = compared.line(text, of_after, i);
        const int begin = (int)(line.data() - text.data()), end = begin + (int)line.size();
        out += sign;
        int at = begin;
        for (const t_span& span : spans[of_after])
            if (sign != ' ' && span.begin >= begin && span.end <= end) {
                out.append(text, at, span.begin - at).append("~").append(text, span.begin, span.end - span.begin).append("~");
                at = span.end;
            }
        out.append(text, at, end - at).append("\n");
    };
    for (const t_change& change : compared.changes) {
        changed_words(before, after, compared, change, &spans[0], &spans[1]);
        for (; a < change.before; a++)
            put(' ', false, a);
        for (; a < change.before_end; a++)
            put('-', false, a);
        for (int b = change.after; b < change.after_end; b++)
            put('+', true, b);
    }
    for (; a < compared.until; a++)
        put(' ', false, a);
    return out;
}

static void changed(const char* what, std::string_view before, std::string_view after, std::string_view as, bool growing = false) {
    const std::string got = changes(before, after, growing);
    if (!check(got == as, what))
        printf("---- it has to be\n%.*s---- it is\n%s----\n", (int)as.size(), as.data(), got.c_str());
}

static void comparing() {
    changed("nothing changed", "a\nb\n", "a\nb\n", " a\n b\n");
    changed("nothing was there", "", "a\nb", "+a\n+b\n");
    changed("nothing is left", "a\nb", "", "-a\n-b\n");
    changed("no text at all", "", "", "");
    changed("another line end is no change", "a\r\nb\r\nc", "a\nb\nc\n", " a\n b\n c\n");
    changed("a line that's new, one that's gone and one that's another", "one\ntwo\nthree\nfour\nfive\n", "zero\none\ntwo\nfour\n5\n", "+zero\n one\n two\n-three\n four\n-five\n+5\n");
    changed("lines that are there more than once", "{\n\ta\n}\n{\n\tb\n}\n", "{\n\ta\n}\n{\n\tc\n}\n{\n\tb\n}\n", " {\n \ta\n }\n+{\n+\tc\n+}\n {\n \tb\n }\n");
    changed("what's far out stays together",
        "int a() {\n    return 1;\n}\n\nint c() {\n    return 1;\n}\n",
        "int a() {\n    return 1;\n}\n\nint b() {\n    return 1;\n}\n\nint c() {\n    return 1;\n}\n",
        " int a() {\n     return 1;\n }\n \n+int b() {\n+    return 1;\n+}\n+\n int c() {\n     return 1;\n }\n");
    changed("also at the end", "a {\n    1\n}\n", "a {\n    1\n}\n\nb {\n    1\n}\n", " a {\n     1\n }\n+\n+b {\n+    1\n+}\n");
    changed("a bracket between two parts that are new is nothing that stayed", "first one {\nsecond\nthird\n}\nfourth\nfifth\n", "all other {\nlines\nhere\n}\nand\nthere\n",
        "-first one {\n-second\n-third\n-}\n-fourth\n-fifth\n+all other {\n+lines\n+here\n+}\n+and\n+there\n");

    changed("the words that changed", "    int size = width(text);\n", "    float size = height(text);\n", "-    ~int~ size = ~width~(text);\n+    ~float~ size = ~height~(text);\n");
    changed("what's further in", "if (a)\n    run();\n", "if (b)\n        run();\n", "-if (~a~)\n-    run();\n+if (~b~)\n+    ~    ~run();\n");
    changed("what was put around it", "draw(rect);\n", "if (shown) draw(rect, 1.f);\n", "-draw(rect);\n+~if (shown)~ draw(rect~, 1.f~);\n");
    changed("signs between two words that changed go with them", "a.first.second(value, number)\n", "a.one.two(value, number)\n", "-a.~first.second~(value, number)\n+a.~one.two~(value, number)\n");
    changed("a line that's another one has no words that changed", "return the_first(one);\n", "auto x = 5;\n", "-return the_first(one);\n+auto x = 5;\n");
    changed("each line has the one it was", "int first = 1;\nint second = 2;\n", "int zero = 0;\nint first = 10;\nint second = 20;\n", "-int first = ~1~;\n-int second = ~2~;\n+int zero = 0;\n+int first = ~10~;\n+int second = ~20~;\n");
}

static void growing_text() {
    const std::string_view before = "one\ntwo\nthree\nfour\nfive\n";
    changed("nothing of it is there yet", before, "", "", true);
    changed("what isn't written yet isn't gone", before, "one\ntwo\n", " one\n two\n", true);
    changed("a line that could still be the next one doesn't show", before, "one\ntwo\nthr", " one\n two\n", true);
    changed("nor when a few are missing before it", before, "one\ntwo\nnew\nthr", " one\n two\n+new\n", true);
    changed("one that can't be does", before, "one\ntwo\nthrow", " one\n two\n+throw\n", true);
    changed("what's gone shows once something after it is there", before, "one\nfour\n", " one\n-two\n-three\n four\n", true);
    changed("and a line that was changed", "one\nint a = first(1);\nint b;\n", "one\nint a = second(1);\nint b;\n", " one\n-int a = ~first~(1);\n+int a = ~second~(1);\n int b;\n", true);
    std::string all = "x0\n";
    for (int i = 1; i < 60; i++)
        all += "x" + std::to_string(i) + "\n";
    changed("a line from far down alone doesn't take out all that's before it", all, "x0\nx50\n", " x0\n+x50\n", true);

    // letter by letter, nothing far before its end changes anymore
    const std::string_view old_text = "#include <a>\n\nint one() {\n    return 1;\n}\n\nint two(int a) {\n    if (a)\n        return 2;\n    return 0;\n}\n\nint three() {\n    return 3;\n}\n",
        new_text = "#include <a>\n#include <b>\n\nint one() {\n    return 1;\n}\n\nint two(int a, int b) {\n    if (a && b)\n        return 2;\n    return 0;\n}\n\nint four() {\n    return 4;\n}\n\nint three() {\n    return 3;\n}\n";
    std::string last;
    int jumps = 0;
    for (size_t size = 0; size <= new_text.size(); size++) {
        const std::string now = changes(old_text, new_text.substr(0, size), true);
        size_t same = 0;
        while (same < last.size() && same < now.size() && last[same] == now[same])
            same++;
        jumps += std::count(last.begin() + same, last.end(), '\n') > 5;
        last = now;
    }
    check(jumps == 0, "a text that's written letter by letter only changes at its end");
    check(last == changes(old_text, new_text, false), "and ends as the same as all at once");
}

static void any_two_texts() {
    std::mt19937 random(1);
    const char* const lines[] = { "", "}", "    }", "int a;", "    int a;", "    int b = 1;", "return a;", "    return a + b;", "// one", "// two", "one two three", "four" };
    std::string wrong;
    for (int n = 0; n < 3000 && wrong.empty(); n++) {
        std::vector<const char*> a, b;
        for (int i = random() % 30; i > 0; i--)
            a.push_back(lines[random() % std::size(lines)]);
        b = a;
        for (int i = random() % 12; i > 0; i--)
            if (const size_t at = random() % (b.size() + 1); at == b.size() || random() % 2)
                b.insert(b.begin() + at, lines[random() % std::size(lines)]);
            else
                b.erase(b.begin() + at);
        std::string before, after, as_before, as_after;
        for (const char* line : a)
            before += std::string(line) + "\n";
        for (const char* line : b)
            after += std::string(line) + "\n";
        const std::string diff = changes(before, after, false);
        for (std::string_view all = diff; !all.empty(); ) { // what's in it has to be the two texts
            const size_t end = all.find('\n') + 1;
            std::string line(all.substr(1, end - 1));
            std::erase(line, '~');
            if (all[0] != '+')
                as_before += line;
            if (all[0] != '-')
                as_after += line;
            all.remove_prefix(end);
        }
        if (as_before != before || as_after != after)
            wrong = before + "----\n" + after;
        const std::string part = changes(before, std::string_view(after).substr(0, random() % (after.size() + 1)), true);
        if (std::count(part.begin(), part.end(), '\n') > (int)(a.size() + b.size()))
            wrong = before + "----\n" + after;
    }
    check(wrong.empty(), "any two texts can be put together from what changed");
    if (!wrong.empty())
        printf("---- from\n%s----\n", wrong.c_str());
}

// patches

static std::string parts_of(const std::vector<t_patched>& files, int count) { // its files, with the numbers of their lines
    std::string out;
    for (int i = 0; i < count; i++) {
        const t_patched& file = files[i];
        const char* const what[] = { "", " (new)", " (gone)", " (binary)" };
        out += (file.name_before.empty() ? "" : file.name_before + " > ") + file.name + what[file.what] + "\n";
        size_t change = 0;
        for (size_t p = 0; p < file.parts.size(); p++) {
            const t_patched::t_from from = file.parts[p];
            const int end[] = { p + 1 < file.parts.size() ? file.parts[p + 1].before : file.compared.lines(false), p + 1 < file.parts.size() ? file.parts[p + 1].after : file.compared.lines(true) };
            out += "@\n";
            const auto put = [&](char sign, int line) {
                const bool of_after = sign != '-';
                const int number = of_after ? from.number_after + line - from.after : from.number_before + line - from.before;
                out += ((of_after ? from.number_after : from.number_before) > 0 ? std::to_string(number) : "?") + sign + std::string(file.compared.line(of_after ? file.after : file.before, of_after, line)) + "\n";
            };
            int before = from.before, after = from.after;
            while (before < end[0] || after < end[1]) {
                const t_change none = { end[0], end[0], end[1], end[1] }, next = change < file.compared.changes.size() && file.compared.changes[change].before_end <= end[0] && file.compared.changes[change].after_end <= end[1] ? file.compared.changes[change++] : none;
                for (; before < next.before; before++)
                    put(' ', after++);
                for (; before < next.before_end; before++)
                    put('-', before);
                for (; after < next.after_end; after++)
                    put('+', after);
            }
        }
    }
    return out;
}

static void taken_apart(const char* what, std::string_view patch, std::string_view as) {
    static std::vector<t_patched> files; // the same ones each time, what's left of the last one must not show
    const std::string got = parts_of(files, read_patch(patch, &files));
    if (!check(got == as, what))
        printf("---- it has to be\n%.*s---- it is\n%s----\n", (int)as.size(), as.data(), got.c_str());
}

static void patches() {
    taken_apart("a commit with two files",
        "commit 1234\nAuthor: somebody\n\n    what it does\n    --- and more of it\n\ndiff --git a/ui/one.cpp b/ui/one.cpp\nindex 12..34 100644\n--- a/ui/one.cpp\n+++ b/ui/one.cpp\n@@ -8,3 +8,4 @@ int main() {\n one\n-two\n+2\n+3\n three\n@@ -20 +21 @@\n-a\n+b\n"
        "diff --git a/two b/two\nindex 12..34 100644\n--- a/two\n+++ b/two\n@@ -1,2 +1,1 @@\n x\n-y\n",
        "ui/one.cpp\n@\n8 one\n9-two\n9+2\n10+3\n11 three\n@\n20-a\n21+b\ntwo\n@\n1 x\n2-y\n");
    taken_apart("new, gone, renamed and binary files",
        "diff --git a/new.txt b/new.txt\nnew file mode 100644\nindex 000..123\n--- /dev/null\n+++ b/new.txt\n@@ -0,0 +1,2 @@\n+a\n+b\n\\ No newline at end of file\n"
        "diff --git a/gone.txt b/gone.txt\ndeleted file mode 100644\n--- a/gone.txt\n+++ /dev/null\n@@ -1 +0,0 @@\n-a\n"
        "diff --git a/old name b/new name\nsimilarity index 100%\nrename from old name\nrename to new name\n"
        "diff --git a/a picture.png b/a picture.png\nBinary files a/a picture.png and b/a picture.png differ\n",
        "new.txt (new)\n@\n1+a\n2+b\ngone.txt (gone)\n@\n1-a\nold name > new name\na picture.png (binary)\n");
    taken_apart("names in quotes, and with dates after them",
        "diff --git \"a/\\303\\244 \\\"b\\\".txt\" \"b/\\303\\244 \\\"b\\\".txt\"\n--- \"a/\\303\\244 \\\"b\\\".txt\"\n+++ \"b/\\303\\244 \\\"b\\\".txt\"\n@@ -1 +1 @@\n-a\n+b\n"
        "--- old/x.c\t2026-01-01 10:00:00 +0100\n+++ new/x.c\t2026-01-02 10:00:00 +0100\n@@ -1 +1 @@\n-a\n+b\n",
        "\xC3\xA4 \"b\".txt\n@\n1-a\n1+b\nold/x.c > new/x.c\n@\n1-a\n1+b\n");
    taken_apart("lines that look like the start of something else",
        "--- a/x.sql\n+++ b/x.sql\n@@ -1,3 +1,3 @@\n--- a comment\n+++ b\n \n@@ no part\n", "x.sql\n@\n1--- a comment\n1+++ b\n2 \n@\n");
    taken_apart("windows' line ends, and an empty line without its space", "--- a/x\r\n+++ b/x\r\n@@ -1,3 +1,3 @@\r\n a\r\n\r\n-b\r\n+c\r\n", "x\n@\n1 a\n2 \n3-b\n3+c\n");
    taken_apart("numbers that are wrong, or not there at all",
        "--- a/x\n+++ b/x\n@@ -5,1 +5,1 @@\n a\n-b\n+c\n d\n@@ ... @@\n e\n+f\n--- a/y\n+++ b/y\n@@ -1,9 +1,9 @@\n-a\n+b\ndiff --git a/z b/z\n@@ -1 +1 @@\n-a\n+b\n",
        "x\n@\n5 a\n6-b\n6+c\n7 d\n@\n? e\n?+f\ny\n@\n1-a\n1+b\nz\n@\n1-a\n1+b\n");
    taken_apart("a part alone", "@@ -3,2 +3,2 @@\n a\n-b\n+c\n", "\n@\n3 a\n4-b\n4+c\n");
    taken_apart("no patch at all", "Hello\n+ there\n", "");

    // cut off anywhere and with letters changed it still comes to an end, with lines that are in it
    const std::string all = "commit 1\n\ndiff --git a/one b/one\nindex 1..2\n--- a/one\n+++ b/one\n@@ -8,3 +8,4 @@ x\n one\n-two\n+2\n+3\n three\n@@ -20 +21 @@\n-a\n+b\ndiff --git \"a/\\303\\244\" \"b/\\303\\244\"\nrename from \"\\303\"\nBinary files a b\n--- a/x\t1\n+++ /dev/null\n@@ -1,2 +0,0 @@\n-a\n-b\n\\ No\n";
    std::mt19937 random(1);
    std::vector<t_patched> files;
    bool right = true;
    for (int n = 0; n < 4000; n++) {
        std::string text = all.substr(0, n % (all.size() + 1));
        for (int i = n < (int)all.size() ? 0 : 6; i > 0 && !text.empty(); i--)
            text[random() % text.size()] = all[random() % all.size()];
        const int count = read_patch(text, &files);
        right = right && count <= (int)files.size();
        for (int i = 0; i < count; i++) {
            const t_compared& compared = files[i].compared;
            right = right && compared.before.back() == (int)files[i].before.size() && compared.after.back() == (int)files[i].after.size() && compared.until == compared.lines(false);
            for (const t_change& change : compared.changes)
                right = right && change.before <= change.before_end && change.before_end <= compared.lines(false) && change.after <= change.after_end && change.after_end <= compared.lines(true);
        }
    }
    check(right, "any text can be taken for a patch");
}

int main(int argc, char** argv) {
    from_the_right = argc > 1 && !strcmp(argv[1], "--from-the-right");
    if (!testing::start({ 800.f, 600.f }))
        return 1;
    languages();
    any_text();
    line_after_line();
    names();
    comparing();
    growing_text();
    any_two_texts();
    patches();
    return testing::finish();
}
