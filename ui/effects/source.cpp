#include "source.h"

#ifdef CELOSUI_SHADER_RELOAD
#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>

using namespace celosia;
using namespace celosia::effects;

static bool in_name(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }
static bool is_space(char c) { return c == ' ' || c == '\t'; }

static std::string_view trimmed(std::string_view text) {
    while (!text.empty() && is_space(text.front())) text.remove_prefix(1);
    while (!text.empty() && is_space(text.back())) text.remove_suffix(1);
    return text;
}

static bool take(std::string_view& text, std::string_view what) { // when it begins with it, after spaces
    std::string_view rest = text;
    while (!rest.empty() && is_space(rest.front())) rest.remove_prefix(1);
    if (!rest.starts_with(what))
        return false;
    text = rest.substr(what.size());
    return true;
}

static std::string_view take_name(std::string_view& text) {
    while (!text.empty() && is_space(text.front())) text.remove_prefix(1);
    size_t end = 0;
    while (end < text.size() && in_name(text[end])) end++;
    const std::string_view name = text.substr(0, end);
    text.remove_prefix(end);
    return name;
}

namespace {
    class t_numbers { // a default like 0.5, 1.0 / 3.0 or float2(0.5, -1)
    public:
        explicit t_numbers(std::string_view text) : left(text) {}
        bool read(float* out, int count);
    private:
        std::string_view left;
        bool wrong = false;
        double sum();
        double product();
        double one();
    };
}

double t_numbers::one() {
    if (take(left, "-"))
        return -one();
    if (take(left, "+"))
        return one();
    if (take(left, "(")) {
        const double out = sum();
        wrong |= !take(left, ")");
        return out;
    }
    left = trimmed(left);
    double out = 0.0;
    const auto [end, error] = std::from_chars(left.data(), left.data() + left.size(), out);
    left.remove_prefix(end - left.data());
    if (left.starts_with('f'))
        left.remove_prefix(1);
    wrong |= error != std::errc() || !std::isfinite(out) || (!left.empty() && in_name(left.front()));
    return out;
}

double t_numbers::product() {
    double out = one();
    while (!wrong)
        if (take(left, "*")) out *= one();
        else if (take(left, "/")) out /= one();
        else break;
    return out;
}

double t_numbers::sum() {
    double out = product();
    while (!wrong)
        if (take(left, "+")) out += product();
        else if (take(left, "-")) out -= product();
        else break;
    return out;
}

bool t_numbers::read(float* out, int count) {
    if (count > 1)
        wrong |= !take(left, count == 2 ? "float2" : "float4") || !take(left, "(");
    for (int i = 0; i < count && !wrong; i++) {
        wrong |= i > 0 && !take(left, ",");
        out[i] = (float)sum();
        wrong |= !std::isfinite(out[i]);
    }
    if (count > 1)
        wrong |= !take(left, ")");
    return !wrong && trimmed(left).empty();
}

static std::string without_comments(const std::string& code) {
    std::string out;
    for (size_t i = 0; i < code.size();) {
        if (code.compare(i, 2, "//") == 0)
            i = smaller(code.find('\n', i), code.size());
        else if (code.compare(i, 2, "/*") == 0) {
            const size_t end = code.find("*/", i + 2);
            i = end == code.npos ? code.size() : end + 2;
        }
        else
            out += code[i++];
    }
    return out;
}

static bool has(const std::string& code, std::string_view name, bool called) { // as a name of its own
    for (size_t at = code.find(name); at != code.npos; at = code.find(name, at + 1)) {
        size_t after = at + name.size();
        if ((at > 0 && (in_name(code[at - 1]) || code[at - 1] == '.')) || (after < code.size() && in_name(code[after])))
            continue;
        while (called && after < code.size() && is_space(code[after])) after++;
        if (!called || (after < code.size() && code[after] == '('))
            return true;
    }
    return false;
}

