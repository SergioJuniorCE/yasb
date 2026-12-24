// Virtual desktops. Windows offers these through undocumented interfaces whose methods move between versions, so they
// are called by their place in a table. A thread of its own asks Explorer; the bar only takes copies.
// Places and ids from https://github.com/Ciantic/VirtualDesktopAccessor
#include "image.h"
#include <hstring.h>
#include <objectarray.h>
#include <servprov.h>
#include <winstring.h>
#include <atomic>
#include <algorithm>
#include <chrono>
#include <mutex>
#include <set>
#include <thread>
#pragma comment(lib, "runtimeobject")

namespace {
using Microsoft::WRL::ComPtr;

GUID id(PCWSTR text) { GUID g{}; CLSIDFromString(text, &g); return g; }
struct Layout {
    PCWSTR manager, desktop;
    int current, all, go, create, remove, find, name, wallpaper, wallpapers, nameOf;
    // Takes a monitor first, always null for all of them
    bool monitor;
};
const PCWSTR WINDOWS11 = L"{3F07F4BE-B107-441A-AF0F-39D82529072C}";
const Layout LAYOUTS[] = {
    {L"{53F5CA0B-158F-4124-900C-057158060B27}", WINDOWS11, 6, 7, 9, 11, 13, 14, 16, 17, 18, 5, false},                                  // 24H2
    {L"{4970BA3D-FD4E-4647-BEA3-D89076EF4B9C}", WINDOWS11, 6, 7, 9, 10, 12, 13, 15, 16, 17, 5, false},                                  // 23H2
    {L"{A3175F2D-239C-4BD2-8AA0-EEBA8B0B138E}", WINDOWS11, 6, 7, 9, 10, 12, 13, 15, 16, 17, 5, false},                                  // 22H2
    {L"{B2F925B9-5A0F-4D2E-9F4D-2B1507593C10}", L"{536D3495-B208-4CC9-AE26-DE8111275BF8}", 6, 7, 9, 10, 12, 13, 15, 16, 17, 6, true},   // 21H2
    {L"{F31574D6-B682-4CDC-BD56-1827860ABEC6}", L"{FF72FFDD-BE7E-43FC-9C03-AD81681E88E4}", 6, 7, 9, 10, 11, 12, 0, 0, 0, 0, false},     // Windows 10
};
constexpr int MOVE = 4;

template<class... A> HRESULT call(IUnknown* on, int place, A... args) {
    using Method = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, A...);
    return (*reinterpret_cast<Method**>(on))[place](on, args...);
}
struct Name {
    HSTRING value = nullptr;
    Name() = default;
    explicit Name(const std::wstring& text) { WindowsCreateString(text.data(), UINT32(text.size()), &value); }
    ~Name() { WindowsDeleteString(value); }
    std::wstring text() const { UINT32 n = 0; const wchar_t* p = WindowsGetStringRawBuffer(value, &n); return {p, n}; }
};
struct Text { LPWSTR value = nullptr; ~Text() { CoTaskMemFree(value); } };

struct Order { unsigned command; int number; HWND window; std::wstring text; };
struct Shared {
    std::mutex lock;
    const HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::vector<Order> orders;
    std::string text;
    ULONGLONG wanted = 0;
    bool started = false;
};
Shared& shared() { static auto* s = new Shared; return *s; }

class Shell {
    const Layout* layout = nullptr;
    ComPtr<IUnknown> manager, renamer, views, pinned;
    struct Desktop { GUID guid{}; std::wstring name; };

