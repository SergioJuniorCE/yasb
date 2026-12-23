// The internet connection, and Wi-Fi: its switch, the networks in reach, and joining, leaving and forgetting them.
#define NOMINMAX
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#include "worker.h"
#include <wlanapi.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Devices.WiFi.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Networking.Connectivity.h>
#include <winrt/Windows.Security.Authorization.AppCapabilityAccess.h>
#include <winrt/Windows.Security.Credentials.h>
#include <algorithm>
#include <chrono>
#include <map>
#include <optional>
#include <vector>
#pragma comment(lib, "iphlpapi")
#pragma comment(lib, "ole32")
#pragma comment(lib, "runtimeobject")

namespace {
using std::wstring;
namespace Net = winrt::Windows::Networking::Connectivity;
namespace Radios = winrt::Windows::Devices::Radios;
namespace WiFi = winrt::Windows::Devices::WiFi;
namespace Access = winrt::Windows::Security::Authorization::AppCapabilityAccess;

// Windows Server may lack the library, so it is looked for while running.
struct Api {
    HMODULE dll = LoadLibraryExW(L"wlanapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
#define YASB_WLAN(name) decltype(&::name) name = reinterpret_cast<decltype(&::name)>(dll ? GetProcAddress(dll, #name) : nullptr)
    YASB_WLAN(WlanOpenHandle);
    YASB_WLAN(WlanCloseHandle);
    YASB_WLAN(WlanEnumInterfaces);
    YASB_WLAN(WlanFreeMemory);
    YASB_WLAN(WlanGetAvailableNetworkList);
    YASB_WLAN(WlanGetProfile);
    YASB_WLAN(WlanSetProfile);
    YASB_WLAN(WlanDeleteProfile);
    YASB_WLAN(WlanRegisterNotification);
    YASB_WLAN(WlanScan);
#undef YASB_WLAN
    bool ready() const {
        return WlanOpenHandle && WlanCloseHandle && WlanEnumInterfaces && WlanFreeMemory && WlanGetAvailableNetworkList &&
            WlanGetProfile && WlanSetProfile && WlanDeleteProfile && WlanRegisterNotification && WlanScan;
    }
};
const Api& api() { static const Api a; return a; }

struct Network {
    // Empty for one that hides its name
    wstring ssid, profile;
    int quality = 0;
    bool secured = false, connected = false, automatic = false;
};
enum class Scan { ok, denied, off, unavailable, failed };

wstring nameOf(const DOT11_SSID& raw) {
    const auto* bytes = reinterpret_cast<const char*>(raw.ucSSID);
    const int size = int(std::min<ULONG>(raw.uSSIDLength, DOT11_SSID_MAX_LENGTH));
    wchar_t text[DOT11_SSID_MAX_LENGTH + 1]{};
    int n = size ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes, size, text, DOT11_SSID_MAX_LENGTH) : 0;
    if (size && !n) for (; n < size; ++n) text[n] = raw.ucSSID[n];
    const wstring name(text, size_t(n));
    return name.find_first_not_of(wstring(L" \t\r\n\0", 5)) == wstring::npos ? L"" : name;
}

// A handle opened when needed. Each belongs to one thread; Windows calls back on its own.
class Client {
    HANDLE handle = nullptr;
    WLAN_NOTIFICATION_CALLBACK told;
    DWORD source;
    std::vector<GUID> interfaces() const {
        std::vector<GUID> out;
        WLAN_INTERFACE_INFO_LIST* list = nullptr;
        if (api().WlanEnumInterfaces(handle, nullptr, &list) || !list) return out;
        for (DWORD i = 0; i < list->dwNumberOfItems; ++i) out.push_back(list->InterfaceInfo[i].InterfaceGuid);
        api().WlanFreeMemory(list);
        return out;
    }
    std::vector<WLAN_AVAILABLE_NETWORK> inReach(const GUID& id) const {
        std::vector<WLAN_AVAILABLE_NETWORK> out;
        WLAN_AVAILABLE_NETWORK_LIST* list = nullptr;
        if (api().WlanGetAvailableNetworkList(handle, &id, 0, nullptr, &list) || !list) return out;
        out.assign(list->Network, list->Network + list->dwNumberOfItems);
        api().WlanFreeMemory(list);
        return out;
    }
    wstring profileXml(const GUID& id, const wstring& profile) const {
        LPWSTR xml = nullptr;
        if (api().WlanGetProfile(handle, &id, profile.c_str(), nullptr, &xml, nullptr, nullptr) || !xml) return {};
        const wstring out = xml;
        api().WlanFreeMemory(xml);
        return out;
    }
    static std::pair<size_t, size_t> mode(const wstring& xml) {
        const size_t open = xml.find(L"<connectionMode>"), close = xml.find(L"</connectionMode>");
        return open == wstring::npos || close == wstring::npos || close < open ? std::pair(wstring::npos, size_t(0)) : std::pair(open + 16, close - open - 16);
    }
public:
    // Windows took the request to be told; for the signal that needs access to the location
    bool listening = false;
    Client(WLAN_NOTIFICATION_CALLBACK told, DWORD source) : told(told), source(source) {}
    bool open() {
        if (handle) return true;
        DWORD version = 0;
        if (!api().ready() || api().WlanOpenHandle(2, nullptr, &version, &handle)) { handle = nullptr; return false; }
        listening = !api().WlanRegisterNotification(handle, source, TRUE, told, nullptr, nullptr, nullptr);
        return true;
    }
    // Waits for a call back under way, so none of its locks may be held
    void close() {
        if (!handle) return;
        api().WlanRegisterNotification(handle, WLAN_NOTIFICATION_SOURCE_NONE, TRUE, nullptr, nullptr, nullptr, nullptr);
        api().WlanCloseHandle(handle, nullptr);
        handle = nullptr;
        listening = false;
    }
    Scan scan() {
        if (!open()) return Scan::unavailable;
        const auto all = interfaces();
        if (all.empty()) return Scan::unavailable;
        for (const GUID& id : all) {
            const DWORD result = api().WlanScan(handle, &id, nullptr, nullptr, nullptr);
            if (result == ERROR_ACCESS_DENIED) return Scan::denied;
            if (result == DWORD(ERROR_NDIS_DOT11_POWER_STATE_INVALID)) return Scan::off;
            if (result) return Scan::failed;
        }
        return Scan::ok;
    }
    std::vector<Network> networks(bool profiles = true) {
        std::vector<Network> out;
        if (!open()) return out;
        for (const GUID& id : interfaces()) {
            // Windows lists a network once for each saved profile, and once without
            for (const auto& entry : inReach(id)) {
                const wstring ssid = nameOf(entry.dot11Ssid);
                auto it = std::find_if(out.begin(), out.end(), [&](const Network& n) { return n.ssid == ssid; });
                if (it == out.end()) { out.emplace_back(); it = out.end() - 1; it->ssid = ssid; }
                const bool connected = entry.dwFlags & WLAN_AVAILABLE_NETWORK_CONNECTED;
                it->quality = std::max(it->quality, int(entry.wlanSignalQuality));
                it->secured |= bool(entry.bSecurityEnabled);
                const wstring profile = entry.dwFlags & WLAN_AVAILABLE_NETWORK_HAS_PROFILE ? entry.strProfileName : L"";
                if (!profile.empty() && (connected || it->profile.empty())) {
                    it->profile = profile;
                    if (profiles) {
                        const wstring xml = profileXml(id, profile);
                        const auto [at, size] = mode(xml);
                        it->automatic = at == wstring::npos || !_wcsicmp(xml.substr(at, size).c_str(), L"auto");
                    }
                }
                it->connected |= connected;
            }
        }
        std::stable_sort(out.begin(), out.end(), [](const Network& a, const Network& b) {
            if (a.connected != b.connected) return a.connected;
            if (a.ssid.empty() != b.ssid.empty()) return b.ssid.empty();
            return a.quality > b.quality;
        });
        return out;
    }
    wstring profileOf(const wstring& ssid) {
        for (const Network& n : networks(false)) if (n.ssid == ssid) return n.profile;
        return {};
    }
    std::vector<std::pair<GUID, int>> strengths() {
        std::vector<std::pair<GUID, int>> out;
        if (!open()) return out;
        for (const GUID& id : interfaces())
            for (const auto& entry : inReach(id))
                if (entry.dwFlags & WLAN_AVAILABLE_NETWORK_CONNECTED) { out.push_back({id, int(entry.wlanSignalQuality)}); break; }
        return out;
    }
    void forget(const wstring& profile) {
        if (open()) for (const GUID& id : interfaces()) api().WlanDeleteProfile(handle, &id, profile.c_str(), nullptr);
    }
    void automatic(const wstring& profile, bool on) {
        if (!open()) return;
        for (const GUID& id : interfaces()) {
            wstring xml = profileXml(id, profile);
            const auto [at, size] = mode(xml);
            if (at == wstring::npos) continue;
            xml.replace(at, size, on ? L"auto" : L"manual");
            DWORD reason = 0;
            api().WlanSetProfile(handle, &id, 0, xml.c_str(), nullptr, TRUE, nullptr, &reason);
        }
    }
};

// The connection.

struct Connection {
    wstring kind = L"none", name, ssid, mobile, adapter, id, ip, connectivity = L"none";
    bool metered = false;
    int signal = -1;
    GUID guid{};
};
struct Watch {
    std::mutex lock;
    std::condition_variable wake;
    bool started = false, changed = true, allowed = false;
    unsigned interval = 1000;
    Connection now;
    std::vector<std::pair<GUID, int>> strengths;
};
Watch& watch() { static auto* w = new Watch; return *w; }

void adapterOf(Connection& c) {
    ULONG size = 16384;
    std::vector<ULONGLONG> data;
    ULONG result = ERROR_BUFFER_OVERFLOW;
    for (int i = 0; i < 3 && result == ERROR_BUFFER_OVERFLOW; ++i) {
        data.resize(size / 8 + 1);
        result = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
            reinterpret_cast<IP_ADAPTER_ADDRESSES*>(data.data()), &size);
    }
    if (result) return;
    for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(data.data()); a; a = a->Next) {
        GUID id{};
        if (ConvertInterfaceLuidToGuid(&a->Luid, &id) || !IsEqualGUID(id, c.guid)) continue;
        c.adapter = a->FriendlyName ? a->FriendlyName : L"";
        for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
            if (!u->Address.lpSockaddr || u->Address.lpSockaddr->sa_family != AF_INET) continue;
            const auto& b = reinterpret_cast<sockaddr_in*>(u->Address.lpSockaddr)->sin_addr.S_un.S_un_b;
            wchar_t text[16];
            swprintf_s(text, L"%u.%u.%u.%u", b.s_b1, b.s_b2, b.s_b3, b.s_b4);
            c.ip = text;
            return;
        }
        return;
    }
}
wstring mobileType(const Net::ConnectionProfile& profile) {
    if (!profile.IsWwanConnectionProfile()) return {};
    using Class = Net::WwanDataClass;
    const auto now = profile.WwanConnectionProfileDetails().GetCurrentDataClass();
    const auto has = [&](Class c) { return (uint32_t(now) & uint32_t(c)) != 0; };
    if (has(Class::NewRadioNonStandalone) || has(Class::NewRadioStandalone)) return L"5G";
    if (has(Class::LteAdvanced)) return L"LTE";
    if (has(Class::Umts) || has(Class::Hsdpa) || has(Class::Hsupa)) return L"3G";
    if (has(Class::Gprs) || has(Class::Edge)) return L"2G";
    return {};
}
Connection readConnection() {
    Connection c;
    const Net::ConnectionProfile profile = Net::NetworkInformation::GetInternetConnectionProfile();
    if (!profile) return c;
    Net::NetworkAdapter adapter{nullptr};
    // Some profiles, such as a VPN's, refuse to name theirs
    try { adapter = profile.NetworkAdapter(); } catch (const winrt::hresult_invalid_argument&) {}
    if (!adapter) return c;
    c.guid = adapter.NetworkAdapterId();
    wchar_t id[40]{};
    StringFromGUID2(c.guid, id, 40);
    c.id = wstring(id).substr(1, 36);
    CharLowerW(c.id.data());
    adapterOf(c);
    const unsigned type = adapter.IanaInterfaceType();
    const bool mobile = !profile.IsWlanConnectionProfile() && (type == 243 || type == 244);
    c.kind = profile.IsWlanConnectionProfile() ? L"wifi" : type == 6 ? L"ethernet" : mobile ? L"mobile" : L"other";
    if (mobile) {
        // Its profile is named with a number, and Windows shows the operator
        const auto names = profile.GetNetworkNames();
        if (names.Size()) c.name = names.GetAt(0);
        c.mobile = mobileType(profile);
    } else c.name = profile.ProfileName();
    if (c.kind == L"wifi") c.ssid = profile.WlanConnectionProfileDetails().GetConnectedSsid();
    switch (profile.GetNetworkConnectivityLevel()) {
    case Net::NetworkConnectivityLevel::LocalAccess: c.connectivity = L"local"; break;
    case Net::NetworkConnectivityLevel::ConstrainedInternetAccess: c.connectivity = L"constrained"; break;
    case Net::NetworkConnectivityLevel::InternetAccess: c.connectivity = L"internet"; break;
    default: break;
    }
    const auto cost = profile.GetConnectionCost().NetworkCostType();
    c.metered = cost == Net::NetworkCostType::Fixed || cost == Net::NetworkCostType::Variable;
    const int most = mobile ? 5 : 4;
    if (const auto bars = profile.GetSignalBars()) c.signal = std::min(int(bars.Value()), most) * 100 / most;
    return c;
}
void WINAPI signalChanged(WLAN_NOTIFICATION_DATA* data, void*) {
    if (data->NotificationSource != WLAN_NOTIFICATION_SOURCE_MSM || data->NotificationCode != wlan_notification_msm_signal_quality_change ||
        !data->pData || data->dwDataSize < sizeof(ULONG)) return;
    Watch& w = watch();
    const std::lock_guard guard(w.lock);
    for (auto& s : w.strengths) if (IsEqualGUID(s.first, data->InterfaceGuid)) { s.second = int(*static_cast<ULONG*>(data->pData)); return; }
    w.strengths.push_back({data->InterfaceGuid, int(*static_cast<ULONG*>(data->pData))});
}
void changed() {
    Watch& w = watch();
    const std::lock_guard guard(w.lock);
    w.changed = true;
    w.wake.notify_one();
}
void watchConnection() {
    Watch& w = watch();
    winrt::event_token status, access;
    Access::AppCapability location{nullptr};
    const auto look = [&w](const Access::AppCapability& c) {
        const bool allowed = c.CheckAccess() == Access::AppCapabilityAccessStatus::Allowed;
        const std::lock_guard guard(w.lock);
        w.changed |= allowed != w.allowed;
        w.allowed = allowed;
        w.wake.notify_one();
    };
    yasb::attempt([&] { status = Net::NetworkInformation::NetworkStatusChanged([](auto&&) { changed(); }); });
    yasb::attempt([&] {
        location = Access::AppCapability::Create(L"location");
        access = location.AccessChanged([look](const Access::AppCapability& c, auto&&) { yasb::attempt([&] { look(c); }); });
        look(location);
    });
    Client client(signalChanged, WLAN_NOTIFICATION_SOURCE_MSM);
    for (;;) {
        bool allowed;
        {
            const std::lock_guard guard(w.lock);
            w.changed = false;
            allowed = w.allowed;
        }
        Connection now;
        yasb::attempt([&] { now = readConnection(); });
        // The exact signal, and being told of its changes, need access to the location
        std::vector<std::pair<GUID, int>> strengths;
        if (allowed && now.kind == L"wifi") {
            if (client.open() && client.listening) strengths = client.strengths();
        } else client.close();
        const bool exact = std::any_of(strengths.begin(), strengths.end(), [&](const auto& s) { return IsEqualGUID(s.first, now.guid); });
        std::unique_lock guard(w.lock);
        w.now = now;
        w.strengths = std::move(strengths);
        const auto news = [&w] { return w.changed; };
        // Windows says nothing when only the bars change
        if (now.kind == L"mobile" || (now.kind == L"wifi" && !exact)) w.wake.wait_for(guard, std::chrono::milliseconds(w.interval), news);
        else w.wake.wait(guard, news);
    }
}

