// The taskbar: which app a window belongs to, its name and icon, starting it, the shell's window events,
// live thumbnails and Peek.
#include "app.h"
#include "image.h"
#include <dwmapi.h>
#include <exdisp.h>
#include <propkey.h>
#include <shellapi.h>
#include <shlguid.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <winternl.h>
#include <atomic>
#include <cstdlib>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#pragma comment(lib, "propsys")
#pragma comment(lib, "shlwapi")
#pragma comment(lib, "version")
#pragma comment(lib, "dwmapi")

namespace {
using Microsoft::WRL::ComPtr;
using std::wstring;
using yasb::aumidOf;
using yasb::processOf;

struct Text {
    LPWSTR value = nullptr;
    ~Text() { CoTaskMemFree(value); }
};
bool isFile(const wstring& path) {
    const DWORD a = path.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
bool endsWith(const wstring& text, const wchar_t* end) {
    const size_t n = wcslen(end);
    return text.size() >= n && !_wcsicmp(text.c_str() + text.size() - n, end);
}
wstring folderOf(const wstring& path) {
    const size_t at = path.find_last_of(L"\\/");
    return at == wstring::npos ? L"" : path.substr(0, at);
}
// The folder a File Explorer window shows: a path, or the shell's name for a special one.
wstring folderShown(HWND hwnd) {
    ComPtr<IShellWindows> windows;
    long count = 0;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&windows))) || FAILED(windows->get_Count(&count))) return {};
    for (long i = 0; i < count; ++i) {
        VARIANT index{};
        index.vt = VT_I4;
        index.lVal = i;
        ComPtr<IDispatch> item;
        ComPtr<IWebBrowserApp> browser;
        SHANDLE_PTR handle = 0;
        if (windows->Item(index, &item) != S_OK || !item || FAILED(item.As(&browser)) ||
            FAILED(browser->get_HWND(&handle)) || reinterpret_cast<HWND>(handle) != hwnd) continue;
        wstring out;
        BSTR url = nullptr;
        if (SUCCEEDED(browser->get_LocationURL(&url)) && url && *url) {
            wchar_t path[2048];
            DWORD size = _countof(path);
            out = !_wcsnicmp(url, L"file:", 5) && SUCCEEDED(PathCreateFromUrlW(url, path, &size, 0)) ? path : url;
        }
        SysFreeString(url);
        if (!out.empty()) return out;
        ComPtr<IServiceProvider> services;
        ComPtr<IShellBrowser> shell;
        ComPtr<IShellView> view;
        ComPtr<IFolderView> folder;
        ComPtr<IShellItem> shown;
        Text name;
        if (SUCCEEDED(item.As(&services)) && SUCCEEDED(services->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&shell))) &&
            SUCCEEDED(shell->QueryActiveShellView(&view)) && SUCCEEDED(view.As(&folder)) &&
            SUCCEEDED(folder->GetFolder(IID_PPV_ARGS(&shown))) &&
            SUCCEEDED(shown->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &name.value)) && wcsstr(name.value, L"::{")) return name.value;
        return {};
    }
    return {};
}
// What follows the program in a process's command line.
wstring argumentsOf(DWORD pid) {
    using Query = NTSTATUS(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*);
    static const auto query = reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"ntdll"), "NtQueryInformationProcess"));
    const HANDLE process = query ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr;
    if (!process) return {};
    constexpr int commandLine = 60; // ProcessCommandLineInformation
    ULONG size = 0;
    query(process, commandLine, nullptr, 0, &size);
    std::vector<ULONGLONG> data(size / 8 + 2);
    const NTSTATUS status = query(process, commandLine, data.data(), ULONG(data.size() * 8), &size);
    CloseHandle(process);
    if (status < 0) return {};
    const auto& text = *reinterpret_cast<UNICODE_STRING*>(data.data());
    if (!text.Buffer) return {};
    const wstring line(text.Buffer, text.Length / 2);
    wstring rest = PathGetArgsW(line.c_str());
    while (!rest.empty() && iswspace(rest.back())) rest.pop_back();
    return rest;
}
wstring itemName(IShellItem* item) {
    Text name;
    return SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &name.value)) ? name.value : L"";
}
ComPtr<IShellItem> appItem(const wstring& aumid) {
    ComPtr<IShellItem> item;
    SHCreateItemInKnownFolder(FOLDERID_AppsFolder, 0, aumid.c_str(), IID_PPV_ARGS(&item));
    return item;
}
ComPtr<IShellItem> pathItem(const wstring& path) {
    ComPtr<IShellItem> item;
    // The shell takes an empty path for the desktop
    if (!path.empty()) SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item));
    return item;
}
wstring description(const wstring& path) {
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    std::vector<BYTE> data(size);
    if (!size || !GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return {};
    struct Language { WORD language, page; };
    Language* languages = nullptr;
    UINT bytes = 0;
    VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&languages), &bytes);
    std::vector<Language> tried(languages, languages + bytes / sizeof(Language));
    tried.push_back({0x409, 1200});
    for (const wchar_t* key : {L"FileDescription", L"ProductName"}) {
        for (const Language& l : tried) {
            wchar_t name[96];
            swprintf_s(name, L"\\StringFileInfo\\%04x%04x\\%s", l.language, l.page, key);
            wchar_t* value = nullptr;
            UINT length = 0;
            if (VerQueryValueW(data.data(), name, reinterpret_cast<void**>(&value), &length) && length > 1 && !wstring(value).empty()) return value;
        }
    }
    return {};
}

