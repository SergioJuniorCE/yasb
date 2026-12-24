// The notification center: what is in it, opening and removing notifications.
#include "app.h"
#include "worker.h"
#include <notificationactivationcallback.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Data.Xml.Dom.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.UI.Notifications.h>
#include <winrt/Windows.UI.Notifications.Management.h>
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <vector>
#pragma comment(lib, "advapi32")
#pragma comment(lib, "ole32")
#pragma comment(lib, "runtimeobject")
#pragma comment(lib, "shell32")

namespace {
using Microsoft::WRL::ComPtr;
using std::wstring;
namespace Model = winrt::Windows::ApplicationModel;
namespace Note = winrt::Windows::UI::Notifications;
namespace Xml = winrt::Windows::Data::Xml::Dom;
using Listener = Note::Management::UserNotificationListener;
using Allowed = Note::Management::UserNotificationListenerAccessStatus;

struct Item {
    unsigned id = 0;
    wstring aumid, app, title, body, attribution, stamp, logo, hero, image, launch, activation = L"foreground";
    bool circle = false;
    long long created = 0;
};
struct Center {
    std::mutex lock;
    bool started = false, allowed = true;
    unsigned count = 0;
    std::vector<Item> items;
};
Center& center() { static auto* c = new Center; return *c; }
yasb::Worker& worker() { static auto* w = new yasb::Worker; return *w; }
std::atomic<unsigned> changes = 0;

wstring trimmed(const wstring& text) {
    const auto space = [](wchar_t c) { return iswspace(c) != 0; };
    const auto from = std::find_if_not(text.begin(), text.end(), space);
    const auto to = std::find_if_not(text.rbegin(), text.rend(), space).base();
    return from < to ? wstring(from, to) : wstring();
}
wstring lower(wstring text) { CharLowerW(text.data()); return text; }

// One toast as its app sent it.
struct Toast {
    std::vector<wstring> texts;
    wstring launch, activation, stamp, attribution, logo, hero, image;
    bool circle = false;
};
wstring value(const Xml::XmlElement& e, PCWSTR name) { return wstring(e.GetAttribute(name)); }
Toast readToast(const Xml::XmlDocument& document) {
    Toast t;
    const auto root = document.DocumentElement();
    t.launch = value(root, L"launch");
    t.activation = value(root, L"activationType");
    t.stamp = value(root, L"displayTimestamp");
    for (const auto& node : root.SelectNodes(L"visual/binding/text")) {
        const wstring text = trimmed(wstring(node.InnerText()));
        if (value(node.as<Xml::XmlElement>(), L"placement") == L"attribution") { if (t.attribution.empty()) t.attribution = text; }
        else if (!text.empty()) t.texts.push_back(text);
    }
    const auto node = root.SelectSingleNode(L"visual/binding");
    if (!node) return t;
    // The templates of Windows 8 have one picture, shown where the logo goes
    const bool old = value(node.as<Xml::XmlElement>(), L"template").rfind(L"ToastImageAndText", 0) == 0;
    bool any = false;
    for (const auto& child : node.SelectNodes(L"image")) {
        const auto image = child.as<Xml::XmlElement>();
        const wstring place = old ? L"appLogoOverride" : value(image, L"placement"), source = value(image, L"src");
        if (place == L"appLogoOverride" && t.logo.empty()) { t.logo = source; t.circle = value(image, L"hint-crop") == L"circle"; }
        else if (place == L"hero" && t.hero.empty()) t.hero = source;
        else if (place.empty() && !any) { t.image = source; any = true; }
        if (old) break;
    }
    return t;
}

wstring decoded(const wstring& text) {
    const std::string in = yasb::utf8(text);
    std::string out;
    const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; };
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%' && i + 2 < in.size() && digit(in[i + 1]) >= 0 && digit(in[i + 2]) >= 0) {
            out += char(digit(in[i + 1]) * 16 + digit(in[i + 2]));
            i += 2;
        } else out += in[i];
    }
    return wstring(winrt::to_hstring(out));
}
wstring installFolder(const wstring& aumid) {
    wstring out;
    yasb::attempt([&] { out = Model::AppInfo::GetFromAppUserModelId(aumid).Package().InstalledPath(); });
    return out;
}
wstring localData() {
    PWSTR path = nullptr;
    SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path);
    const wstring out = path ? path : L"";
    CoTaskMemFree(path);
    return out;
}
// Windows notes where it put the pictures from the web that it showed.
wstring downloaded(const wstring& url) {
    constexpr PCWSTR root = L"Software\\Microsoft\\Windows\\CurrentVersion\\PushNotifications\\wpnidm";
    HKEY key = nullptr;
    wstring out;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, root, 0, KEY_READ, &key)) return out;
    wchar_t name[256], text[2100];
    for (DWORD i = 0; out.empty(); ++i) {
        DWORD size = _countof(name);
        if (RegEnumKeyExW(key, i, name, &size, nullptr, nullptr, nullptr, nullptr)) break;
        size = sizeof text;
        if (RegGetValueW(key, name, L"Url", RRF_RT_REG_SZ, nullptr, text, &size)) continue;
        const wstring saved = text;
        if ((saved.rfind(L"wpnidm:", 0) == 0 ? saved.substr(7) : saved) != url) continue;
        size = sizeof text;
        if (!RegGetValueW(key, name, L"LocalPath", RRF_RT_REG_SZ, nullptr, text, &size)) out = text;
    }
    RegCloseKey(key);
    return out;
}
bool onDrive(const wstring& path) { return path.size() > 3 && iswalpha(path[0]) && path[1] == L':' && (path[2] == L'\\' || path[2] == L'/'); }
// The file on this PC that a picture is in, or empty. A sender chooses the address, so nothing on another computer is
// opened: Windows would hand that computer the account's credentials.
wstring picture(const wstring& address, const wstring& aumid, const wstring& family) {
    const wstring source = trimmed(address);
    const size_t colon = source.find(L':');
    if (source.empty() || colon == wstring::npos) return {};
    const wstring scheme = lower(source.substr(0, colon));
    wstring server, rest = source.substr(colon + 1), path, root;
    if (rest.rfind(L"//", 0) == 0) {
        const size_t slash = rest.find(L'/', 2);
        server = rest.substr(2, slash == wstring::npos ? wstring::npos : slash - 2);
        rest = slash == wstring::npos ? L"" : rest.substr(slash);
    }
    rest = decoded(rest.substr(0, rest.find_first_of(L"?#")));
    rest.erase(0, std::min(rest.find_first_not_of(L'/'), rest.size()));
    if (scheme.size() == 1) path = source;
    else if (scheme == L"file" && server.empty()) path = rest;
    else if (scheme == L"ms-appx" && !family.empty()) {
        root = installFolder(aumid);
        if (root.empty()) return {};
        path = root + L"\\" + rest;
    } else if (scheme == L"ms-appdata" && !family.empty() && lower(rest).rfind(L"local/", 0) == 0) {
        root = localData() + L"\\Packages\\" + family + L"\\LocalState";
        path = root + L"\\" + rest.substr(6);
    } else if (scheme == L"http" || scheme == L"https") {
        root = localData() + L"\\Microsoft\\Windows\\Notifications\\wpnidm";
        path = downloaded(source);
    }
    if (!onDrive(path) || std::any_of(path.begin(), path.end(), [](wchar_t c) { return c < 32; })) return {};
    std::error_code error;
    const wstring real = std::filesystem::canonical(path, error).wstring();
    if (error || !onDrive(real) || !std::filesystem::is_regular_file(real, error)) return {};
    if (!root.empty()) {
        const wstring inside = lower(std::filesystem::canonical(root, error).wstring()) + L"\\";
        if (error || lower(real).rfind(inside, 0) != 0) return {};
    }
    return real;
}

