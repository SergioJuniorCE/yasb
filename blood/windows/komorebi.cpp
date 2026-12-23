// The Komorebi window manager: it writes its whole state to a pipe of ours after every event, and takes commands from
// its own program, komorebic.
#include "common.h"
#include <tlhelp32.h>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace {
constexpr DWORD PATIENCE = 2000;
std::mutex lock;
std::condition_variable wake;
std::string state;
std::atomic<unsigned> changes = 0;
int monitor = -1, workspace = -1;

void keep(std::string text) {
    const std::lock_guard guard(lock);
    if (text == state) return;
    state = std::move(text);
    ++changes;
}
bool running() {
    const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W p{sizeof p};
    bool found = false;
    for (BOOL more = Process32FirstW(all, &p); more && !found; more = Process32NextW(all, &p)) found = !_wcsicmp(p.szExeFile, L"komorebi.exe");
    CloseHandle(all);
    return found;
}
// Whether komorebic did as it was told, and what it printed.
bool run(const std::wstring& arguments, std::string* printed = nullptr) {
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    HANDLE read = nullptr, write = nullptr;
    if (!CreatePipe(&read, &write, &inherit, 1 << 20)) return false;
    SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW start{sizeof start};
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdOutput = write;
    PROCESS_INFORMATION process{};
    std::wstring line = L"komorebic.exe " + arguments;
    const bool started = CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &start, &process);
    CloseHandle(write);
    DWORD code = 1;
    if (started) {
        // Reads as it goes, or a long answer would fill the pipe
        std::string text;
        const ULONGLONG end = GetTickCount64() + PATIENCE;
        for (bool over = false;;) {
            DWORD ready = 0;
            if (PeekNamedPipe(read, nullptr, 0, nullptr, &ready, nullptr) && ready) {
                const size_t had = text.size();
                text.resize(had + ready);
                DWORD got = 0;
                ReadFile(read, text.data() + had, ready, &got, nullptr);
                text.resize(had + got);
                continue;
            }
            if (over) break;
            if (GetTickCount64() > end) { TerminateProcess(process.hProcess, 1); break; }
            over = WaitForSingleObject(process.hProcess, 10) == WAIT_OBJECT_0;
        }
        GetExitCodeProcess(process.hProcess, &code);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        if (printed) *printed = std::move(text);
    }
    CloseHandle(read);
    return started && code == 0;
}

struct Pipe {
    HANDLE pipe = INVALID_HANDLE_VALUE, event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ~Pipe() {
        if (pipe != INVALID_HANDLE_VALUE) CloseHandle(pipe);
        CloseHandle(event);
    }
    // The error an operation ended with, waiting for it no longer than `most`
    DWORD finish(BOOL begun, OVERLAPPED& operation, DWORD& size, DWORD most) {
        const DWORD error = begun ? ERROR_SUCCESS : GetLastError();
        if (error != ERROR_SUCCESS && error != ERROR_IO_PENDING) return error;
        if (WaitForSingleObject(event, most) != WAIT_OBJECT_0) CancelIoEx(pipe, &operation);
        return GetOverlappedResult(pipe, &operation, &size, TRUE) ? ERROR_SUCCESS : GetLastError();
    }
    bool connect() {
        OVERLAPPED operation{};
        operation.hEvent = event;
        ResetEvent(event);
        DWORD size = 0;
        const DWORD error = finish(ConnectNamedPipe(pipe, &operation), operation, size, 5000);
        return error == ERROR_SUCCESS || error == ERROR_PIPE_CONNECTED;
    }
    bool message(std::string& out) {
        out.clear();
        std::vector<char> part(1 << 19);
        for (;;) {
            OVERLAPPED operation{};
            operation.hEvent = event;
            ResetEvent(event);
            DWORD size = 0;
            const DWORD error = finish(ReadFile(pipe, part.data(), DWORD(part.size()), nullptr, &operation), operation, size, INFINITE);
            if (error != ERROR_SUCCESS && error != ERROR_MORE_DATA) return false;
            out.append(part.data(), size);
            if (error == ERROR_SUCCESS) return true;
        }
    }
};
void listenOnce(unsigned round) {
    std::string text;
    // It takes no subscriptions while paused, and says nothing about it
    if (run(L"state", &text) && (text.find("\"is_paused\": true") != std::string::npos || text.find("\"is_paused\":true") != std::string::npos)) { keep(std::move(text)); return; }
    const std::wstring name = L"yasb-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(round);
    Pipe p;
    p.pipe = CreateNamedPipeW((L"\\\\.\\pipe\\" + name).c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
        PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 1 << 19, 1 << 19, 0, nullptr);
    if (p.pipe == INVALID_HANDLE_VALUE || !run(L"subscribe-pipe " + name) && !run(L"subscribe " + name) || !p.connect()) { keep({}); return; }
    // The next event may be long in coming
    if (run(L"state", &text)) keep(std::move(text));
    while (p.message(text)) if (text.find("\"state\"") != std::string::npos) keep(std::move(text));
    keep({});
}
void watchKomorebi() {
    for (unsigned round = 0;; ++round) {
        if (running()) listenOnce(round); else keep({});
        Sleep(3000);
    }
}
// One at a time, and only the last asked for, so fast scrolling does not pile up processes.
void focus() {
    for (;;) {
        int m, w;
        {
            std::unique_lock guard(lock);
            wake.wait(guard, [] { return monitor >= 0; });
            m = monitor;
            w = workspace;
            monitor = -1;
        }
        run(L"focus-monitor-workspace " + std::to_wstring(m) + L" " + std::to_wstring(w));
    }
}
} // namespace

// Goes up when the state changes. The first call starts listening.
extern "C" unsigned yasb_komorebi_changes() {
    static std::once_flag once;
    std::call_once(once, [] { std::thread(watchKomorebi).detach(); std::thread(focus).detach(); });
    return changes;
}
// JSON: the state, or an event with it in `state`. Empty while Komorebi is not running.
extern "C" unsigned yasb_komorebi(char* out, unsigned cap) {
    const std::lock_guard guard(lock);
    return yasb::give(state.data(), state.size(), out, cap);
}
extern "C" void yasb_komorebi_focus(unsigned m, unsigned w) {
    const std::lock_guard guard(lock);
    monitor = int(m);
    workspace = int(w);
    wake.notify_one();
}
