// Brightness and contrast of monitors over DDC/CI, a laptop panel's through its power plan, and do not disturb.
// Monitors take up to half a second to answer, and do not disturb asks another process, so each has a thread.
#include "image.h"
#include <highlevelmonitorconfigurationapi.h>
#include <lowlevelmonitorconfigurationapi.h>
#include <physicalmonitorenumerationapi.h>
#include <powrprof.h>
#include <winrt/Windows.Devices.Display.h>
#include <winrt/Windows.Foundation.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>
#pragma comment(lib, "dxva2")
#pragma comment(lib, "powrprof")
#pragma comment(lib, "runtimeobject")

namespace {
using Microsoft::WRL::ComPtr;
constexpr BYTE BRIGHTNESS = 0x10, CONTRAST = 0x12;
constexpr int ATTEMPTS = 5;

struct Display {
    HMONITOR monitor = nullptr;
    std::wstring device, name, connection;
    bool panel = false, ddc = false;
    int brightness = -1, contrast = -1;
};
struct Shared {
    std::mutex lock;
    std::condition_variable wake;
    std::vector<Display> displays;
    // The newest level asked for, by monitor and code
    std::map<std::pair<HMONITOR, BYTE>, int> wanted;
    bool started = false, refresh = false;
    unsigned interval = 60;
};
Shared& shared() { static auto* s = new Shared; return *s; }

class Physical {
    std::vector<PHYSICAL_MONITOR> all;
public:
    explicit Physical(HMONITOR monitor) {
        DWORD count = 0;
        if (!GetNumberOfPhysicalMonitorsFromHMONITOR(monitor, &count) || !count) return;
        all.resize(count);
        if (!GetPhysicalMonitorsFromHMONITOR(monitor, count, all.data())) all.clear();
    }
    ~Physical() { if (!all.empty()) DestroyPhysicalMonitors(DWORD(all.size()), all.data()); }
    std::wstring name() const { return all.empty() ? L"" : std::wstring(all[0].szPhysicalMonitorDescription); }
    static bool ask(HANDLE handle, BYTE code, DWORD& now, DWORD& most) {
        for (int i = 0; i < ATTEMPTS; ++i) {
            if (i) Sleep(100);
            if (GetVCPFeatureAndVCPFeatureReply(handle, code, nullptr, &now, &most)) return true;
        }
        return false;
    }
    int read(BYTE code) const {
        DWORD now = 0, most = 0;
        for (const auto& p : all) if (ask(p.hPhysicalMonitor, code, now, most)) return int((now * 100 + (most ? most : 1) / 2) / (most ? most : 1));
        return -1;
    }
    void write(BYTE code, int value) const {
        for (const auto& p : all) {
            DWORD now = 0, most = 0;
            if (!ask(p.hPhysicalMonitor, code, now, most) || !most) most = 100;
            for (int i = 0; i < ATTEMPTS && !SetVCPFeature(p.hPhysicalMonitor, code, (DWORD(value) * most + 50) / 100); ++i) Sleep(100);
        }
    }
};

const GUID VIDEO{0x7516b95f, 0xf776, 0x4464, {0x8c, 0x53, 0x06, 0x16, 0x7f, 0x40, 0xcc, 0x99}};
const GUID LEVEL{0xaded5e82, 0xb909, 0x4619, {0x99, 0x49, 0xf5, 0xd7, 0x1d, 0xac, 0x0b, 0xcb}};
int panelLevel(int write = -1) {
    SYSTEM_POWER_STATUS power;
    GUID* plan = nullptr;
    if (!GetSystemPowerStatus(&power) || power.ACLineStatus > 1 || PowerGetActiveScheme(nullptr, &plan)) return -1;
    DWORD level = 0;
    bool ok;
    if (write < 0) ok = !(power.ACLineStatus ? PowerReadACValueIndex : PowerReadDCValueIndex)(nullptr, plan, &VIDEO, &LEVEL, &level);
    else {
        level = DWORD(write);
        ok = !PowerWriteACValueIndex(nullptr, plan, &VIDEO, &LEVEL, level) && !PowerWriteDCValueIndex(nullptr, plan, &VIDEO, &LEVEL, level) &&
            !PowerSetActiveScheme(nullptr, plan);
    }
    LocalFree(plan);
    return ok ? int(std::min<DWORD>(level, 100)) : -1;
}

void describe(Display& d) {
    using namespace winrt::Windows::Devices::Display;
    bool found = false;
    for (DWORD i = 0; i < 16; ++i) {
        DISPLAY_DEVICEW device{sizeof device};
        if (!EnumDisplayDevicesW(d.device.c_str(), i, &device, EDD_GET_DEVICE_INTERFACE_NAME)) break;
        if (!device.DeviceID[0] || !(device.StateFlags & DISPLAY_DEVICE_ACTIVE)) continue;
        try {
            const auto m = DisplayMonitor::FromInterfaceIdAsync(device.DeviceID).get();
            if (!m) continue;
            const bool panel = m.ConnectionKind() == DisplayMonitorConnectionKind::Internal;
            if (found && !panel) continue;
            found = true;
            d.panel = panel;
            d.name = m.DisplayName();
            switch (m.PhysicalConnector()) {
            case DisplayMonitorPhysicalConnectorKind::HD15: d.connection = L"VGA"; break;
            case DisplayMonitorPhysicalConnectorKind::AnalogTV: d.connection = L"Analog TV"; break;
            case DisplayMonitorPhysicalConnectorKind::Dvi: d.connection = L"DVI"; break;
            case DisplayMonitorPhysicalConnectorKind::Hdmi: d.connection = L"HDMI"; break;
            case DisplayMonitorPhysicalConnectorKind::Lvds: d.connection = L"LVDS"; break;
            case DisplayMonitorPhysicalConnectorKind::Sdi: d.connection = L"SDI"; break;
            case DisplayMonitorPhysicalConnectorKind::DisplayPort: d.connection = L"DisplayPort"; break;
            default: d.connection.clear();
            }
            if (panel) break;
        } catch (const winrt::hresult_error&) {}
    }
}
std::vector<HMONITOR> monitors() {
    std::vector<HMONITOR> out;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, RECT*, LPARAM list) -> BOOL {
        reinterpret_cast<std::vector<HMONITOR>*>(list)->push_back(m);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&out));
    return out;
}
std::vector<Display> detect(const std::vector<HMONITOR>& found) {
    std::vector<Display> out;
    bool panel = false;
    for (const HMONITOR m : found) {
        Display d;
        d.monitor = m;
        MONITORINFOEXW info{};
        info.cbSize = sizeof info;
        if (GetMonitorInfoW(m, &info)) d.device = info.szDevice;
        describe(d);
        if (d.panel) {
            // The power plan holds one level, for one panel
            if (panel || (d.brightness = panelLevel()) < 0) continue;
            panel = true;
            if (d.name.empty()) d.name = L"Built-in display";
        } else {
            const Physical physical(m);
            if ((d.brightness = physical.read(BRIGHTNESS)) < 0) continue;
            d.ddc = true;
            d.contrast = physical.read(CONTRAST);
            if (d.name.empty()) d.name = physical.name();
            if (d.name.empty()) d.name = L"Monitor " + std::to_wstring(out.size() + 1);
        }
        out.push_back(std::move(d));
    }
    return out;
}
void watchDisplays() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    Shared& s = shared();
    std::vector<HMONITOR> known;
    ULONGLONG read = 0;
    for (;;) {
        const auto found = monitors();
        if (found != known) {
            known = found;
            auto displays = detect(found);
            read = GetTickCount64();
            const std::lock_guard guard(s.lock);
            s.displays = std::move(displays);
        }
        std::map<std::pair<HMONITOR, BYTE>, int> wanted;
        std::vector<Display> displays;
        bool refresh = false;
        {
            std::unique_lock guard(s.lock);
            s.wake.wait_for(guard, std::chrono::seconds(1), [&] { return s.refresh || !s.wanted.empty(); });
            wanted.swap(s.wanted);
            displays = s.displays;
            refresh = s.refresh || (s.interval && GetTickCount64() - read > s.interval * 1000ull);
            s.refresh = false;
        }
        for (const Display& d : displays) {
            const auto level = [&](BYTE code) { const auto it = wanted.find({d.monitor, code}); return it == wanted.end() ? -1 : it->second; };
            const int brightness = level(BRIGHTNESS), contrast = level(CONTRAST);
            if (d.panel) { if (brightness >= 0) panelLevel(brightness); }
            else if (brightness >= 0 || contrast >= 0) {
                const Physical physical(d.monitor);
                if (brightness >= 0) physical.write(BRIGHTNESS, brightness);
                if (contrast >= 0) physical.write(CONTRAST, contrast);
            }
        }
        if (refresh) read = GetTickCount64();
        for (const Display& d : displays) {
            // Reading the plan is quick, and the brightness keys change it
            if (!d.panel && (!refresh || !wanted.empty())) continue;
            int brightness = -1, contrast = -1;
            if (d.panel) brightness = panelLevel();
            else {
                const Physical physical(d.monitor);
                brightness = physical.read(BRIGHTNESS);
                if (d.contrast >= 0) contrast = physical.read(CONTRAST);
            }
            const std::lock_guard guard(s.lock);
            for (Display& now : s.displays) {
                if (now.monitor != d.monitor) continue;
                // A slider moved meanwhile is newer
                if (brightness >= 0 && !s.wanted.count({d.monitor, BRIGHTNESS})) now.brightness = brightness;
                if (contrast >= 0 && !s.wanted.count({d.monitor, CONTRAST})) now.contrast = contrast;
            }
        }
    }
}