struct App { wstring aumid, name, family; };
App appOf(const Note::UserNotification& n) {
    App out;
    // A sender that Windows doesn't know has none
    yasb::attempt([&] {
        const auto info = n.AppInfo();
        out = {wstring(info.AppUserModelId()), wstring(info.DisplayInfo().DisplayName()), wstring(info.PackageFamilyName())};
    });
    return out;
}
std::vector<wstring> textsOf(const Note::UserNotification& n) {
    std::vector<wstring> out;
    yasb::attempt([&] {
        const auto binding = n.Notification().Visual().GetBinding(Note::KnownNotificationBindings::ToastGeneric());
        if (binding) for (const auto& e : binding.GetTextElements()) { wstring text = trimmed(wstring(e.Text())); if (!text.empty()) out.push_back(std::move(text)); }
    });
    return out;
}
// The newest toasts of an app, newest first. They have no ids.
std::vector<Toast> history(const wstring& aumid, size_t count) {
    std::vector<Toast> out;
    if (aumid.empty()) return out;
    yasb::attempt([&] {
        for (const auto& toast : Note::ToastNotificationManager::History().GetHistory(aumid)) {
            if (out.size() >= count) break;
            // Windows empties the oldest
            yasb::attempt([&] { if (toast.Content().DocumentElement()) out.push_back(readToast(toast.Content())); });
        }
    });
    return out;
}

