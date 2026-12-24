// Notification icons. Apps send theirs to the topmost window of class Shell_TrayWnd, so a hidden one of ours takes
// the messages, keeps a copy and passes each on to Explorer's.
#include "image.h"
#include <objbase.h>
#include <shellapi.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>

namespace {
// Shell_NotifyIcon's data as it crosses processes: handles are 32 bits wide in every app
#pragma pack(push, 4)
struct Sent {
    DWORD magic, message, size, window, id, flags, callback, icon;
    WCHAR tip[128];
    DWORD state, mask;
    WCHAR info[256];
    DWORD version;
    WCHAR title[64];
    DWORD infoFlags;
    GUID guid;
    DWORD balloon;
};
struct Where { DWORD magic, message, size, padding, window, id; GUID guid; };
#pragma pack(pop)
// Older apps send less of it
constexpr size_t SMALLEST = offsetof(Sent, tip);

struct TrayIcon {
    unsigned number = 0, revision = 0;
    HWND window = nullptr;
    UINT id = 0, callback = 0, version = 0;
    DWORD state = 0;
    bool named = false;
    GUID guid{};
    std::wstring tip, path;
    std::vector<BYTE> image;
};
std::mutex lock;
std::vector<TrayIcon> icons;
unsigned numbers = 0;
std::atomic<unsigned> changes = 0;
std::atomic<HWND> own = nullptr;
// While the bars talk to Explorer themselves
std::atomic<bool> aside = false;

HWND explorerTray() {
    static HWND found = nullptr;
    if (found && IsWindow(found)) return found;
    found = nullptr;
    for (HWND h = nullptr; (h = FindWindowExW(nullptr, h, L"Shell_TrayWnd", nullptr)) != nullptr;) {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (h != own && !_wcsicmp(yasb::basename(yasb::processPath(pid)).c_str(), L"explorer.exe")) return found = h;
    }
    return nullptr;
}
LRESULT pass(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    const HWND real = explorerTray();
    // Apps retry an icon nobody took
    if (!real) return message == WM_COPYDATA ? TRUE : DefWindowProcW(hwnd, message, w, l);
    if (message == WM_USER + 372) {
        PostMessageW(real, message, w, l);
        return DefWindowProcW(hwnd, message, w, l);
    }
    return SendMessageW(real, message, w, l);
}
template<size_t N> std::wstring textOf(const WCHAR (&from)[N]) {
    std::wstring out(from, wcsnlen(from, N));
    out.erase(std::remove(out.begin(), out.end(), L'\r'), out.end());
    return out;
}
void take(const Sent& s) {
    const HWND window = reinterpret_cast<HWND>(static_cast<ULONG_PTR>(s.window));
    const bool named = s.flags & NIF_GUID;
    std::vector<BYTE> image;
    if (s.message != NIM_DELETE && s.flags & NIF_ICON && s.icon)
        image = yasb::png(reinterpret_cast<HICON>(static_cast<LONG_PTR>(static_cast<LONG>(s.icon))), 32);
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    const std::wstring path = pid ? yasb::processPath(pid) : L"";

    const std::lock_guard guard(lock);
    auto it = icons.end();
    if (named) it = std::find_if(icons.begin(), icons.end(), [&](const TrayIcon& i) { return i.named && i.guid == s.guid; });
    if (it == icons.end()) it = std::find_if(icons.begin(), icons.end(), [&](const TrayIcon& i) { return i.window == window && i.id == s.id; });
    if (s.message == NIM_DELETE) {
        if (it != icons.end()) icons.erase(it);
    } else if (s.message == NIM_ADD || s.message == NIM_MODIFY || s.message == NIM_SETVERSION) {
        if (it == icons.end()) {
            it = icons.insert(icons.end(), TrayIcon{});
            it->number = ++numbers;
        }
        TrayIcon& i = *it;
        if (window) i.window = window;
        if (s.id) i.id = s.id;
        if (!path.empty()) i.path = path;
        if (s.version > 0 && s.version <= 4) i.version = s.version;
        if (s.flags & NIF_MESSAGE) i.callback = s.callback;
        if (s.flags & NIF_ICON) {
            if (image != i.image) { i.image = std::move(image); ++i.revision; }
        }
        if (s.flags & NIF_TIP) i.tip = textOf(s.tip);
        if (named) { i.named = true; i.guid = s.guid; }
        if (s.flags & NIF_STATE) i.state = (i.state & ~s.mask) | (s.state & s.mask);
    }
    ++changes;
    yasb::wake();
}
LRESULT CALLBACK trayProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    static const UINT created = RegisterWindowMessageW(L"TaskbarCreated");
    if (message == created) {
        SetPropW(hwnd, L"TaskbandHWND", hwnd);
        return 0;
    }
    if (message == WM_TIMER) {
        // Explorer's comes back to the front now and then
        if (!aside && FindWindowW(L"Shell_TrayWnd", nullptr) != hwnd) SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        return 0;
    }
    if (message == WM_COPYDATA) {
        const auto* data = reinterpret_cast<COPYDATASTRUCT*>(l);
        if (!data || !data->cbData) return 0;
        if (data->dwData == 1 && data->lpData && data->cbData >= SMALLEST) {
            Sent s{};
            std::memcpy(&s, data->lpData, std::min<size_t>(data->cbData, sizeof s));
            take(s);
        } else if (data->dwData == 3 && data->lpData && data->cbData >= sizeof(Where)) {
            // An app asks where its icon is, to put a window beside it: where it was just clicked
            const auto* at = static_cast<const Where*>(data->lpData);
            POINT p{};
            GetCursorPos(&p);
            if (at->message == 1) return MAKELONG(p.x, p.y + 1);
            if (at->message == 2) return MAKELONG(p.x + 1, p.y - 1);
            return 0;
        }
        return pass(hwnd, message, w, l);
    }
    if (message == WM_ACTIVATEAPP || message == WM_COMMAND || message >= WM_USER) return pass(hwnd, message, w, l);
    return DefWindowProcW(hwnd, message, w, l);
}
void askApps() { SendNotifyMessageW(HWND_BROADCAST, RegisterWindowMessageW(L"TaskbarCreated"), 0, 0); }
void watchTray() {
    yasb::Apartment apartment;
    WNDCLASSW type{};
    type.lpfnWndProc = trayProc;
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"Shell_TrayWnd";
    if (!RegisterClassW(&type)) return;
    const HWND tray = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, type.lpszClassName, type.lpszClassName,
        WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 0, 0, nullptr, nullptr, type.hInstance, nullptr);
    if (!tray) return;
    own = tray;
    // Apps running as administrator, and the reverse
    for (const UINT m : {UINT(WM_COPYDATA), RegisterWindowMessageW(L"TaskbarCreated")}) ChangeWindowMessageFilterEx(tray, m, MSGFLT_ALLOW, nullptr);
    SetWindowPos(tray, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetTimer(tray, 1, 200, nullptr);
    askApps();
    for (MSG m; GetMessageW(&m, nullptr, 0, 0) > 0;) DispatchMessageW(&m);
}
void order(HWND tray, HWND after) { SetWindowPos(tray, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); }
bool shellWindow(HWND hwnd) {
    wchar_t name[64]{};
    GetClassNameW(hwnd, name, _countof(name));
    for (const wchar_t* c : {L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"}) if (!wcscmp(name, c)) return true;
    return false;
}
} // namespace

// SHAppBarMessage. It talks to the first Shell_TrayWnd it finds, and Explorer doesn't reserve space for what ours
// passes on, so ours goes behind Explorer's for that long.
extern "C" ULONG_PTR yasb_app_bar(DWORD message, APPBARDATA* data) {
    const HWND tray = own;
    if (!tray) return SHAppBarMessage(message, data);
    aside = true;
    order(tray, HWND_BOTTOM);
    const ULONG_PTR out = SHAppBarMessage(message, data);
    order(tray, HWND_TOPMOST);
    aside = false;
    // Icons may have gone past in the meantime
    if (message == ABM_SETPOS) askApps();
    return out;
}
// Goes up with every message about an icon. The first call starts listening.
extern "C" unsigned yasb_tray_changes() {
    static std::once_flag once;
    std::call_once(once, [] { std::thread(watchTray).detach(); });
    return changes;
}
extern "C" unsigned yasb_tray(char* out, unsigned cap) {
    yasb::Records rows;
    const std::lock_guard guard(lock);
    icons.erase(std::remove_if(icons.begin(), icons.end(), [](const TrayIcon& i) { return !IsWindow(i.window); }), icons.end());
    for (const TrayIcon& i : icons) {
        wchar_t guid[40] = L"";
        if (i.named) StringFromGUID2(i.guid, guid, _countof(guid));
        rows.add(i.number).add(i.revision).add(guid).add(i.path).add(i.tip).add(i.state & NIS_HIDDEN || i.image.empty() ? 1 : 0).end();
    }
    return yasb::give(rows.text.data(), rows.text.size(), out, cap);
}
extern "C" unsigned yasb_tray_image(unsigned number, BYTE* out, unsigned cap) {
    const std::lock_guard guard(lock);
    for (const TrayIcon& i : icons) if (i.number == number) return yasb::give(i.image.data(), i.image.size(), out, cap);
    return 0;
}
// 1 for a left click, 2 for a right one, 4 for the middle button and 8 for a double click. The app's process.
extern "C" unsigned yasb_tray_click(unsigned number, unsigned button) {
    TrayIcon icon;
    {
        const std::lock_guard guard(lock);
        const auto it = std::find_if(icons.begin(), icons.end(), [&](const TrayIcon& i) { return i.number == number; });
        if (it == icons.end()) return 0;
        icon = *it;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(icon.window, &pid);
    if (!pid || !icon.callback) return pid;
    // Lets the app bring its own window to the front
    AllowSetForegroundWindow(pid);
    const auto tell = [&](UINT message) {
        POINT p{};
        GetCursorPos(&p);
        const WPARAM w = icon.version > 3 ? MAKEWPARAM(p.x, p.y) : icon.id;
        const LPARAM l = icon.version > 3 ? MAKELPARAM(message, icon.id) : message;
        SendNotifyMessageW(icon.window, icon.callback, w, l);
    };
    switch (button) {
    case 1:
        tell(WM_LBUTTONDOWN);
        tell(WM_LBUTTONUP);
        if (icon.version >= 3) tell(NIN_SELECT);
        break;
    case 2:
        tell(WM_RBUTTONDOWN);
        tell(WM_RBUTTONUP);
        if (icon.version >= 3) tell(WM_CONTEXTMENU);
        break;
    case 4:
        tell(WM_MBUTTONDOWN);
        tell(WM_MBUTTONUP);
        break;
    case 8: tell(WM_LBUTTONDBLCLK); break;
    }
    return pid;
}
extern "C" void yasb_tray_refresh() { askApps(); }
// What is in front after a click: 1 a menu or the app's popup, 2 nothing yet, 3 one of ours, 4 another window, 5 none of these.
extern "C" unsigned yasb_tray_front(unsigned pid) {
    for (HWND menu = nullptr; (menu = FindWindowExW(nullptr, menu, L"#32768", nullptr)) != nullptr;) if (IsWindowVisible(menu)) return 1;
    const HWND front = GetForegroundWindow();
    if (!front) return 2;
    DWORD of = 0;
    GetWindowThreadProcessId(front, &of);
    const LONG_PTR style = GetWindowLongPtrW(front, GWL_STYLE);
    const bool visible = IsWindowVisible(front), shell = shellWindow(front), caption = (style & WS_CAPTION) != 0;
    if (visible && of == pid && !shell && style & WS_POPUP && !caption) return 1;
    if (of == GetCurrentProcessId()) return 3;
    return visible && (shell || caption) ? 4 : 5;
}
