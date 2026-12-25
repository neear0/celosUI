#include "inspect.h"
#include <algorithm>
#ifdef _WIN32
#include <Windows.h>
#include <dbghelp.h> // after it
#include <mutex>
#elif __has_include(<execinfo.h>)
#include <dlfcn.h>
#include <execinfo.h>
#include <filesystem>
#include <link.h>
#endif

// where in the code something was called from. windows' own dbghelp.dll knows that from the .pdb next to a debug build, on linux
// it's llvm-symbolizer or addr2line, one of which comes with every compiler

using celosia::tools::t_code_place;

static constexpr int deepest = 128;

#ifdef _WIN32
std::vector<void*> celosia::tools::call_stack() {
    void* found[deepest];
    return std::vector<void*>(found, found + CaptureStackBackTrace(0, deepest, found, nullptr)); // with { } it would be a list of the two
}

static std::wstring utf16(const std::string& text) {
    std::wstring out((size_t)larger(MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0) - 1, 0), 0);
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, out.data(), (int)out.size());
    return out;
}

static std::string utf8(const wchar_t* text) {
    std::string out((size_t)larger(WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr) - 1, 0), 0);
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), (int)out.size(), nullptr, nullptr);
    return out;
}

static std::string in_quotes(const std::string& text) { return '"' + text + '"'; }

static std::string editor() {
    wchar_t command[1024] = {};
    return (int)GetEnvironmentVariableW(L"CELOSUI_EDITOR", command, count(command)) < count(command) ? utf8(command) : "";
}

static void run(const std::string& command) { // it can be one of the .cmd files, only the prompt runs these
    std::wstring line = L"cmd.exe /s /c \"" + utf16(command) + L"\"";
    STARTUPINFOW start = { sizeof(start) };
    PROCESS_INFORMATION begun = {};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &start, &begun))
        return;
    CloseHandle(begun.hThread);
    CloseHandle(begun.hProcess);
}

static std::vector<t_code_place> look_up(const std::vector<void*>& stack) {
    static const HMODULE library = LoadLibraryW(L"dbghelp.dll");
#define FROM_LIBRARY(name) const auto name = library ? (decltype(&::name))(void*)GetProcAddress(library, #name) : nullptr
    FROM_LIBRARY(SymSetOptions);
    FROM_LIBRARY(SymInitializeW);
    FROM_LIBRARY(SymGetLineFromAddrW64);
    FROM_LIBRARY(SymFromAddrW);
#undef FROM_LIBRARY
    if (!SymSetOptions || !SymInitializeW || !SymGetLineFromAddrW64 || !SymFromAddrW)
        return {};
    static std::mutex one_at_a_time; // it asks for that
    const std::lock_guard lock(one_at_a_time);
    const HANDLE process = GetCurrentProcess();
    static const bool begun = [&] {
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_LOAD_LINES | SYMOPT_DEFERRED_LOADS);
        return SymInitializeW(process, nullptr, TRUE) != 0;
    }();
    std::vector<t_code_place> out;
    for (const void* const address : stack) {
        const DWORD64 at = (DWORD64)address - 1; // it's where the call goes back to, which can be the next line already
        IMAGEHLP_LINEW64 line = { sizeof(line) };
        DWORD past = 0;
        if (!begun || !SymGetLineFromAddrW64(process, at, &past, &line))
            continue;
        alignas(SYMBOL_INFOW) unsigned char memory[sizeof(SYMBOL_INFOW) + 512 * sizeof(wchar_t)] = {};
        SYMBOL_INFOW* const symbol = (SYMBOL_INFOW*)memory;
        symbol->SizeOfStruct = sizeof(*symbol);
        symbol->MaxNameLen = 512;
        DWORD64 into = 0;
        out.push_back({ utf8(line.FileName), (int)line.LineNumber, SymFromAddrW(process, at, &into, symbol) ? utf8(symbol->Name) : "" });
    }
    return out;
}
#elif __has_include(<execinfo.h>)
std::vector<void*> celosia::tools::call_stack() {
    void* found[deepest];
    return std::vector<void*>(found, found + backtrace(found, deepest)); // with { } it would be a list of the two
}

static std::string editor() {
    const char* const command = getenv("CELOSUI_EDITOR");
    return command ? command : "";
}

static void run(const std::string& command) { [[maybe_unused]] const int begun = system(("(" + command + ") </dev/null >/dev/null 2>&1 &").c_str()); }

static std::string in_quotes(const std::string& text) { // for the shell
    std::string out = "'";
    for (const char c : text)
        out += c == '\'' ? std::string("'\\''") : std::string(1, c);
    return out + "'";
}