// Wi-Fi.

struct Wifi {
    std::mutex lock;
    bool watching = false, available = false, enabled = true, scanning = false, joining = false;
    wstring joiningTo, error;
    // When the scan is given up, and when the error goes; 0 for never
    ULONGLONG scanUntil = 0, errorUntil = 0;
    std::vector<Network> networks;
};
Wifi& wifi() { static auto* w = new Wifi; return *w; }
yasb::Worker& worker() { static auto* w = new yasb::Worker; return *w; }

void wlanChanged(WLAN_NOTIFICATION_DATA* data, void*);
void WINAPI wlanTold(WLAN_NOTIFICATION_DATA* data, void* context) { wlanChanged(data, context); }
// Used only on the worker
Client& client() { static auto* c = new Client(wlanTold, WLAN_NOTIFICATION_SOURCE_ACM); return *c; }

void show(std::vector<Network> found) {
    Wifi& w = wifi();
    const std::lock_guard guard(w.lock);
    // An adapter can report nothing for a moment between scans
    if (w.watching && w.enabled && !(found.empty() && !w.networks.empty())) w.networks = std::move(found);
}
void fail(PCWSTR error) {
    Wifi& w = wifi();
    const std::lock_guard guard(w.lock);
    w.error = error;
    w.errorUntil = GetTickCount64() + 4000;
}
bool watching() {
    Wifi& w = wifi();
    const std::lock_guard guard(w.lock);
    return w.watching;
}
void readNetworks() {
    worker().submit([] { if (watching()) show(client().networks()); else client().close(); });
}
void scan() {
    Wifi& w = wifi();
    {
        const std::lock_guard guard(w.lock);
        if (w.scanning) return;
        w.scanning = true;
        // Some adapters never say that they are done
        w.scanUntil = GetTickCount64() + 10000;
    }
    worker().submit([&w] {
        const Scan result = client().scan();
        std::vector<Network> found;
        if (result == Scan::ok) found = client().networks();
        {
            const std::lock_guard guard(w.lock);
            w.available = result != Scan::unavailable;
            if (result == Scan::ok || result == Scan::off) w.enabled = result == Scan::ok;
            if (result != Scan::ok) {
                w.scanning = false;
                w.error = result == Scan::denied ? L"accessDenied" : result == Scan::failed ? L"scanFailed" : L"";
                w.errorUntil = 0;
                w.networks.clear();
                return;
            }
            if (!w.errorUntil) w.error.clear();
        }
        show(std::move(found));
    });
}
void wlanChanged(WLAN_NOTIFICATION_DATA* data, void*) {
    if (data->NotificationSource != WLAN_NOTIFICATION_SOURCE_ACM) return;
    Wifi& w = wifi();
    switch (data->NotificationCode) {
    case wlan_notification_acm_scan_complete:
    case wlan_notification_acm_scan_fail: {
        const std::lock_guard guard(w.lock);
        w.scanning = false;
        break;
    }
    case wlan_notification_acm_interface_arrival:
    case wlan_notification_acm_interface_removal:
        if (watching()) scan();
        return;
    case wlan_notification_acm_scan_list_refresh:
    case wlan_notification_acm_connection_complete:
    case wlan_notification_acm_disconnected:
    case wlan_notification_acm_profile_change:
        break;
    default:
        return;
    }
    if (data->NotificationCode != wlan_notification_acm_scan_fail) readNetworks();
}