// `aumid:`, `path:` and `explorer:` ids, with what follows a `|` as arguments.
struct App {
    wstring kind, value, arguments;
    explicit App(const wstring& id) {
        const size_t colon = id.find(L':');
        if (colon == wstring::npos) return;
        kind = id.substr(0, colon);
        value = id.substr(colon + 1);
        const size_t bar = value.find(L'|');
        if (bar != wstring::npos) {
            arguments = value.substr(bar + 1);
            value.resize(bar);
        }
    }
};
wstring shellName(const wstring& folder) { return folder.rfind(L"::", 0) == 0 ? L"shell:" + folder : folder; }
// The .msc or .cpl file a tool hosted by mmc.exe or rundll32.exe opens; it carries the tool's icon.
wstring toolFile(const wstring& arguments) {
    wstring word;
    for (const wchar_t c : arguments + L' ') {
        if (c != L'"' && c != L',' && !iswspace(c)) { word += c; continue; }
        if (endsWith(word, L".msc") || endsWith(word, L".cpl")) {
            wchar_t system[MAX_PATH];
            GetSystemDirectoryW(system, MAX_PATH);
            const wstring path = PathIsRelativeW(word.c_str()) ? wstring(system) + L"\\" + word : word;
            if (isFile(path)) return path;
        }
        word.clear();
    }
    return {};
}
// Apps that update into a folder per version leave no program at the path their id names.
wstring installed(const wstring& path) {
    if (isFile(path)) return path;
    const wstring folder = folderOf(path);
    wstring best;
    FILETIME newest{};
    WIN32_FIND_DATAW found;
    const HANDLE search = FindFirstFileW((folder + L"\\app-*").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE) return {};
    do {
        const wstring exe = folder + L"\\" + found.cFileName + L"\\" + yasb::basename(path);
        if (isFile(exe) && CompareFileTime(&found.ftCreationTime, &newest) > 0) { best = exe; newest = found.ftCreationTime; }
    } while (FindNextFileW(search, &found));
    FindClose(search);
    return best;
}

bool open(const wstring& target, const wstring& arguments = L"", const wstring& folder = L"") {
    SHELLEXECUTEINFOW info{sizeof info};
    info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.lpFile = target.c_str();
    info.lpParameters = arguments.empty() ? nullptr : arguments.c_str();
    info.lpDirectory = folder.empty() ? nullptr : folder.c_str();
    info.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&info);
}
wstring join(const wstring& a, const wstring& b) { return a.empty() ? b : b.empty() ? a : a + L" " + b; }
void launch(const wstring& id, const wstring& shortcut, const wstring& program, const wstring& extra) {
    yasb::Apartment apartment;
    const App app(id);
    if (app.kind == L"explorer") { open(shellName(app.value)); return; }
    if (app.kind != L"aumid" && app.kind != L"path") return;
    const bool link = isFile(shortcut);
    if (app.kind == L"aumid") {
        if (extra.empty()) {
            if (link && open(shortcut)) return;
            if (open(L"shell:AppsFolder\\" + app.value)) return;
        } else if (app.value.find(L'!') != wstring::npos) {
            ComPtr<IApplicationActivationManager> manager;
            DWORD pid = 0;
            if (SUCCEEDED(CoCreateInstance(CLSID_ApplicationActivationManager, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&manager)))) {
                CoAllowSetForegroundWindow(manager.Get(), nullptr);
                if (SUCCEEDED(manager->ActivateApplication(app.value.c_str(), extra.c_str(), AO_NONE, &pid))) return;
            }
        }
    }
    wstring target, arguments, folder;
    if (link) {
        ComPtr<IShellLinkW> shell;
        ComPtr<IPersistFile> file;
        wchar_t text[2048];
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&shell))) &&
            SUCCEEDED(shell.As(&file)) && SUCCEEDED(file->Load(shortcut.c_str(), STGM_READ))) {
            if (shell->GetPath(text, _countof(text), nullptr, 0) == S_OK) target = text;
            if (SUCCEEDED(shell->GetArguments(text, _countof(text)))) arguments = text;
            if (SUCCEEDED(shell->GetWorkingDirectory(text, _countof(text)))) {
                wchar_t full[2048];
                if (ExpandEnvironmentStringsW(text, full, _countof(full))) folder = full;
            }
        }
    }
    if (!isFile(target) || !app.arguments.empty()) {
        const wstring own = app.kind == L"path" ? installed(app.value) : L"";
        if (!own.empty()) target = own;
        else if (!isFile(target)) target = isFile(program) ? program : L"";
    }
    if (!app.arguments.empty())
        arguments = app.arguments.find(arguments) == wstring::npos ? join(app.arguments, arguments) : app.arguments;
    arguments = join(arguments, extra);
    if (target.empty()) {
        if (app.kind == L"aumid") open(L"shell:AppsFolder\\" + app.value, arguments);
        return;
    }
    const DWORD attributes = folder.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(folder.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) folder = folderOf(target);
    open(target, arguments, folder);
}