std::atomic<bool> readWaits = false;
void read() {
    Center& c = center();
    const auto listener = Listener::Current();
    const bool allowed = listener.GetAccessStatus() == Allowed::Allowed;
    std::vector<Item> items;
    if (allowed) {
        static auto* apps = new std::map<unsigned, App>;
        std::vector<Note::UserNotification> all;
        for (const auto& n : listener.GetNotificationsAsync(Note::NotificationKinds::Toast).get()) all.push_back(n);
        std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.CreationTime() > b.CreationTime(); });
        std::map<unsigned, App> now;
        std::map<wstring, size_t> count;
        for (const auto& n : all) {
            // Asking whose it is takes another process's time, and it never changes
            const auto known = apps->find(n.Id());
            const App& app = now[n.Id()] = known == apps->end() ? appOf(n) : known->second;
            ++count[app.aumid];
        }
        *apps = std::move(now);
        std::map<wstring, std::vector<Toast>> toasts;
        for (const auto& [aumid, n] : count) toasts[aumid] = history(aumid, n);
        for (const auto& n : all) {
            const App& app = (*apps)[n.Id()];
            Item item;
            item.id = n.Id();
            item.aumid = app.aumid;
            item.app = app.name;
            item.created = winrt::clock::to_sys(n.CreationTime()).time_since_epoch() / std::chrono::milliseconds(1);
            const auto texts = textsOf(n);
            for (size_t i = 0; i < texts.size(); ++i) {
                if (i == 0) item.title = texts[i];
                else item.body += (i > 1 ? L"\n" : L"") + texts[i];
            }
            auto& mine = toasts[app.aumid];
            const auto toast = std::find_if(mine.begin(), mine.end(), [&](const Toast& t) { return t.texts == texts; });
            if (toast != mine.end()) {
                item.launch = toast->launch;
                if (!toast->activation.empty()) item.activation = toast->activation;
                item.stamp = toast->stamp;
                item.attribution = toast->attribution;
                item.logo = picture(toast->logo, app.aumid, app.family);
                item.circle = toast->circle;
                item.hero = picture(toast->hero, app.aumid, app.family);
                item.image = picture(toast->image, app.aumid, app.family);
                mine.erase(toast);
            }
            items.push_back(std::move(item));
        }
    }
    const std::lock_guard guard(c.lock);
    c.allowed = allowed;
    c.items = std::move(items);
    ++changes;
    yasb::wake();
}
// A burst of changes is read once
void readSoon() { if (!readWaits.exchange(true)) worker().submit([] { Sleep(100); readWaits = false; read(); }); }

LONG NTAPI totalChanged(ULONGLONG, ULONG, const GUID*, void*, const void* data, ULONG size) {
    Center& c = center();
    if (data && size >= 4) {
        const std::lock_guard guard(c.lock);
        c.count = *static_cast<const ULONG*>(data);
        ++changes;
    }
    readSoon();
    return 0;
}
void start() {
    yasb::attempt([] { Listener::Current().RequestAccessAsync().get(); });
    // Undocumented: how many Windows 11 has in the notification center, and Windows 10 unread
    using Subscribe = LONG(NTAPI*)(void**, ULONGLONG, ULONG, decltype(&totalChanged), void*, const GUID*, ULONG, ULONG);
    const auto subscribe = reinterpret_cast<Subscribe>(GetProcAddress(GetModuleHandleW(L"ntdll"), "RtlSubscribeWnfStateChangeNotification"));
    void* subscription = nullptr;
    if (subscribe && subscribe(&subscription, 0x0D83063EA3B8D035, 0, totalChanged, nullptr, nullptr, 0, 0))
        subscribe(&subscription, 0x0D83063EA3BC1035, 0, totalChanged, nullptr, nullptr, 0, 0);
    read();
}

// Opening one, on a thread of its own.

