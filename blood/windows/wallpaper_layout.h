// Where Windows puts a wallpaper on each monitor, so the last frame of a transition is what comes after it.
// Windows lays out its own copy, which it shrinks when very large; fills are a third of the way down; pictures wider
// than 2.22 span monitors that form a rectangle; and its divisions round toward zero, as C++'s do.
#pragma once
#include <algorithm>
#include <climits>
#include <cstdlib>
#include <vector>

namespace wallpaper {
struct Area { int x, y, w, h; bool operator==(const Area&) const = default; };
enum class Fit { Center, Tile, Stretch, Fit, Fill, Span };
struct Limits { int desktop = 0, monitor = 0; double panorama = 2.22; };
struct Size { int w, h; };

inline Size transcoded(Size s, const Limits& limits) {
    if (limits.desktop <= 0 || limits.monitor <= 0 || s.w <= 0 || s.h <= 0) return s;
    const double aspect = double(s.w) / s.h;
    const int limit = std::max(limits.desktop, int(std::max(limits.monitor * aspect, limits.monitor / aspect)));
    if (s.w <= limit && s.h <= limit) return s;
    return {std::clamp(int(double(limit) / s.h * s.w), 1, limit), std::clamp(int(double(limit) / s.w * s.h), 1, limit)};
}
inline Area bounds(const std::vector<Area>& areas) {
    int left = INT_MAX, top = INT_MAX, right = INT_MIN, bottom = INT_MIN;
    for (const Area& a : areas) left = std::min(left, a.x), top = std::min(top, a.y), right = std::max(right, a.x + a.w), bottom = std::max(bottom, a.y + a.h);
    return {left, top, right - left, bottom - top};
}
inline bool spans(Size s, const std::vector<Area>& areas, double panorama) {
    if (areas.size() < 2 || s.h <= 0 || s.h > s.w || double(s.w) / s.h <= panorama) return false;
    long long covered = 0;
    for (const Area& a : areas) {
        if (a.w != areas[0].w || a.h != areas[0].h) return false;
        covered += (long long)a.w * a.h;
    }
    const Area all = bounds(areas);
    return covered == (long long)all.w * all.h;
}
inline Size scaled(Size s, int w, int h, bool cover) {
    const double x = double(w) / s.w, y = double(h) / s.h, k = cover ? std::max(x, y) : std::min(x, y);
    return {int(s.w * k + 0.5), int(s.h * k + 0.5)};
}
// Where the picture goes on each monitor, from its corner. A tiled one repeats from there.
inline std::vector<Area> layout(Fit fit, Size picture, const std::vector<Area>& areas, const Limits& limits) {
    std::vector<Area> out;
    const Size s = transcoded(picture, limits);
    if (areas.empty() || s.w <= 0 || s.h <= 0) return out;
    const Area all = bounds(areas);
    const bool wide = (fit == Fit::Fill || fit == Fit::Fit) && spans(s, areas, limits.panorama);
    if (fit == Fit::Span || wide) {
        const bool cover = fit != Fit::Fit;
        const Size to = scaled(s, all.w, all.h, cover);
        for (const Area& a : areas) out.push_back({(all.w - to.w) / 2 - (a.x - all.x), (all.h - to.h) / (cover ? 3 : 2) - (a.y - all.y), to.w, to.h});
        return out;
    }
    for (const Area& a : areas) {
        if (fit == Fit::Tile) { out.push_back({all.x - a.x, all.y - a.y, s.w, s.h}); continue; }
        if (fit == Fit::Stretch) { out.push_back({0, 0, a.w, a.h}); continue; }
        const Size to = fit == Fit::Center ? s : scaled(s, a.w, a.h, fit == Fit::Fill);
        out.push_back({(a.w - to.w) / 2, (a.h - to.h) / (fit == Fit::Fill ? 3 : 2), to.w, to.h});
    }
    return out;
}
// The first thing that is wrong, or nothing.
inline const char* check() {
    const std::vector<Area> one{{0, 0, 1920, 1080}}, two{{-1920, 0, 1920, 1080}, {0, 0, 1920, 1080}}, uneven{{0, 0, 1920, 1080}, {1920, 40, 1920, 1080}};
    if (layout(Fit::Fill, {1000, 1000}, one, {})[0] != Area{0, -280, 1920, 1920}) return "a fill keeps more of its top";
    if (layout(Fit::Fit, {1000, 1000}, one, {})[0] != Area{420, 0, 1080, 1080}) return "a fit is in the middle";
    if (layout(Fit::Center, {2001, 100}, one, {})[0] != Area{-40, 490, 2001, 100}) return "a center rounds toward zero";
    if (layout(Fit::Fill, {3840, 1080}, two, {}) != std::vector<Area>{{0, 0, 3840, 1080}, {-1920, 0, 3840, 1080}}) return "a wide picture spans";
    if (layout(Fit::Fill, {3840, 1080}, uneven, {})[1].w != 3840 || layout(Fit::Fill, {3840, 1080}, uneven, {})[1].x != -960) return "but not across a step";
    if (layout(Fit::Tile, {500, 500}, two, {})[1] != Area{-1920, 0, 500, 500}) return "tiles go on across monitors";
    const Size shrunk = transcoded({3900, 3860}, {1920, 3840, 2.22});
    if (shrunk.w != 3879 || shrunk.h != 3839) return "a large picture is shrunk";
    return nullptr;
}
} // namespace wallpaper
