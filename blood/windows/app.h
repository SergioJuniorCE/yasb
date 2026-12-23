// Which app a window belongs to.
#pragma once
#include "common.h"
#include <appmodel.h>
#include <propkey.h>
#include <propsys.h>
#include <shellapi.h>
#include <wrl/client.h>
#pragma comment(lib, "propsys")

namespace yasb {
inline DWORD processOf(HWND hwnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    return pid;
}

inline std::wstring aumidOf(HWND hwnd) {
    std::wstring id;
    Microsoft::WRL::ComPtr<IPropertyStore> store;
    PROPVARIANT value{};
    if (SUCCEEDED(SHGetPropertyStoreForWindow(hwnd, IID_PPV_ARGS(&store))) &&
        SUCCEEDED(store->GetValue(PKEY_AppUserModel_ID, &value)) && value.vt == VT_LPWSTR && value.pwszVal) id = value.pwszVal;
    PropVariantClear(&value);
    if (!id.empty()) return id;
    if (const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processOf(hwnd))) {
        wchar_t text[256];
        UINT32 size = _countof(text);
        if (GetApplicationUserModelId(process, &size, text) == ERROR_SUCCESS) id = text;
        CloseHandle(process);
    }
    return id;
}
} // namespace yasb