// Windows tells a registered window when others open, close, come to the front or ask for attention.
std::atomic<unsigned> events = 0;
std::mutex flashLock;
std::set<HWND> flashing;
LRESULT CALLBACK listener(HWND hwnd, UINT message, WPARAM what, LPARAM data) {
    static const UINT shell = RegisterWindowMessageW(L"SHELLHOOK");
    if (message != shell) return DefWindowProcW(hwnd, message, what, data);
    const HWND window = reinterpret_cast<HWND>(data);
    {
        const std::lock_guard guard(flashLock);
        switch (what) {
        case HSHELL_FLASH: flashing.insert(window); break;
        case HSHELL_WINDOWACTIVATED:
        case HSHELL_RUDEAPPACTIVATED:
        case HSHELL_WINDOWDESTROYED: flashing.erase(window); break;
        }
    }
    ++events;
    yasb::wake();
    return 0;
}
// What the shell doesn't tell: windows that show, hide, minimize, or change desktops.
void CALLBACK windowChanged(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG child, DWORD, DWORD) {
    if (object != OBJID_WINDOW || child != CHILDID_SELF || !window || GetAncestor(window, GA_ROOT) != window ||
        GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return;
    ++events;
    yasb::wake();
}
void watchShell() {
    WNDCLASSW type{};
    type.lpfnWndProc = listener;
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"YasbShellEvents";
    RegisterClassW(&type);
    // Never shown. A message-only window would get no shell messages
    const HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, type.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, type.hInstance, nullptr);
    if (!hwnd || !RegisterShellHookWindow(hwnd)) return;
    const auto follow = [](DWORD first, DWORD last) { SetWinEventHook(first, last, nullptr, windowChanged, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS); };
    follow(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND);
    follow(EVENT_OBJECT_SHOW, EVENT_OBJECT_HIDE);
    follow(EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED);
    for (MSG m; GetMessageW(&m, nullptr, 0, 0) > 0;) DispatchMessageW(&m);
}

std::mutex foldersLock;
std::string foldersText;
std::atomic<bool> foldersBusy = false;
ULONGLONG foldersRead = 0;
// When Explorer last wrote what is in Quick Access; 0 when that can't be told.
ULONGLONG foldersWritten() {
    static const std::wstring path = [] {
        PWSTR recent = nullptr;
        std::wstring out;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Recent, 0, nullptr, &recent))) out = std::wstring(recent) + L"\\AutomaticDestinations\\f01b4d95cf55d32a.automaticDestinations-ms";
        CoTaskMemFree(recent);
        return out;
    }();
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (path.empty() || !GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return 0;
    return ULONGLONG(data.ftLastWriteTime.dwHighDateTime) << 32 | data.ftLastWriteTime.dwLowDateTime;
}
void readFolders() {
    yasb::Apartment apartment;
    yasb::Records rows;
    ComPtr<IEnumShellItems> list;
    int count = 0;
    // Quick Access
    if (const auto root = pathItem(L"shell:::{679F85CB-0220-4080-B29B-5540CC05AAB6}"); root && SUCCEEDED(root->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&list)))) {
        for (ComPtr<IShellItem> item; count < 10 && list->Next(1, item.ReleaseAndGetAddressOf(), nullptr) == S_OK;) {
            Text path;
            if (FAILED(item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &path.value))) continue;
            const DWORD attributes = GetFileAttributesW(path.value);
            const bool folder = attributes != INVALID_FILE_ATTRIBUTES && attributes & FILE_ATTRIBUTE_DIRECTORY;
            if (!folder && !StrStrIW(path.value, L"645FF040-5081-101B-9F08-00AA002F954E")) continue;
            rows.add(itemName(item.Get())).add(path.value).end();
            ++count;
        }
    }
    const std::lock_guard guard(foldersLock);
    foldersText = std::move(rows.text);
    foldersBusy = false;
}

