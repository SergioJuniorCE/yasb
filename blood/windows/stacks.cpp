// Shows what a program's main thread does while it starts: stacks.exe SECONDS SYMBOLS PROGRAM [ARGUMENTS]
// SYMBOLS is a folder with the program's .pdb. Samples from outside, so it works on any build.
#include <windows.h>
#include <dbghelp.h>
#include <psapi.h>
#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>
#pragma comment(lib, "dbghelp")
#pragma comment(lib, "psapi")
#pragma comment(lib, "user32")

struct Sample { double at, cpu; std::vector<DWORD64> stack; };
static HANDLE process;
static DWORD pid;
static double millis() {
    LARGE_INTEGER now, rate;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&rate);
    return double(now.QuadPart) * 1000 / double(rate.QuadPart);
}
static double used(HANDLE thread) {
    FILETIME a, b, k{}, u{};
    GetThreadTimes(thread, &a, &b, &k, &u);
    return double((ULONGLONG(k.dwHighDateTime + u.dwHighDateTime) << 32) + k.dwLowDateTime + u.dwLowDateTime) / 10000;
}
static BOOL CALLBACK seen(HWND h, LPARAM out) {
    DWORD of = 0;
    wchar_t title[64] = L"";
    GetWindowThreadProcessId(h, &of);
    if (of == pid && IsWindowVisible(h) && GetWindowTextW(h, title, 64) && !_wcsnicmp(title, L"YasbBar", 7)) ++*reinterpret_cast<int*>(out);
    return TRUE;
}
static std::string name(DWORD64 at) {
    static std::map<DWORD64, std::string> known;
    if (const auto it = known.find(at); it != known.end()) return it->second;
    alignas(SYMBOL_INFO) char room[sizeof(SYMBOL_INFO) + 512]{};
    auto* symbol = reinterpret_cast<SYMBOL_INFO*>(room);
    symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol->MaxNameLen = 500;
    IMAGEHLP_MODULE64 module{sizeof(IMAGEHLP_MODULE64)};
    std::string text = "?";
    if (SymGetModuleInfo64(process, at, &module)) text = module.ModuleName;
    DWORD64 past = 0;
    if (SymFromAddr(process, at, &past, symbol)) text += "!" + std::string(symbol->Name).substr(0, 110);
    return known[at] = text;
}
int wmain(int argc, wchar_t** argv) {
    if (argc < 4) { std::printf("stacks SECONDS SYMBOLS PROGRAM [ARGUMENTS]\n"); return 2; }
    std::wstring line = L"\"" + std::wstring(argv[3]) + L"\"";
    for (int i = 4; i < argc; ++i) line += L" " + std::wstring(argv[i]);
    std::wstring folder = argv[3];
    folder.resize(folder.find_last_of(L"\\/") == folder.npos ? 0 : folder.find_last_of(L"\\/"));
    STARTUPINFOW start{sizeof start};
    PROCESS_INFORMATION made{};
    const double began = millis();
    if (!CreateProcessW(argv[3], line.data(), nullptr, nullptr, FALSE, 0, nullptr, folder.empty() ? nullptr : folder.c_str(), &start, &made)) {
        std::printf("Could not start it: %lu\n", GetLastError());
        return 1;
    }
    process = made.hProcess;
    pid = made.dwProcessId;
    Sleep(15);
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_FAIL_CRITICAL_ERRORS);
    SymInitializeW(process, argv[2], FALSE);
    std::vector<Sample> samples;
    int windows = 0;
    const double most = _wtof(argv[1]) * 1000;
    while (millis() - began < most && WaitForSingleObject(process, 10) == WAIT_TIMEOUT) {
        int now = 0;
        EnumWindows(seen, reinterpret_cast<LPARAM>(&now));
        if (now != windows) { std::printf("%8.0f ms  %d bar(s) visible\n", millis() - began, now); windows = now; }
        if (samples.size() % 20 == 0) SymRefreshModuleList(process);
        Sample s{millis() - began, used(made.hThread), {}};
        if (SuspendThread(made.hThread) == DWORD(-1)) break;
        CONTEXT c{};
        c.ContextFlags = CONTEXT_FULL;
        if (GetThreadContext(made.hThread, &c)) {
            STACKFRAME64 f{};
            f.AddrPC = {c.Rip, 0, AddrModeFlat};
            f.AddrStack = {c.Rsp, 0, AddrModeFlat};
            f.AddrFrame = {c.Rbp, 0, AddrModeFlat};
            while (s.stack.size() < 90 && StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, made.hThread, &f, &c, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr) && f.AddrPC.Offset)
                s.stack.push_back(f.AddrPC.Offset);
        }
        ResumeThread(made.hThread);
        samples.push_back(std::move(s));
    }
    SymRefreshModuleList(process);
    std::printf("%zu samples; the main thread used %.0f ms of CPU\n", samples.size(), used(made.hThread));
    struct Cost { double wall = 0, cpu = 0, first = 0, last = 0; };
    std::map<std::string, Cost> costs;
    std::printf("\n== Timeline: from, for, CPU, and the stack from outside in\n");
    std::string before;
    double from = 0, cpu = 0;
    const auto flush = [&](double until, double burnt) { if (!before.empty() && until - from >= 60) std::printf("%8.0f %7.0f %6.0f  %s\n", from, until - from, burnt - cpu, before.c_str()); };
    for (size_t i = 0; i < samples.size(); ++i) {
        const Sample& s = samples[i];
        const double wall = i + 1 < samples.size() ? samples[i + 1].at - s.at : 0, burnt = i + 1 < samples.size() ? samples[i + 1].cpu - s.cpu : 0;
        std::set<std::string> once;
        std::string outline, last;
        int shown = 0;
        for (size_t k = s.stack.size(); k-- > 0;) {
            const std::string n = name(s.stack[k]);
            if (once.insert(n).second) {
                Cost& c = costs[n];
                if (!c.wall) c.first = s.at;
                c.wall += wall;
                c.cpu += burnt;
                c.last = s.at;
            }
            // The program's own calls, then the innermost one
            if (n.rfind("yasb!", 0) == 0 && shown < 9 && n != last) { outline += n.substr(5) + " > "; last = n; ++shown; }
        }
        if (!s.stack.empty()) {
            size_t k = 0;
            while (k + 1 < s.stack.size() && (name(s.stack[k]).rfind("ntdll!", 0) == 0 || name(s.stack[k]).rfind("KERNELBASE!", 0) == 0)) ++k;
            outline += name(s.stack[k]);
        }
        if (outline != before) { flush(s.at, s.cpu); before = outline; from = s.at; cpu = s.cpu; }
    }
    if (!samples.empty()) flush(samples.back().at, samples.back().cpu);
    std::vector<std::pair<std::string, Cost>> rows(costs.begin(), costs.end());
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.second.wall > b.second.wall; });
    std::printf("\n== Time inside each function, with what it calls: ms, CPU ms, first and last seen\n");
    for (size_t i = 0; i < rows.size() && i < 220; ++i) std::printf("%8.0f %7.0f  %7.0f-%-7.0f %s\n", rows[i].second.wall, rows[i].second.cpu, rows[i].second.first, rows[i].second.last, rows[i].first.c_str());
    // It stays running, as it would without this
    SymCleanup(process);
    return 0;
}
