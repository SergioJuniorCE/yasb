// The account, power commands, window icons and the encrypted GitHub sign-in.
#include "image.h"
#define SECURITY_WIN32
#include <security.h>
#include <dpapi.h>
#include <powrprof.h>
#include <sddl.h>
#include <shellapi.h>
#pragma comment(lib, "secur32")
#pragma comment(lib, "crypt32")

namespace {
std::wstring accountName(EXTENDED_NAME_FORMAT format) {
    wchar_t name[512];
    ULONG size = _countof(name);
    return GetUserNameExW(format, name, &size) ? name : L"";
}
std::wstring sid() {
    HANDLE token;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
    alignas(TOKEN_USER) BYTE data[256];
    DWORD size = 0;
    std::wstring out;
    LPWSTR text = nullptr;
    if (GetTokenInformation(token, TokenUser, data, sizeof data, &size) &&
        ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(data)->User.Sid, &text)) {
        out = text;
        LocalFree(text);
    }
    CloseHandle(token);
    return out;
}
// Also true for an administrator whose token UAC has filtered.
bool administrator() {
    BYTE admins[SECURITY_MAX_SID_SIZE];
    DWORD size = sizeof admins;
    HANDLE token;
    if (!CreateWellKnownSid(WinBuiltinAdministratorsSid, nullptr, admins, &size) ||
        !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    DWORD bytes = 0;
    GetTokenInformation(token, TokenGroups, nullptr, 0, &bytes);
    std::vector<BYTE> data(bytes);
    bool found = false;
    if (bytes && GetTokenInformation(token, TokenGroups, data.data(), bytes, &bytes)) {
        const auto* groups = reinterpret_cast<TOKEN_GROUPS*>(data.data());
        for (DWORD i = 0; i < groups->GroupCount; ++i) found |= EqualSid(groups->Groups[i].Sid, admins) != 0;
    }
    CloseHandle(token);
    return found;
}
std::wstring picture() {
    const std::wstring path = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AccountPicture\\Users\\" + sid();
    for (const wchar_t* name : {L"Image1080", L"Image448", L"Image240", L"Image208", L"Image192", L"Image96"}) {
        wchar_t file[MAX_PATH];
        DWORD size = sizeof file;
        if (!RegGetValueW(HKEY_LOCAL_MACHINE, path.c_str(), name, RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, file, &size) &&
            GetFileAttributesW(file) != INVALID_FILE_ATTRIBUTES) return file;
    }
    wchar_t fallback[MAX_PATH];
    ExpandEnvironmentStringsW(L"%ProgramData%\\Microsoft\\User Account Pictures\\user-192.png", fallback, MAX_PATH);
    return GetFileAttributesW(fallback) != INVALID_FILE_ATTRIBUTES ? fallback : L"";
}

bool shutdown(const wchar_t* args) {
    wchar_t exe[MAX_PATH];
    GetSystemDirectoryW(exe, MAX_PATH);
    const std::wstring path = std::wstring(exe) + L"\\shutdown.exe";
    std::wstring line = L"\"" + path + L"\" " + args;
    STARTUPINFOW start{sizeof start};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(path.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &start, &process)) return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}
bool sleep() {
    HANDLE token;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &token)) return false;
    TOKEN_PRIVILEGES privilege{1};
    privilege.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    if (LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &privilege.Privileges[0].Luid))
        AdjustTokenPrivileges(token, FALSE, &privilege, 0, nullptr, nullptr);
    CloseHandle(token);
    return SetSuspendState(FALSE, TRUE, FALSE);
}

} // namespace

extern "C" unsigned yasb_user(char* out, unsigned cap) {
    std::wstring name = accountName(NameDisplay), email = accountName(NameUserPrincipal);
    if (name.empty()) {
        wchar_t login[257];
        DWORD size = _countof(login);
        if (GetUserNameW(login, &size)) name = login;
    }
    HKEY key;
    if (email.empty() && !RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\IdentityCRL\\UserExtendedProperties", 0, KEY_READ, &key)) {
        wchar_t found[256];
        DWORD size = _countof(found);
        if (!RegEnumKeyExW(key, 0, found, &size, nullptr, nullptr, nullptr, nullptr)) email = found;
        RegCloseKey(key);
    }
    yasb::Records row;
    row.add(name).add(email).add(administrator()).add(picture()).end();
    return yasb::give(row.text.data(), row.text.size(), out, cap);
}