    ComPtr<IUnknown> current() {
        ComPtr<IUnknown> d;
        if (layout->monitor) call(manager.Get(), layout->current, HMONITOR(nullptr), d.GetAddressOf());
        else call(manager.Get(), layout->current, d.GetAddressOf());
        return d;
    }
    ComPtr<IUnknown> find(const GUID& guid) {
        ComPtr<IUnknown> d;
        call(manager.Get(), layout->find, &guid, d.GetAddressOf());
        return d;
    }
    static GUID guidOf(IUnknown* desktop) { GUID g{}; if (desktop) call(desktop, 4, &g); return g; }
    bool list(std::vector<Desktop>& out) {
        ComPtr<IObjectArray> array;
        UINT count = 0;
        const HRESULT got = layout->monitor ? call(manager.Get(), layout->all, HMONITOR(nullptr), array.GetAddressOf())
                                            : call(manager.Get(), layout->all, array.GetAddressOf());
        if (FAILED(got) || !array || FAILED(array->GetCount(&count))) return false;
        for (UINT i = 0; i < count; ++i) {
            ComPtr<IUnknown> d, named;
            if (FAILED(array->GetAt(i, id(layout->desktop), reinterpret_cast<void**>(d.GetAddressOf())))) return false;
            Desktop desktop{guidOf(d.Get())};
            Name name;
            if (layout->nameOf) call(d.Get(), layout->nameOf, &name.value);
            // Windows 10 names them through a second interface
            else if (SUCCEEDED(d->QueryInterface(id(L"{31EBDE3F-6EC3-4CBD-B9FB-0EF6D09B41F4}"), reinterpret_cast<void**>(named.GetAddressOf()))))
                call(named.Get(), 5, &name.value);
            desktop.name = name.text();
            out.push_back(std::move(desktop));
        }
        return true;
    }
    ComPtr<IUnknown> viewOf(HWND hwnd) {
        ComPtr<IUnknown> view;
        if (hwnd) call(views.Get(), 6, hwnd, view.GetAddressOf());
        return view;
    }
    bool viewPinned(IUnknown* view) { BOOL yes = FALSE; call(pinned.Get(), 6, view, &yes); return yes; }
    bool appPinned(IUnknown* view) {
        Text app;
        BOOL yes = FALSE;
        if (SUCCEEDED(call(view, 17, &app.value)) && app.value) call(pinned.Get(), 3, LPCWSTR(app.value), &yes);
        return yes;
    }
    std::vector<GUID> populated() {
        std::vector<GUID> out;
        ComPtr<IObjectArray> array;
        UINT count = 0;
        if (FAILED(call(views.Get(), 4, array.GetAddressOf())) || !array || FAILED(array->GetCount(&count))) return out;
        for (UINT i = 0; i < count; ++i) {
            ComPtr<IUnknown> view;
            UINT shown = 0;
            GUID guid{};
            if (FAILED(array->GetAt(i, id(L"{372E1D3B-38D3-42E4-A15B-8AB2B178F513}"), reinterpret_cast<void**>(view.GetAddressOf()))) ||
                FAILED(call(view.Get(), 27, &shown)) || !shown || FAILED(call(view.Get(), 25, &guid)) ||
                std::find(out.begin(), out.end(), guid) != out.end() || viewPinned(view.Get()) || appPinned(view.Get())) continue;
            out.push_back(guid);
        }
        return out;
    }

public:
    bool open() {
        if (manager) return true;
        ComPtr<IServiceProvider> shell;
        if (FAILED(CoCreateInstance(id(L"{C2F03A33-21F5-47FA-B4BB-156362A2F239}"), nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&shell)))) return false;
        const GUID service = id(L"{C5E0CDCA-7B6E-41B2-9FC4-D93975CC467B}"), collection = id(L"{1841C6D7-4F9D-42C0-AF41-8747538F10E5}");
        ComPtr<IUnknown> found;
        const Layout* fits = nullptr;
        for (const Layout& l : LAYOUTS) {
            if (SUCCEEDED(shell->QueryService(service, id(l.manager), reinterpret_cast<void**>(found.ReleaseAndGetAddressOf()))) && found) { fits = &l; break; }
        }
        if (!fits ||
            FAILED(shell->QueryService(collection, collection, reinterpret_cast<void**>(views.ReleaseAndGetAddressOf()))) ||
            FAILED(shell->QueryService(id(L"{B5A399E7-1C87-46B8-88E9-FC5747B171BD}"), id(L"{4CE81583-1E4C-4632-A621-07A53543148F}"),
                reinterpret_cast<void**>(pinned.ReleaseAndGetAddressOf())))) return false;
        if (!fits->name) shell->QueryService(service, id(L"{0F3A72B0-4566-487E-9A33-4ED302F6D6CE}"), reinterpret_cast<void**>(renamer.ReleaseAndGetAddressOf()));
        layout = fits;
        manager = found;
        return true;
    }
    // Explorer has restarted
    void close() { manager.Reset(); renamer.Reset(); views.Reset(); pinned.Reset(); }

    std::string read() {
        std::vector<Desktop> desktops;
        if (!list(desktops)) { close(); return {}; }
        yasb::Records rows;
        const HWND front = GetAncestor(GetForegroundWindow(), GA_ROOTOWNER);
        DWORD pid = 0;
        GetWindowThreadProcessId(front, &pid);
        // A menu of ours takes the focus from the window it is about, so that one is reported until another comes
        static HWND last = nullptr;
        if (pid && pid != GetCurrentProcessId()) last = front;
        const auto view = IsWindow(last) ? viewOf(last) : nullptr;
        rows.add(L"front").add(view ? reinterpret_cast<unsigned long long>(last) : 0ull).add(view && viewPinned(view.Get())).add(view && appPinned(view.Get()))
            .add(layout->wallpaper != 0).end();
        const GUID now = guidOf(current().Get());
        const auto used = populated();
        for (const Desktop& d : desktops)
            rows.add(d.name).add(std::find(used.begin(), used.end(), d.guid) != used.end()).add(d.guid == now).end();
        return rows.text;
    }
    void obey(const Order& order) {
        std::vector<Desktop> desktops;
        if (!list(desktops)) { close(); return; }
        const bool known = order.number >= 1 && size_t(order.number) <= desktops.size();
        const auto target = known ? find(desktops[size_t(order.number) - 1].guid) : nullptr;
        const auto view = viewOf(order.window);
        Text app;
        const Name text(order.text);
        IUnknown* m = manager.Get();
        switch (order.command) {
        case 1:
            if (!target) return;
            // Stops the focus staying behind on the old desktop
            AllowSetForegroundWindow(ASFW_ANY);
            if (layout->monitor) call(m, layout->go, HMONITOR(nullptr), target.Get()); else call(m, layout->go, target.Get());
            break;
        case 2: {
            ComPtr<IUnknown> made;
            if (layout->monitor) call(m, layout->create, HMONITOR(nullptr), made.GetAddressOf()); else call(m, layout->create, made.GetAddressOf());
            break;
        }
        case 3:
            if (target && desktops.size() > 1) {
                const auto other = find(desktops[order.number == 1 ? 1 : size_t(order.number) - 2].guid);
                if (other) call(m, layout->remove, target.Get(), other.Get());
            }
            break;
        case 4:
            if (!target) return;
            if (layout->name) call(m, layout->name, target.Get(), text.value);
            else if (renamer) call(renamer.Get(), 14, target.Get(), text.value);
            break;
        case 5: if (target && view) call(m, MOVE, view.Get(), target.Get()); break;
        case 6: if (view) call(pinned.Get(), viewPinned(view.Get()) ? 8 : 7, view.Get()); break;
        case 7: if (view && SUCCEEDED(call(view.Get(), 17, &app.value)) && app.value) call(pinned.Get(), appPinned(view.Get()) ? 5 : 4, LPCWSTR(app.value)); break;
        case 8: if (target && layout->wallpaper) call(m, layout->wallpaper, target.Get(), text.value); break;
        case 9: if (layout->wallpapers) call(m, layout->wallpapers, text.value); break;
        }
    }
};

