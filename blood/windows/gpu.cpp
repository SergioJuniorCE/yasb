// Graphics adapters, sampled every two seconds on a thread of their own: reading the counters of every
// process can take longer than a frame.
#include "common.h"
#include <dxgi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <map>
#include <mutex>
#include <thread>
#include <vector>
#pragma comment(lib, "pdh")
#pragma comment(lib, "dxgi")

namespace {
using Microsoft::WRL::ComPtr;

struct Adapter { std::wstring name, luid; unsigned long long dedicated, shared; };

std::vector<Adapter> adapters() {
    std::vector<Adapter> out;
    ComPtr<IDXGIFactory1> api;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&api)))) return out;
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; api->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf()) == S_OK; ++i) {
        DXGI_ADAPTER_DESC1 d{};
        // 0x1414 is Microsoft's software renderer
        if (FAILED(adapter->GetDesc1(&d)) || d.VendorId == 0x1414 || (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) continue;
        wchar_t luid[40];
        swprintf_s(luid, L"luid_0x%08x_0x%08x", unsigned(d.AdapterLuid.HighPart), unsigned(d.AdapterLuid.LowPart));
        out.push_back({d.Description, luid, d.DedicatedVideoMemory, d.SharedSystemMemory});
    }
    return out;
}

std::vector<std::pair<std::wstring, double>> values(PDH_HCOUNTER counter) {
    std::vector<std::pair<std::wstring, double>> out;
    DWORD bytes = 0, count = 0;
    if (!counter || PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count, nullptr) != LONG(PDH_MORE_DATA)) return out;
    std::vector<BYTE> data(bytes);
    auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(data.data());
    if (PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &bytes, &count, items)) return out;
    for (DWORD i = 0; i < count; ++i) {
        if (items[i].FmtValue.CStatus > PDH_CSTATUS_NEW_DATA) continue;
        std::wstring name = items[i].szName;
        std::transform(name.begin(), name.end(), name.begin(), std::towlower);
        out.emplace_back(name, items[i].FmtValue.doubleValue);
    }
    return out;
}
double total(const std::vector<std::pair<std::wstring, double>>& rows, const std::wstring& luid) {
    double sum = 0;
    for (const auto& row : rows) if (row.first.find(luid) != std::wstring::npos) sum += row.second;
    return sum;
}
// Each engine's work is split by process. An adapter is as busy as its busiest engine.
double busiest(const std::vector<std::pair<std::wstring, double>>& rows, const std::wstring& luid) {
    std::map<std::wstring, double> engines;
    for (const auto& row : rows) {
        const size_t at = row.first.find(luid);
        if (at != std::wstring::npos) engines[row.first.substr(at)] += row.second;
    }
    double most = 0;
    for (const auto& engine : engines) most = std::max(most, engine.second);
    return std::min(most, 100.);
}

// NVIDIA's driver ships NVML. Without it these stay 0 and the popup leaves them out.
struct Nvidia {
    using Device = void*;
    HMODULE dll = LoadLibraryExW(L"nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    template<class F> F get(const char* name) { return dll ? reinterpret_cast<F>(GetProcAddress(dll, name)) : nullptr; }
    int (*init)() = get<int (*)()>("nvmlInit_v2");
    int (*count)(unsigned*) = get<int (*)(unsigned*)>("nvmlDeviceGetCount_v2");
    int (*device)(unsigned, Device*) = get<int (*)(unsigned, Device*)>("nvmlDeviceGetHandleByIndex_v2");
    int (*name)(Device, char*, unsigned) = get<int (*)(Device, char*, unsigned)>("nvmlDeviceGetName");
    int (*temperature)(Device, int, unsigned*) = get<int (*)(Device, int, unsigned*)>("nvmlDeviceGetTemperature");
    int (*fan)(Device, unsigned*) = get<int (*)(Device, unsigned*)>("nvmlDeviceGetFanSpeed");
    int (*power)(Device, unsigned*) = get<int (*)(Device, unsigned*)>("nvmlDeviceGetPowerUsage");
    bool ready = init && count && device && name && !init();

    // The nth device with this name, as two equal cards are told apart only by their order
    Device find(const std::string& wanted, unsigned nth) {
        unsigned n = 0;
        if (!ready || count(&n)) return nullptr;
        for (unsigned i = 0; i < n; ++i) {
            Device d;
            char text[96] = {};
            if (!device(i, &d) && !name(d, text, sizeof text) && wanted == text && !nth--) return d;
        }
        return nullptr;
    }
};

struct State { std::mutex lock; std::string text; bool started = false; };
State& state() { static auto* s = new State; return *s; }

void watch() {
    // Without a graphics card there is nothing to count. One can still be plugged in
    while (adapters().empty()) Sleep(30000);
    PDH_HQUERY query = nullptr;
    PDH_HCOUNTER engine = nullptr, dedicated = nullptr, shared = nullptr;
    if (PdhOpenQueryW(nullptr, 0, &query)) return;
    PdhAddEnglishCounterW(query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &engine);
    PdhAddEnglishCounterW(query, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &dedicated);
    PdhAddEnglishCounterW(query, L"\\GPU Adapter Memory(*)\\Shared Usage", 0, &shared);
    Nvidia nvidia;
    for (;; Sleep(2000)) {
        PdhCollectQueryData(query);
        const auto load = values(engine), used = values(dedicated), borrowed = values(shared);
        yasb::Records rows;
        std::map<std::wstring, unsigned> seen;
        for (const auto& gpu : adapters()) {
            unsigned temperature = 0, fan = 0, power = 0;
            if (auto* device = nvidia.find(yasb::utf8(gpu.name), seen[gpu.name]++)) {
                if (!nvidia.temperature || nvidia.temperature(device, 0, &temperature)) temperature = 0;
                if (!nvidia.fan || nvidia.fan(device, &fan)) fan = 0;
                if (!nvidia.power || nvidia.power(device, &power)) power = 0;
            }
            rows.add(gpu.name).add(llround(busiest(load, gpu.luid) * 100)).add(gpu.dedicated).add(llround(total(used, gpu.luid)))
                .add(gpu.shared).add(llround(total(borrowed, gpu.luid))).add(temperature).add(fan).add(power).end();
        }
        std::lock_guard hold(state().lock);
        state().text = rows.text;
    }
}
} // namespace

extern "C" unsigned yasb_gpu(char* out, unsigned cap) {
    auto& s = state();
    std::lock_guard hold(s.lock);
    if (!s.started) {
        s.started = true;
        std::thread(watch).detach();
    }
    return yasb::give(s.text.data(), s.text.size(), out, cap);
}