namespace {
    class t_reader {
    public:
        t_reader(const t_source& built, t_source& out, t_mistake& mistake) : built(built), out(out), mistake(mistake) {}
        bool read(const std::string& file);
    private:
        const t_source& built;
        t_source& out;
        t_mistake& mistake;
        std::string body;    // all of it without comments and parameters
        std::string fields;  // of the constants
        std::vector<std::string_view> pictures;
        int floats = sizeof(t_inputs) / sizeof(float), gaps = 0;
        size_t end = 0;      // of what's in t_fill::look
        bool ok = true;

        void wrong(const std::string& file, int line, const std::string& text);
        void read_file(const std::string& path);
        void read_include(const std::string& path, int number, std::string_view line);
        void read_parameter(const std::string& path, int number, std::string_view line);
        const char* keep(std::string_view text) { return out.texts.emplace_back(text).c_str(); }
        template<class T> bool add(std::string_view name, e_parameter type, std::string_view comment, const T& usual, bool known = true);
        void put_together();
    };
}

void t_reader::wrong(const std::string& file, int line, const std::string& text) { // the first one
    if (ok)
        mistake.file = file, mistake.line = line, mistake.text = text;
    ok = false;
}

// known: its default could be read. otherwise it stays the one of the build, false when that hasn't one
template<class T> bool t_reader::add(std::string_view name, e_parameter type, std::string_view comment, const T& usual, bool known) {
    t_parameter parameter = { keep(name), type, end, keep(comment) };
    const auto old = std::find_if(built.parameters.begin(), built.parameters.end(), [&](const t_parameter& other) { return other.type == type && other.name == name; });
    const bool is_new = old == built.parameters.end();
    if (is_new)
        end = (end + parameter.size() + 7) / 8 * 8;
    else
        parameter.at = old->at;
    out.parameters.push_back(parameter);
    out.constants.push_back(-1);
    if (end > t_fill::max_look)
        return false;
    if (known)
        memcpy(out.usual.look + parameter.at, &usual, sizeof(usual));
    return known || !is_new;
}

void t_reader::read_include(const std::string& path, int number, std::string_view line) {
    const size_t first = line.find_first_of("\"<"), last = line.find_first_of("\">", first + 1);
    if (first == line.npos || last == line.npos)
        return;
    namespace files = std::filesystem;
    const std::string_view name = line.substr(first + 1, last - first - 1);
    const files::path folder = files::path(out.files[0]).parent_path(), beside = files::path(path).parent_path();
    const files::path included = (folder / name).lexically_normal(), neighbor = (beside / name).lexically_normal();
    std::error_code error;
    if (neighbor != included && files::exists(neighbor, error)) // glslang looks there first and fxc doesn't
        wrong(path, number, "files are included from where the shader is, so this one is \"" + neighbor.lexically_relative(folder).generic_string() + "\"");
    // effect.hlsli has everything a shader could use, so what's in that one doesn't count
    if (included.filename() != "effect.hlsli" && files::exists(included, error) && std::find(out.files.begin(), out.files.end(), included.generic_string()) == out.files.end())
        out.files.push_back(included.generic_string());
}

