// Icons as PNG files.
#pragma once
#include "common.h"
#include <wincodec.h>
#include <wrl/client.h>
#include <vector>
#pragma comment(lib, "windowscodecs")

namespace yasb {
struct Apartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
};
inline Microsoft::WRL::ComPtr<IWICImagingFactory> images() {
    Microsoft::WRL::ComPtr<IWICImagingFactory> api;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&api));
    return api;
}
// No larger than `size`; empty on failure.
inline std::vector<BYTE> png(IWICImagingFactory* api, IWICBitmap* bitmap, unsigned size) {
    using Microsoft::WRL::ComPtr;
    std::vector<BYTE> out;
    ComPtr<IWICBitmapScaler> scaled;
    ComPtr<IWICBitmapSource> straight;
    ComPtr<IStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    UINT w = 0, h = 0;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(bitmap->GetSize(&w, &h)) || !w || !h || FAILED(api->CreateBitmapScaler(&scaled))) return out;
    w = w < size ? w : size;
    h = h < size ? h : size;
    if (FAILED(scaled->Initialize(bitmap, w, h, WICBitmapInterpolationModeFant)) ||
        FAILED(WICConvertBitmapSource(format, scaled.Get(), &straight)) ||
        FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) ||
        FAILED(api->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) ||
        FAILED(frame->SetSize(w, h)) || FAILED(frame->SetPixelFormat(&format)) ||
        FAILED(frame->WriteSource(straight.Get(), nullptr)) || FAILED(frame->Commit()) || FAILED(encoder->Commit())) return out;
    STATSTG stat{};
    HGLOBAL memory = nullptr;
    if (FAILED(stream->Stat(&stat, STATFLAG_NONAME)) || FAILED(GetHGlobalFromStream(stream.Get(), &memory))) return out;
    if (const auto* bytes = static_cast<BYTE*>(GlobalLock(memory))) {
        out.assign(bytes, bytes + stat.cbSize.QuadPart);
        GlobalUnlock(memory);
    }
    return out;
}
inline std::vector<BYTE> png(HICON icon, unsigned size) {
    Microsoft::WRL::ComPtr<IWICBitmap> bitmap;
    const auto api = images();
    if (!api || FAILED(api->CreateBitmapFromHICON(icon, &bitmap))) return {};
    return png(api.Get(), bitmap.Get(), size);
}
// The shell's bitmaps carry premultiplied alpha.
inline std::vector<BYTE> png(HBITMAP picture, unsigned size) {
    Microsoft::WRL::ComPtr<IWICBitmap> bitmap;
    const auto api = images();
    if (!api || FAILED(api->CreateBitmapFromHBITMAP(picture, nullptr, WICBitmapUsePremultipliedAlpha, &bitmap))) return {};
    return png(api.Get(), bitmap.Get(), size);
}
} // namespace yasb
