#include "../win32/ui_win32.h"
#include "../system/paths.h"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <inspectable.h>
#include <mutex>
#include <roapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <thread>
#include <utility>
#include <winstring.h>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "runtimeobject.lib")
#pragma comment(lib, "shell32.lib")

// notifications on windows. since windows 10 they can have buttons, for apps that are written down in the registry with a name and an
// icon. that's done here, on a thread of its own because the first one takes a while. where it fails there's the older kind, which
// belongs to an icon next to the clock and has no buttons

using namespace celosia;
using celosia_win32::wide;

namespace winrt_parts { // of windows.ui.notifications.h, which not every compiler has. what isn't used is only there for its place
    struct IToastNotification : IInspectable {
        static constexpr GUID id = { 0x997e2675, 0x059e, 0x4e60, { 0x8b, 0x06, 0x17, 0x60, 0x91, 0x7c, 0x8b, 0x80 } };
        virtual HRESULT STDMETHODCALLTYPE get_Content(IUnknown** out) = 0;
        virtual HRESULT STDMETHODCALLTYPE put_ExpirationTime(IUnknown* time) = 0;
        virtual HRESULT STDMETHODCALLTYPE get_ExpirationTime(IUnknown** out) = 0;
        virtual HRESULT STDMETHODCALLTYPE add_Dismissed(IUnknown* handler, INT64* token) = 0;
        virtual HRESULT STDMETHODCALLTYPE remove_Dismissed(INT64 token) = 0;
        virtual HRESULT STDMETHODCALLTYPE add_Activated(IUnknown* handler, INT64* token) = 0;
        virtual HRESULT STDMETHODCALLTYPE remove_Activated(INT64 token) = 0;
        virtual HRESULT STDMETHODCALLTYPE add_Failed(IUnknown* handler, INT64* token) = 0;
        virtual HRESULT STDMETHODCALLTYPE remove_Failed(INT64 token) = 0;
    };
    struct IToastNotification2 : IInspectable {
        static constexpr GUID id = { 0x9dfb9fd1, 0x143a, 0x490e, { 0x90, 0xbf, 0xb9, 0xfb, 0xa7, 0x13, 0x2d, 0xe7 } };
        virtual HRESULT STDMETHODCALLTYPE put_Tag(HSTRING text) = 0;
        virtual HRESULT STDMETHODCALLTYPE get_Tag(HSTRING* out) = 0;
        virtual HRESULT STDMETHODCALLTYPE put_Group(HSTRING text) = 0;
        virtual HRESULT STDMETHODCALLTYPE get_Group(HSTRING* out) = 0;
        virtual HRESULT STDMETHODCALLTYPE put_SuppressPopup(boolean on) = 0;
        virtual HRESULT STDMETHODCALLTYPE get_SuppressPopup(boolean* out) = 0;
    };
    struct IToastNotificationFactory : IInspectable {
        static constexpr GUID id = { 0x04124b20, 0x82c6, 0x4229, { 0xb1, 0x09, 0xfd, 0x9e, 0xd4, 0x66, 0x2b, 0x53 } };
        virtual HRESULT STDMETHODCALLTYPE CreateToastNotification(IUnknown* xml, IToastNotification** out) = 0;
    };
    struct IToastNotifier : IInspectable {
        static constexpr GUID id = { 0x75927b93, 0x03f3, 0x41ec, { 0x91, 0xd3, 0x6e, 0x5b, 0xac, 0x1b, 0x38, 0xe7 } };
        virtual HRESULT STDMETHODCALLTYPE Show(IToastNotification* notice) = 0;
        virtual HRESULT STDMETHODCALLTYPE Hide(IToastNotification* notice) = 0;
        virtual HRESULT STDMETHODCALLTYPE get_Setting(int* out) = 0; // 0: they show. 1 to 3: turned off for this app, all of them, by the administrator
        virtual HRESULT STDMETHODCALLTYPE AddToSchedule(IUnknown* notice) = 0;
        virtual HRESULT STDMETHODCALLTYPE RemoveFromSchedule(IUnknown* notice) = 0;
        virtual HRESULT STDMETHODCALLTYPE GetScheduledToastNotifications(IUnknown** out) = 0;
    };
    struct IToastNotificationManagerStatics : IInspectable {
        static constexpr GUID id = { 0x50ac103f, 0xd235, 0x4598, { 0xbb, 0xef, 0x98, 0xfe, 0x4d, 0x1a, 0x3a, 0xd4 } };
        virtual HRESULT STDMETHODCALLTYPE CreateToastNotifier(IToastNotifier** out) = 0;
        virtual HRESULT STDMETHODCALLTYPE CreateToastNotifierWithId(HSTRING app, IToastNotifier** out) = 0;
        virtual HRESULT STDMETHODCALLTYPE GetTemplateContent(int kind, IUnknown** out) = 0;
    };
    struct IToastNotificationHistory : IInspectable {
        static constexpr GUID id = { 0x5caddc63, 0x01d3, 0x4c97, { 0x98, 0x6f, 0x05, 0x33, 0x48, 0x3f, 0xee, 0x14 } };
        virtual HRESULT STDMETHODCALLTYPE RemoveGroup(HSTRING group) = 0;
        virtual HRESULT STDMETHODCALLTYPE RemoveGroupWithId(HSTRING group, HSTRING app) = 0;
        virtual HRESULT STDMETHODCALLTYPE RemoveGroupedTagWithId(HSTRING tag, HSTRING group, HSTRING app) = 0;
        virtual HRESULT STDMETHODCALLTYPE RemoveGroupedTag(HSTRING tag, HSTRING group) = 0;
        virtual HRESULT STDMETHODCALLTYPE Remove(HSTRING tag) = 0;
        virtual HRESULT STDMETHODCALLTYPE Clear() = 0;
        virtual HRESULT STDMETHODCALLTYPE ClearWithId(HSTRING app) = 0;
    };
    struct IToastNotificationManagerStatics2 : IInspectable {
        static constexpr GUID id = { 0x7ab93c52, 0x0e48, 0x4750, { 0xba, 0x9d, 0x1a, 0x41, 0x13, 0x98, 0x18, 0x47 } };
        virtual HRESULT STDMETHODCALLTYPE get_History(IToastNotificationHistory** out) = 0;
    };
    struct IToastActivatedEventArgs : IInspectable {
        static constexpr GUID id = { 0xe3bf92f3, 0xc197, 0x436f, { 0x82, 0x65, 0x06, 0x25, 0x82, 0x4f, 0x8d, 0xac } };
        virtual HRESULT STDMETHODCALLTYPE get_Arguments(HSTRING* out) = 0;
    };
    struct IToastDismissedEventArgs : IInspectable {
        static constexpr GUID id = { 0x3f89d935, 0xd9cb, 0x4538, { 0xa0, 0xf0, 0xff, 0xe7, 0x65, 0x99, 0x38, 0xf8 } };
        virtual HRESULT STDMETHODCALLTYPE get_Reason(int* out) = 0; // 0: the user closed it. 2: it's only among the older ones now, and can still be clicked there
    };
    struct IXmlDocumentIO : IInspectable {
        static constexpr GUID id = { 0x6cd0e74e, 0xee65, 0x4489, { 0x9e, 0xbf, 0xca, 0x43, 0xe8, 0x7b, 0xa6, 0x37 } };
        virtual HRESULT STDMETHODCALLTYPE LoadXml(HSTRING xml) = 0;
        virtual HRESULT STDMETHODCALLTYPE LoadXmlWithSettings(HSTRING xml, IUnknown* settings) = 0;
        virtual HRESULT STDMETHODCALLTYPE SaveToFileAsync(IUnknown* file, IUnknown** out) = 0;
    };
    struct IHandler : IUnknown { // TypedEventHandler<ToastNotification, ...>
        virtual HRESULT STDMETHODCALLTYPE Invoke(IUnknown* notice, IUnknown* how) = 0;
    };
    constexpr GUID xml_document = { 0xf7f3a506, 0x1e87, 0x42d6, { 0xbc, 0xfb, 0xb8, 0xc8, 0x09, 0xfa, 0x54, 0x94 } };
    constexpr GUID on_activated = { 0xab54de2d, 0x97d9, 0x5528, { 0xb6, 0xad, 0x10, 0x5a, 0xfe, 0x15, 0x65, 0x30 } };
    constexpr GUID on_dismissed = { 0x61c2402f, 0x0ed0, 0x5a18, { 0xab, 0x69, 0x59, 0xf4, 0xaa, 0x99, 0xa3, 0x68 } };
    constexpr GUID on_failed = { 0x95e3e803, 0xc969, 0x5e3a, { 0x97, 0x53, 0xea, 0x2a, 0xd2, 0x2a, 0x9a, 0x33 } };
    constexpr GUID from_any_thread = { 0x94ea2b94, 0xe9cc, 0x49e0, { 0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90 } }; // IAgileObject
}
using namespace winrt_parts;

