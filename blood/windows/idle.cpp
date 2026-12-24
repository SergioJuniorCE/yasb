// What lets the bar rest: Windows tells of changes here, so nothing has to be read again to find out.
#include "common.h"
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {
using Microsoft::WRL::ComPtr;
std::atomic<unsigned> surroundings = 1, sound = 1;
std::atomic<bool> hearing = false;
const HANDLE devicesChanged = CreateEventW(nullptr, FALSE, FALSE, nullptr);

void soundChanged() { ++sound; yasb::wake(); }

// These two live as long as the program, so they count no references.
struct Volume final : IAudioEndpointVolumeCallback {
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (id != __uuidof(IUnknown) && id != __uuidof(IAudioEndpointVolumeCallback)) { *out = nullptr; return E_NOINTERFACE; }
        *out = this;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA) override { soundChanged(); return S_OK; }
};
struct Devices final : IMMNotificationClient {
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (id != __uuidof(IUnknown) && id != __uuidof(IMMNotificationClient)) { *out = nullptr; return E_NOINTERFACE; }
        *out = this;
        return S_OK;
    }
    // The volume must not be asked for in here, so the watcher does it
    HRESULT changed() { SetEvent(devicesChanged); return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return changed(); }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return changed(); }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return changed(); }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow, ERole, LPCWSTR) override { return changed(); }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY key) override {
        // Only a new name matters here; others change all the time
        static constexpr GUID name = {0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}};
        return IsEqualGUID(key.fmtid, name) ? changed() : S_OK;
    }
};

// Follows the volume of the default output and input.
void hear() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
    static Volume volume;
    static Devices devices;
    ComPtr<IMMDeviceEnumerator> api;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&api))) ||
        FAILED(api->RegisterEndpointNotificationCallback(&devices))) return;
    ComPtr<IAudioEndpointVolume> followed[2];
    for (;;) {
        bool whole = true;
        for (const EDataFlow flow : {eRender, eCapture}) {
            auto& f = followed[flow];
            if (f) f->UnregisterControlChangeNotify(&volume);
            f.Reset();
            ComPtr<IMMDevice> device;
            const HRESULT found = api->GetDefaultAudioEndpoint(flow, eMultimedia, &device);
            if (found == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) continue;
            if (FAILED(found) || FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(f.GetAddressOf()))) ||
                FAILED(f->RegisterControlChangeNotify(&volume))) { f.Reset(); whole = false; }
        }
        hearing = whole;
        soundChanged();
        // Without the callbacks the bar asks by itself until they work
        WaitForSingleObject(devicesChanged, whole ? INFINITE : 10000);
        // Several of these come together
        Sleep(50);
        ResetEvent(devicesChanged);
    }
}

LRESULT CALLBACK surroundingsProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_DISPLAYCHANGE || message == WM_SETTINGCHANGE || message == WM_DEVICECHANGE) { ++surroundings; yasb::wake(); }
    return DefWindowProcW(hwnd, message, w, l);
}
// The config folder, Windows' colours and the monitors.
void watchSurroundings(std::wstring home) {
    WNDCLASSW type{};
    type.lpfnWndProc = surroundingsProc;
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = L"YasbSurroundings";
    RegisterClassW(&type);
    // Never shown. A message-only window would not be told
    CreateWindowExW(WS_EX_TOOLWINDOW, type.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, type.hInstance, nullptr);
    std::vector<HANDLE> events;
    std::vector<HKEY> keys;
    for (const PCWSTR path : {L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"Software\\Microsoft\\Windows\\DWM"}) {
        HKEY key;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, path, 0, KEY_NOTIFY, &key)) continue;
        const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (RegNotifyChangeKeyValue(key, FALSE, REG_NOTIFY_CHANGE_LAST_SET, event, TRUE)) { CloseHandle(event); RegCloseKey(key); continue; }
        keys.push_back(key);
        events.push_back(event);
    }
    const HANDLE folder = FindFirstChangeNotificationW(home.c_str(), TRUE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE);
    if (folder != INVALID_HANDLE_VALUE) events.push_back(folder);
    for (;;) {
        const DWORD which = MsgWaitForMultipleObjects(DWORD(events.size()), events.data(), FALSE, INFINITE, QS_ALLINPUT);
        if (which == WAIT_FAILED) return;
        if (which < events.size()) {
            const bool ok = which < keys.size() ? !RegNotifyChangeKeyValue(keys[which], FALSE, REG_NOTIFY_CHANGE_LAST_SET, events[which], TRUE)
                                                : FindNextChangeNotification(events[which]) != 0;
            ++surroundings;
            yasb::wake();
            // A handle that stays signalled must not keep this running
            if (!ok) Sleep(5000);
        }
        for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&m);
    }
}
} // namespace

// Goes up when the config folder, Windows' colours or the monitors may have changed. The first call starts watching,
// and its thread is the one that is woken from then on.
extern "C" unsigned yasb_surroundings(PCWSTR home) {
    static std::once_flag once;
    std::call_once(once, [&] {
        yasb::sleeper() = GetCurrentThreadId();
        std::thread(watchSurroundings, std::wstring(home)).detach();
    });
    return surroundings;
}
// Whether another thread ended the bar's rest since the last call, and not a timer.
extern "C" unsigned yasb_woken() { return yasb::called().exchange(false); }
// Goes up when a device or its volume changed; 0 while Windows doesn't tell.
extern "C" unsigned yasb_audio_changes() {
    static std::once_flag once;
    std::call_once(once, [] { std::thread(hear).detach(); });
    return hearing ? sound.load() : 0;
}
// Memory that is not in use may go to other programs. What is used again comes back by itself.
extern "C" void yasb_page_out() { SetProcessWorkingSetSizeEx(GetCurrentProcess(), SIZE_T(-1), SIZE_T(-1), 0); }
