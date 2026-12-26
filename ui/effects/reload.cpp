#include "source.h"

// compiles a shader again when its file was saved and swaps it in, so it can be worked on with the window open. debug
// builds only (CELOSUI_SHADER_RELOAD in CMakeLists.txt), with the compiler and the command the build used

#ifdef CELOSUI_SHADER_RELOAD
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#ifdef _WIN32
#define popen _popen
#define pclose _pclose
#endif

using t_file_time = std::filesystem::file_time_type;

struct t_watched {
    std::vector<std::string> files; // the shader's own first, then what it includes
    t_file_time compiled, seen;     // when they were last saved, as of the version that's drawn and the last look
};
static std::vector<t_watched> watched; // by t_shader::index

static t_file_time last_saved(const std::vector<std::string>& files) {
    t_file_time latest = (t_file_time::min)(); // in brackets, windows.h has a min macro
    for (const std::string& file : files) {
        std::error_code missing; // an editor may be replacing it right now
        const t_file_time saved = std::filesystem::last_write_time(file, missing);
        if (!missing)
            latest = larger(latest, saved);
    }
    return latest;
}

// what each shader's files said, by t_shader::index and t_shader::reloaded. the first one is what the program was built with. all of
// them stay, there may still be fills and names from them
static std::vector<std::vector<std::unique_ptr<const celosia::effects::t_source>>> versions;

static const celosia::effects::t_source& built(const celosia::effects::t_shader& shader) {
    versions.resize(celosia::effects::all().size());
    auto& of = versions[shader.index];
    if (of.empty()) {
        auto source = std::make_unique<celosia::effects::t_source>();
        source->parameters.assign(shader.parameters.begin(), shader.parameters.end());
        source->uses = shader.uses;
        source->usual = shader.make();
        of.push_back(std::move(source));
    }
    return *of[0];
}

static void write_parameters(const celosia::effects::t_fill& fill, float* out) { // t_fill::write of one that was changed
    using namespace celosia::effects;
    const t_source& source = *versions[fill.shader->index][fill.version];
    for (size_t i = 0; i < source.parameters.size(); i++) {
        const t_parameter& parameter = source.parameters[i];
        const void* const from = fill.look + parameter.at;
        float* const to = out + source.constants[i];
        if (source.constants[i] < 0)
            continue;
        if (parameter.type == parameter_color) {
            t_tint tint;
            memcpy(&tint, from, sizeof(tint));
            put(to, tint);
        }
        else if (parameter.type == parameter_bool)
            put(to, *(const unsigned char*)from != 0);
        else {
            memcpy(to, from, parameter.size());
            if (parameter.type == parameter_pixels)
                put(to, to_pixels(*to * celosia::style::scale));
        }
    }
}

const celosia::effects::t_fill& celosia::effects::converted(const t_fill& fill) {
    const t_source& was = *versions[fill.shader->index][fill.version], & now = *versions[fill.shader->index][fill.shader->reloaded];
    t_fill made = now.usual;
    for (const t_parameter& parameter : now.parameters)
        for (const t_parameter& other : was.parameters)
            if (other.type == parameter.type && !strcmp(other.name, parameter.name) && !other.same(fill.look + other.at, was.usual.look + other.at)) // the app wants another one than the default, whatever that is by now
                memcpy(made.look + parameter.at, fill.look + other.at, parameter.size());
    look_changed(made);
    made.file = fill.file, made.line = fill.line, made.known = fill.known;
    static t_fill out;
    return out = made;
}

static bool run(std::string command, std::string* printed) { // what the compiler prints, errors too
#ifdef _WIN32
    command = "\"" + command + " 2>&1\""; // cmd takes the outer quotes off
#else
    command += " 2>&1";
#endif
    FILE* pipe = popen(command.c_str(), "r");
    if (!pipe)
        return false;
    char part[512];
    while (fgets(part, sizeof(part), pipe))
        *printed += part;
    return pclose(pipe) == 0;
}

