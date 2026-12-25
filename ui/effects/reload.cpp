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
        return false;
    }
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
