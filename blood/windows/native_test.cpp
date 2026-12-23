// Checks the helpers without a bar. With --play it stays open as a media player for the desktop test, and with
// --window as an ordinary window.
#include "common.h"
#include <systemmediatransportcontrolsinterop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Media.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <functional>
#pragma comment(lib, "runtimeobject")
#pragma comment(lib, "user32")

extern "C" {
unsigned yasb_user(char*, unsigned);
unsigned yasb_power(unsigned);
unsigned yasb_icon(unsigned long long, PCWSTR, unsigned, BYTE*, unsigned);
unsigned yasb_secret(unsigned, BYTE*, unsigned, BYTE*, unsigned);
unsigned yasb_gpu(char*, unsigned);
unsigned yasb_server_check(unsigned, PCWSTR, unsigned, unsigned, unsigned);
unsigned yasb_server_results(char*, unsigned);
unsigned yasb_media(char*, unsigned);
void yasb_media_send(unsigned, long long, PCWSTR);
}
namespace {
using namespace winrt::Windows::Media;
char text[262144];
std::atomic<int> paused = 0;

void expect(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAILED", what);
    std::fflush(stdout);
    if (!ok) std::_Exit(1);
}
void pump(DWORD ms) {
    const ULONGLONG end = GetTickCount64() + ms;
    for (MSG m; GetTickCount64() < end; Sleep(10))
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
}
bool waitFor(const std::function<bool()>& test) {
    for (int i = 0; i < 100; ++i) { if (test()) return true; pump(100); }
    return false;
}
HWND window(const wchar_t* title) {
    WNDCLASSW c{};
    c.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
        if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
        return DefWindowProcW(h, m, w, l);
    };
    c.hInstance = GetModuleHandleW(nullptr);
    c.lpszClassName = L"YasbNativeTest";
    c.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    RegisterClassW(&c);
    return CreateWindowW(c.lpszClassName, title, WS_OVERLAPPEDWINDOW | WS_VISIBLE, 200, 300, 400, 200, nullptr, nullptr, c.hInstance, nullptr);
}
SystemMediaTransportControls play(HWND hwnd) {
    SystemMediaTransportControls controls{nullptr};
    const auto api = winrt::get_activation_factory<SystemMediaTransportControls, ISystemMediaTransportControlsInterop>();
    winrt::check_hresult(api->GetForWindow(hwnd, winrt::guid_of<SystemMediaTransportControls>(), winrt::put_abi(controls)));
    controls.IsPlayEnabled(true);
    controls.IsPauseEnabled(true);
    controls.IsNextEnabled(true);
    controls.ButtonPressed([](auto&&, const SystemMediaTransportControlsButtonPressedEventArgs& e) {
        if (e.Button() == SystemMediaTransportControlsButton::Pause) ++paused;
    });
    controls.PlaybackStatus(MediaPlaybackStatus::Playing);
    const auto display = controls.DisplayUpdater();
    display.Type(MediaPlaybackType::Music);
    display.MusicProperties().Title(L"Test song");
    display.MusicProperties().Artist(L"Test band");
    display.Update();
    SystemMediaTransportControlsTimelineProperties line;
    line.EndTime(std::chrono::minutes(3));
    line.MaxSeekTime(std::chrono::minutes(3));
    line.Position(std::chrono::seconds(30));
    controls.UpdateTimelineProperties(line);
    return controls;
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    if (argc > 1) {
        const bool player = !wcscmp(argv[1], L"--play");
        const HWND hwnd = window(player ? L"Test player" : L"Test window");
        SystemMediaTransportControls controls{nullptr};
        if (player) controls = play(hwnd);
        for (MSG m; GetMessageW(&m, nullptr, 0, 0) > 0;) { TranslateMessage(&m); DispatchMessageW(&m); }
        return 0;
    }
    expect(yasb_user(text, sizeof text) > 4, "the account has a name");
    expect(!yasb_user(text, 2), "a short buffer is refused");
    expect(!yasb_power(0) && !yasb_power(99), "unknown power actions do nothing");

    BYTE secret[] = "gho_example", sealed[1024], opened[1024];
    const unsigned size = yasb_secret(0, secret, sizeof secret, sealed, sizeof sealed);
    expect(size > sizeof secret && std::string_view(reinterpret_cast<char*>(sealed), size).find("gho_example") == std::string_view::npos, "a secret is encrypted");
    expect(yasb_secret(1, sealed, size, opened, sizeof opened) == sizeof secret && !std::memcmp(secret, opened, sizeof secret), "and comes back");
    sealed[size / 2] ^= 1;
    expect(!yasb_secret(1, sealed, size, opened, sizeof opened), "a changed one does not");

    static BYTE image[65536];
    const unsigned pixels = yasb_icon(0, L"C:\\Windows\\explorer.exe", 48, image, sizeof image);
    expect(pixels > 100 && !std::memcmp(image, "\x89PNG", 4), "a program's icon is a PNG");

    expect(yasb_server_check(7, L"https://github.com/", 1, 1, 15) && yasb_server_check(8, L"http://127.0.0.1:9/", 1, 1, 3), "two servers are asked");
    std::string answers;
    expect(waitFor([&] { answers.append(text, yasb_server_results(text, sizeof text)); return std::count(answers.begin(), answers.end(), '\x1e') == 2; }), "both answer");
    expect(answers.find("7\x1f" "200\x1f") != std::string::npos, "github.com is online");
    const size_t at = answers.find("7\x1f" "200\x1f"), end = answers.find('\x1e', at);
    const std::string row = answers.substr(at, end - at);
    const size_t days = row.rfind('\x1f', row.size() - 2);
    expect(std::atoi(row.c_str() + days + 1) > 0, "its certificate has days left");
    expect(answers.find("8\x1f" "0\x1f" "0\x1f" "0\x1f") != std::string::npos, "a closed port is offline");

    yasb_gpu(text, sizeof text);
    pump(2500);
    const unsigned gpus = yasb_gpu(text, sizeof text);
    std::printf("graphics adapters: %s\n", std::string(text, gpus).c_str());

    const auto controls = play(window(L"Test player"));
    std::string players;
    expect(waitFor([&] { players.assign(text, yasb_media(text, sizeof text)); return players.find("Test song\x1fTest band") != std::string::npos; }), "a media session is seen");
    std::printf("%s\n", players.c_str());
    yasb_media_send(1, 0, players.substr(0, players.find('\x1f')).empty() ? L"" : winrt::to_hstring(players.substr(0, players.find('\x1f'))).c_str());
    expect(waitFor([] { return paused > 0; }), "and told to pause");
    std::printf("Native test passed\n");
    std::fflush(stdout);
    std::_Exit(0);
}
