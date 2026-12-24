// Windows' media sessions, watched on a thread of their own. WinRT calls there may wait for a player;
// the bar only takes copies.
#include "common.h"
#include <propkey.h>
#include <propsys.h>
#include <appmodel.h>
#include <shellapi.h>
#include <shlobj.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#pragma comment(lib, "runtimeobject")
#pragma comment(lib, "propsys")

namespace {
using namespace winrt::Windows::Media::Control;
using winrt::Windows::Media::MediaPlaybackAutoRepeatMode;
using Session = GlobalSystemMediaTransportControlsSession;
constexpr unsigned ART_LIMIT = 4 << 20;

enum Command { Toggle = 1, Previous, Next, Seek, Shuffle, Repeat, Forward, Back };
struct Order { unsigned command; long long value; std::wstring app; };

struct Player {
    Session session{nullptr};
    std::shared_ptr<std::atomic<bool>> stale = std::make_shared<std::atomic<bool>>(true);
    std::wstring name, process, title, artist, album;
    bool playing = false, canToggle = true, canPrevious = true, canNext = true, canSeek = false, canShuffle = false, canRepeat = false, shuffle = false;
    int repeat = 0;
    double position = 0, updated = 0, duration = 0, rate = 1; // seconds; `updated` since 1970
    unsigned art = 0;
    std::vector<uint8_t> image;
};
struct Shared {
    std::mutex lock;
    std::condition_variable wake;
    std::vector<Order> orders;
    std::string text;
    std::map<unsigned, std::vector<uint8_t>> art;
    unsigned changes = 1;
    bool started = false;
};
Shared& shared() { static auto* s = new Shared; return *s; }

double now() { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); }
double seconds(winrt::Windows::Foundation::TimeSpan t) { return std::chrono::duration<double>(t).count(); }

struct Search { const std::wstring& app; HWND window = nullptr; };
std::wstring appOf(HWND hwnd) {
    std::wstring id;
    winrt::com_ptr<IPropertyStore> store;
    PROPVARIANT value{};
    if (SUCCEEDED(SHGetPropertyStoreForWindow(hwnd, IID_PPV_ARGS(store.put()))) &&
        SUCCEEDED(store->GetValue(PKEY_AppUserModel_ID, &value)) && value.vt == VT_LPWSTR && value.pwszVal) id = value.pwszVal;
    PropVariantClear(&value);
    if (!id.empty()) return id;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t text[256];
        UINT32 size = _countof(text);
        if (GetApplicationUserModelId(process, &size, text) == ERROR_SUCCESS) id = text;
        CloseHandle(process);
    }
    return id.empty() ? yasb::basename(yasb::processPath(pid)) : id;
}
HWND windowOf(const std::wstring& app) {
    Search search{app};
    EnumWindows([](HWND hwnd, LPARAM data) -> BOOL {
        auto& s = *reinterpret_cast<Search*>(data);
        if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) || !GetWindowTextLengthW(hwnd)) return TRUE;
        if (_wcsicmp(appOf(hwnd).c_str(), s.app.c_str())) return TRUE;
        s.window = hwnd;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.window;
}
std::wstring processOf(const std::wstring& app) {
    if (app.size() > 4 && !_wcsicmp(app.c_str() + app.size() - 4, L".exe")) return yasb::basename(app);
    const HWND hwnd = windowOf(app);
    DWORD pid = 0;
    if (hwnd) GetWindowThreadProcessId(hwnd, &pid);
    return pid ? yasb::basename(yasb::processPath(pid)) : L"";
}
std::wstring nameOf(const std::wstring& app) {
    winrt::com_ptr<IShellItem> item;
    LPWSTR text = nullptr;
    if (SUCCEEDED(SHCreateItemInKnownFolder(FOLDERID_AppsFolder, 0, app.c_str(), IID_PPV_ARGS(item.put()))) &&
        SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &text))) {
        std::wstring name = text;
        CoTaskMemFree(text);
        return name;
    }
    std::wstring name = yasb::basename(app);
    if (name.size() > 4 && !_wcsicmp(name.c_str() + name.size() - 4, L".exe")) name.resize(name.size() - 4);
    return name;
}

