// The account, power commands, window icons and the encrypted GitHub sign-in.
#include "common.h"
#define SECURITY_WIN32
#include <security.h>
#include <dpapi.h>
#include <powrprof.h>
#include <sddl.h>
#include <shellapi.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <vector>
#pragma comment(lib, "secur32")
#pragma comment(lib, "crypt32")
#pragma comment(lib, "windowscodecs")

namespace {
using Microsoft::WRL::ComPtr;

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

std::vector<BYTE> png(HICON icon, unsigned size) {
    std::vector<BYTE> out;
    ComPtr<IWICImagingFactory> api;
    ComPtr<IWICBitmap> bitmap;
    ComPtr<IWICBitmapScaler> scaled;
    ComPtr<IStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    UINT w = 0, h = 0;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&api))) ||
        FAILED(api->CreateBitmapFromHICON(icon, &bitmap)) || FAILED(bitmap->GetSize(&w, &h)) || !w || !h ||
        FAILED(api->CreateBitmapScaler(&scaled))) return out;
    w = w < size ? w : size;
    h = h < size ? h : size;
    if (FAILED(scaled->Initialize(bitmap.Get(), w, h, WICBitmapInterpolationModeFant)) ||
        FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) ||
        FAILED(api->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) ||
        FAILED(frame->SetSize(w, h)) || FAILED(frame->SetPixelFormat(&format)) ||
        FAILED(frame->WriteSource(scaled.Get(), nullptr)) || FAILED(frame->Commit()) || FAILED(encoder->Commit())) return out;
    STATSTG stat{};
    HGLOBAL memory = nullptr;
    if (FAILED(stream->Stat(&stat, STATFLAG_NONAME)) || FAILED(GetHGlobalFromStream(stream.Get(), &memory))) return out;
    if (const auto* bytes = static_cast<BYTE*>(GlobalLock(memory))) {
        out.assign(bytes, bytes + stat.cbSize.QuadPart);
        GlobalUnlock(memory);
    }
    return out;
}
struct Apartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
};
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
    Apartment apartment;
    const HWND hwnd = reinterpret_cast<HWND>(window);
    DWORD_PTR icon = 0;
    if (hwnd) {
        for (WPARAM kind : {ICON_BIG, ICON_SMALL2})
            if (!icon) SendMessageTimeoutW(hwnd, WM_GETICON, kind, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 50, &icon);
        if (!icon) icon = GetClassLongPtrW(hwnd, GCLP_HICON);
    }
    std::vector<BYTE> image;
    if (icon) image = png(reinterpret_cast<HICON>(icon), size);
    if (image.empty() && path && *path) {
        SHFILEINFOW info{};
        if (SHGetFileInfoW(path, 0, &info, sizeof info, SHGFI_ICON | SHGFI_LARGEICON) && info.hIcon) {
            image = png(info.hIcon, size);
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