Radios::Radio findRadio() {
    for (const auto& radio : Radios::Radio::GetRadiosAsync().get()) if (radio.Kind() == Radios::RadioKind::WiFi) return radio;
    return nullptr;
}
void radioChanged(bool on) {
    Wifi& w = wifi();
    {
        const std::lock_guard guard(w.lock);
        if (on == w.enabled) return;
        w.enabled = on;
        if (!on) {
            w.scanning = false;
            w.networks.clear();
            if (!w.errorUntil) w.error.clear();
        }
        if (!on || !w.watching) return;
    }
    scan();
}
// Used only on the worker
std::optional<std::pair<Radios::Radio, winrt::event_token>>& radioWatch() { static std::optional<std::pair<Radios::Radio, winrt::event_token>> r; return r; }
void watchRadio(bool on) {
    auto& now = radioWatch();
    if (on && !now) {
        const auto radio = findRadio();
        if (!radio) return;
        now.emplace(radio, radio.StateChanged([](const Radios::Radio& r, auto&&) { yasb::attempt([&] { radioChanged(r.State() == Radios::RadioState::On); }); }));
        radioChanged(radio.State() == Radios::RadioState::On);
    } else if (!on && now) {
        now->first.StateChanged(now->second);
        now.reset();
    }
}

WiFi::WiFiAdapter findAdapter() {
    const auto all = WiFi::WiFiAdapter::FindAllAdaptersAsync().get();
    return all.Size() ? all.GetAt(0) : nullptr;
}
WiFi::WiFiAvailableNetwork findNetwork(const WiFi::WiFiAdapter& adapter, const wstring& ssid) {
    for (const auto& n : adapter.NetworkReport().AvailableNetworks()) if (n.Ssid() == ssid) return n;
    return nullptr;
}
PCWSTR connect(const wstring& ssid, const wstring& password, bool automatic, bool hidden) {
    using Status = WiFi::WiFiConnectionStatus;
    const auto adapter = findAdapter();
    if (!adapter) return L"networkNotAvailable";
    // A hidden network is found by its empty name
    const wstring listed = hidden ? L"" : ssid;
    auto network = findNetwork(adapter, listed);
    if (!network) {
        adapter.ScanAsync().get();
        network = findNetwork(adapter, listed);
    }
    if (!network) return L"networkNotAvailable";
    const auto kind = automatic ? WiFi::WiFiReconnectionKind::Automatic : WiFi::WiFiReconnectionKind::Manual;
    winrt::Windows::Security::Credentials::PasswordCredential secret;
    if (!password.empty()) secret.Password(password);
    const auto result = hidden ? adapter.ConnectAsync(network, kind, secret, ssid).get()
        : password.empty() ? adapter.ConnectAsync(network, kind).get() : adapter.ConnectAsync(network, kind, secret).get();
    switch (result.ConnectionStatus()) {
    case Status::Success: return L"";
    case Status::InvalidCredential: return L"invalidCredential";
    case Status::NetworkNotAvailable: return L"networkNotAvailable";
    case Status::Timeout: return L"timeout";
    case Status::AccessRevoked: return L"accessRevoked";
    case Status::UnsupportedAuthenticationProtocol: return L"unsupportedAuthenticationProtocol";
    default: return L"connectFailed";
    }
}
void join(wstring ssid, wstring password, bool automatic, bool hidden) {
    Wifi& w = wifi();
    {
        const std::lock_guard guard(w.lock);
        if (w.joining || ssid.empty()) return;
        w.joining = true;
        w.joiningTo = hidden ? L"" : ssid;
        w.error.clear();
        w.errorUntil = 0;
    }
    yasb::aside([&w, ssid = std::move(ssid), password = std::move(password), automatic, hidden] {
        PCWSTR error = L"connectFailed";
        try { error = connect(ssid, password, automatic, hidden); }
        catch (const winrt::hresult_error& e) { if (e.code() == E_ACCESSDENIED) error = L"accessDenied"; }
        {
            const std::lock_guard guard(w.lock);
            w.joining = false;
            w.joiningTo.clear();
        }
        if (*error) fail(error);
        readNetworks();
    });
}
} // namespace

