// One thread per server check, so a slow server delays neither the bar nor the others.
#include "common.h"
#include <winhttp.h>
#include <wincrypt.h>
#include <algorithm>
#include <mutex>
#include <thread>
#pragma comment(lib, "winhttp")
#pragma comment(lib, "crypt32")

namespace {
struct Handle {
    HINTERNET h;
    ~Handle() { if (h) WinHttpCloseHandle(h); }
    operator HINTERNET() const { return h; }
};
struct State { std::mutex lock; std::string text; unsigned running = 0; };
State& state() { static auto* s = new State; return *s; }
constexpr long long UNKNOWN = -100000;

void check(const std::wstring& url, bool verify, bool certificates, unsigned timeout, long long& code, long long& ms, long long& days) {
    URL_COMPONENTS parts{sizeof parts};
    wchar_t host[256];
    parts.lpszHostName = host;
    parts.dwHostNameLength = _countof(host);
    parts.dwUrlPathLength = parts.dwExtraInfoLength = DWORD(-1);
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts)) return;
    const bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    std::wstring path(parts.lpszUrlPath ? parts.lpszUrlPath : L"", parts.lpszUrlPath ? parts.dwUrlPathLength : 0);
    if (parts.lpszExtraInfo) path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    path.resize(std::min(path.size(), path.find(L'#')));
    Handle session{WinHttpOpen(L"YASB Server Monitor", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
    if (!session) return;
    const int limit = int(timeout) * 1000;
    WinHttpSetTimeouts(session, limit, limit, limit, limit);
    Handle connection{WinHttpConnect(session, host, parts.nPort, 0)};
    if (!connection) return;
    Handle request{WinHttpOpenRequest(connection, L"GET", path.empty() ? L"/" : path.c_str(), nullptr, nullptr, nullptr, secure ? WINHTTP_FLAG_SECURE : 0)};
    if (!request) return;
    if (!verify) {
        DWORD flags = SECURITY_FLAG_IGNORE_UNKNOWN_CA | SECURITY_FLAG_IGNORE_CERT_CN_INVALID |
                      SECURITY_FLAG_IGNORE_CERT_DATE_INVALID | SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE;
        WinHttpSetOption(request, WINHTTP_OPTION_SECURITY_FLAGS, &flags, sizeof flags);
    }
    const ULONGLONG start = GetTickCount64();
    DWORD status = 0, size = sizeof status;
    if (!WinHttpSendRequest(request, nullptr, 0, nullptr, 0, 0, 0) || !WinHttpReceiveResponse(request, nullptr) ||
        !WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &size, nullptr)) return;
    code = status;
    ms = GetTickCount64() - start;
    PCCERT_CONTEXT certificate = nullptr;
    size = sizeof certificate;
    if (certificates && WinHttpQueryOption(request, WINHTTP_OPTION_SERVER_CERT_CONTEXT, &certificate, &size) && certificate) {
        FILETIME now;
        GetSystemTimeAsFileTime(&now);
        const auto ticks = [](FILETIME t) { return (long long)(ULARGE_INTEGER{{t.dwLowDateTime, t.dwHighDateTime}}.QuadPart); };
        const long long left = ticks(certificate->pCertInfo->NotAfter) - ticks(now), day = 864000000000;
        days = left / day - (left % day < 0);
        CertFreeCertificateContext(certificate);
    }
}
} // namespace

extern "C" unsigned yasb_server_check(unsigned id, PCWSTR url, unsigned verify, unsigned certificates, unsigned timeout) {
    auto& s = state();
    {
        std::lock_guard hold(s.lock);
        if (s.running >= 64) return 0;
        ++s.running;
    }
    std::thread([id, address = std::wstring(url), verify, certificates, timeout] {
        long long code = 0, ms = 0, days = UNKNOWN;
        check(address, verify != 0, certificates != 0, timeout, code, ms, days);
        yasb::Records row;
        row.add(id).add(code).add(ms).add(days == UNKNOWN ? 0 : 1).add(days).end();
        auto& s = state();
        std::lock_guard hold(s.lock);
        s.text += row.text;
        --s.running;
    }).detach();
    return 1;
}

// What finished since the last call.
extern "C" unsigned yasb_server_results(char* out, unsigned cap) {
    auto& s = state();
    std::lock_guard hold(s.lock);
    const unsigned n = yasb::give(s.text.data(), s.text.size(), out, cap);
    if (n) s.text.clear();
    return n;
}