bool open(const wstring& target) {
    SHELLEXECUTEINFOW info{sizeof info};
    info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.lpFile = target.c_str();
    info.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&info);
}
// At least two letters, so a drive is not taken for one. A file: address is a program or document the sender chose.
bool isLink(const wstring& text) {
    const size_t colon = text.find(L':');
    if (colon == wstring::npos || colon < 2 || !iswalpha(text[0])) return false;
    for (size_t i = 0; i < colon; ++i) if (text[i] > 127 || (!iswalnum(text[i]) && !wcschr(L"+.-", text[i]))) return false;
    return lower(text.substr(0, colon)) != L"file";
}
bool manifestActivator(const wstring& aumid, CLSID& out) {
    const size_t bang = aumid.find(L'!');
    const wstring folder = bang == wstring::npos ? L"" : installFolder(aumid);
    if (folder.empty()) return false;
    std::ifstream in((folder + L"\\AppxManifest.xml").c_str(), std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    if (text.rfind("\xEF\xBB\xBF", 0) == 0) text.erase(0, 3);
    bool found = false;
    yasb::attempt([&] {
        Xml::XmlDocument document;
        document.LoadXml(winrt::to_hstring(text));
        for (const auto& app : document.SelectNodes(L"//*[local-name()='Application']")) {
            if (value(app.as<Xml::XmlElement>(), L"Id") != aumid.substr(bang + 1)) continue;
            const auto node = app.SelectSingleNode(L".//*[local-name()='ToastNotificationActivation']");
            found = node && SUCCEEDED(CLSIDFromString((L"{" + value(node.as<Xml::XmlElement>(), L"ToastActivatorCLSID") + L"}").c_str(), &out));
            return;
        }
    });
    return found;
}
// The COM class an app registered for its toasts: in the registry, on its shortcut in Start, or in its manifest.
bool findActivator(const wstring& aumid, CLSID& out) {
    wchar_t text[64];
    DWORD size = sizeof text;
    if (aumid.empty()) return false;
    if (!RegGetValueW(HKEY_CLASSES_ROOT, (L"AppUserModelId\\" + aumid).c_str(), L"CustomActivator", RRF_RT_REG_SZ, nullptr, text, &size) &&
        SUCCEEDED(CLSIDFromString(text, &out))) return true;
    for (const auto& id : {FOLDERID_Programs, FOLDERID_CommonPrograms}) {
        PWSTR folder = nullptr;
        SHGetKnownFolderPath(id, 0, nullptr, &folder);
        const std::filesystem::path root = folder ? folder : L"";
        CoTaskMemFree(folder);
        std::error_code error;
        for (std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error)) {
            if (_wcsicmp(it->path().extension().c_str(), L".lnk")) continue;
            ComPtr<IPropertyStore> store;
            if (FAILED(SHGetPropertyStoreFromParsingName(it->path().c_str(), nullptr, GPS_DEFAULT, IID_PPV_ARGS(&store)))) continue;
            PROPVARIANT name{}, activator{};
            const bool mine = SUCCEEDED(store->GetValue(PKEY_AppUserModel_ID, &name)) && name.vt == VT_LPWSTR && name.pwszVal && aumid == name.pwszVal;
            const bool has = mine && SUCCEEDED(store->GetValue(PKEY_AppUserModel_ToastActivatorCLSID, &activator)) && activator.vt == VT_CLSID && activator.puuid;
            if (has) out = *activator.puuid;
            PropVariantClear(&name);
            PropVariantClear(&activator);
            if (has) return true;
        }
    }
    return manifestActivator(aumid, out);
}
bool handToApp(const Item& item) {
    if (item.activation == L"protocol") {
        if (!isLink(item.launch)) return false;
        AllowSetForegroundWindow(ASFW_ANY);
        return open(item.launch);
    }
    if (item.activation != L"foreground" && item.activation != L"background") return false;
    CLSID id{};
    ComPtr<INotificationActivationCallback> activator;
    // In a process of the app's own: its code never runs in the bar
    if (!findActivator(item.aumid, id) || FAILED(CoCreateInstance(id, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&activator)))) return false;
    AllowSetForegroundWindow(ASFW_ANY);
    return SUCCEEDED(activator->Activate(item.aumid.c_str(), item.launch.c_str(), nullptr, 0));
}
// Brings the app's window to the front, or starts the app.
bool showApp(const wstring& aumid) {
    if (aumid.empty()) return false;
    ComPtr<IShellItem2> entry;
    wstring program = lower(aumid).ends_with(L".exe") ? lower(yasb::basename(aumid)) : L"";
    if (SUCCEEDED(SHCreateItemInKnownFolder(FOLDERID_AppsFolder, 0, aumid.c_str(), IID_PPV_ARGS(&entry))) && program.empty()) {
        PWSTR target = nullptr;
        if (SUCCEEDED(entry->GetString(PKEY_Link_TargetParsingPath, &target)) && target) program = lower(yasb::basename(target));
        CoTaskMemFree(target);
    }
    struct Search { const wstring& aumid; const wstring& program; HWND exact = nullptr, near_ = nullptr; } search{aumid, program};
    EnumWindows([](HWND hwnd, LPARAM data) -> BOOL {
        Search& s = *reinterpret_cast<Search*>(data);
        wchar_t type[64]{};
        GetClassNameW(hwnd, type, _countof(type));
        // A minimized Store app leaves this behind, and its frame is the one to restore
        if (!IsWindowVisible(hwnd) || !wcscmp(type, L"Windows.UI.Core.CoreWindow")) return TRUE;
        if (yasb::aumidOf(hwnd) == s.aumid) { s.exact = hwnd; return FALSE; }
        if (!s.near_ && !s.program.empty() && GetWindowTextLengthW(hwnd) && lower(yasb::basename(yasb::processPath(yasb::processOf(hwnd)))) == s.program) s.near_ = hwnd;
        return TRUE;
    }, reinterpret_cast<LPARAM>(&search));
    if (const HWND hwnd = search.exact ? search.exact : search.near_) {
        if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
        SetForegroundWindow(hwnd);
        return true;
    }
    return entry && open(L"shell:AppsFolder\\" + aumid);
}
void removeOne(unsigned id) {
    worker().submit([id] {
        yasb::attempt([id] { Listener::Current().RemoveNotification(id); });
        readSoon();
    });
}
void activate(unsigned id) {
    Center& c = center();
    Item item;
    {
        const std::lock_guard guard(c.lock);
        const auto it = std::find_if(c.items.begin(), c.items.end(), [&](const Item& i) { return i.id == id; });
        if (it == c.items.end()) return;
        item = *it;
    }
    std::thread([item = std::move(item)] {
        winrt::init_apartment(winrt::apartment_type::single_threaded);
        yasb::attempt([&] {
            bool done = handToApp(item);
            // Without arguments the app can't tell which one was clicked, so its window comes to the front too
            if (!done || item.launch.empty()) done = showApp(item.aumid) || done;
            if (done) removeOne(item.id);
        });
    }).detach();
}
// All of them, or those of one app; an empty name is for senders that Windows doesn't know.
void clear(bool all, const wstring& aumid) {
    worker().submit([all, aumid] {
        Center& c = center();
        std::set<wstring> apps;
        std::vector<unsigned> rest;
        {
            const std::lock_guard guard(c.lock);
            for (const Item& i : c.items) {
                if (!all && i.aumid != aumid) continue;
                if (i.aumid.empty()) rest.push_back(i.id); else apps.insert(i.aumid);
            }
        }
        for (const wstring& app : apps) yasb::attempt([&] { Note::ToastNotificationManager::History().Clear(app); });
        const auto listener = Listener::Current();
        if (all) yasb::attempt([&] {
            rest.clear();
            for (const auto& n : listener.GetNotificationsAsync(Note::NotificationKinds::Toast).get()) rest.push_back(n.Id());
        });
        for (const unsigned id : rest) yasb::attempt([&] { listener.RemoveNotification(id); });
        readSoon();
    });
}
} // namespace