namespace {
    template<class T> struct t_com { // lets go of it at the end of the scope
        T* object = nullptr;
        t_com() = default;
        t_com(t_com&& from) noexcept : object(std::exchange(from.object, nullptr)) {}
        t_com& operator=(t_com&& from) noexcept { std::swap(object, from.object); return *this; }
        ~t_com() { celosia_win32::release(object); }
        T* operator->() const { return object; }
        explicit operator bool() const { return object; }
        template<class U> t_com<U> as() const { // null when it isn't one
            t_com<U> out;
            if (object)
                object->QueryInterface(U::id, (void**)&out.object);
            return out;
        }
    };
    struct t_text { // windows' newer kind
        HSTRING text = nullptr;
        t_text() = default;
        explicit t_text(const std::wstring& from) { WindowsCreateString(from.c_str(), (UINT32)from.size(), &text); }
        t_text(const t_text&) = delete;
        ~t_text() { WindowsDeleteString(text); }
    };
    class t_handler : public IHandler { // what's called when something happens to a notification, on any thread
    public:
        t_handler(const GUID& id, std::function<void(IUnknown*)> f) : id(id), f(std::move(f)) {}
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID wanted, void** out) override {
            const bool is = IsEqualGUID(wanted, id) || IsEqualGUID(wanted, IID_IUnknown) || IsEqualGUID(wanted, from_any_thread);
            *out = is ? this : nullptr;
            if (is)
                AddRef();
            return is ? S_OK : E_NOINTERFACE;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return ++count; }
        ULONG STDMETHODCALLTYPE Release() override {
            const ULONG left = --count;
            if (left == 0)
                delete this;
            return left;
        }
        HRESULT STDMETHODCALLTYPE Invoke(IUnknown*, IUnknown* how) override {
            f(how);
            return S_OK;
        }
    private:
        virtual ~t_handler() = default;
        const GUID id;
        const std::function<void(IUnknown*)> f;
        std::atomic<ULONG> count = 1;
    };
    struct t_known {
        std::shared_ptr<platform::t_shown> shown;
        t_com<IToastNotification> notice;
    };
}