class Watcher {
    GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
    std::map<std::wstring, Player> players;
    std::wstring current, system;
    unsigned revision = 0;

    static std::vector<uint8_t> image(const winrt::Windows::Storage::Streams::IRandomAccessStreamReference& reference) {
        using namespace winrt::Windows::Storage::Streams;
        if (!reference) return {};
        try {
            const auto stream = reference.OpenReadAsync().get();
            if (!stream.Size() || stream.Size() > ART_LIMIT) return {};
            const auto data = stream.ReadAsync(Buffer(uint32_t(stream.Size())), uint32_t(stream.Size()), InputStreamOptions::ReadAhead).get();
            return {data.data(), data.data() + data.Length()};
        } catch (const winrt::hresult_error&) { return {}; }
    }
    void sample(Player& p) {
        if (const auto info = p.session.GetPlaybackInfo()) {
            const bool playing = info.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
            if (playing != p.playing && p.updated > 0) {
                // Players often send no timeline when they stop or start
                if (p.playing) p.position += (now() - p.updated) * p.rate;
                p.updated = now();
            }
            p.playing = playing;
            const auto rate = info.PlaybackRate();
            p.rate = rate && rate.Value() > 0 ? rate.Value() : 1;
            const auto shuffle = info.IsShuffleActive();
            p.shuffle = shuffle && shuffle.Value();
            const auto repeat = info.AutoRepeatMode();
            p.repeat = repeat ? int(repeat.Value()) : 0;
            if (const auto can = info.Controls()) {
                p.canToggle = can.IsPlayPauseToggleEnabled();
                p.canPrevious = can.IsPreviousEnabled();
                p.canNext = can.IsNextEnabled();
                p.canSeek = can.IsPlaybackPositionEnabled();
                p.canShuffle = can.IsShuffleEnabled();
                p.canRepeat = can.IsRepeatEnabled();
            }
        }
        if (const auto line = p.session.GetTimelineProperties()) {
            const double at = std::chrono::duration<double>(winrt::clock::to_sys(line.LastUpdatedTime()).time_since_epoch()).count();
            // An unset time is in 1601
            if (at > 0) {
                p.duration = seconds(line.EndTime());
                if (at > p.updated) { p.position = seconds(line.Position()); p.updated = at; }
            }
        }
        if (p.stale->exchange(false)) {
            const auto media = p.session.TryGetMediaPropertiesAsync().get();
            if (!media) return;
            p.title = media.Title();
            p.artist = media.Artist();
            p.album = media.AlbumTitle();
            auto picture = image(media.Thumbnail());
            if (picture != p.image) {
                p.image = std::move(picture);
                p.art = p.image.empty() ? 0 : ++revision;
            }
        }
    }
    void read() {
        std::map<std::wstring, Session> found;
        for (const auto& session : manager.GetSessions()) found.emplace(std::wstring(session.SourceAppUserModelId()), session);
        for (auto it = players.begin(); it != players.end();) it = found.count(it->first) ? std::next(it) : players.erase(it);
        for (const auto& [id, session] : found) {
            auto [it, added] = players.try_emplace(id);
            Player& p = it->second;
            try {
                if (added) {
                    p.session = session;
                    p.name = nameOf(id);
                    // The handler outlives the player only as long as its session does
                    session.MediaPropertiesChanged([stale = p.stale](auto&&, auto&&) { *stale = true; shared().wake.notify_one(); });
                }
                if (p.process.empty()) p.process = processOf(id);
                sample(p);
            } catch (const winrt::hresult_error&) { players.erase(it); }
        }
        const auto front = manager.GetCurrentSession();
        const std::wstring id = front ? std::wstring(front.SourceAppUserModelId()) : L"";
        // Follow Windows, until the user picks another player here
        if (id != system || !players.count(current)) current = players.count(id) ? id : players.empty() ? L"" : players.begin()->first;
        system = id;
    }
    void obey(const Order& order) {
        const auto it = players.find(order.app);
        if (it == players.end()) return;
        Player& p = it->second;
        switch (order.command) {
        case Toggle: p.session.TryTogglePlayPauseAsync().get(); break;
        case Previous: p.session.TrySkipPreviousAsync().get(); break;
        case Next: p.session.TrySkipNextAsync().get(); break;
        case Seek:
            if (p.session.TryChangePlaybackPositionAsync(order.value * 10000).get()) {
                p.position = order.value / 1000.;
                p.updated = now();
            }
            break;
        case Shuffle: if (p.canShuffle) p.session.TryChangeShuffleActiveAsync(!p.shuffle).get(); break;
        case Repeat:
            // None, then the list, then the track
            if (p.canRepeat) p.session.TryChangeAutoRepeatModeAsync(p.repeat == 0 ? MediaPlaybackAutoRepeatMode::List
                : p.repeat == 2 ? MediaPlaybackAutoRepeatMode::Track : MediaPlaybackAutoRepeatMode::None).get();
            break;
        case Forward: current = std::next(it) == players.end() ? players.begin()->first : std::next(it)->first; break;
        case Back: current = it == players.begin() ? players.rbegin()->first : std::prev(it)->first; break;
        }
    }
    void publish() {
        yasb::Records rows;
        std::map<unsigned, std::vector<uint8_t>> art;
        for (const auto& [id, p] : players) {
            rows.add(id).add(p.name).add(p.process).add(p.title).add(p.artist).add(p.album).add(id == current).add(p.playing)
                .add(p.canToggle).add(p.canPrevious).add(p.canNext).add(p.canSeek).add(p.canShuffle).add(p.canRepeat).add(p.shuffle).add(p.repeat)
                .add((long long)(p.position * 1000)).add((long long)(p.updated * 1000)).add((long long)(p.duration * 1000))
                .add((long long)(p.rate * 1000)).add(p.art).end();
            if (p.art) art.emplace(p.art, p.image);
        }
        std::lock_guard hold(shared().lock);
        if (shared().text == rows.text) return;
        ++shared().changes;
        yasb::wake();
        shared().text = std::move(rows.text);
        shared().art = std::move(art);
    }

public:
    void run() {
        auto& s = shared();
        for (;;) {
            std::vector<Order> orders;
            {
                std::unique_lock hold(s.lock);
                orders.swap(s.orders);
            }
            try {
                if (!manager) manager = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
                for (const auto& order : orders) {
                    try { obey(order); } catch (const winrt::hresult_error&) {}
                }
                read();
            } catch (const winrt::hresult_error&) {
                manager = nullptr;
                players.clear();
            }
            publish();
            std::unique_lock hold(s.lock);
            if (s.orders.empty()) s.wake.wait_for(hold, std::chrono::milliseconds(500));
        }
    }
};
} // namespace