// Goes up with every change.
extern "C" unsigned yasb_notification_changes() {
    Center& c = center();
    const std::lock_guard guard(c.lock);
    if (!c.started) { c.started = true; worker().submit(start); }
    return changes;
}
// Whether Windows lets apps read them and how many it counts, and then each, newest first. A line break is U+2028.
extern "C" unsigned yasb_notifications(char* out, unsigned cap) {
    Center& c = center();
    const std::lock_guard guard(c.lock);
    yasb::Records rows;
    rows.add(c.allowed).add(c.count).end();
    size_t whole = rows.text.size();
    for (const Item& i : c.items) {
        wstring body = i.body;
        std::replace(body.begin(), body.end(), L'\n', L'\u2028');
        rows.add(i.id).add(i.aumid).add(i.app).add(i.title).add(body).add(i.attribution).add(i.created).add(i.stamp)
            .add(i.logo).add(i.circle).add(i.hero).add(i.image).end();
        // The newest that fit
        if (rows.text.size() > cap) break;
        whole = rows.text.size();
    }
    return yasb::give(rows.text.data(), whole, out, cap);
}
// 1 read again, 2 remove one, 3 open one, 4 remove an app's, 5 remove all, 6 open Windows' own.
extern "C" void yasb_notification_do(unsigned what, unsigned id, PCWSTR app) {
    switch (what) {
    case 1: readSoon(); break;
    case 2: removeOne(id); break;
    case 3: activate(id); break;
    case 4: clear(false, app); break;
    case 5: clear(true, L""); break;
    case 6: std::thread([] { winrt::init_apartment(winrt::apartment_type::single_threaded); open(L"ms-actioncenter:"); }).detach(); break;
    }
}