// "ERROR: /shaders/aurora.hlsl:12: 'foo' : unknown variable" or "C:\shaders\aurora.hlsl(12,14-16): error X3004: undeclared
// identifier 'foo'". false when the line is something else
static bool read_mistake(std::string_view line, std::string_view* path, int* number, std::string_view* text) {
    size_t at = line.npos, words = line.npos; // the number, and what's after it
    if (line.starts_with("ERROR: ")) {
        line.remove_prefix(7);
        for (size_t colon = line.find(':'); colon != line.npos && at == line.npos; colon = line.find(':', colon + 1)) // there may be one in the path too
            if (const size_t end = line.find_first_not_of("0123456789", colon + 1); end > colon + 1 && end != line.npos && line[end] == ':')
                at = colon + 1, words = end + 1;
    }
    else if (const size_t error = line.find("): error X"); error != line.npos) {
        at = line.rfind('(', error) + 1;
        words = line.find(':', error + 10) + 1;
    }
    if (at == line.npos || at == 0 || words == 0)
        return false;
    *path = line.substr(0, at - 1);
    *number = atoi(line.data() + at);
    *text = line.substr(words);
    while (!text->empty() && text->front() <= ' ') text->remove_prefix(1);
    while (!text->empty() && text->back() <= ' ') text->remove_suffix(1);
    return true;
}

static const std::string* own_file(const celosia::effects::t_shader& shader, std::string_view path) { // which of the shader's files that is, null when it's none
    const std::filesystem::path there = std::filesystem::path(path).lexically_normal();
    const std::vector<std::string>& files = watched[shader.index].files;
    if (!shader.make && there == std::filesystem::path(std::string(shader.reload->output) + ".hlsl").lexically_normal()) // a copy of it
        return &files[0];
    for (const bool all : { true, false }) // the compiler may write the path in another way
        for (const std::string& file : files)
            if (const std::filesystem::path own = std::filesystem::path(file).lexically_normal(); all ? own == there : own.filename() == there.filename())
                return &file;
    return nullptr;
}

static void find_mistake(const celosia::effects::t_shader& shader, const std::string& printed, celosia::effects::t_mistake& out) { // the first one, what comes after it is often only because of that
    for (std::string_view left = printed; !left.empty();) {
        const std::string_view line = left.substr(0, left.find('\n'));
        left.remove_prefix(smaller(line.size() + 1, left.size()));
        std::string_view path, text;
        int number = 0;
        if (!read_mistake(line, &path, &number, &text))
            continue;
        if (const std::string* const file = own_file(shader, path)) {
            out.file = *file;
            out.line = number;
            out.text = text;
            break;
        }
        if (out.text.empty()) // in what's put after the shader
            out.text = std::string(text) + " (after its end, something in it may not be closed)";
    }
    if (out.text.empty()) // the compiler isn't there, for example
        out.text = printed.substr(0, printed.find('\n'));
}

static std::string name_of(const std::string& path) { return path.substr(path.find_last_of("/\\") + 1); }

static void tell(celosia::effects::t_mistake mistake) { // in the app's first window, also when another one is being built
    using namespace celosia;
    std::ifstream file(mistake.file);
    std::string line;
    int last = 0;
    while (std::getline(file, line))
        last++;
    mistake.first = larger((mistake.line > 0 ? mistake.line : last) - 3, 1);
    file.clear();
    file.seekg(0);
    for (int i = 1; i < mistake.first + 7 && std::getline(file, line); i++)
        if (i >= mistake.first)
            mistake.code += line + "\n";
    std::erase_if(effects::mistakes, [&](const effects::t_mistake& other) { return other.shader == mistake.shader; });
    effects::mistakes.push_back(mistake);

    std::string text = name_of(mistake.file);
    if (mistake.line > 0)
        text += ", line " + std::to_string(mistake.line);
    text += "\n" + mistake.text;
    const ui::meanwhile there(nullptr);
    widgets::toast(text.c_str(), widgets::toast_error, FLT_MAX, mistake.shader->name);
}

static void tell_works(const celosia::effects::t_shader& shader, const std::string& picture) { // again, or not yet without a new picture
    using namespace celosia;
    const bool again = std::erase_if(effects::mistakes, [&](const effects::t_mistake& other) { return other.shader == &shader; }) > 0;
    const std::string name = name_of(shader.reload->files[0]);
    const ui::meanwhile there(nullptr);
    if (!picture.empty())
        widgets::toast((name + " doesn't show without a picture\nC++ can give it its \"" + picture + "\" after the next build, and the tools (F12) now").c_str(), widgets::toast_warning, 10.f, shader.name);
    else if (again)
        widgets::toast((name + " works again").c_str(), widgets::toast_success, 2.f, shader.name);
}

