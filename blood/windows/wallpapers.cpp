// The wallpapers in people's folders, small pictures of them, and setting one, after a transition drawn between the
// wallpaper and the desktop's icons.
#include "worker.h"
#include "transitions.h"
#include "wallpaper_layout.h"
#include <d2d1_1.h>
#include <d3d11.h>
#include <dispatcherqueue.h>
#include <dxgi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <windows.ui.composition.interop.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Composition.Desktop.h>
#include <atomic>
#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <set>
#pragma comment(lib, "coremessaging")
#pragma comment(lib, "d2d1")
#pragma comment(lib, "d3d11")
#pragma comment(lib, "dxguid")
#pragma comment(lib, "runtimeobject")
#pragma comment(lib, "shlwapi")
#pragma comment(lib, "windowscodecs")

namespace {
using winrt::check_hresult;
using winrt::com_ptr;
using wallpaper::Area;
namespace fs = std::filesystem;

std::mutex lock;
std::string found, current, made;
std::wstring setPath;
unsigned scans = 0, sets = 0, screens = 0;
std::atomic<int> scanning{0};
std::atomic<bool> playing{false};

struct Allocated {
    LPWSTR text = nullptr;
    ~Allocated() { CoTaskMemFree(text); }
    std::wstring str() const { return text ? text : L""; }
};
com_ptr<IDesktopWallpaper> desktop() { return winrt::create_instance<IDesktopWallpaper>(__uuidof(DesktopWallpaper), CLSCTX_ALL); }
struct Screen { std::wstring id, path; RECT rect; };
// In Windows' own order, without those that are not attached.
std::vector<Screen> attached(IDesktopWallpaper* from) {
    std::vector<Screen> out;
    UINT count = 0;
    from->GetMonitorDevicePathCount(&count);
    for (UINT i = 0; i < count; ++i) {
        Allocated id, path;
        Screen screen{};
        if (FAILED(from->GetMonitorDevicePathAt(i, &id.text)) || from->GetMonitorRECT(id.text, &screen.rect) != S_OK) continue;
        from->GetWallpaper(id.text, &path.text);
        screen.id = id.str();
        screen.path = path.str();
        out.push_back(screen);
    }
    return out;
}
void lookAtScreens() {
    const auto from = desktop();
    const auto all = attached(from.get());
    yasb::Records r;
    for (const Screen& s : all) r.add(reinterpret_cast<unsigned long long>(MonitorFromRect(&s.rect, MONITOR_DEFAULTTONEAREST))).add(s.path).end();
    const std::lock_guard guard(lock);
    current = r.text;
    screens = unsigned(all.size());
}

DWORD setting(PCWSTR key, PCWSTR name) {
    DWORD value = 0, size = sizeof value;
    return RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS ? value : 0;
}
std::wstring words(PCWSTR key, PCWSTR name) {
    wchar_t value[256];
    DWORD size = sizeof value;
    return RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_SZ, nullptr, value, &size) == ERROR_SUCCESS ? value : L"";
}
std::set<std::wstring> types() {
    std::set<std::wstring> out{L".png", L".jpg", L".jpeg", L".gif", L".bmp", L".tif", L".tiff"};
    constexpr PCWSTR Key = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    wchar_t text[32]{};
    DWORD size = sizeof text, update = 0, four = sizeof update;
    RegGetValueW(HKEY_LOCAL_MACHINE, Key, L"CurrentBuildNumber", RRF_RT_REG_SZ, nullptr, text, &size);
    RegGetValueW(HKEY_LOCAL_MACHINE, Key, L"UBR", RRF_RT_REG_DWORD, nullptr, &update, &four);
    const int build = _wtoi(text);
    // Since these, Windows takes WebP
    if ((build >= 26220 && update >= 7653) || (build >= 26100 && update >= 8037)) out.insert(L".webp");
    return out;
}
std::wstring lower(std::wstring text) { CharLowerBuffW(text.data(), DWORD(text.size())); return text; }