struct Thumbnail {
    HWND into = nullptr, of = nullptr;
    HTHUMBNAIL handle = nullptr;
};
std::map<unsigned, Thumbnail>& thumbnails() { static auto* t = new std::map<unsigned, Thumbnail>; return *t; }

using LivePreview = HRESULT(WINAPI*)(BOOL, HWND, HWND, UINT, RECT*);
LivePreview livePreview() {
    // Exported by number only, and not by every build
    static const auto call = reinterpret_cast<LivePreview>(GetProcAddress(GetModuleHandleW(L"dwmapi"), MAKEINTRESOURCEA(113)));
    return call;
}
bool peeking = false;
} // namespace

// The parts of an app's identity; `taskbar.blood` chooses among them.
extern "C" unsigned yasb_app(unsigned long long window, PCWSTR path, char* out, unsigned cap) {
    yasb::Apartment apartment;
    const HWND hwnd = reinterpret_cast<HWND>(window);
    const wstring program = path, aumid = aumidOf(hwnd);
    const wstring folder = endsWith(program, L"\\explorer.exe") ? folderShown(hwnd) : L"";
    const bool host = endsWith(program, L"\\mmc.exe") || endsWith(program, L"\\rundll32.exe");
    wstring name;
    if (!aumid.empty()) { if (const auto item = appItem(aumid)) name = itemName(item.Get()); }
    else if (!folder.empty()) { if (const auto item = pathItem(shellName(folder))) name = itemName(item.Get()); }
    if (name.empty() && !host && folder.empty()) {
        // A Store app runs inside ApplicationFrameHost.exe, and its own process owns a child window
        const HWND child = endsWith(program, L"\\ApplicationFrameHost.exe") ? FindWindowExW(hwnd, nullptr, L"Windows.UI.Core.CoreWindow", nullptr) : nullptr;
        name = description(child ? yasb::processPath(processOf(child)) : program);
    }
    yasb::Records row;
    row.add(aumid).add(folder).add(host ? argumentsOf(processOf(hwnd)) : L"").add(name).end();
    return yasb::give(row.text.data(), row.text.size(), out, cap);
}

// `bin` is 1 for an empty Recycle Bin and 2 for a full one, whose own icon Windows does not change.
extern "C" unsigned yasb_app_icon(PCWSTR id, PCWSTR shortcut, PCWSTR program, unsigned bin, unsigned size, BYTE* out, unsigned cap) {
    yasb::Apartment apartment;
    const App app(id);
    std::vector<BYTE> image;
    if (bin) {
        SHSTOCKICONINFO info{sizeof info};
        if (SUCCEEDED(SHGetStockIconInfo(bin == 2 ? SIID_RECYCLERFULL : SIID_RECYCLER, SHGSI_ICON | SHGSI_LARGEICON, &info))) {
            image = yasb::png(info.hIcon, size);
            DestroyIcon(info.hIcon);
        }
        return yasb::give(image.data(), image.size(), out, cap);
    }
    ComPtr<IShellItem> item;
    if (app.kind == L"aumid") item = appItem(app.value);
    if (!item && isFile(shortcut)) item = pathItem(shortcut);
    if (!item && app.kind == L"explorer") item = pathItem(shellName(app.value));
    if (!item && app.kind == L"path") {
        const wstring tool = toolFile(app.arguments);
        item = pathItem(tool.empty() ? installed(app.value) : tool);
    }
    if (!item && isFile(program)) item = pathItem(program);
    ComPtr<IShellItemImageFactory> factory;
    HBITMAP bitmap = nullptr;
    if (item && SUCCEEDED(item.As(&factory)) && SUCCEEDED(factory->GetImage({LONG(size), LONG(size)}, SIIGBF_ICONONLY, &bitmap))) {
        image = yasb::png(bitmap, size);
        DeleteObject(bitmap);
    }
    return yasb::give(image.data(), image.size(), out, cap);
}

