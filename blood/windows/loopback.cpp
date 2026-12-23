// The sound an output device plays, for the visualizer. A thread for each device keeps the newest samples.
#include "worker.h"
#include <audioclient.h>
#include <mmdeviceapi.h>
// After it, as it needs its macros
#include <functiondiscoverykeys_devpkey.h>
#include <algorithm>
#include <cmath>
#include <memory>

namespace {
constexpr size_t Kept = 512;
// About -100 dB, under anything that would move a bar
constexpr float Silence = 1e-5f;
struct Format { int channels = 0, stride = 0, rate = 0; bool real = false; int size = 0; };

struct Listener {
    std::wstring wanted;
    HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr), sound = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::mutex lock;
    float samples[Kept][2]{};
    size_t next = 0;
    bool active = false;
    int rate = 48000;
    unsigned count = 0;
    ~Listener() { CloseHandle(stop); CloseHandle(sound); }

    void quiet() {
        const std::lock_guard guard(lock);
        active = false;
        std::fill(&samples[0][0], &samples[0][0] + 2 * Kept, 0.f);
    }
    bool stopped(DWORD wait) { return WaitForSingleObject(stop, wait) == WAIT_OBJECT_0; }
};
std::mutex lock;
std::shared_ptr<Listener> listeners[8];

std::wstring idOf(IMMDevice* device) {
    LPWSTR id = nullptr;
    if (!device || FAILED(device->GetId(&id))) return {};
    std::wstring out = id;
    CoTaskMemFree(id);
    return out;
}
winrt::com_ptr<IMMDevice> pick(IMMDeviceEnumerator* all, const std::wstring& name) {
    if (!name.empty()) {
        winrt::com_ptr<IMMDeviceCollection> devices;
        UINT count = 0;
        if (SUCCEEDED(all->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, devices.put()))) devices->GetCount(&count);
        for (UINT i = 0; i < count; ++i) {
            winrt::com_ptr<IMMDevice> device;
            winrt::com_ptr<IPropertyStore> store;
            if (FAILED(devices->Item(i, device.put())) || FAILED(device->OpenPropertyStore(STGM_READ, store.put()))) continue;
            PROPVARIANT value;
            PropVariantInit(&value);
            const bool same = SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &value)) && value.vt == VT_LPWSTR && name == value.pwszVal;
            PropVariantClear(&value);
            if (same) return device;
        }
    }
    // The default stands in for a device that is not there
    winrt::com_ptr<IMMDevice> device;
    all->GetDefaultAudioEndpoint(eRender, eMultimedia, device.put());
    return device;
}
Format describe(const WAVEFORMATEX* f) {
    Format out{f->nChannels, f->nBlockAlign, int(f->nSamplesPerSec)};
    if (!out.channels || !out.stride) return {};
    out.size = out.stride / out.channels;
    WORD tag = f->wFormatTag;
    // The subformat starts with the plain tag
    if (tag == WAVE_FORMAT_EXTENSIBLE && f->cbSize >= 22) tag = WORD(reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(f)->SubFormat.Data1);
    out.real = tag == WAVE_FORMAT_IEEE_FLOAT;
    const bool known = out.real ? out.size == 4 : tag == WAVE_FORMAT_PCM && out.size >= 2 && out.size <= 4;
    return known ? out : Format{};
}
float sample(const BYTE* at, const Format& f) {
    if (f.real) { float v; std::memcpy(&v, at, 4); return std::isfinite(v) ? v : 0; }
    int v = 0;
    std::memcpy(reinterpret_cast<BYTE*>(&v) + 4 - f.size, at, size_t(f.size));
    return float(v / 2147483648.0);
}