// what's asked of the thread
static std::mutex& guard = *new std::mutex; // of the next two
static std::vector<std::function<void()>>& jobs = *new std::vector<std::function<void()>>;
static bool ends = false;
static std::condition_variable& more = *new std::condition_variable;
static std::thread& thread = *new std::thread;

// the thread's
static t_com<IToastNotifier>& notifier = *new t_com<IToastNotifier>;
static std::vector<t_known>& known = *new std::vector<t_known>;

static std::wstring app_id() { return wide(platform::id_of_app()); }
static std::wstring tag_of(std::string_view name) { return std::to_wstring(hash(name)); } // they can only be short

static void write_app_down(const platform::t_icon& icon) { // with a name and an icon, windows shows no notifications of an app that it doesn't know
    const std::wstring key = L"Software\\Classes\\AppUserModelId\\" + app_id();
    const auto write = [&key](const wchar_t* name, const std::wstring& value) { RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), name, REG_SZ, value.c_str(), (DWORD)((value.size() + 1) * sizeof(wchar_t))); };
    write(L"DisplayName", wide(platform::name_of_app()));
    wchar_t* folder = nullptr;
    if (icon.rgba.empty() || FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &folder)))
        return;
    const std::string file = celosia_win32::narrow(folder) + "\\" + platform::id_of_app() + "\\icon.png";
    CoTaskMemFree(folder);
    std::error_code error;
    std::filesystem::create_directories(path_of(file).parent_path(), error);
    if (resources::images::save(file, icon.rgba, icon.width, icon.height))
        write(L"IconUri", wide(file));
}