// Goes up with every change. The first call starts watching.
extern "C" unsigned yasb_media_changes() {
    auto& s = shared();
    std::lock_guard hold(s.lock);
    if (!s.started) {
        s.started = true;
        std::thread([] {
            winrt::init_apartment();
            Watcher().run();
        }).detach();
    }
    return s.changes;
}
extern "C" unsigned yasb_media(char* out, unsigned cap) {
    auto& s = shared();
    std::lock_guard hold(s.lock);
    return yasb::give(s.text.data(), s.text.size(), out, cap);
}
extern "C" unsigned yasb_media_art(unsigned id, unsigned char* out, unsigned cap) {
    auto& s = shared();
    std::lock_guard hold(s.lock);
    const auto it = s.art.find(id);
    return it == s.art.end() ? 0 : yasb::give(it->second.data(), it->second.size(), out, cap);
}
extern "C" void yasb_media_send(unsigned command, long long value, PCWSTR app) {
    auto& s = shared();
    {
        std::lock_guard hold(s.lock);
        s.orders.push_back({command, value, app});
    }
    s.wake.notify_one();
}
// Shows the player's window, or starts the app when it has none.
extern "C" void yasb_media_open(PCWSTR app) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (const HWND hwnd = windowOf(app)) {
        if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
        SetForegroundWindow(hwnd);
    } else {
        ShellExecuteW(nullptr, L"open", (std::wstring(L"shell:AppsFolder\\") + app).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    if (SUCCEEDED(com)) CoUninitialize();
}
