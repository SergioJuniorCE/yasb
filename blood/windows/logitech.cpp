// The batteries of Logitech's devices, over HID++. One thread reads every device's reports.
#include "worker.h"
#include "hidpp.h"
#include <cfgmgr32.h>
#include <hidsdi.h>
#include <initguid.h>
#include <atomic>
#include <memory>
#include <regex>

namespace {
struct Info { std::wstring path; std::string group; bool bluetooth; DWORD in, out; };

std::string group(const std::wstring& path) {
    // Without the number of its collection and of its instance, which differ within one device
    std::string text = yasb::utf8(path);
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    text = std::regex_replace(text, std::regex("&col[0-9a-f]+"), "");
    return std::regex_replace(text, std::regex("&[0-9a-f]{4}(#\\{)"), "$1");
}
std::vector<Info> look() {
    GUID hid;
    HidD_GetHidGuid(&hid);
    std::vector<wchar_t> list;
    for (int tries = 0; tries < 5; ++tries) {
        ULONG size = 0;
        if (CM_Get_Device_Interface_List_SizeW(&size, &hid, nullptr, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS) return {};
        list.assign(size + 1, 0);
        const CONFIGRET result = CM_Get_Device_Interface_ListW(&hid, nullptr, list.data(), size, CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
        if (result == CR_SUCCESS) break;
        list.clear();
        if (result != CR_BUFFER_SMALL) return {};
    }
    std::vector<Info> out;
    for (const wchar_t* at = list.data(); !list.empty() && *at; at += wcslen(at) + 1) {
        const std::wstring path = at;
        if (group(path).find("046d") == std::string::npos) continue;
        // This much needs no access
        const HANDLE file = CreateFileW(at, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE) continue;
        HIDD_ATTRIBUTES attributes{sizeof attributes};
        PHIDP_PREPARSED_DATA data = nullptr;
        HIDP_CAPS caps{};
        if (HidD_GetAttributes(file, &attributes) && attributes.VendorID == 0x046d && HidD_GetPreparsedData(file, &data)) {
            if (HidP_GetCaps(data, &caps) != HIDP_STATUS_SUCCESS) caps = {};
            HidD_FreePreparsedData(data);
        }
        CloseHandle(file);
        // Theirs, for receivers and cables, and for Bluetooth
        if ((caps.UsagePage != 0xff00 && caps.UsagePage != 0xff43) || (caps.OutputReportByteLength != hidpp::Short && caps.OutputReportByteLength != hidpp::Long)) continue;
        out.push_back({path, group(path), caps.UsagePage == 0xff43, caps.InputReportByteLength, caps.OutputReportByteLength});
    }
    return out;
}

struct Collection {
    Info info;
    HANDLE file = INVALID_HANDLE_VALUE, came = CreateEventW(nullptr, TRUE, FALSE, nullptr), sent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::vector<uint8_t> buffer;
    OVERLAPPED reading{};
    bool pending = false;
    explicit Collection(const Info& i) : info(i), buffer(std::max<size_t>(i.in, hidpp::Long)) {
        file = CreateFileW(i.path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (file != INVALID_HANDLE_VALUE) read();
    }
    Collection(const Collection&) = delete;
    ~Collection() {
        if (pending) {
            // Windows may write into the buffer until this is done
            DWORD size = 0;
            CancelIoEx(file, &reading);
            GetOverlappedResult(file, &reading, &size, TRUE);
        }
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        CloseHandle(came);
        CloseHandle(sent);
    }
    bool read() {
        ResetEvent(came);
        reading = {};
        reading.hEvent = came;
        pending = ReadFile(file, buffer.data(), DWORD(buffer.size()), nullptr, &reading) || GetLastError() == ERROR_IO_PENDING;
        return pending;
    }
    bool write(const hidpp::Bytes& report) {
        OVERLAPPED writing{};
        writing.hEvent = sent;
        DWORD size = 0;
        if (!WriteFile(file, report.data(), DWORD(report.size()), nullptr, &writing)) {
            if (GetLastError() != ERROR_IO_PENDING) return false;
            if (WaitForSingleObject(sent, 1000) != WAIT_OBJECT_0) {
                CancelIoEx(file, &writing);
                GetOverlappedResult(file, &writing, &size, TRUE);
                return false;
            }
        }
        return GetOverlappedResult(file, &writing, &size, FALSE);
    }
};

const HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
std::atomic<bool> arrived{true}, wanted{false};

struct Hid final : hidpp::Port {
    std::vector<std::unique_ptr<Collection>> all;
    std::vector<std::string> gone;
    long long now() override { return (long long)GetTickCount64(); }
    bool has(const std::string& endpoint) override {
        return std::any_of(all.begin(), all.end(), [&](const auto& c) { return c->info.group == endpoint && c->info.out == hidpp::Long; });
    }
    bool write(const std::string& endpoint, const hidpp::Bytes& report) override {
        for (const auto& c : all) if (c->info.group == endpoint && c->info.out == report.size()) return c->write(report);
        return false;
    }
    std::optional<hidpp::Got> wait(int ms) override {
        std::vector<HANDLE> events{wake};
        for (const auto& c : all) events.push_back(c->came);
        const DWORD what = WaitForMultipleObjects(DWORD(events.size()), events.data(), FALSE, ms < 0 ? INFINITE : DWORD(ms));
        if (what == WAIT_FAILED) Sleep(100);
        if (what <= WAIT_OBJECT_0 || what >= WAIT_OBJECT_0 + events.size()) return {};
        const size_t at = what - WAIT_OBJECT_0 - 1;
        Collection& c = *all[at];
        DWORD size = 0;
        const bool ok = GetOverlappedResult(c.file, &c.reading, &size, FALSE);
        c.pending = false;
        hidpp::Got got{c.info.group, {}};
        if (ok) got.report.assign(c.buffer.begin(), c.buffer.begin() + std::min<size_t>(size, c.buffer.size()));
        if (ok && c.read()) return got;
        all.erase(all.begin() + ptrdiff_t(at));
        if (!has(got.from)) {
            std::erase_if(all, [&](const auto& other) { return other->info.group == got.from; });
            gone.push_back(got.from);
        }
        return {};
    }
    // The endpoints that are new.
    std::vector<std::pair<std::string, bool>> scan() {
        std::vector<std::pair<std::string, bool>> out;
        std::set<std::string> before;
        for (const auto& c : all) before.insert(c->info.group);
        for (const Info& info : look()) {
            // 64 can be waited for, one of them to wake
            if (all.size() >= 63 || std::any_of(all.begin(), all.end(), [&](const auto& c) { return c->info.path == info.path; })) continue;
            auto c = std::make_unique<Collection>(info);
            if (c->pending) all.push_back(std::move(c));
        }
        std::set<std::string> done;
        for (const auto& c : all) if (!before.count(c->info.group) && has(c->info.group) && done.insert(c->info.group).second) out.emplace_back(c->info.group, c->info.bluetooth);
        std::erase_if(all, [&](const auto& c) { return !before.count(c->info.group) && !done.count(c->info.group); });
        return out;
    }
};

std::mutex lock;
std::string rows;
std::atomic<unsigned> refreshed{0};

void keep(const std::map<std::pair<std::string, int>, hidpp::Device>& devices) {
    yasb::Records out;
    for (const auto& [slot, d] : devices) {
        std::wstring name(d.name.size(), L'\0');
        name.resize(size_t(MultiByteToWideChar(CP_UTF8, 0, d.name.data(), int(d.name.size()), name.data(), int(name.size()))));
        out.add(winrt::to_hstring(slot.first) + L"#" + std::to_wstring(slot.second)).add(name).add(d.kind).add(winrt::to_hstring(d.connection)).add(int(d.online));
        out.add(d.known ? d.feature : 0).add(int(d.gauge)).add(int(d.battery[0])).add(int(d.battery[1])).add(int(d.battery[2])).end();
    }
    const std::lock_guard guard(lock);
    rows = out.text;
}
DWORD CALLBACK arrival(HCMNOTIFICATION, void*, CM_NOTIFY_ACTION action, PCM_NOTIFY_EVENT_DATA, DWORD) {
    if (action == CM_NOTIFY_ACTION_DEVICEINTERFACEARRIVAL) { arrived = true; SetEvent(wake); }
    return ERROR_SUCCESS;
}
void run() {
    CM_NOTIFY_FILTER filter{};
    filter.cbSize = sizeof filter;
    filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
    HidD_GetHidGuid(&filter.u.DeviceInterface.ClassGuid);
    HCMNOTIFICATION watch = nullptr;
    CM_Register_Notification(&filter, nullptr, arrival, &watch);
    Hid port;
    hidpp::Devices devices(port, keep);
    bool refreshing = false;
    for (;;) {
        for (const std::string& endpoint : std::exchange(port.gone, {})) devices.lost(endpoint);
        if (arrived.exchange(false)) {
            // Windows adds the parts of a device one by one
            Sleep(500);
            for (const auto& [endpoint, bluetooth] : port.scan()) devices.add(endpoint, bluetooth);
        }
        if (wanted.exchange(false)) { devices.refresh(); refreshing = true; }
        if (refreshing && !devices.refreshing()) { refreshing = false; ++refreshed; }
        devices.step(-1);
    }
}
} // namespace

extern "C" {
// How many refreshes ended, and the devices.
unsigned yasb_logitech(char* out, unsigned cap) {
    static std::once_flag once;
    std::call_once(once, [] { yasb::aside(run); });
    yasb::Records r;
    r.add(refreshed.load()).end();
    const std::lock_guard guard(lock);
    r.text += rows;
    return yasb::give(r.text.data(), r.text.size(), out, cap);
}
void yasb_logitech_refresh() { wanted = true; SetEvent(wake); }
}