void scan(const std::wstring& folders) {
    std::vector<std::wstring> files;
    const auto known = types();
    size_t start = 0;
    while (start <= folders.size()) {
        const size_t end = std::min(folders.find(L'\n', start), folders.size());
        std::wstring folder = folders.substr(start, end - start);
        start = end + 1;
        if (folder.empty()) {
            if (!folders.empty()) continue;
            Allocated pictures;
            if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, 0, nullptr, &pictures.text))) folder = pictures.str();
        }
        std::error_code failed;
        fs::recursive_directory_iterator at(folder, fs::directory_options::skip_permission_denied, failed), last;
        while (!failed && at != last && files.size() < 20'000) {
            std::error_code ignored;
            if (known.count(lower(at->path().extension().wstring())) && at->is_regular_file(ignored)) files.push_back(fs::path(at->path()).make_preferred().wstring());
            at.increment(failed);
        }
    }
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { const int order = StrCmpLogicalW(a.c_str(), b.c_str()); return order ? order < 0 : a < b; });
    files.erase(std::unique(files.begin(), files.end()), files.end());
    yasb::Records r;
    for (const auto& file : files) r.add(file).end();
    const std::lock_guard guard(lock);
    found = std::move(r.text);
}

com_ptr<IWICImagingFactory> imaging() { return winrt::create_instance<IWICImagingFactory>(CLSID_WICImagingFactory); }
// The picture, turned the way its camera noted, as Windows shows it.
com_ptr<IWICBitmapSource> open(IWICImagingFactory* api, const std::wstring& path) {
    com_ptr<IWICBitmapDecoder> decoder;
    com_ptr<IWICBitmapFrameDecode> frame;
    check_hresult(api->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.put()));
    check_hresult(decoder->GetFrame(0, frame.put()));
    com_ptr<IWICMetadataQueryReader> notes;
    int turned = 1;
    if (SUCCEEDED(frame->GetMetadataQueryReader(notes.put()))) {
        PROPVARIANT value;
        PropVariantInit(&value);
        for (const PCWSTR place : {L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}"})
            if (SUCCEEDED(notes->GetMetadataByName(place, &value)) && value.vt == VT_UI2) { turned = value.uiVal; break; }
        PropVariantClear(&value);
    }
    constexpr int Ways[] = {WICBitmapTransformRotate0, WICBitmapTransformRotate0, WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate180, WICBitmapTransformFlipVertical,
        WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate90, WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate270};
    com_ptr<IWICFormatConverter> plain;
    check_hresult(api->CreateFormatConverter(plain.put()));
    check_hresult(plain->Initialize(frame.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
    if (turned < 2 || turned > 8) return plain;
    // Turning reads the picture in any order
    com_ptr<IWICBitmap> kept;
    com_ptr<IWICBitmapFlipRotator> rotator;
    check_hresult(api->CreateBitmapFromSource(plain.get(), WICBitmapCacheOnLoad, kept.put()));
    check_hresult(api->CreateBitmapFlipRotator(rotator.put()));
    check_hresult(rotator->Initialize(kept.get(), WICBitmapTransformOptions(Ways[turned])));
    return rotator;
}

// A small picture that fills this size, kept in `folder` for the next time.
std::wstring shrink(const std::wstring& path, UINT w, UINT h, const std::wstring& folder) {
    WIN32_FILE_ATTRIBUTE_DATA about{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &about)) return {};
    const std::wstring key = lower(path) + L"|" + std::to_wstring(about.ftLastWriteTime.dwHighDateTime) + L"." + std::to_wstring(about.ftLastWriteTime.dwLowDateTime)
        + L"|" + std::to_wstring(about.nFileSizeLow) + L"|" + std::to_wstring(w) + L"x" + std::to_wstring(h);
    uint64_t hash = 14695981039346656037u;
    for (const wchar_t c : key) hash = (hash ^ c) * 1099511628211u;
    const std::wstring file = folder + L"\\" + std::to_wstring(hash) + L".png";
    if (GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES) return file;
    std::error_code ignored;
    fs::create_directories(folder, ignored);

    const auto api = imaging();
    const auto source = open(api.get(), path);
    UINT sw = 0, sh = 0;
    check_hresult(source->GetSize(&sw, &sh));
    if (!sw || !sh) return {};
    const double scale = std::max(double(w) / sw, double(h) / sh);
    const UINT tw = std::max(w, UINT(sw * scale + 0.5)), th = std::max(h, UINT(sh * scale + 0.5));
    com_ptr<IWICBitmapScaler> scaler;
    com_ptr<IWICBitmapClipper> clipper;
    check_hresult(api->CreateBitmapScaler(scaler.put()));
    check_hresult(scaler->Initialize(source.get(), tw, th, WICBitmapInterpolationModeFant));
    check_hresult(api->CreateBitmapClipper(clipper.put()));
    const WICRect middle{INT((tw - w) / 2), INT((th - h) / 2), INT(w), INT(h)};
    check_hresult(clipper->Initialize(scaler.get(), &middle));

    const std::wstring partial = file + L"." + std::to_wstring(GetCurrentThreadId());
    {
        com_ptr<IWICStream> stream;
        com_ptr<IWICBitmapEncoder> encoder;
        com_ptr<IWICBitmapFrameEncode> frame;
        check_hresult(api->CreateStream(stream.put()));
        check_hresult(stream->InitializeFromFilename(partial.c_str(), GENERIC_WRITE));
        check_hresult(api->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
        check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
        check_hresult(encoder->CreateNewFrame(frame.put(), nullptr));
        check_hresult(frame->Initialize(nullptr));
        check_hresult(frame->SetSize(w, h));
        WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
        check_hresult(frame->SetPixelFormat(&format));
        check_hresult(frame->WriteSource(clipper.get(), nullptr));
        check_hresult(frame->Commit());
        check_hresult(encoder->Commit());
    }
    if (!MoveFileExW(partial.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileW(partial.c_str());
    return file;
}
// Those a month old go, and then the oldest over 100 MB.
void prune(const std::wstring& folder) {
    struct Old { fs::file_time_type time; uintmax_t size; fs::path path; };
    std::vector<Old> all;
    std::error_code failed;
    uintmax_t total = 0;
    for (const auto& entry : fs::directory_iterator(folder, failed)) {
        std::error_code ignored;
        const Old old{entry.last_write_time(ignored), entry.file_size(ignored), entry.path()};
        if (old.path.extension() != L".png" && old.path.wstring().find(L".png.") == std::wstring::npos) continue;
        total += old.size;
        all.push_back(old);
    }
    std::sort(all.begin(), all.end(), [](const Old& a, const Old& b) { return a.time < b.time; });
    const auto month = fs::file_time_type::clock::now() - std::chrono::hours(24 * 30);
    for (const Old& old : all) {
        if (old.time >= month && total <= 100u << 20) break;
        if (fs::remove(old.path, failed)) total -= old.size;
    }
}
yasb::Worker looker, makers[2];

// Everything that draws lives on one thread, whose windows and compositor need its message loop.
class Stage {
    winrt::Windows::System::DispatcherQueue queue{nullptr};
    winrt::Windows::UI::Composition::Compositor compositor{nullptr};
    winrt::Windows::UI::Composition::CompositionGraphicsDevice graphics{nullptr};
    winrt::Windows::UI::Composition::Desktop::DesktopWindowTarget target{nullptr};
    com_ptr<ID2D1Device> device;
    HWND window = nullptr;
    std::wstring path, monitor;
    bool applied = true;

    static LRESULT CALLBACK procedure(HWND hwnd, UINT message, WPARAM w, LPARAM l);
    void prepare() {
        if (graphics) return;
        com_ptr<ID3D11Device> d3d;
        for (const D3D_DRIVER_TYPE type : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP})
            if (SUCCEEDED(D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, d3d.put(), nullptr, nullptr))) break;
        if (!d3d) winrt::throw_hresult(E_FAIL);
        check_hresult(D2D1CreateDevice(d3d.as<IDXGIDevice>().get(), nullptr, device.put()));
        if (!compositor) compositor = {};
        winrt::Windows::UI::Composition::ICompositionGraphicsDevice made;
        check_hresult(compositor.as<ABI::Windows::UI::Composition::ICompositorInterop>()->CreateGraphicsDevice(device.get(),
            reinterpret_cast<ABI::Windows::UI::Composition::ICompositionGraphicsDevice**>(winrt::put_abi(made))));
        graphics = made.as<winrt::Windows::UI::Composition::CompositionGraphicsDevice>();
    }
    // The window between the wallpaper and the icons, or none.
    static HWND behindIcons() {
        const HWND shell = FindWindowW(L"Progman", nullptr);
        if (!shell) return nullptr;
        SendMessageTimeoutW(shell, 0x052c, 0, 0, SMTO_NORMAL, 1000, nullptr);
        HWND worker = FindWindowExW(shell, nullptr, L"WorkerW", nullptr);
        if (!worker) EnumWindows([](HWND top, LPARAM out) -> BOOL {
            if (!FindWindowExW(top, nullptr, L"SHELLDLL_DefView", nullptr)) return TRUE;
            const HWND next = FindWindowExW(nullptr, top, L"WorkerW", nullptr);
            if (next) *reinterpret_cast<HWND*>(out) = next;
            return !next;
        }, reinterpret_cast<LPARAM>(&worker));
        if (worker) ShowWindow(worker, SW_SHOW);
        return worker;
    }
    winrt::Windows::UI::Composition::CompositionSurfaceBrush draw(ID2D1Bitmap* bitmap, const Area& screen, const Area& at, bool tiled, D2D1_COLOR_F back) {
        using namespace winrt::Windows::Graphics::DirectX;
        const auto surface = graphics.CreateDrawingSurface({float(screen.w), float(screen.h)}, DirectXPixelFormat::B8G8R8A8UIntNormalized, DirectXAlphaMode::Premultiplied);
        const auto access = surface.as<ABI::Windows::UI::Composition::ICompositionDrawingSurfaceInterop>();
        com_ptr<ID2D1DeviceContext> to;
        POINT offset{};
        check_hresult(access->BeginDraw(nullptr, __uuidof(ID2D1DeviceContext), to.put_void(), &offset));
        // In pixels, and where the surface is in a larger one
        to->SetDpi(96, 96);
        to->SetTransform(D2D1::Matrix3x2F::Translation(float(offset.x), float(offset.y)));
        to->PushAxisAlignedClip(D2D1::RectF(0, 0, float(screen.w), float(screen.h)), D2D1_ANTIALIAS_MODE_ALIASED);
        to->Clear(back);
        for (int y = at.y; y < screen.h; y += at.h) {
            for (int x = at.x; x < screen.w; x += at.w) {
                if (x + at.w > 0 && y + at.h > 0)
                    to->DrawBitmap(bitmap, D2D1::RectF(float(x), float(y), float(x + at.w), float(y + at.h)), 1, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
                if (!tiled) break;
            }
            if (!tiled) break;
        }
        to->PopAxisAlignedClip();
        check_hresult(access->EndDraw());
        const auto brush = compositor.CreateSurfaceBrush(surface);
        return brush;
    }
    struct Picture { com_ptr<ID2D1Bitmap1> bitmap; wallpaper::Size size; };
    Picture load(IWICImagingFactory* api, ID2D1DeviceContext* context, const std::wstring& file) {
        const auto source = open(api, file);
        UINT w = 0, h = 0;
        check_hresult(source->GetSize(&w, &h));
        Picture out{nullptr, {int(w), int(h)}};
        check_hresult(context->CreateBitmapFromWicBitmap(source.get(), nullptr, out.bitmap.put()));
        return out;
    }
    void play(IDesktopWallpaper* from, int screen, const std::wstring& name, unsigned ms) {
        using wallpaper::Fit;
        const std::vector<Screen> all = attached(from);
        const std::wstring style = words(L"Control Panel\\Desktop", L"WallpaperStyle");
        const Fit fit = words(L"Control Panel\\Desktop", L"TileWallpaper") == L"1" ? Fit::Tile : style == L"0" ? Fit::Center : style == L"2" ? Fit::Stretch
            : style == L"6" ? Fit::Fit : style == L"22" ? Fit::Span : Fit::Fill;
        // Laid out across every monitor, so one has no transition of its own
        if (all.empty() || (screen >= 0 && (fit == Fit::Tile || fit == Fit::Span))) winrt::throw_hresult(E_NOTIMPL);
        wallpaper::Limits limits{int(setting(L"Control Panel\\Desktop", L"MaxVirtualDesktopDimension")), int(setting(L"Control Panel\\Desktop", L"MaxMonitorDimension"))};
        if (const DWORD wide = setting(L"Control Panel\\Desktop", L"PanoramaThreshold")) limits.panorama = wide / 1000.0;
        int red = 0, green = 0, blue = 0;
        swscanf_s(words(L"Control Panel\\Colors", L"Background").c_str(), L"%d %d %d", &red, &green, &blue);
        const D2D1_COLOR_F back{red / 255.f, green / 255.f, blue / 255.f, 1};

        std::vector<Screen> shown;
        for (size_t i = 0; i < all.size(); ++i) if (screen < 0 || size_t(screen) == i) shown.push_back(all[i]);
        std::vector<Area> areas;
        for (const Screen& s : shown) areas.push_back({s.rect.left, s.rect.top, s.rect.right - s.rect.left, s.rect.bottom - s.rect.top});
        const bool alike = std::all_of(shown.begin(), shown.end(), [&](const Screen& s) { return s.path == shown[0].path; });

        const HWND worker = behindIcons();
        if (!worker) winrt::throw_hresult(E_NOTIMPL);
        prepare();
        const auto api = imaging();
        com_ptr<ID2D1DeviceContext> context;
        check_hresult(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, context.put()));
        const auto old = [&](const Screen& s) {
            if (!s.path.empty() && GetFileAttributesW(s.path.c_str()) != INVALID_FILE_ATTRIBUTES) return load(api.get(), context.get(), s.path);
            // Its file is gone, but Windows keeps a copy
            wchar_t copy[MAX_PATH];
            ExpandEnvironmentStringsW(L"%APPDATA%\\Microsoft\\Windows\\Themes\\TranscodedWallpaper", copy, _countof(copy));
            return load(api.get(), context.get(), copy);
        };
        std::vector<winrt::Windows::UI::Composition::CompositionSurfaceBrush> before, after;
        if (alike) {
            const Picture was = old(shown[0]);
            const auto places = wallpaper::layout(fit, was.size, areas, limits);
            for (size_t i = 0; i < places.size(); ++i) before.push_back(draw(was.bitmap.get(), areas[i], places[i], fit == Fit::Tile, back));
        } else for (size_t i = 0; i < shown.size(); ++i) {
            const Picture was = old(shown[i]);
            const auto places = wallpaper::layout(fit, was.size, {areas[i]}, limits);
            if (!places.empty()) before.push_back(draw(was.bitmap.get(), areas[i], places[0], fit == Fit::Tile, back));
        }
        const Picture next = load(api.get(), context.get(), path);
        const auto places = wallpaper::layout(fit, next.size, areas, limits);
        for (size_t i = 0; i < places.size(); ++i) after.push_back(draw(next.bitmap.get(), areas[i], places[i], fit == Fit::Tile, back));
        if (before.size() != areas.size() || after.size() != areas.size()) winrt::throw_hresult(E_FAIL);

        RECT whole{};
        GetWindowRect(worker, &whole);
        window = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE, L"YasbWallpaper", nullptr, WS_CHILD, 0, 0, whole.right - whole.left, whole.bottom - whole.top,
            worker, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!window) winrt::throw_last_error();
        const auto root = compositor.CreateContainerVisual();
        for (size_t i = 0; i < areas.size(); ++i) {
            const float w = float(areas[i].w), h = float(areas[i].h);
            const auto place = compositor.CreateContainerVisual();
            place.Offset({float(areas[i].x - whole.left), float(areas[i].y - whole.top), 0});
            place.Size({w, h});
            place.Clip(compositor.CreateInsetClip());
            const auto was = compositor.CreateSpriteVisual();
            was.Size({w, h});
            was.Brush(before[i]);
            place.Children().InsertAtTop(was);
            transitions::play(name, {compositor, place, was, after[i], w, h, std::chrono::duration_cast<transitions::Time>(std::chrono::milliseconds(ms))});
            root.Children().InsertAtTop(place);
        }
        winrt::Windows::UI::Composition::Desktop::IDesktopWindowTarget into;
        check_hresult(compositor.as<ABI::Windows::UI::Composition::Desktop::ICompositorDesktopInterop>()->CreateDesktopWindowTarget(window, FALSE,
            reinterpret_cast<ABI::Windows::UI::Composition::Desktop::IDesktopWindowTarget**>(winrt::put_abi(into))));
        target = into.as<winrt::Windows::UI::Composition::Desktop::DesktopWindowTarget>();
        target.Root(root);
        ShowWindow(window, SW_SHOWNA);
        SetTimer(window, 1, ms, nullptr);
    }
    void apply() {
        if (std::exchange(applied, true)) return;
        yasb::attempt([&] {
            check_hresult(desktop()->SetWallpaper(monitor.empty() ? nullptr : monitor.c_str(), path.c_str()));
            {
                const std::lock_guard guard(lock);
                ++sets;
                setPath = path;
            }
            // Windows takes a moment to say so itself
            yasb::aside([path = yasb::utf8(path)] {
                for (int i = 0; i < 20; ++i) {
                    lookAtScreens();
                    {
                        const std::lock_guard guard(lock);
                        if (current.find('\x1f' + path + '\x1f') != std::string::npos) return;
                    }
                    Sleep(250);
                }
            });
        });
        playing = false;
    }
    void clear() {
        if (target) { target.Root(nullptr); target.Close(); target = nullptr; }
        if (const HWND old = std::exchange(window, nullptr)) DestroyWindow(old);
    }

public:
    void run(std::promise<void>& ready) {
        SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        winrt::Windows::System::DispatcherQueueController controller{nullptr};
        const DispatcherQueueOptions options{sizeof options, DQTYPE_THREAD_CURRENT, DQTAT_COM_STA};
        const HRESULT made = CreateDispatcherQueueController(options, reinterpret_cast<ABI::Windows::System::IDispatcherQueueController**>(winrt::put_abi(controller)));
        if (SUCCEEDED(made)) queue = controller.DispatcherQueue();
        WNDCLASSW type{};
        type.lpfnWndProc = procedure;
        type.hInstance = GetModuleHandleW(nullptr);
        type.lpszClassName = L"YasbWallpaper";
        RegisterClassW(&type);
        ready.set_value();
        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) DispatchMessageW(&message);
    }
    bool later(std::function<void()> task) { return queue && queue.TryEnqueue([task = std::move(task)] { yasb::attempt(task); }); }
    void set(const std::wstring& file, int screen, const std::wstring& name, unsigned ms) {
        clear();
        path = file;
        monitor.clear();
        applied = false;
        try {
            const auto from = desktop();
            if (screen >= 0) {
                const auto all = attached(from.get());
                if (size_t(screen) >= all.size()) { applied = true; playing = false; return; }
                monitor = all[size_t(screen)].id;
            }
            if (!name.empty() && ms) { play(from.get(), screen, name, ms); return; }
        } catch (const winrt::hresult_error&) { clear(); }
        apply();
    }
    void on(HWND hwnd, UINT message, WPARAM what) {
        if (hwnd != window) return;
        if (message == WM_DESTROY) {
            // Explorer makes a new place for wallpapers when one is set
            window = nullptr;
            clear();
            apply();
        } else if (message == WM_TIMER) {
            KillTimer(hwnd, what);
            if (what == 1) { apply(); if (window == hwnd) SetTimer(hwnd, 2, 3000, nullptr); }
            // Windows shows it by now
            else clear();
        }
    }
};
Stage& stage() {
    // Never destroyed, as its thread doesn't end
    static Stage& only = *[] {
        auto* made = new Stage;
        std::promise<void> ready;
        std::thread([made, &ready] { made->run(ready); }).detach();
        ready.get_future().wait();
        return made;
    }();
    return only;
}
LRESULT CALLBACK Stage::procedure(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_DESTROY || message == WM_TIMER) yasb::attempt([&] { stage().on(hwnd, message, w); });
    return DefWindowProcW(hwnd, message, w, l);
}
} // namespace

