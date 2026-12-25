#include "../win32/ui_win32.h"
#include <shobjidl.h>
#include <thread>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")

// windows' own window to pick files in. it only comes back once it's closed, so it gets a thread of its own and the app goes on

using namespace celosia;
using celosia_win32::wide;

namespace {
    template<class T> struct t_com { // lets go of it at the end of the scope
        T* object = nullptr;
        t_com() = default;
        t_com(const t_com&) = delete;
        ~t_com() { celosia_win32::release(object); }
        T* operator->() const { return object; }
    };
}

static std::string path_of(IShellItem* item) {
    std::string out;
    if (wchar_t* path = nullptr; SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
        out = celosia_win32::narrow(path);
        CoTaskMemFree(path);
    }
    return out;
}

static std::vector<std::string> picked_in(IFileDialog* dialog, bool several) {
    std::vector<std::string> out;
    const auto take = [&out](IShellItem* item) {
        if (std::string path = path_of(item); !path.empty())
            out.push_back(std::move(path));
    };
    if (several) {
        t_com<IFileOpenDialog> opens;
        t_com<IShellItemArray> items;
        DWORD count = 0;
        if (SUCCEEDED(dialog->QueryInterface(IID_PPV_ARGS(&opens.object))) && SUCCEEDED(opens->GetResults(&items.object)) && SUCCEEDED(items->GetCount(&count)))
            for (DWORD i = 0; i < count; i++)
                if (t_com<IShellItem> item; SUCCEEDED(items->GetItemAt(i, &item.object)))
                    take(item.object);
    }
    else if (t_com<IShellItem> item; SUCCEEDED(dialog->GetResult(&item.object)))
        take(item.object);
    return out;
}

static bool show(HWND owner, dialog::t_pick& pick) { // false when windows has none
    const dialog::t_file_options& options = pick.options;
    const bool folder = pick.what == dialog::t_pick::folder, save = pick.what == dialog::t_pick::save, several = options.several && !save;
    t_com<IFileDialog> dialog;
    if (FAILED(CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog.object))))
        return false;

    wchar_t program[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, program, MAX_PATH);
    const std::string which = celosia_win32::narrow(program) + '\n' + pick.name; // windows remembers where it was the last time for each of these
    dialog->SetClientGuid({ hash(which), (WORD)hash(which, 1), (WORD)hash(which, 2), { 0x80, 0x63, 0x65, 0x6C, 0x6F, 0x73, 0x55, 0x49 } });

    DWORD how = 0;
    dialog->GetOptions(&how);
    dialog->SetOptions(how | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | (folder ? FOS_PICKFOLDERS : 0) | (several ? FOS_ALLOWMULTISELECT : 0));
    if (!options.title.empty())
        dialog->SetTitle(wide(options.title).c_str());
    if (!options.button.empty())
        dialog->SetOkButtonLabel(wide(options.button).c_str());
    if (save && !options.name.empty())
        dialog->SetFileName(wide(options.name).c_str());
    if (!options.kinds.empty() && !folder) {
        std::vector<std::wstring> texts;
        for (const dialog::t_file_kind& kind : options.kinds) {
            std::string patterns = kind.endings.empty() ? "*" : "";
            dialog::each_ending(kind.endings, [&patterns](std::string_view ending) { patterns.append(patterns.empty() ? "*." : ";*.").append(ending); });
            texts.push_back(wide(kind.name));
            texts.push_back(wide(patterns));
        }
        std::vector<COMDLG_FILTERSPEC> kinds;
        for (size_t i = 0; i < texts.size(); i += 2)
            kinds.push_back({ texts[i].c_str(), texts[i + 1].c_str() });
        dialog->SetFileTypes((UINT)kinds.size(), kinds.data());
        if (const std::string& endings = options.kinds.front().endings; save) // it goes along with the kind that's picked
            dialog->SetDefaultExtension(wide(endings.substr(0, endings.find(' '))).c_str());
    }
    if (t_com<IShellItem> start; !options.folder.empty() && SUCCEEDED(SHCreateItemFromParsingName(wide(options.folder).c_str(), nullptr, IID_PPV_ARGS(&start.object))))
        dialog->SetFolder(start.object);

    std::vector<std::string> paths;
    if (SUCCEEDED(dialog->Show(owner)))
        paths = picked_in(dialog.object, several);
    dialog::answer(pick, std::move(paths));
    return true;
}

void celosia::platform::pick_files(const std::shared_ptr<dialog::t_pick>& pick) {
    pick->shows = true; // or it says at once that it can't
    std::thread([pick, owner = (HWND)native_window()] {
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
        if (!show(owner, *pick))
            dialog::miss(*pick);
        if (com)
            CoUninitialize();
    }).detach();
}