// 1 off, 2 priority only, 3 alarms only
const PCWSTR PROFILES[] = {L"Microsoft.QuietHoursProfile.Unrestricted", L"Microsoft.QuietHoursProfile.PriorityOnly", L"Microsoft.QuietHoursProfile.AlarmsOnly"};
struct __declspec(uuid("6BFF4732-81EC-4FFB-AE67-B6C1BC29631F")) QuietHours : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE get(LPWSTR* profile) = 0;
    virtual HRESULT STDMETHODCALLTYPE put(LPCWSTR profile) = 0;
};
struct Quiet {
    std::mutex lock;
    std::condition_variable wake;
    bool started = false, changed = true;
    unsigned status = 0, set = 0;
};
Quiet& quiet() { static auto* q = new Quiet; return *q; }
LONG NTAPI quietChanged(ULONGLONG, ULONG, const GUID*, void*, const void*, ULONG) {
    Quiet& q = quiet();
    const std::lock_guard guard(q.lock);
    q.changed = true;
    q.wake.notify_one();
    return 0;
}
void watchQuiet() {
    yasb::Apartment apartment;
    // Undocumented: tells of a change made elsewhere
    using Subscribe = LONG(NTAPI*)(void**, ULONGLONG, ULONG, decltype(&quietChanged), void*, const GUID*, ULONG, ULONG);
    const auto subscribe = reinterpret_cast<Subscribe>(GetProcAddress(GetModuleHandleW(L"ntdll"), "RtlSubscribeWnfStateChangeNotification"));
    void* subscription = nullptr;
    if (subscribe) subscribe(&subscription, 0x0D83063EA3BF1C75, 0, quietChanged, nullptr, nullptr, 0, 0);
    Quiet& q = quiet();
    for (;;) {
        unsigned set = 0;
        {
            std::unique_lock guard(q.lock);
            q.wake.wait(guard, [&] { return q.changed || q.set; });
            q.changed = false;
            std::swap(set, q.set);
        }
        unsigned status = 0;
        {
            CLSID server{};
            ComPtr<QuietHours> hours;
            CLSIDFromString(L"{F53321FA-34F8-4B7F-B9A3-361877CB94CF}", &server);
            LPWSTR profile = nullptr;
            if (SUCCEEDED(CoCreateInstance(server, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&hours)))) {
                if (set) hours->put(PROFILES[set - 1]);
                if (SUCCEEDED(hours->get(&profile)) && profile)
                    for (unsigned i = 0; i < 3; ++i) if (!wcscmp(profile, PROFILES[i])) status = i + 1;
                CoTaskMemFree(profile);
            }
        }
        const std::lock_guard guard(q.lock);
        if (!q.set) q.status = status;
    }
}
} // namespace