extern "C" {
// Folders apart by line ends; none for Pictures.
void yasb_wallpapers_scan(PCWSTR folders, PCWSTR cache) {
    ++scanning;
    looker.submit([where = std::wstring(folders), kept = std::wstring(cache)] {
        yasb::attempt([&] { scan(where); });
        yasb::attempt(lookAtScreens);
        {
            const std::lock_guard guard(lock);
            ++scans;
        }
        --scanning;
        if (!kept.empty()) prune(kept);
    });
}
// Whether it looks, whether a transition plays, how often it looked, how often one was set, and which; then what is
// on each monitor.
unsigned yasb_wallpapers(char* out, unsigned cap) {
    const std::lock_guard guard(lock);
    yasb::Records r;
    r.add(int(scanning > 0)).add(int(playing.load())).add(scans).add(sets).add(setPath).add(screens).end();
    r.text += current;
    return yasb::give(r.text.data(), r.text.size(), out, cap);
}
unsigned yasb_wallpaper_images(char* out, unsigned cap) {
    const std::lock_guard guard(lock);
    return yasb::give(found.data(), found.size(), out, cap);
}
// On one screen, or on all below 0. 0 while another is being set.
unsigned yasb_wallpaper_set(PCWSTR path, int screen, PCWSTR transition, unsigned ms) {
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES || playing.exchange(true)) return 0;
    const bool ok = stage().later([file = std::wstring(path), screen, name = std::wstring(transition), ms] { stage().set(file, screen, name, ms); });
    if (!ok) playing = false;
    return ok;
}
void yasb_wallpaper_small(PCWSTR path, unsigned w, unsigned h, PCWSTR folder) {
    if (!w || !h || w > 4096 || h > 4096) return;
    static std::atomic<unsigned> turn{0};
    makers[turn++ % std::size(makers)].submit([file = std::wstring(path), w, h, where = std::wstring(folder)] {
        std::wstring picture;
        yasb::attempt([&] { picture = shrink(file, w, h, where); });
        yasb::Records r;
        r.add(file).add(w).add(h).add(picture).end();
        const std::lock_guard guard(lock);
        made += r.text;
    });
}
// Those made since the last call.
unsigned yasb_wallpaper_made(char* out, unsigned cap) {
    const std::lock_guard guard(lock);
    const unsigned size = yasb::give(made.data(), made.size(), out, cap);
    made.clear();
    return size;
}
// A command line of the user's own, through cmd.exe and out of sight.
void yasb_run_hidden(PCWSTR command) {
    wchar_t system[MAX_PATH];
    GetSystemDirectoryW(system, _countof(system));
    const std::wstring shell = std::wstring(system) + L"\\cmd.exe";
    std::wstring line = L"cmd.exe /d /s /c \"" + std::wstring(command) + L"\"";
    STARTUPINFOW startup{sizeof startup};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(shell.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) return;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}
}