void t_reader::read_parameter(const std::string& path, int number, std::string_view line) {
    static constexpr std::string_view taken[] = { "size", "mouse", "time", "rounding", "hovered", "held", "scale", "right_to_left", "from_edge", "image", "behind", "reach", "shader", "uses", "main", "files", "write",
        "floats", "images", "put_images", "parameters", "source_texture", "source_sampler", "behind_texture" };
    const size_t begins = smaller(line.find("//"), line.size());
    std::string_view code = trimmed(line.substr(0, begins)), comment = line.substr(smaller(begins + 2, line.size()));
    while (comment.starts_with(' ')) comment.remove_prefix(1);
    std::string_view left = code;
    take(left, "parameter");
    take(left, "(");
    const std::string_view type = take_name(left);
    bool readable = take(left, ",");
    const std::string name(take_name(left));
    readable &= take(left, ",") && left.ends_with(')') && !name.empty() && (name[0] < '0' || name[0] > '9');
    const std::string_view value = readable ? trimmed(left.substr(0, left.size() - 1)) : "";
    if (value.empty())
        return wrong(path, number, "can't read \"" + std::string(line) + "\", a parameter is parameter(type, name, default) on a line of its own");
    if (std::find(std::begin(taken), std::end(taken), name) != std::end(taken) || name.starts_with("effect_"))
        return wrong(path, number, name + " is something every shader has, the parameter needs another name");
    if (std::any_of(out.parameters.begin(), out.parameters.end(), [&](const t_parameter& other) { return other.name == name; }))
        return wrong(path, number, "there's a parameter called " + name + " already");

    const auto is_wrong = [&](const std::string& text) { wrong(path, number, name + " can't be \"" + std::string(value) + "\", " + text); };
    const auto needs_build = [&] { wrong(path, number, end > t_fill::max_look ? "there are too many parameters" : "the default of " + name + " isn't a number, that needs a build"); };
    if (type == "image") {
        if (value != "none")
            return is_wrong("a picture comes from c++. it's parameter(image, " + name + ", none)");
        const t_texture none = nullptr;
        if (!add(name, parameter_image, comment.empty() ? "what " + name + "() reads, nothing is drawn without one" : std::string(comment), none))
            return needs_build();
        pictures.push_back(out.parameters.back().name);
        return;
    }
    if (name == "outside" && type != "pixels")
        return wrong(path, number, "outside is how far past its shape the shader draws, so it's parameter(pixels, outside, " + std::string(value) + ")");
    if (name == "fps" && type != "float")
        return wrong(path, number, "fps is how often a second the shader moves, so it's parameter(float, fps, " + std::string(value) + ")");

    int count = 1;
    bool added = false;
    float v[4] = {};
    const char* shader_type = "float";
    if (type == "float" || type == "pixels") {
        const bool known = t_numbers(value).read(v, 1);
        added = add(name, type == "float" ? parameter_float : parameter_pixels, comment, v[0], known);
    }
    else if (type == "int") {
        const bool known = t_numbers(value).read(v, 1);
        added = add(name, parameter_int, comment, (int)v[0], known);
        shader_type = "int";
    }
    else if (type == "bool") {
        const bool known = value == "true" || value == "false" || t_numbers(value).read(v, 1);
        added = add(name, parameter_bool, comment, value == "true" || v[0] != 0.f, known);
        shader_type = "bool";
    }
    else if (type == "float2") {
        const bool known = t_numbers(value).read(v, count = 2);
        added = add(name, parameter_float2, comment, t_vec2(v[0], v[1]), known);
        shader_type = "float2";
    }
    else if (type == "float4") {
        const bool known = t_numbers(value).read(v, count = 4);
        added = add(name, parameter_float4, comment, t_vec4(v[0], v[1], v[2], v[3]), known);
        shader_type = "float4";
    }
    else if (type == "color") {
        const auto of_theme = std::find_if(std::begin(theme::all), std::end(theme::all), [&](const auto& color) { return value == color.name; });
        std::string_view rest = value;
        if (of_theme == std::end(theme::all) && (!take(rest, "float4") || !take(rest, "(")))
            return is_wrong("a color is float4(red, green, blue, alpha) or one of the theme's: accent, accent_end, background, panel or text, or own");
        const bool known = of_theme != std::end(theme::all) || t_numbers(value).read(v, 4);
        added = add(name, parameter_color, comment, of_theme != std::end(theme::all) ? t_tint(of_theme->color) : t_tint(t_vec4(v[0], v[1], v[2], v[3])), known);
        count = 4;
        shader_type = "float4";
    }
    else
        return wrong(path, number, name + " can't be a " + std::string(type) + ", the types are float, float2, float4, int, bool, color, pixels and image");
    if (!added)
        return needs_build();
    // where both compilers put it: a float2 on 8 bytes and a float4 on 16, with the gap written out
    for (; floats % count != 0; floats++)
        fields += " float effect_gap" + std::to_string(gaps++) + ";";
    out.constants.back() = floats;
    fields += " " + std::string(shader_type) + " " + name + ";";
    floats += count;
    if (floats > t_fill::max_floats)
        wrong(path, number, "there are too many parameters");
}