extern "C" unsigned yasb_displays(char* out, unsigned cap) {
    Shared& s = shared();
    const std::lock_guard guard(s.lock);
    if (!s.started) { s.started = true; std::thread(watchDisplays).detach(); }
    yasb::Records rows;
    for (const Display& d : s.displays)
        rows.add(reinterpret_cast<unsigned long long>(d.monitor)).add(d.device).add(d.name).add(d.connection).add(d.brightness).add(d.contrast).end();
    return yasb::give(rows.text.data(), rows.text.size(), out, cap);
}
extern "C" void yasb_display_level(unsigned long long monitor, unsigned contrast, unsigned level) {
    Shared& s = shared();
    const std::lock_guard guard(s.lock);
    const HMONITOR m = reinterpret_cast<HMONITOR>(monitor);
    level = std::min(level, 100u);
    for (Display& d : s.displays) {
        if (d.monitor != m || (contrast && d.contrast < 0)) continue;
        (contrast ? d.contrast : d.brightness) = int(level);
        s.wanted[{m, contrast ? CONTRAST : BRIGHTNESS}] = int(level);
        s.wake.notify_one();
    }
}
extern "C" void yasb_displays_refresh(unsigned interval) {
    Shared& s = shared();
    const std::lock_guard guard(s.lock);
    s.interval = interval;
    s.refresh = true;
    s.wake.notify_one();
}
// 0 while unknown. A `set` of 0 only reads.
extern "C" unsigned yasb_quiet(unsigned set) {
    Quiet& q = quiet();
    const std::lock_guard guard(q.lock);
    if (!q.started) { q.started = true; std::thread(watchQuiet).detach(); }
    if (set && set <= 3 && q.status) {
        q.set = q.status = set;
        q.wake.notify_one();
    }
    return q.status;
}
