// Start's All apps, and global shortcuts.
#include "image.h"
#include <propkey.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.h>
#include <algorithm>
#include <atomic>
#include <deque>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>
#pragma comment(lib, "runtimeobject")

namespace {
using Microsoft::WRL::ComPtr;
using std::wstring;

struct App { wstring id, name, target, arguments, icon; };
std::mutex lock;
std::vector<App> apps;
std::atomic<unsigned> reads = 0;

wstring take(PWSTR text) {
    wstring out = text ? text : L"";
    CoTaskMemFree(text);
    return out;
}
wstring known(REFKNOWNFOLDERID folder) {
    PWSTR path = nullptr;
    SHGetKnownFolderPath(folder, 0, nullptr, &path);
    return take(path);
}
// An icon becomes a file, so the list the bar holds stays small. Its name is a hash of the app's id.
wstring iconFile(IShellItem* item, const wstring& id, const wstring& folder) {
    unsigned long long hash = 14695981039346656037ull;
    for (const wchar_t c : id) hash = (hash ^ c) * 1099511628211ull;
    wchar_t name[32];
    swprintf_s(name, L"\\%016llx.png", hash);
    const wstring path = folder + name;
    ComPtr<IShellItemImageFactory> images;
    HBITMAP bitmap = nullptr;
    std::vector<BYTE> image;
    if (SUCCEEDED(item->QueryInterface(IID_PPV_ARGS(&images))) && SUCCEEDED(images->GetImage({96, 96}, SIIGBF_ICONONLY, &bitmap))) {
        image = yasb::png(bitmap, 96);
        DeleteObject(bitmap);
    }
    std::ifstream old(path.c_str(), std::ios::binary);
    const std::vector<char> before{std::istreambuf_iterator<char>(old), std::istreambuf_iterator<char>()};
    old.close();
    if (image.empty()) return before.empty() ? L"" : path;
    if (before.size() != image.size() || std::memcmp(before.data(), image.data(), image.size())) {
        std::ofstream out(path.c_str(), std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(image.data()), std::streamsize(image.size()));
        if (!out) return L"";
    }
    return path;
}
bool readApps() {
    const wstring local = known(FOLDERID_LocalAppData), folder = local + L"\\YASB-Blood\\icons";
    CreateDirectoryW((local + L"\\YASB-Blood").c_str(), nullptr);
    CreateDirectoryW(folder.c_str(), nullptr);
    ComPtr<IShellItem> root;
    ComPtr<IEnumShellItems> all;
    if (FAILED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&root))) ||
        FAILED(root->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&all)))) return false;
    std::vector<App> found;
    for (ComPtr<IShellItem> item; all->Next(1, item.ReleaseAndGetAddressOf(), nullptr) == S_OK;) {
        App app;
        PWSTR text = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_PARENTRELATIVEPARSING, &text))) app.id = take(text);
        text = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &text))) app.name = take(text);
        if (app.id.empty() || app.name.empty()) continue;
        ComPtr<IShellItem2> more;
        if (app.id.find(L'!') == wstring::npos && SUCCEEDED(item.As(&more))) {
            text = nullptr;
            if (SUCCEEDED(more->GetString(PKEY_Link_TargetParsingPath, &text))) app.target = take(text);
            text = nullptr;
            if (SUCCEEDED(more->GetString(PKEY_Link_Arguments, &text))) app.arguments = take(text);
        }
        app.icon = iconFile(item.Get(), app.id, folder);
        found.push_back(std::move(app));
    }
    std::stable_sort(found.begin(), found.end(), [](const App& a, const App& b) {
        return CompareStringOrdinal(a.name.c_str(), -1, b.name.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    });
    const std::lock_guard guard(lock);
    apps = std::move(found);
    ++reads;
    return true;
}
void watchApps() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    std::vector<HANDLE> events{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
    // Shortcuts of desktop apps, the user's own and everybody's
    for (const auto& folder : {FOLDERID_Programs, FOLDERID_CommonPrograms}) {
        const HANDLE h = FindFirstChangeNotificationW(known(folder).c_str(), TRUE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME);
        if (h != INVALID_HANDLE_VALUE) events.push_back(h);
    }
    winrt::Windows::ApplicationModel::PackageCatalog store{nullptr};
    try {
        store = winrt::Windows::ApplicationModel::PackageCatalog::OpenForCurrentUser();
        const auto done = [event = events[0]](auto&&, auto&& e) { if (e.IsComplete()) SetEvent(event); };
        store.PackageInstalling(done);
        store.PackageUninstalling(done);
        store.PackageUpdating(done);
    } catch (const winrt::hresult_error&) {}
    bool stale = !readApps();
    for (;;) {
        // An install changes many files, so the read waits until five seconds after the last
        const DWORD which = WaitForMultipleObjects(DWORD(events.size()), events.data(), FALSE, stale ? 5000 : INFINITE);
        if (which == WAIT_TIMEOUT) { stale = !readApps(); continue; }
        if (which >= events.size()) { Sleep(5000); continue; }
        if (which) FindNextChangeNotification(events[which]);
        stale = true;
    }
}
void open(PCWSTR verb, wstring target, wstring arguments) {
    std::thread([verb, target = std::move(target), arguments = std::move(arguments)] {
        yasb::Apartment apartment;
        ShellExecuteW(nullptr, verb, target.c_str(), arguments.empty() ? nullptr : arguments.c_str(), nullptr, SW_SHOWNORMAL);
    }).detach();
}