void t_reader::read_file(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    std::string code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (!file)
        wrong(path, 0, "it can't be read");
    std::erase(code, '\r');
    for (char& c : code) // as in the build, whose lists end at these
        c = c == '\\' ? '/' : c == '[' || c == ']' || c == ';' ? ' ' : c;
    std::string of_effect;
    int number = 0;
    for (std::string_view left = code; !left.empty();) {
        const std::string_view line = left.substr(0, left.find('\n'));
        left.remove_prefix(smaller(line.size() + 1, left.size()));
        number++;
        std::string_view rest = line;
        if (take(rest, "#") && take(rest, "include"))
            read_include(path, number, rest);
        rest = line;
        if (take(rest, "parameter") && take(rest, "("))
            read_parameter(path, number, line);
        else
            (of_effect += line) += '\n';
    }
    body += without_comments(of_effect);
}

void t_reader::put_together() {
    const bool time = has(body, "time", false), behind = has(body, "behind", true), image = has(body, "image", true);
    const auto of = [&](std::string_view name) { return std::any_of(out.parameters.begin(), out.parameters.end(), [&](const t_parameter& other) { return other.name == name; }); };
    out.uses = (time ? uses_time : 0) | (has(body, "mouse", false) ? uses_mouse : 0) | (behind ? uses_backdrop : 0);
    const std::string file = std::filesystem::path(out.files[0]).filename().string();
    out.main = "// generated from " + file + " by celosui_add_shader()\n#define EFFECT_MAIN\n#define EFFECT_PARAMETERS" + fields + "\n";
    if (of("outside"))
        out.main += "#define EFFECT_OUTSIDE\n";
    bool fits = true;
    if (image) {
        fits &= add("image", parameter_image, "what image() reads, nothing is drawn without one", (t_texture)nullptr);
        pictures.push_back("image");
    }
    if (behind) {
        out.main += "#define EFFECT_BEHIND\n";
        fits &= add("reach", parameter_pixels, "how far past its edges it looks with behind(), in pixels at scale 1. the less the cheaper", FLT_MAX);
    }
    if (time && !of("fps"))
        fits &= add("fps", parameter_float, "how often a second it moves, 0 is in every frame. a slow one looks the same with 30 and is cheaper", 0.f);
    out.main += "#include \"effect.hlsli\"\n";
    int slot = behind ? 2 : 1; // 0 is the draw's own, vulkan's set 1 has the constants
    for (const std::string_view name : pictures) {
        out.main += "effect_picture(" + std::string(name) + ", " + std::to_string(slot) + ", " + std::to_string(slot + 1) + ")\n";
        slot++;
    }
    out.main += "#include \"" + file + "\"\n#include \"effect_main.hlsli\"\n";
    out.uses |= pictures.empty() ? 0 : uses_image;
    if (!has(body, "effect_main", true))
        wrong(out.files[0], 1, "there's no float4 effect_main(float2 uv, float2 pixel) in it");
    else if (slot > 3)
        wrong(out.files[0], 1, "a shader can have two pictures, or one and behind()");
    else if (!fits)
        wrong(out.files[0], 1, "there are too many parameters");
}

bool t_reader::read(const std::string& file) {
    out.files = { std::filesystem::path(file).lexically_normal().generic_string() };
    out.usual = built.usual;
    for (const t_parameter& parameter : built.parameters)
        end = larger(end, (parameter.at + parameter.size() + 7) / 8 * 8);
    for (size_t i = 0; i < out.files.size(); i++)
        read_file(std::string(out.files[i]));
    put_together();
    out.usual.floats = (floats + 3) / 4 * 4;
    return ok;
}

bool celosia::effects::read_source(const std::string& file, const t_source& built, t_source* out, t_mistake* mistake) {
    return t_reader(built, *out, *mistake).read(file);
}
#endif