// The connection Windows uses for the internet, as one record. `interval` is how often to look at the bars.
extern "C" unsigned yasb_network(unsigned interval, char* out, unsigned cap) {
    Watch& w = watch();
    const std::lock_guard guard(w.lock);
    w.interval = std::clamp(interval, 500u, 60000u);
    if (!w.started) { w.started = true; yasb::aside(watchConnection); }
    const Connection& c = w.now;
    int signal = c.signal;
    if (c.kind == L"wifi") for (const auto& s : w.strengths) if (IsEqualGUID(s.first, c.guid)) signal = s.second;
    yasb::Records row;
    row.add(c.kind).add(c.name).add(c.ssid).add(c.mobile).add(c.adapter).add(c.id).add(c.ip).add(c.connectivity).add(c.metered).add(signal).end();
    return yasb::give(row.text.data(), row.text.size(), out, cap);
}
// Whether there is an adapter, it is on, scanning and joining, the network joined and the error; then the networks.
extern "C" unsigned yasb_wifi(char* out, unsigned cap) {
    Wifi& w = wifi();
    yasb::Records rows;
    bool late = false;
    {
        const std::lock_guard guard(w.lock);
        const ULONGLONG now = GetTickCount64();
        if (w.scanning && now > w.scanUntil) { w.scanning = false; late = true; }
        if (w.errorUntil && now > w.errorUntil) { w.error.clear(); w.errorUntil = 0; }
        rows.add(w.available).add(w.enabled).add(w.scanning).add(w.joining).add(w.joiningTo).add(w.error).end();
        for (const Network& n : w.networks)
            rows.add(n.ssid).add(n.quality).add(n.secured).add(n.connected).add(!n.profile.empty()).add(n.automatic).end();
    }
    if (late) readNetworks();
    return yasb::give(rows.text.data(), rows.text.size(), out, cap);
}
// 1 watch the networks or stop, 2 scan, 3 turn on or off, 4 join, 5 join a hidden one, 6 leave, 7 forget, 8 join by itself or not.
extern "C" void yasb_wifi_do(unsigned what, unsigned on, PCWSTR name, PCWSTR password) {
    Wifi& w = wifi();
    const wstring ssid = name;
    switch (what) {
    case 1: {
        bool enabled;
        {
            const std::lock_guard guard(w.lock);
            if (w.watching == (on != 0)) return;
            w.watching = on != 0;
            enabled = w.enabled;
            if (!on) w.scanning = false;
        }
        worker().submit([on] { yasb::attempt([on] { watchRadio(on != 0); }); if (!on) client().close(); });
        if (on && enabled) scan();
        break;
    }
    case 2: scan(); break;
    case 3:
        worker().submit([on] {
            if (Radios::Radio::RequestAccessAsync().get() != Radios::RadioAccessStatus::Allowed) { fail(L"radioDenied"); return; }
            if (const auto radio = findRadio()) radio.SetStateAsync(on ? Radios::RadioState::On : Radios::RadioState::Off).get();
        });
        break;
    case 4:
    case 5: join(ssid, password, on != 0, what == 5); break;
    case 6:
        yasb::aside([] {
            if (const auto adapter = findAdapter()) adapter.Disconnect();
            readNetworks();
        });
        break;
    case 7:
        worker().submit([ssid] {
            const wstring profile = client().profileOf(ssid);
            if (!profile.empty()) client().forget(profile);
            readNetworks();
        });
        break;
    case 8:
        worker().submit([&w, ssid, on] {
            const wstring profile = client().profileOf(ssid);
            if (profile.empty()) return;
            bool connected = false;
            {
                const std::lock_guard guard(w.lock);
                for (const Network& n : w.networks) connected |= n.ssid == ssid && n.connected;
            }
            client().automatic(profile, on != 0);
            readNetworks();
            // Windows leaves a network whose profile changes
            if (connected) join(ssid, L"", on != 0, false);
        });
        break;
    }
}