static bool find_notifier(const platform::t_icon& icon) { // false when windows has none
    if (notifier)
        return true;
    write_app_down(icon);
    t_com<IToastNotificationManagerStatics> manager;
    const t_text name(L"Windows.UI.Notifications.ToastNotificationManager"), app(app_id());
    return SUCCEEDED(RoGetActivationFactory(name.text, IToastNotificationManagerStatics::id, (void**)&manager.object)) && SUCCEEDED(manager->CreateToastNotifierWithId(app.text, &notifier.object)) && notifier;
}

static std::wstring as_xml(const platform::t_shown& shown) {
    const platform::t_notice& notice = shown.notice;
    const auto plain = [](std::string_view text) {
        std::string out;
        size_t end = smaller(text.size(), (size_t)1000); // 5 kb is the most it can be, and far less of it shows
        while (end < text.size() && end > 0 && (text[end] & 0xC0) == 0x80)
            end--;
        for (const char c : text.substr(0, end))
            switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default: out += (unsigned char)c >= ' ' || c == '\n' ? c : ' ';
            }
        return out;
    };
    std::vector<std::string> buttons = notice.buttons;
    if (notice.urgent && buttons.empty())
        buttons.push_back(platform::notice_opens); // only ones with a button stay until something is done about them
    std::string out = std::string("<toast duration=\"") + (notice.urgent ? "long\" scenario=\"reminder" : "short") + "\" launch=\"-\"><visual><binding template=\"ToastGeneric\">";
    for (const std::string* const text : { &notice.title, &notice.text })
        if (!text->empty())
            out += "<text>" + plain(*text) + "</text>";
    if (!notice.picture.empty()) {
        std::error_code error;
        out += "<image placement=\"appLogoOverride\" src=\"" + plain(platform::address_of(utf8_of(std::filesystem::absolute(path_of(notice.picture), error)))) + "\"/>";
    }
    out += "</binding></visual>";
    if (!buttons.empty()) {
        out += "<actions>";
        for (size_t i = 0; i < buttons.size() && i < 5; i++) // more aren't allowed
            out += "<action content=\"" + plain(buttons[i]) + "\" arguments=\"" + (notice.buttons.empty() ? "-" : std::to_string(i)) + "\"/>";
        out += "</actions>";
    }
    return wide(out + (notice.silent ? "<audio silent=\"true\"/>" : "") + "</toast>");
}

static void show_older_kind(const std::shared_ptr<platform::t_shown>& shown);

static void take_click(const std::shared_ptr<platform::t_shown>& shown, int button) {
    ui::call([shown, button] {
        platform::answer(*shown, button);
        shown->over = true; // windows takes it away
        if (button == platform::the_notice && shown->notice.to_front)
            platform::focus();
    });
}