static std::vector<t_code_place> look_up(const std::vector<void*>& stack) {
    std::vector<t_code_place> out;
    static const int own = 0;
    Dl_info program;
    if (!dladdr(&own, &program))
        return out;
    // where the program begins in memory, when it isn't always at the same place. the libraries it uses aren't of the app
    const size_t begin = ((const ElfW(Ehdr)*)program.dli_fbase)->e_type == ET_EXEC ? 0 : (size_t)program.dli_fbase;
    std::string addresses;
    for (const void* const address : stack)
        if (Dl_info in; dladdr(address, &in) && in.dli_fbase == program.dli_fbase) {
            char text[32];
            snprintf(text, sizeof(text), " 0x%zx", (size_t)address - 1 - begin); // it's where the call goes back to, which can be the next line already
            addresses += text;
        }
    if (addresses.empty())
        return out;
    std::error_code error;
    std::string file = std::filesystem::read_symlink("/proc/self/exe", error).string(); // the name it was started by can be from another folder
    if (program.dli_fname && (error || program.dli_fname[0] == '/')) // it can be one of the app's .so files, too
        file = program.dli_fname;
    const std::string which = in_quotes(file) + addresses;
    FILE* const pipe = popen(("(llvm-symbolizer --output-style=GNU -a -C -i -f --obj=" + which + " || addr2line -Cfiae " + which + ") </dev/null 2>/dev/null").c_str(), "r");
    if (!pipe)
        return out;
    std::string line, function;
    bool named = false;
    for (int c; (c = fgetc(pipe)) != EOF;) {
        if (c != '\n') {
            line += (char)c;
            continue;
        }
        // the address, and then the function and the place for each one that's inlined there
        if (!named && line.starts_with("0x"))
            ;
        else if (!named)
            function = line, named = true;
        else {
            named = false;
            if (const size_t colon = line.rfind(':'); colon != line.npos && atoi(line.c_str() + colon + 1) > 0)
                out.push_back({ std::filesystem::path(line.substr(0, colon)).lexically_normal().string(), atoi(line.c_str() + colon + 1), function });
        }
        line.clear();
    }
    pclose(pipe);
    return out;
}
#else
std::vector<void*> celosia::tools::call_stack() { return {}; }
static std::string editor() { return ""; }
static void run(const std::string&) {}
static std::string in_quotes(const std::string& text) { return text; }
static std::vector<t_code_place> look_up(const std::vector<void*>&) { return {}; }
#endif

// "void app::page<int>(int)::{lambda(auto&)#1}::operator()<int>(int&) const" is in app::page
static std::string short_name(std::string name) {
    for (const std::string_view nobody : { "(anonymous namespace)::", "`anonymous namespace'::", "`anonymous-namespace'::" })
        for (size_t at; (at = name.find(nobody)) != name.npos;)
            name.erase(at, nobody.size());
    std::string out;
    int depth = 0;
    for (size_t i = 0; i < name.size(); i++) {
        const std::string_view left = std::string_view(name).substr(i);
        const auto lambda = [&](std::string_view how) { return left.starts_with(how); };
        if (depth == 0 && left.starts_with("operator")) // the rest of it may be brackets
            return out + std::string(left.substr(0, left.find('(', 9)));
        if (depth == 0 && (left[0] == '(' || lambda("::{lambda") || lambda("::<lambda") || lambda("::$_") || lambda("::'lambda")))
            break;
        depth += left[0] == '<' ? 1 : 0;
        if (depth == 0)
            out += left[0];
        depth -= left[0] == '>' ? 1 : 0;
        if (left[0] == ' ' && depth == 0) // that was what it returns
            out.clear();
    }
    return out;
}

bool celosia::tools::open_in_editor(const t_code_place& place) {
    std::string command = editor();
    if (command.empty())
        return false;
    for (const auto& [what, with] : { std::pair<std::string_view, std::string>("{file}", in_quotes(place.file)), { "{line}", std::to_string(place.line) } })
        for (size_t at = 0; (at = command.find(what, at)) != command.npos; at += with.size())
            command.replace(at, what.size(), with);
    run(command);
    return true;
}

static bool same_path(std::string_view a, std::string_view b) { // windows' compiler doesn't always write them the same way
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) {
        const auto plain = [](char c) { return c == '\\' ? '/' : c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; };
        return plain(x) == plain(y);
    });
}

std::vector<t_code_place> celosia::tools::places_in_app(const std::vector<void*>& stack) {
    std::vector<t_code_place> all = look_up(stack), out;
    if (all.empty())
        return out;
    // the first one is in this file, which says where the library is. when that has no debug info none of its functions are here
    const std::string_view first = all[0].file, here = "tools/code_places.cpp";
    const bool known = first.size() > here.size() && same_path(first.substr(first.size() - here.size()), here);
    const std::string library(first.substr(0, known ? first.size() - here.size() : 0));
    for (t_code_place& place : all) {
        const std::string name = short_name(place.function);
        if ((known && same_path(std::string_view(place.file).substr(0, library.size()), library)) || name.starts_with("std::") || name.starts_with("__gnu_cxx::"))
            continue;
        if (!out.empty() && out.back().file == place.file && out.back().function == name) // one of its lambdas
            continue;
        out.push_back({ std::move(place.file), place.line, name });
    }
    return out;
}