struct Shortcut { unsigned modifiers, key, where; };
struct Pressed { unsigned number; bool failed; HMONITOR monitor; };
std::mutex keyLock;
std::vector<Shortcut> wanted;
std::deque<Pressed> pressed;
DWORD keyThread = 0;
constexpr UINT RENEW = WM_APP + 1;

HMONITOR target(unsigned where) {
    POINT p{};
    if (where == 1) { GetCursorPos(&p); return MonitorFromPoint(p, MONITOR_DEFAULTTOPRIMARY); }
    if (where == 0) if (const HWND front = GetForegroundWindow()) return MonitorFromWindow(front, MONITOR_DEFAULTTOPRIMARY);
    return MonitorFromPoint(p, MONITOR_DEFAULTTOPRIMARY);
}
void watchKeys(HANDLE ready) {
    MSG m;
    PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE);
    keyThread = GetCurrentThreadId();
    SetEvent(ready);
    std::vector<Shortcut> held;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (m.message == RENEW) {
            for (size_t i = 0; i < held.size(); ++i) UnregisterHotKey(nullptr, int(i) + 1);
            const std::lock_guard guard(keyLock);
            held = wanted;
            for (size_t i = 0; i < held.size(); ++i)
                if (!RegisterHotKey(nullptr, int(i) + 1, held[i].modifiers | MOD_NOREPEAT, held[i].key)) pressed.push_back({unsigned(i), true, nullptr});
        } else if (m.message == WM_HOTKEY && m.wParam >= 1 && m.wParam <= held.size()) {
            const unsigned i = unsigned(m.wParam) - 1;
            const HMONITOR monitor = target(held[i].where);
            const std::lock_guard guard(keyLock);
            pressed.push_back({i, false, monitor});
            yasb::wake();
        }
    }
}
} // namespace

// Goes up with every read, and is 0 before the first. Asking starts the reading.
extern "C" unsigned yasb_start_reads() {
    static std::once_flag once;
    std::call_once(once, [] { std::thread(watchApps).detach(); });
    return reads;
}
extern "C" unsigned yasb_start_apps(char* out, unsigned cap) {
    yasb::Records rows;
    const std::lock_guard guard(lock);
    for (const App& a : apps) rows.add(a.id).add(a.name).add(a.target).add(a.arguments).add(a.icon).end();
    return yasb::give(rows.text.data(), rows.text.size(), out, cap);
}
// 0 starts an app of the list, 1 does so as administrator, 2 shows its file and 3 opens Settings to uninstall it.
extern "C" unsigned yasb_start_run(unsigned action, PCWSTR id) {
    App app;
    {
        const std::lock_guard guard(lock);
        const auto it = std::find_if(apps.begin(), apps.end(), [&](const App& a) { return a.id == id; });
        if (it == apps.end()) return 0;
        app = *it;
    }
    if (action == 0) open(nullptr, L"shell:AppsFolder\\" + app.id, L"");
    else if (action == 1 && !app.target.empty()) open(L"runas", app.target, app.arguments);
    else if (action == 2 && !app.target.empty()) open(nullptr, L"explorer.exe", L"/select,\"" + app.target + L"\"");
    else if (action == 3) open(nullptr, L"ms-settings:appsfeatures", L"");
    else return 0;
    return 1;
}
// Replaces every shortcut. Each is three numbers: modifiers as in RegisterHotKey, the key, and whose screen it is for:
// 0 the front window's, 1 the mouse's, 2 the primary.
extern "C" void yasb_hotkeys(const unsigned* list, unsigned count) {
    static std::once_flag once;
    std::call_once(once, [] {
        const HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        std::thread(watchKeys, ready).detach();
        WaitForSingleObject(ready, INFINITE);
        CloseHandle(ready);
    });
    const std::lock_guard guard(keyLock);
    wanted.clear();
    pressed.clear();
    for (unsigned i = 0; i < count; ++i) wanted.push_back({list[i * 3], list[i * 3 + 1], list[i * 3 + 2]});
    PostThreadMessageW(keyThread, RENEW, 0, 0);
}
// The place in that list of each one pressed since the last call, whether it could not be had, and the screen.
extern "C" unsigned yasb_hotkeys_pressed(char* out, unsigned cap) {
    yasb::Records rows;
    const std::lock_guard guard(keyLock);
    for (const Pressed& p : pressed) rows.add(p.number).add(p.failed).add(reinterpret_cast<unsigned long long>(p.monitor)).end();
    pressed.clear();
    return yasb::give(rows.text.data(), rows.text.size(), out, cap);
}