// The order is that of `power_action` in Blood.
// Starting with Windows, by the Run key YASB 3 uses. 0 asks, 1 turns it on with these arguments, 2 turns it off.
// The answer: 0 off, 1 on, 2 another program has the entry, 3 Windows refused.
extern "C" unsigned yasb_autostart(unsigned what, PCWSTR args) {
    constexpr auto run = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
    // Task Manager keeps here what the user turned off, with an odd first byte
    constexpr auto approved = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
    constexpr auto name = L"YASB";
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!n || n == MAX_PATH) return 3;
    // yasbc.exe is beside it
    std::wstring exe(path, n);
    exe = exe.substr(0, exe.find_last_of(L'\\') + 1) + L"BloodSB.exe";
    const std::wstring own = L'"' + exe + L'"';
    if (what == 1) {
        if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) return 3;
        const std::wstring line = *args ? own + L' ' + args : own;
        if (RegSetKeyValueW(HKEY_CURRENT_USER, run, name, REG_SZ, line.c_str(), DWORD((line.size() + 1) * sizeof(wchar_t)))) return 3;
        RegDeleteKeyValueW(HKEY_CURRENT_USER, approved, name);
        return 1;
    }
    wchar_t line[2048];
    DWORD size = sizeof line;
    if (RegGetValueW(HKEY_CURRENT_USER, run, name, RRF_RT_REG_SZ, nullptr, line, &size)) return 0;
    if (_wcsnicmp(line, own.c_str(), own.size()) && _wcsicmp(line, exe.c_str())) return 2;
    if (what == 2) return RegDeleteKeyValueW(HKEY_CURRENT_USER, run, name) ? 3 : 0;
    BYTE state[12]{};
    size = sizeof state;
    if (!RegGetValueW(HKEY_CURRENT_USER, approved, name, RRF_RT_REG_BINARY, nullptr, state, &size) && state[0] & 1) return 0;
    return 1;
}
extern "C" unsigned yasb_power(unsigned action) {
    switch (action) {
    case 1: return LockWorkStation() != 0;
    case 2: return shutdown(L"/l");
    case 3: return sleep();
    case 4: return shutdown(L"/h");
    case 5: return shutdown(L"/r /t 0");
    case 6: return shutdown(L"/s /hybrid /t 0");
    case 7: return shutdown(L"/r /f /t 0");
    case 8: return shutdown(L"/s /f /t 0");
    }
    return 0;
}

// The window's own icon, or its program's, as a PNG no larger than `size`.
extern "C" unsigned yasb_icon(unsigned long long window, PCWSTR path, unsigned size, BYTE* out, unsigned cap) {
    yasb::Apartment apartment;
    const HWND hwnd = reinterpret_cast<HWND>(window);
    DWORD_PTR icon = 0;
    if (hwnd) {
        for (WPARAM kind : {ICON_BIG, ICON_SMALL2})
            if (!icon) SendMessageTimeoutW(hwnd, WM_GETICON, kind, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 50, &icon);
        if (!icon) icon = GetClassLongPtrW(hwnd, GCLP_HICON);
    }
    std::vector<BYTE> image;
    if (icon) image = yasb::png(reinterpret_cast<HICON>(icon), size);
    if (image.empty() && path && *path) {
        SHFILEINFOW info{};
        if (SHGetFileInfoW(path, 0, &info, sizeof info, SHGFI_ICON | SHGFI_LARGEICON) && info.hIcon) {
            image = yasb::png(info.hIcon, size);
            DestroyIcon(info.hIcon);
        }
    }
    return yasb::give(image.data(), image.size(), out, cap);
}

// DPAPI: only this Windows user can read the result back.
extern "C" unsigned yasb_secret(unsigned open, BYTE* in, unsigned size, BYTE* out, unsigned cap) {
    static BYTE label[] = "yasb.blood.github.v1";
    DATA_BLOB from{size, in}, salt{sizeof label - 1, label}, to{};
    const BOOL ok = open ? CryptUnprotectData(&from, nullptr, &salt, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &to)
                         : CryptProtectData(&from, nullptr, &salt, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &to);
    if (!ok) return 0;
    const unsigned written = yasb::give(to.pbData, to.cbData, out, cap);
    SecureZeroMemory(to.pbData, to.cbData);
    LocalFree(to.pbData);
    return written;
}
