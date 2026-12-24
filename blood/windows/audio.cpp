// The SDK owns the COM interfaces. Only copied values leave this call.
#define NOMINMAX
#include <windows.h>
#include <mmdeviceapi.h>
#include <propsys.h>
#include <endpointvolume.h>
#include <audiopolicy.h>
#include <wrl/client.h>
#include <cstddef>
#include <cwchar>

extern "C" unsigned yasb_audio_changes();

namespace {
using Microsoft::WRL::ComPtr;
struct Row {
    DWORD pid, level, muted, current;
    wchar_t key[1024], name[256];
};
static_assert(sizeof(Row) == 2576 && offsetof(Row, key) == 16 && offsetof(Row, name) == 2064);

enum Action { Sample, Toggle, Level, Device, AppLevel, AppMute };

struct Apartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
};

struct TaskString {
    LPWSTR text = nullptr;
    ~TaskString() { CoTaskMemFree(text); }
};

void describe(IMMDevice* device, Row& row) {
    constexpr PROPERTYKEY friendly = {{0xa45c254e,0xdf1c,0x4efd,{0x80,0x20,0x67,0xd1,0x46,0xa8,0x50,0xe0}},14};
    ComPtr<IPropertyStore> props;
    PROPVARIANT v{};
    if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props)) &&
        SUCCEEDED(props->GetValue(friendly, &v)) && v.vt == VT_LPWSTR && v.pwszVal)
        wcsncpy_s(row.name, v.pwszVal, _TRUNCATE);
    PropVariantClear(&v);
}

// The same private Windows policy interface used by pycaw. Only call its
// default-device method, and only for an ID observed in the active collection.
struct __declspec(uuid("f8679f50-850a-41cf-9c72-430f290290c8")) Policy : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat() = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR, ERole) = 0;
};
struct __declspec(uuid("870af99c-171d-4f9e-af0d-e63df40c2bc9")) PolicyClient;

void selectDevice(PCWSTR id) {
    ComPtr<Policy> policy;
    if (SUCCEEDED(CoCreateInstance(__uuidof(PolicyClient), nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&policy)))) {
        policy->SetDefaultEndpoint(id, eConsole);
        policy->SetDefaultEndpoint(id, eMultimedia);
    }
}

template<class T>
bool activate(IMMDevice* device, ComPtr<T>& service) {
    return SUCCEEDED(device->Activate(__uuidof(T), CLSCTX_ALL, nullptr,
                                      reinterpret_cast<void**>(service.GetAddressOf())));
}

unsigned sessions(IMMDevice* device, unsigned action, unsigned value, PCWSTR key,
                  Row* rows, unsigned n, unsigned cap) {
    ComPtr<IAudioSessionManager2> manager;
    ComPtr<IAudioSessionEnumerator> list;
    int count = 0;
    if (!activate(device, manager) || FAILED(manager->GetSessionEnumerator(&list)) ||
        FAILED(list->GetCount(&count))) return n;
    for (int i = 0; i < count && n < cap; ++i) {
        ComPtr<IAudioSessionControl> base;
        ComPtr<IAudioSessionControl2> session;
        ComPtr<ISimpleAudioVolume> volume;
        AudioSessionState state;
        TaskString id;
        DWORD pid = 0;
        if (FAILED(list->GetSession(i, &base)) || FAILED(base.As(&session)) ||
            FAILED(base.As(&volume)) || FAILED(session->GetState(&state)) ||
            state == AudioSessionStateExpired || FAILED(session->GetProcessId(&pid)) || !pid ||
            FAILED(session->GetSessionInstanceIdentifier(&id.text)) || !id.text ||
            wcslen(id.text) >= _countof(rows[n].key)) continue;
        if (!wcscmp(id.text, key)) {
            if (action == AppLevel) volume->SetMasterVolume(value / 100.f, nullptr);
            if (action == AppMute) volume->SetMute(value != 0, nullptr);
        }
        float level = 0;
        BOOL muted = FALSE;
        if (FAILED(volume->GetMasterVolume(&level)) || FAILED(volume->GetMute(&muted))) continue;
        auto& row = rows[n++];
        row.pid = pid;
        row.level = static_cast<DWORD>(level * 100 + .5f);
        row.muted = muted;
        wcscpy_s(row.key, id.text);
    }
    return n;
}
} // namespace

// Caller supplies zeroed rows. Row zero holds the default endpoint. Remaining
// rows hold active devices (pid == 0) followed by render sessions.
extern "C" unsigned yasb_audio(unsigned input, unsigned action, unsigned value,
                               PCWSTR target, Row* rows, unsigned cap) {
    if (!rows || !cap || !target || value > 100) return 0;
    // Only the volume, and Windows said nothing changed since. Called from one thread
    static struct { unsigned changes; Row row; } known[2];
    const unsigned changes = yasb_audio_changes();
    auto& last = known[input ? 1 : 0];
    const bool brief = action == Sample && cap == 1;
    if (brief && changes && last.changes == changes) { rows[0] = last.row; return 1; }
    Apartment apartment;
    if (FAILED(apartment.result) && apartment.result != RPC_E_CHANGED_MODE) return 0;
    ComPtr<IMMDeviceEnumerator> api;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&api)))) return 0;
    const auto flow = input ? eCapture : eRender;
    unsigned n = 1;
    if (cap > 1) {
        ComPtr<IMMDeviceCollection> devices;
        UINT count = 0;
        if (SUCCEEDED(api->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &devices)))
            devices->GetCount(&count);
        for (UINT i = 0; i < count && n < cap; ++i) {
            ComPtr<IMMDevice> device;
            TaskString id;
            if (FAILED(devices->Item(i, &device)) || FAILED(device->GetId(&id.text)) ||
                !id.text || wcslen(id.text) >= _countof(rows[n].key)) continue;
            if (action == Device && !wcscmp(target, id.text)) selectDevice(id.text);
            wcscpy_s(rows[n].key, id.text);
            describe(device.Get(), rows[n++]);
        }
    }
    ComPtr<IMMDevice> device;
    if (FAILED(api->GetDefaultAudioEndpoint(flow, eMultimedia, &device))) return n;
    TaskString current;
    if (SUCCEEDED(device->GetId(&current.text)) && current.text)
        for (unsigned i = 1; i < n; ++i) rows[i].current = !wcscmp(current.text, rows[i].key);
    describe(device.Get(), rows[0]);
    ComPtr<IAudioEndpointVolume> endpoint;
    if (activate(device.Get(), endpoint)) {
        BOOL muted = FALSE;
        float level = 0;
        if (action == Toggle && SUCCEEDED(endpoint->GetMute(&muted))) endpoint->SetMute(!muted, nullptr);
        if (action == Level) endpoint->SetMasterVolumeLevelScalar(value / 100.f, nullptr);
        if (SUCCEEDED(endpoint->GetMute(&muted)) && SUCCEEDED(endpoint->GetMasterVolumeLevelScalar(&level))) {
            rows[0].current = 1;
            rows[0].level = static_cast<DWORD>(level * 100 + .5f);
            rows[0].muted = muted;
        }
    }
    if (brief) last = {changes, rows[0]};
    return input || n == cap ? n : sessions(device.Get(), action, value, target, rows, n, cap);
}