static bool show_newer_kind(const std::shared_ptr<platform::t_shown>& shown) { // false when it can't be
    int setting = 0;
    if (!find_notifier(shown->icon))
        return false;
    if (SUCCEEDED(notifier->get_Setting(&setting)) && setting >= 1 && setting <= 3) { // the user doesn't want any
        shown->over = true;
        return true;
    }
    const t_text document_name(L"Windows.Data.Xml.Dom.XmlDocument"), notice_name(L"Windows.UI.Notifications.ToastNotification"), xml(as_xml(*shown)), tag(tag_of(shown->name)), group(L"celosui");
    t_com<IInspectable> document;
    t_com<IUnknown> content;
    t_com<IToastNotificationFactory> factory;
    t_com<IToastNotification> notice;
    if (FAILED(RoActivateInstance(document_name.text, &document.object)))
        return false;
    const t_com<IXmlDocumentIO> io = document.as<IXmlDocumentIO>();
    if (!io || FAILED(io->LoadXml(xml.text)) || FAILED(document->QueryInterface(xml_document, (void**)&content.object)))
        return false;
    if (FAILED(RoGetActivationFactory(notice_name.text, IToastNotificationFactory::id, (void**)&factory.object)) || FAILED(factory->CreateToastNotification(content.object, &notice.object)) || !notice)
        return false;
    if (const t_com<IToastNotification2> more = notice.as<IToastNotification2>()) { // one with the same ones takes its place
        more->put_Tag(tag.text);
        more->put_Group(group.text);
    }
    INT64 token = 0;
    const auto hear = [&](const GUID& what, HRESULT (STDMETHODCALLTYPE IToastNotification::* add)(IUnknown*, INT64*), std::function<void(IUnknown*)> f) {
        t_com<IUnknown> handler;
        handler.object = new t_handler(what, std::move(f));
        (notice.object->*add)(handler.object, &token);
    };
    hear(on_activated, &IToastNotification::add_Activated, [shown](IUnknown* how) {
        t_com<IToastActivatedEventArgs> with;
        t_text button;
        if (how && SUCCEEDED(how->QueryInterface(IToastActivatedEventArgs::id, (void**)&with.object)))
            with->get_Arguments(&button.text);
        const wchar_t* const text = WindowsGetStringRawBuffer(button.text, nullptr); // empty for none
        take_click(shown, *text >= L'0' && *text <= L'9' ? _wtoi(text) : platform::the_notice);
    });
    hear(on_dismissed, &IToastNotification::add_Dismissed, [shown](IUnknown* how) {
        t_com<IToastDismissedEventArgs> with;
        int why = 0;
        if (how && SUCCEEDED(how->QueryInterface(IToastDismissedEventArgs::id, (void**)&with.object)))
            with->get_Reason(&why);
        if (why == 0)
            shown->over = true;
    });
    hear(on_failed, &IToastNotification::add_Failed, [shown](IUnknown*) { ui::call([shown] { show_older_kind(shown); }); });
    if (FAILED(notifier->Show(notice.object)))
        return false;
    std::erase_if(known, [&shown](const t_known& other) { return other.shown->name == shown->name || (other.shown->over && other.shown->answer == -1); });
    known.push_back({ shown, std::move(notice) });
    return true;
}

static void hide_newer_kind(const std::string& name) {
    t_com<IToastNotificationManagerStatics2> manager;
    t_com<IToastNotificationHistory> history;
    const t_text manager_name(L"Windows.UI.Notifications.ToastNotificationManager"), tag(tag_of(name)), group(L"celosui"), app(app_id());
    for (const t_known& one : known)
        if (one.shown->name == name)
            notifier->Hide(one.notice.object);
    std::erase_if(known, [&name](const t_known& one) { return one.shown->name == name; });
    if (notifier && SUCCEEDED(RoGetActivationFactory(manager_name.text, IToastNotificationManagerStatics2::id, (void**)&manager.object)) && SUCCEEDED(manager->get_History(&history.object)) && history)
        history->RemoveGroupedTagWithId(tag.text, group.text, app.text); // it's among the older ones, after a while
}

static void run() {
    const bool ready = SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED));
    std::unique_lock lock(guard);
    while (!ends || !jobs.empty()) { // what was asked for right before the app ends still shows
        if (jobs.empty()) {
            more.wait(lock);
            continue;
        }
        const std::vector<std::function<void()>> now = std::exchange(jobs, {});
        lock.unlock();
        for (const std::function<void()>& job : now)
            job();
        lock.lock();
    }
    lock.unlock();
    known.clear();
    notifier = {};
    if (ready)
        RoUninitialize();
}

static void remove_older_kind();

static void end() {
    {
        const std::lock_guard lock(guard);
        ends = true;
    }
    more.notify_one();
    if (thread.joinable())
        thread.join();
    ends = false;
    remove_older_kind();
}

static void ask(std::function<void()> job) {
    platform::at_end(end);
    {
        const std::lock_guard lock(guard);
        jobs.push_back(std::move(job));
    }
    more.notify_one();
    if (!thread.joinable())
        thread = std::thread(run);
}

