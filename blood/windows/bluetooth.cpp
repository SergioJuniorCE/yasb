// Bluetooth: its switch, the paired devices with their charge, finding new ones, and connecting headphones and speakers.
#include "worker.h"
#include <bluetoothapis.h>
#include <cfgmgr32.h>
#include <devicetopology.h>
#include <mmdeviceapi.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <map>
#include <optional>
#include <set>
#include <vector>
#pragma comment(lib, "cfgmgr32")
#pragma comment(lib, "ole32")
#pragma comment(lib, "runtimeobject")

namespace {
using Microsoft::WRL::ComPtr;
using std::wstring;
namespace BT = winrt::Windows::Devices::Bluetooth;
namespace Found = winrt::Windows::Devices::Enumeration;
namespace Radios = winrt::Windows::Devices::Radios;

struct Device {
    wstring name;
    ULONGLONG address = 0;
    // Low energy; then `major` and `minor` are its appearance, and otherwise its class
    bool le = false, connected = false, known = false;
    unsigned major = 0, minor = 0;
    int battery = -1;
    // Windows offers no way to connect others
    bool audio() const { return !le && major == 4; }
};
struct State {
    std::mutex lock;
    bool started = false, on = false;
    int busy = 0;
    ULONGLONG pending = 0, errorUntil = 0;
    std::wstring error;
    std::vector<Device> devices, nearby;
};
State& state() { static auto* s = new State; return *s; }
yasb::Worker& worker() { static auto* w = new yasb::Worker; return *w; }

wstring written(ULONGLONG address) {
    wchar_t text[18];
    swprintf_s(text, L"%02X:%02X:%02X:%02X:%02X:%02X", unsigned(address >> 40 & 255), unsigned(address >> 32 & 255), unsigned(address >> 24 & 255),
        unsigned(address >> 16 & 255), unsigned(address >> 8 & 255), unsigned(address & 255));
    return text;
}
wstring hex(ULONGLONG address) {
    wchar_t text[13];
    swprintf_s(text, L"%012llX", address);
    return text;
}
wstring upper(wstring text) { CharUpperW(text.data()); return text; }
void fail(const wstring& error) {
    State& s = state();
    const std::lock_guard guard(s.lock);
    s.error = error;
    s.errorUntil = GetTickCount64() + 4000;
}
void clearError() {
    State& s = state();
    const std::lock_guard guard(s.lock);
    s.error.clear();
}

// Windows Server may lack the library, so it is looked for while running.
struct Api {
    HMODULE dll = LoadLibraryExW(L"BluetoothApis.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
#define YASB_BT(name) decltype(&::name) name = reinterpret_cast<decltype(&::name)>(dll ? GetProcAddress(dll, #name) : nullptr)
    YASB_BT(BluetoothFindFirstRadio);
    YASB_BT(BluetoothFindNextRadio);
    YASB_BT(BluetoothFindRadioClose);
    YASB_BT(BluetoothFindFirstDevice);
    YASB_BT(BluetoothFindNextDevice);
    YASB_BT(BluetoothFindDeviceClose);
#undef YASB_BT
    bool ready() const {
        return BluetoothFindFirstRadio && BluetoothFindNextRadio && BluetoothFindRadioClose && BluetoothFindFirstDevice && BluetoothFindNextDevice && BluetoothFindDeviceClose;
    }
};
const Api& api() { static const Api a; return a; }

// `inquiry` asks devices around to answer, which takes a few seconds.
void listClassic(std::vector<Device>& out, bool inquiry) {
    if (!api().ready()) return;
    BLUETOOTH_FIND_RADIO_PARAMS any{sizeof any};
    HANDLE radio = nullptr;
    const HBLUETOOTH_RADIO_FIND radios = api().BluetoothFindFirstRadio(&any, &radio);
    if (!radios) return;
    do {
        BLUETOOTH_DEVICE_SEARCH_PARAMS search{sizeof search};
        search.fReturnAuthenticated = search.fReturnRemembered = search.fReturnConnected = TRUE;
        search.fReturnUnknown = search.fIssueInquiry = inquiry;
        search.cTimeoutMultiplier = inquiry ? 2 : 1;
        search.hRadio = radio;
        BLUETOOTH_DEVICE_INFO info{};
        info.dwSize = sizeof info;
        if (const HBLUETOOTH_DEVICE_FIND devices = api().BluetoothFindFirstDevice(&search, &info)) {
            do {
                Device d;
                d.address = info.Address.ullLong;
                d.name = info.szName[0] ? info.szName : written(d.address);
                d.major = info.ulClassofDevice >> 8 & 31;
                d.minor = info.ulClassofDevice >> 2 & 63;
                d.connected = info.fConnected;
                d.known = info.fAuthenticated || info.fRemembered;
                const auto it = std::find_if(out.begin(), out.end(), [&](const Device& o) { return o.address == d.address; });
                if (it == out.end()) out.push_back(d);
                else if (d.known != it->known ? d.known : d.connected && !it->connected) *it = d;
            } while (api().BluetoothFindNextDevice(devices, &info));
            api().BluetoothFindDeviceClose(devices);
        }
        CloseHandle(radio);
    } while (api().BluetoothFindNextRadio(radios, &radio));
    api().BluetoothFindRadioClose(radios);
}

// The charge is a property of the device's node. Headsets have it on the hands-free one, and while that one has none
// the others' may be old.
int readBattery(ULONGLONG address) {
    static const DEVPROPKEY key{{0x104EA319, 0x6EE2, 0x4701, {0xBD, 0x47, 0x8D, 0xDB, 0xF4, 0x25, 0xBB, 0xE5}}, 2};
    const wstring mac = hex(address);
    int other = -1;
    for (const PCWSTR kind : {L"BthHFEnum", L"BTHENUM", L"BTHLE"}) {
        constexpr ULONG flags = CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT;
        std::vector<wchar_t> ids;
        CONFIGRET result = CR_BUFFER_SMALL;
        for (int i = 0; i < 2 && result == CR_BUFFER_SMALL; ++i) {
            ULONG size = 0;
            if (CM_Get_Device_ID_List_SizeW(&size, kind, flags) != CR_SUCCESS || size < 2 || size > 262144) break;
            ids.assign(size + 1, 0);
            result = CM_Get_Device_ID_ListW(kind, ids.data(), size, flags);
        }
        if (result != CR_SUCCESS) continue;
        bool present = false;
        int level = -1;
        for (const wchar_t* id = ids.data(); *id; id += wcslen(id) + 1) {
            if (upper(id).find(mac) == wstring::npos) continue;
            DEVINST node = 0;
            if (CM_Locate_DevNodeW(&node, const_cast<DEVINSTID_W>(id), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS) continue;
            present = true;
            DEVPROPTYPE type = 0;
            BYTE value = 0;
            ULONG size = 1;
            if (level < 0 && CM_Get_DevNode_PropertyW(node, &key, &type, &value, &size, 0) == CR_SUCCESS && type == DEVPROP_TYPE_BYTE && value <= 100) level = value;
        }
        if (present && !wcscmp(kind, L"BthHFEnum")) return level;
        if (other < 0) other = level;
    }
    return other;
}

// 1 on, 0 off, -1 without a radio or while Windows doesn't say. Used only on the worker, as all below.
int radioState() {
    int out = -1;
    yasb::attempt([&] {
        for (const auto& radio : Radios::Radio::GetRadiosAsync().get()) {
            if (radio.Kind() != Radios::RadioKind::Bluetooth) continue;
            out = std::max(out, radio.State() == Radios::RadioState::On ? 1 : 0);
        }
    });
    return out;
}

void refresh();
std::atomic<bool> refreshWaits = false;
// Many events come at once, and one look is enough for them
void refreshSoon() { if (!refreshWaits.exchange(true)) worker().submit([] { Sleep(150); refreshWaits = false; refresh(); }); }

// Objects whose events are wanted live as long as their device is paired.
std::optional<std::pair<Radios::Radio, winrt::event_token>>& radioWatch() { static auto* r = new std::optional<std::pair<Radios::Radio, winrt::event_token>>; return *r; }
std::map<ULONGLONG, BT::BluetoothDevice>& classics() { static auto* m = new std::map<ULONGLONG, BT::BluetoothDevice>; return *m; }
std::map<ULONGLONG, BT::BluetoothLEDevice>& les() { static auto* m = new std::map<ULONGLONG, BT::BluetoothLEDevice>; return *m; }

void watchRadio() {
    auto& now = radioWatch();
    if (now) return;
    for (const auto& radio : Radios::Radio::GetRadiosAsync().get()) {
        if (radio.Kind() != Radios::RadioKind::Bluetooth) continue;
        now.emplace(radio, radio.StateChanged([](auto&&, auto&&) { refreshSoon(); }));
        return;
    }
}
void forgetObjects(const std::set<ULONGLONG>& keep) {
    const auto clean = [&](auto& all) {
        for (auto it = all.begin(); it != all.end();) {
            if (keep.count(it->first)) { ++it; continue; }
            yasb::attempt([&] { it->second.Close(); });
            it = all.erase(it);
        }
    };
    clean(classics());
    clean(les());
}
void describe(Device& d) {
    if (d.le) {
        auto it = les().find(d.address);
        if (it == les().end()) {
            const auto device = BT::BluetoothLEDevice::FromBluetoothAddressAsync(d.address).get();
            if (!device) return;
            device.ConnectionStatusChanged([](auto&&, auto&&) { refreshSoon(); });
            it = les().emplace(d.address, device).first;
        }
        const auto& device = it->second;
        d.connected = device.ConnectionStatus() == BT::BluetoothConnectionStatus::Connected;
        if (!device.Name().empty()) d.name = device.Name();
        if (const auto look = device.Appearance()) { d.major = look.Category(); d.minor = look.SubCategory(); }
    } else {
        auto it = classics().find(d.address);
        if (it == classics().end()) {
            const auto device = BT::BluetoothDevice::FromBluetoothAddressAsync(d.address).get();
            if (!device) return;
            // One that isn't paired is only looked at
            if (d.known) device.ConnectionStatusChanged([](auto&&, auto&&) { refreshSoon(); });
            it = classics().emplace(d.address, device).first;
        }
        const auto& device = it->second;
        d.connected = device.ConnectionStatus() == BT::BluetoothConnectionStatus::Connected;
        if (!device.Name().empty()) d.name = device.Name();
        if (const auto type = device.ClassOfDevice()) { d.major = unsigned(type.MajorClass()); d.minor = unsigned(type.MinorClass()); }
    }
    d.battery = d.connected ? readBattery(d.address) : -1;
}
std::vector<Device> list(bool inquiry) {
    std::vector<Device> out;
    listClassic(out, false);
    std::erase_if(out, [](const Device& d) { return !d.known; });
    if (inquiry) {
        std::vector<Device> around;
        listClassic(around, true);
        for (const Device& d : around)
            if (!d.known && std::none_of(out.begin(), out.end(), [&](const Device& o) { return o.address == d.address; })) out.push_back(d);
    }
    yasb::attempt([&] {
        for (const auto& found : Found::DeviceInformation::FindAllAsync(BT::BluetoothLEDevice::GetDeviceSelectorFromPairingState(true)).get()) {
            yasb::attempt([&] {
                const auto device = BT::BluetoothLEDevice::FromIdAsync(found.Id()).get();
                const ULONGLONG address = device ? device.BluetoothAddress() : 0;
                if (!address || std::any_of(out.begin(), out.end(), [&](const Device& o) { return o.address == address && o.known; })) return;
                Device d;
                d.address = address;
                d.name = found.Name().empty() ? written(address) : wstring(found.Name());
                d.le = d.known = true;
                std::erase_if(out, [&](const Device& o) { return o.address == address; });
                out.push_back(d);
            });
        }
    });
    std::set<ULONGLONG> known;
    for (Device& d : out) {
        yasb::attempt([&] { describe(d); });
        if (d.known) known.insert(d.address);
    }
    forgetObjects(known);
    std::stable_sort(out.begin(), out.end(), [](const Device& a, const Device& b) {
        if (a.connected != b.connected) return a.connected;
        return CompareStringOrdinal(a.name.c_str(), -1, b.name.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    });
    return out;
}
void turnedOff() {
    forgetObjects({});
    State& s = state();
    const std::lock_guard guard(s.lock);
    s.on = false;
    s.devices.clear();
    s.nearby.clear();
}
void look(bool inquiry) {
    State& s = state();
    const int radio = radioState();
    yasb::attempt(watchRadio);
    if (radio == 0) return turnedOff();
    auto found = list(inquiry);
    // Windows can be slow to name a new radio while its devices are there already
    if (radio < 0 && found.empty()) return turnedOff();
    const std::lock_guard guard(s.lock);
    s.on = true;
    s.devices.clear();
    if (inquiry) s.nearby.clear();
    for (Device& d : found) (d.known ? s.devices : s.nearby).push_back(std::move(d));
    std::erase_if(s.nearby, [&](const Device& n) { return std::any_of(s.devices.begin(), s.devices.end(), [&](const Device& d) { return d.address == n.address; }); });
}
void refresh() { look(false); }

void watchPairs() {
    static auto* watchers = new std::vector<Found::DeviceWatcher>;
    for (const auto& selector : {BT::BluetoothAdapter::GetDeviceSelector(), BT::BluetoothDevice::GetDeviceSelectorFromPairingState(true),
                                 BT::BluetoothLEDevice::GetDeviceSelectorFromPairingState(true)}) {
        const auto w = Found::DeviceInformation::CreateWatcher(selector);
        // What is there already is reported first
        const auto ready = std::make_shared<std::atomic<bool>>(false);
        w.Added([ready](auto&&, auto&&) { if (*ready) refreshSoon(); });
        w.Removed([ready](auto&&, auto&&) { if (*ready) refreshSoon(); });
        // Without a handler for changes Windows reports none of the rest
        w.Updated([](auto&&, auto&&) {});
        w.EnumerationCompleted([ready](auto&&, auto&&) { *ready = true; });
        w.Start();
        watchers->push_back(w);
    }
}

// Connecting audio is a request to its driver, found from the sound devices.

struct __declspec(uuid("28F54685-06FD-11D2-B27A-00A0C9223196")) KsControl : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE property(const void* request, ULONG size, void* data, ULONG dataSize, ULONG* got) = 0;
    virtual HRESULT STDMETHODCALLTYPE method(const void* request, ULONG size, void* data, ULONG dataSize, ULONG* got) = 0;
    virtual HRESULT STDMETHODCALLTYPE event(const void* request, ULONG size, void* data, ULONG dataSize, ULONG* got) = 0;
};
struct Endpoint { ComPtr<IMMDevice> device; wstring name, container; DWORD state = 0; };
ComPtr<IMMDeviceEnumerator> sounds() {
    ComPtr<IMMDeviceEnumerator> out;
    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&out));
    return out;
}
std::vector<Endpoint> endpoints(IMMDeviceEnumerator* all) {
    static const PROPERTYKEY nameKey{{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};
    static const PROPERTYKEY containerKey{{0x8c7ed206, 0x3f8a, 0x4827, {0xb3, 0xab, 0xae, 0x9e, 0x1f, 0xae, 0xfc, 0x6c}}, 2};
    std::vector<Endpoint> out;
    ComPtr<IMMDeviceCollection> found;
    UINT count = 0;
    if (!all || FAILED(all->EnumAudioEndpoints(eAll, DEVICE_STATEMASK_ALL, &found)) || FAILED(found->GetCount(&count))) return out;
    for (UINT i = 0; i < count; ++i) {
        Endpoint e;
        ComPtr<IPropertyStore> store;
        if (FAILED(found->Item(i, &e.device)) || FAILED(e.device->GetState(&e.state))) continue;
        if (SUCCEEDED(e.device->OpenPropertyStore(STGM_READ, &store))) {
            PROPVARIANT value{};
            if (SUCCEEDED(store->GetValue(nameKey, &value)) && value.vt == VT_LPWSTR && value.pwszVal) e.name = upper(value.pwszVal);
            PropVariantClear(&value);
            if (SUCCEEDED(store->GetValue(containerKey, &value)) && value.vt == VT_CLSID && value.puuid) {
                wchar_t id[40]{};
                StringFromGUID2(*value.puuid, id, 40);
                e.container = id;
            }
            PropVariantClear(&value);
        }
        out.push_back(std::move(e));
    }
    return out;
}
// 1 in use, 0 not, -1 when it has no sound devices.
int heard(const wstring& name) {
    int out = -1;
    const wstring wanted = upper(name);
    if (wanted.empty()) return out;
    for (const Endpoint& e : endpoints(sounds().Get()))
        if (e.name.find(wanted) != wstring::npos) out = std::max(out, e.state == DEVICE_STATE_ACTIVE ? 1 : 0);
    return out;
}
std::vector<ComPtr<KsControl>> drivers(ULONGLONG address, const wstring& name) {
    struct Candidate { wstring id, container; bool sure; };
    const wstring mac = hex(address), wanted = upper(name);
    const auto all = sounds();
    std::vector<Candidate> candidates;
    std::set<wstring> containers, seen;
    for (const Endpoint& e : endpoints(all.Get())) {
        ComPtr<IDeviceTopology> topology;
        UINT count = 0;
        if (FAILED(e.device->Activate(__uuidof(IDeviceTopology), CLSCTX_ALL, nullptr, &topology)) || FAILED(topology->GetConnectorCount(&count))) continue;
        for (UINT i = 0; i < count; ++i) {
            ComPtr<IConnector> connector;
            LPWSTR other = nullptr;
            if (FAILED(topology->GetConnector(i, &connector)) || FAILED(connector->GetDeviceIdConnectedTo(&other)) || !other) continue;
            const wstring id = other;
            CoTaskMemFree(other);
            const wstring big = upper(id);
            if (big.find(L"BTH") == wstring::npos) continue;
            const bool sure = big.find(mac) != wstring::npos || (!wanted.empty() && e.name.find(wanted) != wstring::npos);
            if (sure && !e.container.empty()) containers.insert(e.container);
            candidates.push_back({id, e.container, sure});
        }
    }
    std::vector<ComPtr<KsControl>> out;
    for (const Candidate& c : candidates) {
        if (containers.empty() ? !c.sure : !containers.count(c.container)) continue;
        if (!seen.insert(c.id).second) continue;
        ComPtr<IMMDevice> device;
        ComPtr<KsControl> control;
        if (SUCCEEDED(all->GetDevice(c.id.c_str(), &device)) && SUCCEEDED(device->Activate(__uuidof(KsControl), CLSCTX_ALL, nullptr, &control))) out.push_back(control);
    }
    return out;
}
// Empty when it worked.
wstring connectAudio(const Device& d, bool on) {
    const wstring what = on ? L"Failed to connect device" : L"Failed to disconnect device";
    const int before = heard(d.name);
    if (before < 0) return what + L" (no audio path; use Windows Settings)";
    if (on && before == 1) return {};
    const auto all = drivers(d.address, d.name);
    if (all.empty()) return what + L" (no audio path; use Windows Settings)";
    // KSPROPSETID_BtAudio, KSPROPERTY_ONESHOT_RECONNECT or _DISCONNECT, KSPROPERTY_TYPE_GET
    const struct { GUID set; ULONG id, flags; } request{{0x7FA06C40, 0xB8F6, 0x4C7E, {0x85, 0x56, 0xE8, 0xC3, 0x3A, 0x12, 0xE5, 0x4D}}, on ? 0ul : 1ul, 1};
    bool sent = false;
    for (const auto& control : all) {
        ULONG got = 0;
        sent |= SUCCEEDED(control->property(&request, sizeof request, nullptr, 0, &got));
    }
    if (!sent) return what + L" (audio driver request failed)";
    bool done = false;
    for (int i = 0; i < 40 && !done; ++i) {
        done = heard(d.name) == (on ? 1 : 0);
        if (!done) Sleep(250);
    }
    if (!done) return on ? L"Failed to connect device. Is it powered on and in range?" : what;
    if (!on && before != 1) {
        // Its sound was off before, so only the device itself can tell
        Device now = d;
        for (int i = 0; i < 8; ++i) {
            yasb::attempt([&] { describe(now); });
            if (!now.connected) return {};
            Sleep(250);
        }
        return what;
    }
    return {};
}
void connect(ULONGLONG address, bool on) {
    State& s = state();
    {
        const std::lock_guard guard(s.lock);
        if (s.pending || !address) return;
        s.pending = address;
    }
    worker().submit([&s, address, on] {
        std::optional<Device> device;
        {
            const std::lock_guard guard(s.lock);
            for (const Device& d : s.devices) if (d.address == address) device = d;
        }
        wstring error = L"Device not found";
        if (device) error = device->audio() ? connectAudio(*device, on) : L"Use Windows Settings to manage this device";
        if (!error.empty()) fail(error);
        yasb::attempt(refresh);
        const std::lock_guard guard(s.lock);
        s.pending = 0;
    });
}
void busily(std::function<void()> task) {
    State& s = state();
    {
        const std::lock_guard guard(s.lock);
        ++s.busy;
    }
    worker().submit([&s, task = std::move(task)] {
        yasb::attempt(task);
        const std::lock_guard guard(s.lock);
        --s.busy;
    });
}
} // namespace

// Whether it is on, busy, the device being connected and the error; then the devices, the paired ones first.
extern "C" unsigned yasb_bluetooth(char* out, unsigned cap) {
    State& s = state();
    const std::lock_guard guard(s.lock);
    if (!s.started) {
        s.started = true;
        worker().submit([] { yasb::attempt(refresh); yasb::attempt(watchPairs); });
    }
    if (GetTickCount64() > s.errorUntil) s.error.clear();
    yasb::Records rows;
    rows.add(s.on).add(s.busy > 0).add(s.pending ? written(s.pending) : L"").add(s.error).end();
    for (const auto* all : {&s.devices, &s.nearby})
        for (const Device& d : *all)
            rows.add(written(d.address)).add(d.name).add(d.le).add(d.major).add(d.minor).add(d.connected).add(d.known).add(d.battery).end();
    return yasb::give(rows.text.data(), rows.text.size(), out, cap);
}
// 1 read again, 2 find devices, 3 turn on, 4 turn off, 5 connect, 6 disconnect.
extern "C" void yasb_bluetooth_do(unsigned what, unsigned long long address) {
    switch (what) {
    case 1: clearError(); busily(refresh); break;
    case 2: clearError(); busily([] { look(true); }); break;
    case 3:
    case 4:
        busily([on = what == 3] {
            bool ok = false;
            yasb::attempt([&] {
                if (Radios::Radio::RequestAccessAsync().get() != Radios::RadioAccessStatus::Allowed) return;
                for (const auto& radio : Radios::Radio::GetRadiosAsync().get()) {
                    if (radio.Kind() != Radios::RadioKind::Bluetooth) continue;
                    ok = radio.SetStateAsync(on ? Radios::RadioState::On : Radios::RadioState::Off).get() == Radios::RadioAccessStatus::Allowed;
                    break;
                }
            });
            if (!ok) fail(L"Unable to change Bluetooth power");
            refresh();
        });
        break;
    case 5:
    case 6: connect(address, what == 5); break;
    }
}