// Starting an app can take seconds, so it has a thread of its own.
extern "C" void yasb_launch(PCWSTR id, PCWSTR shortcut, PCWSTR program, PCWSTR arguments) {
    std::thread(launch, wstring(id), wstring(shortcut), wstring(program), wstring(arguments)).detach();
}

// Goes up with every event from the shell.
extern "C" unsigned yasb_shell_events() {
    static std::once_flag once;
    std::call_once(once, [] { std::thread(watchShell).detach(); });
    return events;
}
extern "C" unsigned yasb_flashing(unsigned long long hwnd) {
    const std::lock_guard guard(flashLock);
    return flashing.count(reinterpret_cast<HWND>(hwnd)) != 0;
}
// Whether a cloaked window is on no virtual desktop: a Store app Windows started early.
extern "C" unsigned yasb_ghost(unsigned long long hwnd) {
    yasb::Apartment apartment;
    ComPtr<IVirtualDesktopManager> manager;
    GUID desktop{};
    return FAILED(CoCreateInstance(CLSID_VirtualDesktopManager, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&manager))) ||
           FAILED(manager->GetWindowDesktopId(reinterpret_cast<HWND>(hwnd), &desktop)) || IsEqualGUID(desktop, GUID_NULL);
}

// The folders in Quick Access as last read; network ones can take long to answer.
extern "C" unsigned yasb_folders(char* out, unsigned cap) {
    // Reading them loads much of Explorer, so only after a change, and now and then for a folder that went away
    static ULONGLONG written = 0;
    const ULONGLONG now = GetTickCount64(), latest = foldersWritten();
    if ((!foldersRead || now - foldersRead > 300000 || (latest != written && now - foldersRead > 15000)) && !foldersBusy.exchange(true)) {
        foldersRead = now;
        written = latest;
        std::thread(readFolders).detach();
    }
    const std::lock_guard guard(foldersLock);
    return yasb::give(foldersText.data(), foldersText.size(), out, cap);
}

// `at` is a rectangle in the window drawn into, the part of the source it shows in ten-thousandths, and the opacity.
// Returns the source's width and height, or 0. A source of 0 removes the thumbnail.
extern "C" unsigned long long yasb_thumbnail(unsigned id, unsigned long long into, unsigned long long of, const long long* at) {
    Thumbnail& t = thumbnails()[id];
    const HWND target = reinterpret_cast<HWND>(into), source = reinterpret_cast<HWND>(of);
    if (t.handle && (t.into != target || t.of != source)) {
        DwmUnregisterThumbnail(t.handle);
        t = {};
    }
    if (!source || processOf(target) != GetCurrentProcessId() ||
        (!t.handle && FAILED(DwmRegisterThumbnail(target, source, &t.handle)))) {
        if (t.handle) DwmUnregisterThumbnail(t.handle);
        thumbnails().erase(id);
        return 0;
    }
    t.into = target;
    t.of = source;
    SIZE size{};
    DWM_THUMBNAIL_PROPERTIES p{};
    if (SUCCEEDED(DwmQueryThumbnailSourceSize(t.handle, &size))) {
        p.dwFlags = DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE | DWM_TNP_VISIBLE | DWM_TNP_OPACITY | DWM_TNP_SOURCECLIENTAREAONLY;
        p.rcDestination = {LONG(at[0]), LONG(at[1]), LONG(at[2]), LONG(at[3])};
        p.rcSource = {LONG(at[4] * size.cx / 10000), LONG(at[5] * size.cy / 10000), LONG(at[6] * size.cx / 10000), LONG(at[7] * size.cy / 10000)};
        p.fVisible = at[2] > at[0] && at[3] > at[1] && at[8] > 0;
        p.opacity = BYTE(at[8]);
        if (SUCCEEDED(DwmUpdateThumbnailProperties(t.handle, &p))) return (unsigned long long)(size.cx) << 32 | unsigned(size.cy);
    }
    DwmUnregisterThumbnail(t.handle);
    thumbnails().erase(id);
    return 0;
}

extern "C" unsigned yasb_can_peek() { return livePreview() != nullptr; }
// Fades every window but this one, which goes below `top`. 0 brings them back.
extern "C" unsigned yasb_peek(unsigned long long hwnd, unsigned long long top) {
    const auto call = livePreview();
    if (!call || (!hwnd && !peeking)) return 0;
    static std::once_flag once;
    std::call_once(once, [] { std::atexit([] { if (peeking) livePreview()(FALSE, nullptr, nullptr, 3, nullptr); }); });
    const bool ok = SUCCEEDED(call(hwnd != 0, reinterpret_cast<HWND>(hwnd), reinterpret_cast<HWND>(top), 3, nullptr));
    peeking = hwnd && ok;
    return ok;
}