// the older kind. it has an icon next to the clock for as long as it shows, on the ui's thread
static constexpr UINT on_older_kind = WM_APP;
static HWND listener = nullptr;
static std::vector<std::shared_ptr<platform::t_shown>> older; // the ones that show

static NOTIFYICONDATAW about(std::string_view name) {
    NOTIFYICONDATAW out = {};
    out.cbSize = sizeof(out);
    out.hWnd = listener;
    out.uID = hash(name) & 0x7FFF; // it comes back in 16 bits
    return out;
}

static void take_away(UINT id) {
    std::erase_if(older, [id](const auto& one) {
        NOTIFYICONDATAW data = about(one->name);
        if (data.uID != id)
            return false;
        Shell_NotifyIconW(NIM_DELETE, &data);
        one->over = true;
        return true;
    });
}

static LRESULT CALLBACK heard(HWND hwnd, UINT message, WPARAM w_param, LPARAM l_param) {
    if (message == on_older_kind) {
        const UINT id = HIWORD(l_param), what = LOWORD(l_param);
        const auto one = std::find_if(older.begin(), older.end(), [id](const auto& one) { return about(one->name).uID == id; });
        if (what == NIN_BALLOONUSERCLICK && one != older.end())
            take_click(*one, platform::the_notice);
        if (what == NIN_BALLOONUSERCLICK || what == NIN_BALLOONTIMEOUT || what == NIN_BALLOONHIDE)
            take_away(id);
        return 0;
    }
    return DefWindowProcW(hwnd, message, w_param, l_param);
}

static void show_older_kind(const std::shared_ptr<platform::t_shown>& shown) {
    if (!platform::on_screen() || platform::notice_of(shown->name) != shown) // it was taken back meanwhile
        return;
    platform::at_end(end);
    if (!listener)
        listener = celosia_win32::window::create_hidden(heard);
    NOTIFYICONDATAW data = about(shown->name);
    take_away(data.uID);
    const platform::t_notice& notice = shown->notice;
    const auto put = [](const std::string& text, wchar_t* to, size_t size) { wide(text).copy(to, size - 1); };
    const HICON little = celosia_win32::as_icon(shown->icon, GetSystemMetrics(SM_CXSMICON)), large = celosia_win32::as_icon(shown->icon, GetSystemMetrics(SM_CXICON));
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP | NIF_INFO;
    data.uCallbackMessage = on_older_kind;
    data.hIcon = little ? little : LoadIconW(nullptr, IDI_APPLICATION);
    data.hBalloonIcon = large;
    data.dwInfoFlags = (large ? NIIF_USER | NIIF_LARGE_ICON : NIIF_NONE) | (notice.silent ? NIIF_NOSOUND : 0);
    put(platform::name_of_app(), data.szTip, std::size(data.szTip));
    put(notice.text.empty() ? "" : notice.title, data.szInfoTitle, std::size(data.szInfoTitle));
    put(notice.text.empty() ? notice.title : notice.text, data.szInfo, std::size(data.szInfo)); // without one it doesn't show
    if (listener && Shell_NotifyIconW(NIM_ADD, &data)) {
        older.push_back(shown);
        data.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &data);
    }
    else
        platform::miss(shown);
    for (const HICON icon : { little, large })
        if (icon)
            DestroyIcon(icon);
}

static void remove_older_kind() {
    while (!older.empty())
        take_away(about(older.back()->name).uID);
    if (listener)
        DestroyWindow(std::exchange(listener, nullptr));
}

void celosia::platform::show_notice(const std::shared_ptr<t_shown>& shown) {
    if (!icon.rgba.empty())
        shown->icon = icon.sized(256);
    else if (const HICON own = celosia_win32::own_icon(48)) {
        shown->icon = celosia_win32::picture_of(own);
        DestroyIcon(own);
    }
    ask([shown] {
        if (!show_newer_kind(shown))
            ui::call([shown] { show_older_kind(shown); });
    });
}

void celosia::platform::hide_notice(std::string_view name) {
    take_away(about(name).uID);
    ask([name = std::string(name)] { hide_newer_kind(name); });
}