void watchDesktops() {
    yasb::Apartment apartment;
    Shell shell;
    Shared& s = shared();
    // Explorer keeps the desktops, and which is shown, in one of these. Asking it for all of them costs far more
    std::vector<HANDLE> events{s.wake};
    std::vector<HKEY> keys;
    const auto listen = [&](size_t i) { return !RegNotifyChangeKeyValue(keys[i], TRUE, REG_NOTIFY_CHANGE_NAME | REG_NOTIFY_CHANGE_LAST_SET, events[i + 1], TRUE); };
    for (const PCWSTR path : {L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\VirtualDesktops", L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\SessionInfo"}) {
        HKEY key;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, path, 0, KEY_NOTIFY, &key)) continue;
        keys.push_back(key);
        events.push_back(CreateEventW(nullptr, FALSE, FALSE, nullptr));
        listen(keys.size() - 1);
    }
    HWND front = nullptr;
    ULONGLONG read = 0;
    for (;;) {
        // A call from Explorer comes as a message
        const DWORD which = MsgWaitForMultipleObjects(DWORD(events.size()), events.data(), FALSE, 200, QS_ALLINPUT);
        if (which == WAIT_FAILED) Sleep(200);
        if (which > 0 && which < events.size()) listen(which - 1);
        for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
        std::vector<Order> orders;
        {
            const std::lock_guard guard(s.lock);
            // Rests while no bar shows them
            if (s.orders.empty() && GetTickCount64() - s.wanted > 3000) continue;
            orders.swap(s.orders);
        }
        // The last look is for windows that moved without coming to the front
        const HWND now = GetForegroundWindow();
        if (which >= events.size() && orders.empty() && now == front && GetTickCount64() - read < 1000) continue;
        front = now;
        read = GetTickCount64();
        std::string text;
        if (shell.open()) {
            for (const Order& order : orders) shell.obey(order);
            if (shell.open()) text = shell.read();
        }
        // Lets an apartment-bound call from Explorer through
        for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
        const std::lock_guard guard(s.lock);
        if (s.text == text) continue;
        s.text = std::move(text);
        yasb::wake();
    }
}
void startDesktops(Shared& s) {
    s.wanted = GetTickCount64();
    if (!s.started) { s.started = true; std::thread(watchDesktops).detach(); }
}
} // namespace

extern "C" unsigned yasb_desktops(char* out, unsigned cap) {
    Shared& s = shared();
    const std::lock_guard guard(s.lock);
    startDesktops(s);
    return yasb::give(s.text.data(), s.text.size(), out, cap);
}
// The commands are those of `desktop_order` in Blood.
extern "C" void yasb_desktop(unsigned command, unsigned number, unsigned long long window, PCWSTR text) {
    Shared& s = shared();
    const std::lock_guard guard(s.lock);
    startDesktops(s);
    s.orders.push_back({command, int(number), reinterpret_cast<HWND>(window), text});
    SetEvent(s.wake);
}