// Listens to one device until it goes, another becomes the default, or the bar asks to stop.
bool follow(Listener& to, IMMDeviceEnumerator* all) {
    const auto device = pick(all, to.wanted);
    const std::wstring id = idOf(device.get());
    winrt::com_ptr<IAudioClient> client;
    if (!device || FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, client.put_void()))) return false;
    WAVEFORMATEX* wave = nullptr;
    if (FAILED(client->GetMixFormat(&wave))) return false;
    const Format format = describe(wave);
    const HRESULT ready = format.size ? client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK, 1'000'000, 0, wave, nullptr) : E_FAIL;
    CoTaskMemFree(wave);
    winrt::com_ptr<IAudioCaptureClient> capture;
    if (FAILED(ready) || FAILED(client->SetEventHandle(to.sound)) || FAILED(client->GetService(__uuidof(IAudioCaptureClient), capture.put_void())) || FAILED(client->Start())) return false;
    REFERENCE_TIME period = 100'000;
    client->GetDevicePeriod(&period, nullptr);
    const ULONGLONG patience = std::max<ULONGLONG>(160, ULONGLONG(period) * 4 / 10'000 + 1);
    {
        const std::lock_guard guard(to.lock);
        to.rate = format.rate;
    }
    ULONGLONG heard = GetTickCount64(), looked = heard;
    const HANDLE events[] = {to.stop, to.sound};
    bool ok = true;
    while (ok) {
        const DWORD what = WaitForMultipleObjects(2, events, FALSE, DWORD(patience));
        if (what == WAIT_OBJECT_0) break;
        const ULONGLONG now = GetTickCount64();
        UINT32 size = 0;
        while (ok && SUCCEEDED(capture->GetNextPacketSize(&size)) && size) {
            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) { ok = false; break; }
            if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT) && data) {
                const std::lock_guard guard(to.lock);
                float loud = 0;
                for (UINT32 i = 0; i < frames; ++i) {
                    const BYTE* at = data + size_t(i) * size_t(format.stride);
                    const float left = sample(at, format), right = format.channels > 1 ? sample(at + format.size, format) : left;
                    to.samples[to.next][0] = left;
                    to.samples[to.next][1] = right;
                    to.next = (to.next + 1) % Kept;
                    loud = std::max({loud, std::abs(left), std::abs(right)});
                }
                if (loud > Silence) { heard = now; to.active = true; }
                to.count += frames;
            }
            capture->ReleaseBuffer(frames);
        }
        if (now - heard >= patience) to.quiet();
        if (now - looked >= 1000) {
            looked = now;
            UINT32 waiting = 0;
            ok = SUCCEEDED(client->GetCurrentPadding(&waiting)) && idOf(pick(all, to.wanted).get()) == id;
        }
    }
    client->Stop();
    return true;
}
} // namespace

extern "C" {
void yasb_loopback_close(unsigned slot) {
    if (slot >= std::size(listeners)) return;
    const std::lock_guard guard(lock);
    if (listeners[slot]) SetEvent(listeners[slot]->stop);
    listeners[slot].reset();
}
// "" for the default device, also when that changes.
void yasb_loopback_open(unsigned slot, PCWSTR device) {
    if (slot >= std::size(listeners)) return;
    yasb_loopback_close(slot);
    auto listener = std::make_shared<Listener>();
    listener->wanted = device;
    {
        const std::lock_guard guard(lock);
        listeners[slot] = listener;
    }
    yasb::aside([listener] {
        const auto all = winrt::create_instance<IMMDeviceEnumerator>(__uuidof(MMDeviceEnumerator));
        DWORD pause = 500;
        while (!listener->stopped(0)) {
            const bool worked = follow(*listener, all.get());
            listener->quiet();
            if (worked) pause = 500;
            if (listener->stopped(worked ? 100 : pause)) break;
            pause = std::min<DWORD>(pause * 2, 8000);
        }
    });
}
// Whether it plays, its rate, how many samples came, and then the newest 512 of both channels.
void yasb_loopback(unsigned slot, int* out, unsigned cap) {
    if (slot >= std::size(listeners) || cap < 3 + 2 * Kept) return;
    std::shared_ptr<Listener> from;
    {
        const std::lock_guard guard(lock);
        from = listeners[slot];
    }
    if (!from) return;
    const std::lock_guard guard(from->lock);
    out[0] = from->active;
    out[1] = from->rate;
    out[2] = int(from->count & 0x7fffffff);
    for (size_t i = 0; i < Kept; ++i)
        for (size_t side = 0; side < 2; ++side)
            out[3 + 2 * i + side] = int(std::clamp(from->samples[(from->next + i) % Kept][side], -1.f, 0.9999999f) * 2147483648.0);
}
}
