#include "../ui.h"

// compiles a shader again when its file was saved and swaps it in, so it can be worked on with the window open. debug
// builds only (CELOSUI_SHADER_RELOAD in CMakeLists.txt), with the compiler and the command the build used

#ifdef CELOSUI_SHADER_RELOAD
#include <cstdio>
#include <filesystem>
#include <fstream>
#ifdef _WIN32
#define popen _popen
#define pclose _pclose
#endif

using t_file_time = std::filesystem::file_time_type;

struct t_watched {
    t_file_time compiled, seen; // when the files were last saved, as of the version that's drawn and the last look
};

static t_file_time last_saved(const celosia::effects::t_reload& reload) {
    t_file_time latest = (t_file_time::min)(); // in brackets, Windows.h has a min macro
    for (int i = 0; i < reload.count; i++) {
        std::error_code missing; // an editor may be replacing it right now
        const t_file_time saved = std::filesystem::last_write_time(reload.files[i], missing);
        if (!missing)
            latest = larger(latest, saved);
    }
    return latest;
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

static const char* own_file(const celosia::effects::t_reload& reload, std::string_view path) { // which of the shader's files that is, null when it's none
    const std::filesystem::path there = std::filesystem::path(path).lexically_normal();
    if (!reload.main && there == std::filesystem::path(std::string(reload.output) + ".hlsl").lexically_normal()) // a copy of it
        return reload.files[0];
    for (const bool all : { true, false }) // the compiler may write the path in another way
        for (int i = 0; i < reload.count; i++)
            if (const std::filesystem::path own = std::filesystem::path(reload.files[i]).lexically_normal(); all ? own == there : own.filename() == there.filename())
                return reload.files[i];
    return nullptr;
}

static celosia::effects::t_mistake find_mistake(const celosia::effects::t_shader& shader, const std::string& printed) { // the first one, what comes after it is often only because of that
    celosia::effects::t_mistake out = { &shader, shader.reload->files[0] };
    for (std::string_view left = printed; !left.empty();) {
        const std::string_view line = left.substr(0, left.find('\n'));
        left.remove_prefix(smaller(line.size() + 1, left.size()));
        std::string_view path, text;
        int number = 0;
        if (!read_mistake(line, &path, &number, &text))
            continue;
        if (const char* const file = own_file(*shader.reload, path)) {
            out.file = file;
            out.line = number;
            out.text = text;
            break;
        }
        if (out.text.empty()) // in what's put after the shader
            out.text = std::string(text) + " (after its end, something in it may not be closed)";
    }
    if (out.text.empty()) // the compiler isn't there, for example
        out.text = printed.substr(0, printed.find('\n'));
    std::ifstream file(out.file);
    std::string line;
    int last = 0;
    while (std::getline(file, line))
        last++;
    out.first = larger((out.line > 0 ? out.line : last) - 3, 1);
    file.clear();
    file.seekg(0);
    for (int i = 1; i < out.first + 7 && std::getline(file, line); i++)
        if (i >= out.first)
            out.code += line + "\n";
    return out;
}

static std::string name_of(const std::string& path) { return path.substr(path.find_last_of("/\\") + 1); }

static void tell(const celosia::effects::t_mistake& mistake) { // in the app's first window, also when another one is being built
    using namespace celosia;
    std::string text = name_of(mistake.file);
    if (mistake.line > 0)
        text += ", line " + std::to_string(mistake.line);
    text += "\n" + mistake.text;
    const ui::meanwhile there(nullptr);
    widgets::toast(text.c_str(), widgets::toast_error, FLT_MAX, mistake.shader->name);
}

static void forget(const celosia::effects::t_shader& shader) { // it's right again
    using namespace celosia;
    if (std::erase_if(effects::mistakes, [&](const effects::t_mistake& other) { return other.shader == &shader; }) == 0)
        return;
    const ui::meanwhile there(nullptr);
    widgets::toast((name_of(shader.reload->files[0]) + " works again").c_str(), widgets::toast_success, 2.f, shader.name);
}

static bool compile(const celosia::effects::t_shader& shader) {
    const celosia::effects::t_reload& reload = *shader.reload;
    const std::string output = reload.output;
    {
        std::ofstream source(output + ".hlsl", std::ios::binary);
        if (reload.main)
            source << reload.main; // the parameters are those this program was built with, whatever the build folder has by now
        else
            source << std::ifstream(reload.files[0], std::ios::binary).rdbuf();
        if (!source)
            return false;
    }
    std::string command = reload.command, printed;
    for (size_t at; (at = command.find("@output@")) != std::string::npos;)
        command.replace(at, 8, output);
    if (!run(command, &printed)) {
        std::cerr << "[shaders] " << shader.name << " doesn't compile, the last version that did stays:\n" << printed;
        if (reload.main)
            std::cerr << "(a new parameter, or the first image() or behind(), needs a build)\n";
        std::cerr << std::flush;
        std::erase_if(celosia::effects::mistakes, [&](const celosia::effects::t_mistake& other) { return other.shader == &shader; });
        celosia::effects::mistakes.push_back(find_mistake(shader, printed));
        tell(celosia::effects::mistakes.back());
        return false;
    }
    forget(shader);
    std::ifstream file(output, std::ios::binary);
    const std::vector<char> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    return !code.empty() && celosia::platform::replace_shader(shader, code.data(), code.size());
}

void celosia::effects::reload_changed() {
    static std::vector<t_watched> watched;
    static std::chrono::steady_clock::time_point looked;
    const auto now = std::chrono::steady_clock::now();
    if (watched.empty()) { // the first frame, what's compiled in is up to date
        for (const t_shader* shader : all()) {
            const t_file_time saved = shader->reload ? last_saved(*shader->reload) : (t_file_time::min)();
            watched.push_back({ saved, saved });
        }
        looked = now;
    }
    if (now - looked < std::chrono::milliseconds(200))
        return;
    static int devices = 0;
    if (devices != platform::devices_restored) { // it has the ones that are compiled in again
        devices = platform::devices_restored;
        for (const t_shader* shader : all())
            if (shader->reloaded)
                watched[shader->index].compiled = (t_file_time::min)();
    }
    looked = now;
    for (const t_shader* shader : all()) {
        if (!shader->reload)
            continue;
        t_watched& w = watched[shader->index];
        const t_file_time saved = last_saved(*shader->reload);
        const bool settled = saved == w.seen; // the editor is done writing
        w.seen = saved;
        if (saved == w.compiled || !settled)
            continue;
        w.compiled = saved;
        if (compile(*shader)) {
            shader->reloaded = true;
            if (shader->make)
                shader->uses |= uses_time | uses_mouse; // it may have started to, the window just doesn't go idle with it
            std::cerr << "[shaders] reloaded " << shader->name << std::endl;
            ui::redraw();
        }
    }
}
#else
void celosia::effects::reload_changed() {}
#endif
