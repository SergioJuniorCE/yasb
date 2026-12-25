// Checks the helpers without a bar. With --play it stays open as a media player for the desktop test, and with
// --window as an ordinary window, and with --tray as a notification icon.
#include "common.h"
#include "hidpp_test.h"
#include "wallpaper_layout.h"
#include <shellapi.h>
#include <systemmediatransportcontrolsinterop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Data.Xml.Dom.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.UI.Notifications.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#pragma comment(lib, "runtimeobject")
#pragma comment(lib, "user32")

extern "C" {
unsigned yasb_user(char*, unsigned);
unsigned yasb_power(unsigned);
unsigned yasb_icon(unsigned long long, PCWSTR, unsigned, BYTE*, unsigned);
unsigned yasb_secret(unsigned, BYTE*, unsigned, BYTE*, unsigned);
unsigned yasb_gpu(char*, unsigned);
void yasb_drive_speeds(double*);
unsigned yasb_server_check(unsigned, PCWSTR, unsigned, unsigned, unsigned);
unsigned yasb_server_results(char*, unsigned);
unsigned yasb_media(char*, unsigned);
unsigned yasb_media_changes();
void yasb_media_send(unsigned, long long, PCWSTR);
unsigned yasb_app(unsigned long long, PCWSTR, char*, unsigned);
unsigned yasb_app_icon(PCWSTR, PCWSTR, PCWSTR, unsigned, unsigned, BYTE*, unsigned);
unsigned yasb_shell_events();
unsigned yasb_flashing(unsigned long long);
unsigned yasb_folders(char*, unsigned);
unsigned long long yasb_thumbnail(unsigned, unsigned long long, unsigned long long, const long long*);
unsigned yasb_peek(unsigned long long, unsigned long long);
unsigned yasb_tray_changes();
unsigned yasb_tray(char*, unsigned);
unsigned yasb_tray_image(unsigned, BYTE*, unsigned);
unsigned yasb_tray_click(unsigned, unsigned);
unsigned yasb_desktops(char*, unsigned);
void yasb_desktop(unsigned, unsigned, unsigned long long, PCWSTR);
unsigned yasb_displays(char*, unsigned);
unsigned yasb_quiet(unsigned);
unsigned yasb_start_reads();
unsigned yasb_updates_check(unsigned);
unsigned yasb_updates(unsigned, char*, unsigned);
void yasb_updates_run(unsigned, PCWSTR);
void yasb_loopback_open(unsigned, PCWSTR);
void yasb_loopback_close(unsigned);
void yasb_loopback(unsigned, int*, unsigned);
unsigned yasb_logitech(char*, unsigned);
void yasb_logitech_refresh();
void yasb_wallpapers_scan(PCWSTR, PCWSTR);
unsigned yasb_wallpapers(char*, unsigned);
unsigned yasb_wallpaper_images(char*, unsigned);
unsigned yasb_wallpaper_set(PCWSTR, int, PCWSTR, unsigned);
void yasb_wallpaper_small(PCWSTR, unsigned, unsigned, PCWSTR);
unsigned yasb_wallpaper_made(char*, unsigned);
void yasb_run_hidden(PCWSTR);
void yasb_quick_ask(unsigned, PCWSTR, PCWSTR);
unsigned yasb_quick_answer(char*, unsigned);
unsigned yasb_start_apps(char*, unsigned);
unsigned yasb_start_run(unsigned, PCWSTR);
void yasb_hotkeys(const unsigned*, unsigned);
unsigned yasb_hotkeys_pressed(char*, unsigned);
unsigned yasb_komorebi_changes();
unsigned yasb_komorebi(char*, unsigned);
void yasb_komorebi_focus(unsigned, unsigned);
unsigned yasb_network(unsigned, char*, unsigned);
unsigned yasb_wifi(char*, unsigned);
void yasb_wifi_do(unsigned, unsigned, PCWSTR, PCWSTR);
unsigned yasb_bluetooth(char*, unsigned);
void yasb_bluetooth_do(unsigned, unsigned long long);
unsigned yasb_notification_changes();
unsigned yasb_notifications(char*, unsigned);
void yasb_notification_do(unsigned, unsigned, PCWSTR);
}
namespace {
using namespace winrt::Windows::Media;
char text[1048576];
std::atomic<int> paused = 0;
bool standing = false;
std::atomic<int> clicks = 0;
constexpr UINT TRAY = WM_APP + 1;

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
void tray(HWND hwnd, DWORD what) {
    NOTIFYICONDATAW data{sizeof data};
    data.hWnd = hwnd;
    data.uID = 7;
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    data.uCallbackMessage = TRAY;
    data.hIcon = LoadIconW(nullptr, IDI_INFORMATION);
    wcscpy_s(data.szTip, L"Test icon");
    SetPropW(hwnd, L"tray", hwnd);
    Shell_NotifyIconW(what, &data);
}
HWND window(const wchar_t* title) {
    WNDCLASSW c{};
    c.lpfnWndProc = [](HWND h, UINT m, WPARAM w, LPARAM l) -> LRESULT {
        static const UINT again = RegisterWindowMessageW(L"TaskbarCreated");
        if (m == again && GetPropW(h, L"tray")) tray(h, NIM_ADD);
        if (m == TRAY && l == WM_LBUTTONUP) ++clicks;
        if (m == WM_DESTROY) { if (standing) PostQuitMessage(0); return 0; }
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
std::filesystem::path own() {
    wchar_t path[1024];
    GetModuleFileNameW(nullptr, path, _countof(path));
    return path;
}
HANDLE start(const std::wstring& program, const std::wstring& arguments) {
    std::wstring line = L"\"" + program + L"\" " + arguments;
    STARTUPINFOW info{sizeof info};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &info, &process)) return nullptr;
    CloseHandle(process.hThread);
    return process.hProcess;
}
// Copies of this program stand in for Komorebi: one that runs and writes to the pipe, and its command line.
int komorebi(int argc, wchar_t** argv) {
    HANDLE pipe = INVALID_HANDLE_VALUE;
    if (argc > 1 && wcscmp(argv[1], L"--wait")) {
        pipe = CreateFileW((std::wstring(L"\\\\.\\pipe\\") + argv[1]).c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        // Longer than one read
        const std::string message = "{\"event\":{},\"state\":{\"pad\":\"" + std::string(600000, 'x') + "\",\"end\":1}}";
        DWORD sent = 0;
        Sleep(1000);
        WriteFile(pipe, message.data(), DWORD(message.size()), &sent, nullptr);
    }
    Sleep(argc > 1 && pipe == INVALID_HANDLE_VALUE ? 60000 : 5000);
    return 0;
}
int komorebic(int argc, wchar_t** argv) {
    const std::wstring command = argc > 1 ? argv[1] : L"";
    if (command == L"state") { std::printf("{\"is_paused\": false}"); return 0; }
    if (command == L"subscribe-pipe" && argc > 2) return start(own().replace_filename(L"komorebi.exe"), argv[2]) ? 0 : 1;
    if (command == L"focus-monitor-workspace" && argc > 3) {
        std::wofstream(own().replace_filename(L"focused.txt")) << argv[2] << L" " << argv[3];
        return 0;
    }
    return 1;
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    if (own().filename() == L"komorebi.exe") return komorebi(argc, argv);
    if (own().filename() == L"komorebic.exe") return komorebic(argc, argv);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    if (argc > 1) {
        standing = true;
        const bool player = !wcscmp(argv[1], L"--play");
        const HWND hwnd = window(player ? L"Test player" : L"Test window");
        if (!wcscmp(argv[1], L"--tray")) { ShowWindow(hwnd, SW_HIDE); tray(hwnd, NIM_ADD); }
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

    const auto drawn = [](PCWSTR id, unsigned bin) {
        const unsigned n = yasb_app_icon(id, L"", L"", bin, 48, image, sizeof image);
        return n > 100 && !std::memcmp(image, "\x89PNG", 4);
    };
    expect(drawn(L"path:C:\\Windows\\System32\\notepad.exe", 0), "a pinned program has an icon");
    expect(drawn(L"path:C:\\Windows\\System32\\mmc.exe|eventvwr.msc", 0), "so has a tool");
    expect(drawn(L"explorer:::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", 0), "and a special folder");
    expect(drawn(L"", 1) && drawn(L"", 2), "and the Recycle Bin, empty and full");
    expect(!drawn(L"path:C:\\none.exe", 0) && !drawn(L"window:5", 0), "but nothing else");

    const unsigned before = yasb_shell_events();
    pump(500);
    const HWND first = window(L"First"), second = window(L"Second");
    const auto number = [](HWND h) { return (unsigned long long)(reinterpret_cast<uintptr_t>(h)); };
    expect(waitFor([&] { return yasb_shell_events() != before; }), "the shell reports new windows");
    const std::string app(text, yasb_app(number(first), L"C:\\Windows\\explorer.exe", text, sizeof text));
    std::printf("app: %s\n", app.c_str());
    expect(std::count(app.begin(), app.end(), '\x1f') == 4 && app.find("Windows Explorer") != std::string::npos, "a program has a name");
    FLASHWINFO flash{sizeof flash, first, FLASHW_ALL, 3, 0};
    FlashWindowEx(&flash);
    std::printf("flashing: %s\n", waitFor([&] { return yasb_flashing(number(first)) != 0; }) ? "seen" : "not seen");
    const long long place[] = {0, 0, 200, 100, 0, 0, 10000, 10000, 255};
    const auto extent = yasb_thumbnail(1, number(first), number(second), place);
    expect((extent >> 32) > 100 && (extent & 0xffffffff) > 100, "a window is drawn into another");
    expect(!yasb_thumbnail(1, number(first), 0, place) && !yasb_thumbnail(1, number(GetDesktopWindow()), number(second), place), "and removed, and only into our own");
    std::printf("peek: %u\n", yasb_peek(number(second), number(first)));
    yasb_peek(0, 0);
    yasb_folders(text, sizeof text);
    waitFor([] { return yasb_folders(text, sizeof text) != 0; });
    std::printf("folders: %s\n", std::string(text, yasb_folders(text, sizeof text)).c_str());
    DestroyWindow(first);
    DestroyWindow(second);
    pump(200);

    const auto read = [](unsigned (*from)(char*, unsigned)) { return std::string(text, from(text, sizeof text)); };
    yasb_tray_changes();
    pump(500);
    const HWND owner = window(L"Icon owner");
    tray(owner, NIM_ADD);
    unsigned icon = 0;
    expect(waitFor([&] {
        const std::string all = read(yasb_tray);
        const size_t tip = all.find("\x1fTest icon\x1f");
        if (tip == std::string::npos) return false;
        const size_t start = all.rfind('\x1e', tip);
        icon = unsigned(std::atoi(all.c_str() + (start == std::string::npos ? 0 : start + 1)));
        return true;
    }), "a notification icon is seen");
    std::printf("icons: %s\n", read(yasb_tray).c_str());
    expect(yasb_tray_image(icon, image, sizeof image) > 100 && !std::memcmp(image, "\x89PNG", 4), "with its picture");
    expect(yasb_tray_click(icon, 1) == GetCurrentProcessId() && waitFor([] { return clicks > 0; }), "and told of a click");
    tray(owner, NIM_DELETE);
    expect(waitFor([&] { return read(yasb_tray).find("Test icon") == std::string::npos; }), "and gone when removed");
    DestroyWindow(owner);

    const auto desktops = [&] { return read(yasb_desktops); };
    const auto count = [&] { const std::string all = desktops(); return std::count(all.begin(), all.end(), '\x1e') - 1; };
    expect(waitFor([&] { return count() > 0; }), "the virtual desktops are read");
    const auto had = count();
    std::printf("desktops: %s\n", desktops().c_str());
    yasb_desktop(2, 0, 0, L"");
    expect(waitFor([&] { return count() == had + 1; }), "one is added");
    const unsigned added = unsigned(had + 1);
    yasb_desktop(4, added, 0, L"Mail");
    expect(waitFor([&] { return desktops().find("\x1eMail\x1f") != std::string::npos; }), "and named");
    const HWND moved = window(L"Moved");
    pump(500);
    yasb_desktop(5, added, number(moved), L"");
    expect(waitFor([&] { return desktops().find("\x1eMail\x1f" "1\x1f") != std::string::npos; }), "a window moves to it");
    yasb_desktop(1, added, 0, L"");
    expect(waitFor([&] { return desktops().find("\x1eMail\x1f" "1\x1f" "1\x1f") != std::string::npos; }), "it comes into view");
    yasb_desktop(3, added, 0, L"");
    expect(waitFor([&] { return count() == had; }), "and is removed");
    DestroyWindow(moved);

    yasb_start_reads();
    expect(waitFor([] { return yasb_start_reads() > 0; }) || waitFor([] { return yasb_start_reads() > 0; }), "Start's apps are read");
    const std::string all = read(yasb_start_apps);
    std::printf("apps: %d, such as %s\n", int(std::count(all.begin(), all.end(), '\x1e')), all.substr(0, 300).c_str());
    expect(std::count(all.begin(), all.end(), '\x1e') > 10 && all.find(".png\x1f") != std::string::npos, "with their icons");
    expect(!yasb_start_run(0, L"C:\\Windows\\notepad.exe") && !yasb_start_run(9, L""), "and nothing else is started");

    // Ctrl, Alt and Shift with F11, and one that Windows keeps for itself
    const unsigned keys[] = {MOD_CONTROL | MOD_ALT | MOD_SHIFT, VK_F11, 0, MOD_WIN, 'L', 1};
    yasb_hotkeys(keys, 2);
    pump(500);
    for (const DWORD up : {0ul, DWORD(KEYEVENTF_KEYUP)})
        for (const BYTE key : {BYTE(VK_CONTROL), BYTE(VK_MENU), BYTE(VK_SHIFT), BYTE(VK_F11)}) keybd_event(key, 0, up, 0);
    std::string hits;
    expect(waitFor([&] { hits += read(yasb_hotkeys_pressed); return hits.find("0\x1f" "0\x1f") != std::string::npos; }), "a shortcut is heard");
    std::printf("shortcuts: %s\n", hits.c_str());
    yasb_hotkeys(keys, 0);

    const auto stand = own().replace_filename(L"komorebi.exe"), told = own().replace_filename(L"focused.txt");
    std::filesystem::copy_file(own(), stand, std::filesystem::copy_options::overwrite_existing);
    std::filesystem::copy_file(own(), own().replace_filename(L"komorebic.exe"), std::filesystem::copy_options::overwrite_existing);
    std::filesystem::remove(told);
    const HANDLE running = start(stand, L"--wait");
    yasb_komorebi_changes();
    expect(waitFor([&] { return read(yasb_komorebi).find("is_paused") != std::string::npos; }), "Komorebi's state is read");
    expect(waitFor([&] { return read(yasb_komorebi).ends_with("\"end\":1}}"); }), "and what it sends, in full");
    yasb_komorebi_focus(0, 2);
    expect(waitFor([&] { std::ifstream in(told); std::string said; std::getline(in, said); return said == "0 2"; }), "it is told to switch");
    TerminateProcess(running, 0);
    expect(waitFor([&] { return read(yasb_komorebi).empty(); }), "and its state goes when it does");

    const auto network = [&] { return std::string(text, yasb_network(1000, text, sizeof text)); };
    expect(waitFor([&] { return network().find("\x1finternet\x1f") != std::string::npos; }), "the internet connection is read");
    std::printf("network: %s\n", network().c_str());
    yasb_wifi_do(1, 1, L"", L"");
    expect(waitFor([&] { return read(yasb_wifi).find("\x1f" "0\x1f" "0\x1f") != std::string::npos; }), "a scan for Wi-Fi ends");
    std::printf("Wi-Fi: %s\n", read(yasb_wifi).c_str());
    yasb_wifi_do(1, 0, L"", L"");
    read(yasb_bluetooth);
    yasb_bluetooth_do(1, 0);
    expect(waitFor([&] { return read(yasb_bluetooth).find("\x1f" "0\x1f\x1f") == 1; }), "Bluetooth is looked at");
    std::printf("Bluetooth: %s\n", read(yasb_bluetooth).c_str());

    // From PowerShell's name, as a program needs one of Start's to show any
    const wchar_t sender[] = L"{1AC14E77-02E7-4E5D-B744-2EB1AE5198B7}\\WindowsPowerShell\\v1.0\\powershell.exe";
    const auto notify = [&](PCWSTR title) {
        namespace Note = winrt::Windows::UI::Notifications;
        winrt::Windows::Data::Xml::Dom::XmlDocument xml;
        xml.LoadXml(std::wstring(L"<toast launch='https://example.com/' activationType='protocol' displayTimestamp='2026-01-02T03:04:05Z'><visual><binding template='ToastGeneric'><text>")
            + title + L"</text><text>One</text><text>Two</text><text placement='attribution'>via test</text>"
            L"<image placement='appLogoOverride' hint-crop='circle' src='file:///C:/Windows/SystemApps/../System32/@WLOGO_96x96.png'/>"
            L"<image src='file://127.0.0.1/c$/Windows/win.ini'/></binding></visual></toast>");
        const auto notifier = Note::ToastNotificationManager::CreateToastNotifier(sender);
        Note::ToastNotification toast(xml);
        toast.Failed([](auto&&, const Note::ToastFailedEventArgs& e) { std::printf("toast refused: %08x\n", unsigned(e.ErrorCode().value)); std::fflush(stdout); });
        int setting = -1;
        try { notifier.Show(toast); setting = int(notifier.Setting()); }
        catch (const winrt::hresult_error& e) { std::printf("toast error: %08x\n", unsigned(e.code().value)); }
        std::printf("toast setting: %d\n", setting);
    };
    yasb_notification_changes();
    pump(1500);
    notify(L"First toast");
    notify(L"Second toast");
    pump(3000);
    std::printf("center: %s, %u changes\n", read(yasb_notifications).c_str(), yasb_notification_changes());
    std::fflush(stdout);
    expect(waitFor([&] { const std::string all = read(yasb_notifications); return all.find("First toast") != std::string::npos && all.find("Second toast") != std::string::npos; }), "notifications are read");
    std::string notes = read(yasb_notifications);
    std::printf("notifications: %s\n", notes.c_str());
    expect(notes.find("One\u2028Two\x1fvia test\x1f") != std::string::npos && notes.find("2026-01-02T03:04:05Z") != std::string::npos, "with what their app sent");
    expect(notes.find("win.ini") == std::string::npos && notes.find("127.0.0.1") == std::string::npos, "and nothing from another computer");
    const size_t note = notes.find("First toast");
    yasb_notification_do(2, unsigned(std::strtoul(notes.c_str() + notes.rfind('\x1e', note) + 1, nullptr, 10)), L"");
    expect(waitFor([&] { return read(yasb_notifications).find("First toast") == std::string::npos; }), "one is removed");
    expect(read(yasb_notifications).find("Second toast") != std::string::npos, "and not the other");
    yasb_notification_do(4, 0, sender);
    expect(waitFor([&] { return read(yasb_notifications).find("Second toast") == std::string::npos; }), "then all of an app's");
    notify(L"Kept toast");
    pump(1500);

    read(yasb_displays);
    yasb_quiet(0);
    pump(4000);
    std::printf("displays: %s\n", read(yasb_displays).c_str());
    std::printf("do not disturb: %u\n", yasb_quiet(0));
    if (const unsigned was = yasb_quiet(0)) {
        yasb_quiet(was == 2 ? 1 : 2);
        pump(1500);
        std::printf("after a change: %u\n", yasb_quiet(0));
        yasb_quiet(was);
        pump(500);
    }

    if (const char* wrong = hidpp::check()) expect(false, wrong);
    std::printf("Logitech: %s\n", read(yasb_logitech).c_str());
    yasb_logitech_refresh();
    expect(waitFor([&] { return read(yasb_logitech).starts_with("1\x1f"); }), "a refresh of Logitech's devices ends");

    // Without a device of its own, a runner only shows that this does no harm
    static int sound[3 + 2 * 512];
    yasb_loopback_open(0, L"");
    yasb_loopback_open(1, L"No such device");
    pump(1500);
    yasb_loopback(0, sound, unsigned(std::size(sound)));
    std::printf("sound: %d at %d, %d samples\n", sound[0], sound[1], sound[2]);
    yasb_loopback_close(0);
    yasb_loopback_close(1);

    if (const char* wrong = wallpaper::check()) expect(false, wrong);
    const auto walls = own().parent_path() / L"walls";
    std::filesystem::remove_all(walls);
    std::filesystem::create_directories(walls / L"more");
    const auto draw = [](const std::filesystem::path& to, int w, int h, unsigned color) {
        BITMAPFILEHEADER file{0x4d42, DWORD(54 + w * h * 4), 0, 0, 54};
        BITMAPINFOHEADER info{40, w, h, 1, 32, BI_RGB};
        std::ofstream out(to, std::ios::binary);
        out.write(reinterpret_cast<char*>(&file), sizeof file).write(reinterpret_cast<char*>(&info), sizeof info);
        for (int i = 0; i < w * h; ++i) out.write(reinterpret_cast<char*>(&color), 4);
    };
    draw(walls / L"one.bmp", 640, 360, 0xff3060c0);
    draw(walls / L"more" / L"two.bmp", 300, 500, 0xffc06030);
    std::ofstream(walls / L"not.txt") << "no";
    const auto minis = own().parent_path() / L"small";
    std::filesystem::remove_all(minis);
    yasb_wallpapers_scan(walls.c_str(), minis.c_str());
    expect(waitFor([&] { return read(yasb_wallpapers).starts_with("0\x1f" "0\x1f" "1\x1f"); }), "wallpapers are looked for");
    const std::string images = read(yasb_wallpaper_images);
    expect(images.find("one.bmp\x1f") != std::string::npos && images.find("two.bmp\x1f") != std::string::npos && images.find("not.txt") == std::string::npos, "and found");
    yasb_wallpaper_small((walls / L"one.bmp").c_str(), 200, 112, minis.c_str());
    std::string made;
    expect(waitFor([&] { made += read(yasb_wallpaper_made); return !made.empty(); }), "a small picture is made");
    std::printf("%s\n", made.c_str());
    expect(made.find("\x1f" "200\x1f" "112\x1f\x1f") == std::string::npos && !std::filesystem::is_empty(minis), "and kept");
    for (const wchar_t* transition : {L"", L"circle", L"dive"}) {
        const bool first = !*transition;
        const auto path = first ? walls / L"one.bmp" : *transition == L'c' ? walls / L"more" / L"two.bmp" : walls / L"one.bmp";
        expect(yasb_wallpaper_set(path.c_str(), -1, transition, 400) == 1, "a wallpaper is taken");
        const std::string now = winrt::to_string(path.wstring());
        const bool set = waitFor([&] { const auto s = read(yasb_wallpapers); return s.starts_with("0\x1f" "0\x1f") && s.find("\x1f" + now + "\x1f") != std::string::npos; });
        std::printf("%s\n", read(yasb_wallpapers).c_str());
        expect(set, "and set");
        expect(waitFor([&] {
            wchar_t shown[MAX_PATH]{};
            SystemParametersInfoW(SPI_GETDESKWALLPAPER, MAX_PATH, shown, 0);
            const auto s = read(yasb_wallpapers);
            return shown == path && s.find("\x1f" + now + "\x1f\x1e", s.find('\x1e')) != std::string::npos;
        }), "and Windows shows it");
    }
    expect(yasb_wallpaper_set(L"C:\\none.png", -1, L"", 0) == 0, "one that isn't there is not");
    const auto written = own().replace_filename(L"told me.txt");
    std::filesystem::remove(written);
    yasb_run_hidden((L"echo hi> \"" + written.wstring() + L"\"").c_str());
    expect(waitFor([&] { return std::filesystem::exists(written); }), "a command runs");

    const auto ask = [&](PCWSTR what, const std::wstring& with) {
        static unsigned id = 0;
        yasb_quick_ask(++id, what, with.c_str());
        const std::string head = std::to_string(id) + "\x1f\x1e";
        std::string said;
        const bool ok = waitFor([&] { const unsigned n = yasb_quick_answer(text, sizeof text); if (n) said.assign(text, n); return said.starts_with(head); })
            || waitFor([&] { const unsigned n = yasb_quick_answer(text, sizeof text); if (n) said.assign(text, n); return said.starts_with(head); });
        std::printf("%s: %s\n", winrt::to_string(what).c_str(), said.substr(0, 700).c_str());
        expect(ok, "Quick Launch has an answer");
        return said.substr(head.size());
    };
    const std::wstring here = walls.wstring();
    std::string got = ask(L"files", L"disk\x1f" "10\x1f" + here + L"\\ TWO");
    expect(got.starts_with("disk\x1f\x1e") && got.find("two.bmp\x1f" "0\x1f" "600054\x1f") != std::string::npos && got.find("one.bmp") == std::string::npos, "a file is found");
    expect(ask(L"files", L"disk\x1f" "10\x1f" + here + L"\\ *.bmp").find("one.bmp") != std::string::npos, "by a pattern");
    expect(ask(L"files", L"disk\x1f" "1\x1f" "DESKTOP").find("esktop") != std::string::npos, "anywhere");
    ask(L"files", L"index\x1f" "5\x1fnotepad");
    expect(ask(L"processes", L"").find("\x1f") != std::string::npos, "processes");
    STARTUPINFOW start{sizeof start};
    PROCESS_INFORMATION made_{};
    wchar_t sleeper[] = L"ping.exe -n 60 127.0.0.1";
    expect(CreateProcessW(nullptr, sleeper, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &start, &made_), "a process to end");
    const std::wstring pid = std::to_wstring(made_.dwProcessId);
    pump(300);
    expect(ask(L"kill", pid + L"\x1fother.exe").starts_with("0"), "not under another name");
    expect(ask(L"kill", pid + L"\x1fPING.EXE").starts_with("1") && WaitForSingleObject(made_.hProcess, 3000) == WAIT_OBJECT_0, "and it ends");
    got = ask(L"ports", L"");
    expect(got.find("LISTENING") != std::string::npos && got.find("udp") != std::string::npos, "ports");
    expect(ask(L"adapters", L"").find("255.") != std::string::npos, "adapters");
    expect(ask(L"dns", L"localhost").find("127.0.0.1") != std::string::npos, "a lookup");
    expect(ask(L"write", here + L"\\made\\a.txt\x1fone\n\u00c0").starts_with("1") && ask(L"read", here + L"\\made\\a.txt") == "one\n\xc3\x80\x1f\x1e", "a file is written and read");
    expect(ask(L"list", here).find("more\x1f" "1\x1f") != std::string::npos, "a folder is listed");
    expect(ask(L"run", L"cmd.exe /c echo hi& exit 3\x1f" "5000").starts_with("3\x1fhi"), "a command is heard");
    expect(ask(L"hash", L"abc").find("900150983cd24fb0d6963f7d28e17f72\x1f" "a9993e364706816aba3e25717850c26c9cd0d89d\x1f" "ba7816bf") == 0, "hashes");
    expect(ask(L"random", L"16").size() == 34, "random bytes");
    expect(ask(L"control-panel", L"").find("Microsoft.") != std::string::npos, "Control Panel");
    expect(ask(L"zones", L"Asia/Kolkata\x1f" "UTC\x1f" "Asia/Tokyo").find("\x1f" "330\x1f" "0\x1f" "540\x1f") != std::string::npos, "time zones");
    ask(L"clipboard", L"list\x1f" "10");
    expect(ask(L"colors", L"3").size() == 9 * 8 + 1, "colours around the mouse");
    yasb_start_reads();
    expect(waitFor([&] { return yasb_start_reads() > 0; }) || waitFor([&] { return yasb_start_reads() > 0; }), "Start's apps");
    expect(ask(L"describe", L"").find("Microsoft") != std::string::npos, "and what they are");

    const auto shims = own().parent_path() / L"scoop" / L"shims";
    std::filesystem::create_directories(shims);
    std::ofstream(shims / L"scoop.cmd") << "@echo off\r\nif not %1==status exit /b\r\necho Name Installed Latest\r\necho ---- --------- ------\r\necho 7zip 1.0       2.0\r\n";
    SetEnvironmentVariableW(L"SCOOP", shims.parent_path().c_str());
    const auto updates = [&](unsigned source) { return std::string(text, yasb_updates(source, text, sizeof text)); };
    expect(updates(3).starts_with("1\x1f" "0\x1f") && yasb_updates_check(3) && !yasb_updates_check(3), "Scoop is asked once");
    expect(waitFor([&] { return updates(3).find("7zip 1.0       2.0\x1f") != std::string::npos; }) || waitFor([&] { return updates(3).find("7zip") != std::string::npos; }), "and its table is read");
    const auto ran = own().replace_filename(L"ran.txt");
    std::filesystem::remove(ran);
    yasb_updates_run(3, (L"Set-Content '" + ran.wstring() + L"' \"a b\\\"; exit").c_str());
    expect(waitFor([&] { return updates(3).starts_with("1\x1f" "0\x1f" "0\x1f") && std::filesystem::exists(ran); }) || waitFor([&] { return std::filesystem::exists(ran); }), "a terminal runs the updates");
    std::ifstream said(ran);
    std::string line;
    std::getline(said, line);
    expect(line.starts_with("a b\\"), "with its quotes");
    yasb_updates_check(1);
    if (yasb_updates_check(2)) {
        for (int i = 0; i < 24 && !waitFor([&] { return updates(2).starts_with("1\x1f" "0\x1f"); }); ++i) {}
        std::printf("winget: %s\n", updates(2).substr(0, 3000).c_str());
        expect(updates(2).starts_with("1\x1f" "0\x1f" "0\x1f\x1f"), "winget answers");
    }
    for (int i = 0; i < 12 && !waitFor([&] { return updates(1).starts_with("1\x1f" "0\x1f"); }); ++i) {}
    std::printf("Windows Update: %s\n", updates(1).substr(0, 2000).c_str());

    // Something is written until the counters notice, on whichever drive has the temporary files
    double rates[52]{};
    const auto before_drives = GetTickCount64();
    yasb_drive_speeds(rates);
    expect(GetTickCount64() - before_drives < 100, "the drives' speeds don't keep the bar waiting");
    const auto filler = std::filesystem::temp_directory_path() / "speed.bin";
    bool moving = false;
    for (int i = 0; i < 40 && !moving; ++i) {
        const HANDLE file = CreateFileW(filler.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_WRITE_THROUGH, nullptr);
        const std::string block(1 << 20, 'x');
        DWORD done = 0;
        for (int n = 0; n < 8; ++n) WriteFile(file, block.data(), DWORD(block.size()), &done, nullptr);
        CloseHandle(file);
        pump(500);
        yasb_drive_speeds(rates);
        for (int drive = 0; drive < 26; ++drive) moving = moving || rates[drive * 2 + 1] > 0;
    }
    DeleteFileW(filler.c_str());
    expect(moving, "a drive's speed is read");

    yasb_gpu(text, sizeof text);
    pump(2500);
    const unsigned gpus = yasb_gpu(text, sizeof text);
    std::printf("graphics adapters: %s\n", std::string(text, gpus).c_str());

    const auto controls = play(window(L"Test player"));
    std::string players;
    yasb_media_changes();
    expect(waitFor([&] { players.assign(text, yasb_media(text, sizeof text)); return players.find("Test song\x1fTest band") != std::string::npos; }), "a media session is seen");
    std::printf("%s\n", players.c_str());
    yasb_media_send(1, 0, players.substr(0, players.find('\x1f')).empty() ? L"" : winrt::to_hstring(players.substr(0, players.find('\x1f'))).c_str());
    expect(waitFor([] { return paused > 0; }), "and told to pause");
    std::printf("Native test passed\n");
    std::fflush(stdout);
    std::_Exit(0);
}
