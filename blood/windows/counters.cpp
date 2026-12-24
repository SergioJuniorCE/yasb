// The processor's speed and the paging file's use. Windows takes most of a second to look these counters up, so a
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
} // namespace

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
