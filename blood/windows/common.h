// Text for Blood: UTF-8 fields that end in \x1f, in records that end in \x1e.
#pragma once
#define NOMINMAX
#include <windows.h>
#include <atomic>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>

namespace yasb {
inline std::string utf8(std::wstring_view text) {
    if (text.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}
struct Records {
    std::string text;
    Records& add(std::wstring_view value) {
        std::string part = utf8(value);
        for (char& c : part) if (static_cast<unsigned char>(c) < 32) c = ' ';
        text += part + '\x1f';
        return *this;
    }
    template<class N, class = std::enable_if_t<std::is_arithmetic_v<N>>>
    Records& add(N n) { text += std::to_string(n) + '\x1f'; return *this; }
    void end() { text += '\x1e'; }
};
// The size written, or 0 when it does not fit.
inline unsigned give(const void* data, size_t size, void* out, unsigned cap) {
    if (!out || size > cap) return 0;
    std::memcpy(out, data, size);
    return unsigned(size);
}
// The thread the bar runs on, once it wants to be woken.
inline std::atomic<DWORD>& sleeper() { static std::atomic<DWORD> id = 0; return id; }
// Whether it was woken since it last asked.
inline std::atomic<bool>& called() { static std::atomic<bool> yes = false; return yes; }
// Ends the bar's rest: there is something new for it.
inline void wake() {
    called() = true;
    static const UINT message = RegisterWindowMessageW(L"BloodQtWake");
    if (const DWORD id = sleeper()) PostThreadMessageW(id, message, 0, 0);
}
inline std::wstring basename(const std::wstring& path) { return path.substr(path.find_last_of(L"\\/") + 1); }
inline std::wstring processPath(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    wchar_t path[1024];
    DWORD size = _countof(path);
    const bool ok = QueryFullProcessImageNameW(process, 0, path, &size);
    CloseHandle(process);
    return ok ? std::wstring(path, size) : std::wstring();
}
} // namespace yasb
