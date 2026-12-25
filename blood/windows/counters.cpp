// The processor's speed, the paging file's use and the drives' speeds. Windows takes most of a second to look these counters up, so a
// thread of their own does that, and the bar gets what was last read.
#include "common.h"
#include <pdh.h>
#include <pdhmsg.h>
#include <mutex>
#include <thread>
#pragma comment(lib, "pdh")

namespace {
std::mutex lock;
double latest[3]{};
HANDLE asked = nullptr;

double value(PDH_HCOUNTER counter) {
    PDH_FMT_COUNTERVALUE v{};
    if (!counter || PdhGetFormattedCounterValue(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, nullptr, &v) || (v.CStatus != PDH_CSTATUS_VALID_DATA && v.CStatus != PDH_CSTATUS_NEW_DATA)) return 0;
    return v.doubleValue > 0 && v.doubleValue < 1e12 ? v.doubleValue : 0;
}
void read() {
    PDH_HQUERY query = nullptr;
    PDH_HCOUNTER counters[3]{};
    if (PdhOpenQueryW(nullptr, 0, &query)) return;
    const wchar_t* const paths[] = {L"\\Processor Information(_Total)\\Processor Frequency", L"\\Processor Information(_Total)\\% Processor Performance", L"\\Paging File(_Total)\\% Usage"};
    for (int i = 0; i < 3; ++i) if (PdhAddEnglishCounterW(query, paths[i], 0, &counters[i])) counters[i] = nullptr;
    // One of them is a rate, which takes two readings
    PdhCollectQueryData(query);
    while (WaitForSingleObject(asked, INFINITE) == WAIT_OBJECT_0) {
        if (PdhCollectQueryData(query)) continue;
        const double now[] = {value(counters[0]), value(counters[1]), value(counters[2])};
        const std::lock_guard guard(lock);
        std::copy(std::begin(now), std::end(now), latest);
    }
}

struct Speed { PDH_HCOUNTER read = nullptr, write = nullptr; };
double speeds[52]{};
HANDLE asked_drives = nullptr;

void read_drives() {
    PDH_HQUERY query = nullptr;
    Speed drives[26]{};
    DWORD known = 0;
    while (WaitForSingleObject(asked_drives, INFINITE) == WAIT_OBJECT_0) {
        // Local ones only. A network drive that is gone could keep this waiting
        DWORD local = 0;
        const DWORD all = GetLogicalDrives();
        for (int i = 0; i < 26; ++i) {
            const wchar_t root[] = {wchar_t(L'A' + i), L':', L'\\', 0};
            if (!(all & (1u << i))) continue;
            const UINT kind = GetDriveTypeW(root);
            if (kind == DRIVE_FIXED || kind == DRIVE_REMOVABLE) local |= 1u << i;
        }
        if (local != known || !query) {
            if (query) PdhCloseQuery(query);
            query = nullptr;
            std::fill(std::begin(drives), std::end(drives), Speed{});
            if (PdhOpenQueryW(nullptr, 0, &query)) { query = nullptr; continue; }
            known = local;
            for (int i = 0; i < 26; ++i) {
                if (!(local & (1u << i))) continue;
                const std::wstring drive = std::wstring(L"\\LogicalDisk(") + wchar_t(L'A' + i) + L":)\\Disk ";
                if (PdhAddEnglishCounterW(query, (drive + L"Read Bytes/sec").c_str(), 0, &drives[i].read)) drives[i].read = nullptr;
                if (PdhAddEnglishCounterW(query, (drive + L"Write Bytes/sec").c_str(), 0, &drives[i].write)) drives[i].write = nullptr;
            }
        }
        double now[52]{};
        if (!PdhCollectQueryData(query)) {
            for (int i = 0; i < 26; ++i) { now[i * 2] = value(drives[i].read); now[i * 2 + 1] = value(drives[i].write); }
        }
        const std::lock_guard guard(lock);
        std::copy(std::begin(now), std::end(now), speeds);
    }
}
} // namespace

// Bytes read and written a second, for each of the drives A to Z, as they were when this was last called. 0 for unknown.
extern "C" void yasb_drive_speeds(double* out) {
    static std::once_flag once;
    std::call_once(once, [] {
        asked_drives = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        std::thread(read_drives).detach();
    });
    SetEvent(asked_drives);
    const std::lock_guard guard(lock);
    std::copy(std::begin(speeds), std::end(speeds), out);
}

// The base frequency in MHz, the current one as a percentage of it, and the paging file's use in percent, as they
// were when this was last called. 0 for unknown.
extern "C" void yasb_counters(double* out) {
    static std::once_flag once;
    std::call_once(once, [] {
        asked = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        std::thread(read).detach();
    });
    SetEvent(asked);
    const std::lock_guard guard(lock);
    std::copy(std::begin(latest), std::end(latest), out);
}