static bool compile(const celosia::effects::t_shader& shader) {
    using namespace celosia::effects;
    const std::string output = shader.reload->output;
    std::vector<std::string>& files = watched[shader.index].files;
    t_mistake mistake = { &shader, files[0] };
    auto source = std::make_unique<t_source>();
    if (shader.make) { // it may have other parameters by now
        const bool right = read_source(files[0], built(shader), source.get(), &mistake);
        files = source->files;
        watched[shader.index].compiled = watched[shader.index].seen = last_saved(files); // a file it didn't include before may be newer
        if (!right) {
            std::cerr << "[shaders] " << mistake.file << ", line " << mistake.line << ": " << mistake.text << std::endl;
            tell(mistake);
            return false;
        }
    }
    {
        std::ofstream code(output + ".hlsl", std::ios::binary);
        if (shader.make)
            code << source->main;
        else
            code << std::ifstream(files[0], std::ios::binary).rdbuf();
        if (!code)
            return false;
    }
    std::string command = shader.reload->command, printed;
    for (size_t at; (at = command.find("@output@")) != std::string::npos;)
        command.replace(at, 8, output);
    if (!run(command, &printed)) {
        std::cerr << "[shaders] " << shader.name << " doesn't compile, the last version that did stays:\n" << printed << std::flush;
        find_mistake(shader, printed, mistake);
        tell(mistake);
        return false;
    }
    std::ifstream file(output, std::ios::binary);
    const std::vector<char> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const int uses = shader.uses;
    if (shader.make)
        shader.uses = source->uses; // the renderer goes by it
    if (code.empty() || !celosia::platform::replace_shader(shader, code.data(), code.size())) {
        shader.uses = uses;
        return false;
    }
    std::string picture; // one it didn't have before
    if (shader.make) {
        auto& all = versions[shader.index];
        for (const t_parameter& parameter : source->parameters)
            if (parameter.type == parameter_image && std::none_of(shader.parameters.begin(), shader.parameters.end(), [&](const t_parameter& other) { return other.type == parameter_image && !strcmp(other.name, parameter.name); }))
                picture = parameter.name;
        shader.parameters = source->parameters;
        shader.reloaded = source->usual.version = (int)all.size();
        source->usual.write = write_parameters;
        look_changed(source->usual);
        all.push_back(std::move(source));
    }
    else
        shader.reloaded++;
    tell_works(shader, picture);
    return true;
}

void celosia::effects::reload_changed() {
    static std::chrono::steady_clock::time_point looked;
    const auto now = std::chrono::steady_clock::now();
    if (watched.empty()) { // the first frame, what's compiled in is up to date
        for (const t_shader* shader : all()) {
            t_watched& w = watched.emplace_back();
            if (shader->reload)
                w.files.assign(shader->reload->files, shader->reload->files + shader->reload->count);
            w.compiled = w.seen = last_saved(w.files);
        }
        looked = now;
    }
    static int devices = 0;
    if (devices != platform::devices_restored) { // it has the ones that are compiled in again
        devices = platform::devices_restored;
        for (const t_shader* shader : all())
            if (shader->reloaded) {
                watched[shader->index].compiled = (t_file_time::min)();
                shader->reloaded = 0;
                if (shader->make)
                    shader->parameters = built(*shader).parameters, shader->uses = built(*shader).uses;
            }
    }
    if (now - looked < std::chrono::milliseconds(200))
        return;
    looked = now;
    for (const t_shader* shader : all()) {
        if (!shader->reload)
            continue;
        t_watched& w = watched[shader->index];
        const t_file_time saved = last_saved(w.files);
        const bool settled = saved == w.seen; // the editor is done writing
        w.seen = saved;
        if (saved == w.compiled || !settled)
            continue;
        w.compiled = saved;
        if (compile(*shader)) {
            std::cerr << "[shaders] reloaded " << shader->name << std::endl;
            windows::each([] { ui::redraw(); windows::happened(); });
        }
    }
}
#else
void celosia::effects::reload_changed() {}
const celosia::effects::t_fill& celosia::effects::converted(const t_fill& fill) { return fill; }
#endif
