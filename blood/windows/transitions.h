// The ways one wallpaper gives way to the next, on one monitor. The Desktop Window Manager plays them by itself.
#pragma once
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.Numerics.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Composition.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <random>
#include <string>
#include <vector>

namespace transitions {
using namespace winrt::Windows::UI::Composition;
using winrt::Windows::Foundation::Numerics::float2;
using winrt::Windows::Foundation::Numerics::float3;
using winrt::Windows::Foundation::Numerics::float4x4;
using winrt::Windows::UI::Color;
using Time = winrt::Windows::Foundation::TimeSpan;
constexpr float Pi = 3.14159265f;

inline float chance(float low, float high) {
    static std::mt19937 random{std::random_device{}()};
    return std::uniform_real_distribution<float>(low, high)(random);
}
template<class T> T one(const std::vector<T>& of) { return of[size_t(chance(0, float(of.size()) - 0.001f))]; }

struct Scene {
    Compositor make;
    ContainerVisual monitor;
    SpriteVisual old;
    CompositionSurfaceBrush fresh;
    float w, h;
    Time duration;

    float2 size() const { return {w, h}; }
    CompositionEasingFunction linear() const { return make.CreateLinearEasingFunction(); }
    CompositionEasingFunction curve(float2 a, float2 b) const { return make.CreateCubicBezierEasingFunction(a, b); }
    SpriteVisual sprite(const CompositionBrush& brush, float2 s) const {
        const auto visual = make.CreateSpriteVisual();
        visual.Size(s);
        visual.Brush(brush);
        return visual;
    }
    // The new wallpaper, in front.
    SpriteVisual reveal() const {
        const auto visual = sprite(fresh, size());
        monitor.Children().InsertAtTop(visual);
        return visual;
    }
    Time part(double share) const { return Time(int64_t(double(duration.count()) * share)); }
};
template<class V> struct Frame { float at; V value; CompositionEasingFunction ease; };
template<class A, class V> A frames(const Scene& s, A animation, const std::vector<Frame<V>>& all) {
    if (all.front().at > 0) animation.InsertKeyFrame(0, all.front().value);
    for (const auto& f : all) animation.InsertKeyFrame(f.at, f.value, f.ease);
    if (all.back().at < 1) animation.InsertKeyFrame(1, all.back().value);
    animation.Duration(s.duration);
    return animation;
}
template<class A, class V> A ease(const Scene& s, A animation, V from, V to) {
    animation.InsertKeyFrame(0, from);
    animation.InsertKeyFrame(1, to, s.curve({1 / 3.f, 2 / 3.f}, {2 / 3.f, 1}));
    animation.Duration(s.duration);
    return animation;
}

inline void grow(const Scene& s, float2 center) {
    const float across = std::max(center.x, s.w - center.x), down = std::max(center.y, s.h - center.y), reach = std::hypot(across, down);
    const auto circle = s.make.CreateEllipseGeometry();
    circle.Center(center);
    circle.Radius({0, 0});
    circle.StartAnimation(L"Radius", ease(s, s.make.CreateVector2KeyFrameAnimation(), float2{0, 0}, float2{reach, reach}));
    s.reveal().Clip(s.make.CreateGeometricClip(circle));
}
inline void circle(const Scene& s) { grow(s, {std::floor(s.w / 2), std::floor(s.h / 2)}); }
inline void circleTop(const Scene& s) { grow(s, {std::floor(s.w / 2), 0}); }
inline void diamond(const Scene& s) {
    const float2 center{std::floor(s.w / 2), std::floor(s.h / 2)};
    const float side = (std::max(center.x, s.w - center.x) + std::max(center.y, s.h - center.y)) * std::sqrt(2.f);
    const auto square = s.make.CreateRectangleGeometry();
    square.Offset({center.x - side / 2, center.y - side / 2});
    square.Size({side, side});
    const auto clip = s.make.CreateGeometricClip(square);
    clip.CenterPoint(center);
    clip.RotationAngleInDegrees(45);
    clip.Scale({0, 0});
    clip.StartAnimation(L"Scale", ease(s, s.make.CreateVector2KeyFrameAnimation(), float2{0, 0}, float2{1, 1}));
    s.reveal().Clip(clip);
}
inline void split(const Scene& s) {
    const auto top = s.make.CreateInsetClip(), bottom = s.make.CreateInsetClip();
    top.BottomInset(s.h);
    bottom.TopInset(s.h);
    top.StartAnimation(L"BottomInset", ease(s, s.make.CreateScalarKeyFrameAnimation(), s.h, s.h / 2));
    bottom.StartAnimation(L"TopInset", ease(s, s.make.CreateScalarKeyFrameAnimation(), s.h, s.h / 2));
    s.reveal().Clip(top);
    s.reveal().Clip(bottom);
}
inline void zoom(const Scene& s) {
    const auto visual = s.reveal();
    visual.CenterPoint({s.w / 2, s.h / 2, 0});
    visual.Scale({1.5f, 1.5f, 1});
    visual.Opacity(0);
    visual.StartAnimation(L"Scale", ease(s, s.make.CreateVector3KeyFrameAnimation(), float3{1.5f, 1.5f, 1}, float3{1, 1, 1}));
    visual.StartAnimation(L"Opacity", frames<ScalarKeyFrameAnimation, float>(s, s.make.CreateScalarKeyFrameAnimation(), {{0, 0, s.linear()}, {83 / 250.f, 1, s.linear()}}));
}
inline void hyperspeed(const Scene& s) {
    constexpr int Copies = 8;
    const auto streaks = [&](const CompositionBrush& brush, bool leaving) {
        const auto group = s.make.CreateContainerVisual();
        group.Size(s.size());
        for (int copy = 0; copy < Copies; ++copy) {
            const float rush = 1.6f * (1 + 0.35f * copy / (Copies - 1));
            const float3 away{rush, rush, 1}, close{1, 1, 1};
            const auto visual = s.sprite(brush, s.size());
            visual.CenterPoint({s.w / 2, s.h / 2, 0});
            visual.Opacity(1.f / (copy + 1));
            visual.StartAnimation(L"Scale", frames<Vector3KeyFrameAnimation, float3>(s, s.make.CreateVector3KeyFrameAnimation(),
                leaving ? std::vector<Frame<float3>>{{0, close, s.linear()}, {0.5f, away, s.curve({1, 0}, {1, 1})}}
                        : std::vector<Frame<float3>>{{0.5f, away, s.linear()}, {1, close, s.curve({0, 0}, {0, 1})}}));
            group.Children().InsertAtTop(visual);
        }
        s.monitor.Children().InsertAtTop(group);
        return group;
    };
    streaks(s.old.Brush(), true);
    const auto fresh = streaks(s.fresh, false);
    fresh.Opacity(0);
    fresh.StartAnimation(L"Opacity", frames<ScalarKeyFrameAnimation, float>(s, s.make.CreateScalarKeyFrameAnimation(), {{0.4f, 0, s.linear()}, {0.6f, 1, s.linear()}}));
}
inline void sweep(const Scene& s) {
    const float lean = 20 * Pi / 180, band = 0.35f * s.w;
    const float2 across{std::cos(lean), std::sin(lean)};
    const float travel = s.w * across.x + s.h * across.y + band;
    const auto fade = s.make.CreateLinearGradientBrush();
    fade.MappingMode(CompositionMappingMode::Absolute);
    fade.StartPoint({-band * across.x, -band * across.y});
    fade.EndPoint({0, 0});
    fade.ColorStops().Append(s.make.CreateColorGradientStop(0, Color{255, 0, 0, 0}));
    fade.ColorStops().Append(s.make.CreateColorGradientStop(1, Color{0, 0, 0, 0}));
    fade.StartAnimation(L"Offset", frames<Vector2KeyFrameAnimation, float2>(s, s.make.CreateVector2KeyFrameAnimation(), {{0, {0, 0}, s.linear()}, {1, {travel * across.x, travel * across.y}, s.linear()}}));
    const auto mask = s.make.CreateMaskBrush();
    mask.Source(s.fresh);
    mask.Mask(fade);
    s.reveal().Brush(mask);
}
inline void dive(const Scene& s) {
    const float3 center{s.w / 2, s.h / 2, 0};
    const auto rush = s.curve({0.42f, 0}, {0.12f, 1}), soft = s.curve({1 / 3.f, 0}, {2 / 3.f, 1});
    const auto fresh = s.make.CreateContainerVisual();
    fresh.Size(s.size());
    // Mirrored past its edges, without the outer pixels, which Windows mixes with others when it scales them
    for (const int column : {-1, 1, 0})
        for (const int row : {-1, 1, 0}) {
            const auto visual = s.sprite(s.fresh, s.size());
            visual.CenterPoint(center);
            visual.Offset({column * (s.w - 3), row * (s.h - 3), 0});
            visual.Scale({column ? -1.f : 1.f, row ? -1.f : 1.f, 1});
            visual.Clip(s.make.CreateInsetClip(1, 1, 1, 1));
            fresh.Children().InsertAtTop(visual);
        }
    // The middle of the old one goes first
    const auto fade = s.make.CreateRadialGradientBrush();
    const Color shown{255, 0, 0, 0}, gone{0, 0, 0, 0};
    for (int stop = 0; stop < 5; ++stop) {
        const float reach = stop / 4.f, start = 0.1f + 0.24f * reach;
        const auto color = s.make.CreateColorGradientStop(reach, shown);
        color.StartAnimation(L"Color", frames<ColorKeyFrameAnimation, Color>(s, s.make.CreateColorKeyFrameAnimation(), {{start, shown, s.linear()}, {start + 0.34f, gone, soft}}));
        fade.ColorStops().Append(color);
    }
    const auto mask = s.make.CreateMaskBrush();
    mask.Source(s.old.Brush());
    mask.Mask(fade);
    const auto old = s.sprite(mask, s.size());
    const auto approach = [&](const Visual& visual, float from) {
        visual.CenterPoint(center);
        visual.StartAnimation(L"Scale", frames<Vector3KeyFrameAnimation, float3>(s, s.make.CreateVector3KeyFrameAnimation(),
            {{0, {from, from, 1}, s.linear()}, {1, {from * 1.6f, from * 1.6f, 1}, rush}}));
        s.monitor.Children().InsertAtTop(visual);
    };
    approach(fresh, 1 / 1.6f);
    approach(old, 1);
}
inline void drops(const Scene& s) {
    // How far inside the drop each layer starts, and how much it bends the wallpaper; the first is a rim of light
    constexpr float Layers[][2] = {{0, 0}, {0.0014f, 0.55f}, {0.0069f, 1}, {0.0124f, 0.8f}, {0.0179f, 0.5f}, {0.0234f, 0.22f}, {0.0289f, 0}};
    constexpr int Steps = 16;
    const int columns = s.w >= s.h ? 5 : 3, rows = s.w >= s.h ? 3 : 5;
    const float width = s.w / columns, height = s.h / rows;
    std::vector<float2> places;
    for (int column = 0; column < columns; ++column)
        for (int row = 0; row < rows; ++row) places.push_back({(column + chance(0, 1)) * width, (row + chance(0, 1)) * height});
    // The middle one first, and the others in any order
    std::swap(places[0], places[places.size() / 2]);
    for (size_t i = places.size() - 1; i > 1; --i) std::swap(places[i], places[1 + size_t(chance(0, float(i) - 0.001f))]);
    // Covers a drop's own part of the screen, wherever it lands
    const float radius = std::hypot(width, height);
    const auto light = s.make.CreateScalarKeyFrameAnimation();
    std::vector<Vector2KeyFrameAnimation> edges, bends;
    for (size_t i = 0; i < std::size(Layers); ++i) edges.push_back(s.make.CreateVector2KeyFrameAnimation()), bends.push_back(s.make.CreateVector2KeyFrameAnimation());
    for (int step = 0; step <= Steps; ++step) {
        const float at = float(step) / Steps, grown = radius * (1 - std::pow(1 - at, 1.7f)), calm = std::pow(1 - at, 1.2f);
        light.InsertKeyFrame(at, 0.22f * calm, s.linear());
        for (size_t i = 0; i < std::size(Layers); ++i) {
            const float size = std::max(0.f, grown - Layers[i][0] * s.h), bent = 1 + std::min(0.6f, 0.016f * s.h * Layers[i][1] * calm / std::max(size, 1.f));
            edges[i].InsertKeyFrame(at, {size / radius, size / radius}, s.linear());
            bends[i].InsertKeyFrame(at, {bent, bent}, s.linear());
        }
    }
    for (size_t n = 0; n < places.size(); ++n) {
        const float2 place = places[n];
        const double start = 0.55 * std::pow(double(n) / double(places.size() - 1), 0.62);
        const auto time = [&](const KeyFrameAnimation& animation) { animation.DelayTime(s.part(start)); animation.Duration(s.part(1 - start)); };
        time(light);
        for (size_t i = 0; i < std::size(Layers); ++i) {
            time(edges[i]);
            time(bends[i]);
            const auto ellipse = s.make.CreateEllipseGeometry();
            ellipse.Center(place);
            ellipse.Radius({radius, radius});
            if (!i) {
                const auto rim = s.make.CreateSpriteShape(ellipse);
                rim.StrokeBrush(s.make.CreateColorBrush(Color{255, 255, 255, 255}));
                rim.StrokeThickness(Layers[1][0] * s.h);
                rim.IsStrokeNonScaling(true);
                rim.CenterPoint(place);
                rim.Scale({0, 0});
                rim.StartAnimation(L"Scale", edges[i]);
                const auto visual = s.make.CreateShapeVisual();
                visual.Size(s.size());
                visual.Shapes().Append(rim);
                visual.Opacity(0);
                visual.StartAnimation(L"Opacity", light);
                s.monitor.Children().InsertAtTop(visual);
                continue;
            }
            const auto visual = s.reveal();
            const auto clip = s.make.CreateGeometricClip(ellipse);
            clip.CenterPoint(place);
            clip.Scale({0, 0});
            clip.StartAnimation(L"Scale", edges[i]);
            visual.Clip(clip);
            if (Layers[i][1] > 0) {
                const auto brush = s.make.CreateSurfaceBrush(s.fresh.Surface());
                brush.CenterPoint(place);
                brush.StartAnimation(L"Scale", bends[i]);
                visual.Brush(brush);
            }
        }
    }
}
// The wallpaper comes apart in panels, which turn over.
inline void transform(const Scene& s) {
    constexpr int Steps = 27;
    // How much of the time one panel takes
    constexpr float Share = 0.54f;
    const float unit = std::min(s.w, s.h) / 1080, thick = 44 * unit, slide = 40 * unit, lift = 230 * unit;
    struct Panel { float x, y, w, h, start; int across, down; };
    // Cut into blocks, which are cut into panels; the blocks open in a wave from one side
    const float side = chance(0, 1) < 0.5f ? 0 : s.w;
    const std::vector<std::pair<int, int>> ways{{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    std::vector<Panel> panels, pending{{0, 0, s.w, s.h, 0, 0, 0}};
    while (!pending.empty()) {
        Panel p = pending.back();
        pending.pop_back();
        const bool cut = p.across || p.down, wide = p.w > p.h * chance(0.8f, 1.4f);
        const float least = (cut ? 62'000.f : 330'000.f) * unit * unit * chance(0.75f, 1.45f), length = wide ? p.w : p.h;
        if (p.w * p.h >= least && length >= 260 * unit) {
            const float at = std::round(length * one<float>({0.38f, 0.5f, 0.62f}));
            Panel a = p, b = p;
            if (wide) a.w = at, b.x += at, b.w -= at; else a.h = at, b.y += at, b.h -= at;
            pending.push_back(a);
            pending.push_back(b);
        } else if (!cut) {
            p.start = std::min(1.f, std::hypot(p.x + p.w / 2 - side, (p.y + p.h / 2 - s.h / 2) * 0.8f) / std::hypot(s.w, s.h * 0.4f));
            std::tie(p.across, p.down) = one(ways);
            pending.push_back(p);
        } else {
            p.start = (1 - Share) * (0.8f * p.start + 0.18f * chance(0, 1));
            panels.push_back(p);
        }
    }

    const auto scalar = [&] { return s.make.CreateScalarKeyFrameAnimation(); };
    const auto turn = scalar(), shade = scalar(), metal = scalar(), rim = scalar(), light = scalar(), dark = scalar();
    const auto shrink = s.make.CreateVector3KeyFrameAnimation();
    std::map<std::pair<int, int>, Vector3KeyFrameAnimation> moves;
    for (const auto& way : ways) moves.emplace(way, s.make.CreateVector3KeyFrameAnimation());
    const auto line = s.linear();
    for (int step = 0; step <= Steps; ++step) {
        const float at = float(step) / Steps, turned = std::clamp((at - 0.22f) / 0.67f, 0.f, 1.f), lock = std::max(0.f, (at - 0.83f) / 0.17f);
        const float opened = (1 - std::pow(1 - std::min(1.f, at / 0.18f), 3.f)) * (1 - lock * lock * lock), high = std::sin(Pi * std::min(1.f, turned / 0.86f));
        // Swings a little too far, and settles
        const float swing = std::min(1.f, turned / 0.72f), settle = std::max(0.f, (turned - 0.72f) / 0.28f);
        const float angle = 180 * (1.035f * std::pow(swing * swing * (3 - 2 * swing), 1.25f) - 0.035f * settle * settle * (3 - 2 * settle));
        turn.InsertKeyFrame(at, angle, line);
        shade.InsertKeyFrame(at, std::min(1.f, 0.2f * opened + 0.6f * std::abs(std::sin(angle * Pi / 180))), line);
        metal.InsertKeyFrame(at, std::min(1.f, opened * 4), line);
        dark.InsertKeyFrame(at, step ? 1.f : 0.f, line);
        rim.InsertKeyFrame(at, 0.5f * opened, line);
        light.InsertKeyFrame(at, std::clamp(0.75f * opened + 0.6f * std::sin(Pi * lock), 0.f, 1.f), line);
        shrink.InsertKeyFrame(at, {1 - 0.06f * opened, 1 - 0.06f * opened, 1}, line);
        const float push = slide * opened * (1 - 0.4f * high);
        for (const auto& [way, move] : moves) move.InsertKeyFrame(at, {way.first * push, way.second * push, lift * high - thick / 2 - 46 * unit * opened}, line);
    }

    const auto black = s.make.CreateColorBrush(Color{255, 0, 0, 0});
    const auto steel = s.make.CreateLinearGradientBrush();
    for (const auto& [at, grey] : std::vector<std::pair<float, int>>{{0.f, 48}, {0.45f, 136}, {0.52f, 185}, {1.f, 59}})
        steel.ColorStops().Append(s.make.CreateColorGradientStop(at, Color{255, uint8_t(grey - 5), uint8_t(grey), uint8_t(grey + 7)}));
    const auto glow = [&](float2 end) {
        const auto brush = s.make.CreateLinearGradientBrush();
        brush.EndPoint(end);
        for (const auto& [at, alpha] : std::vector<std::pair<float, int>>{{0.f, 110}, {0.05f, 45}, {0.12f, 0}, {0.88f, 0}, {0.95f, 45}, {1.f, 110}})
            brush.ColorStops().Append(s.make.CreateColorGradientStop(at, Color{uint8_t(alpha), 60, 190, 255}));
        return brush;
    };
    const auto frame = [&](float thickness, Color color) {
        const auto brush = s.make.CreateNineGridBrush();
        brush.Source(s.make.CreateColorBrush(color));
        brush.SetInsets(thickness);
        brush.IsCenterHollow(true);
        return brush;
    };
    const auto glowAcross = glow({1, 0}), glowDown = glow({0, 1});
    const auto edge = frame(1.5f * unit, Color{255, 255, 255, 255}), neon = frame(2 * unit, Color{255, 127, 227, 255});

    const auto floor = s.make.CreateContainerVisual(), space = s.make.CreateContainerVisual();
    // The perspective, looking at the middle of the screen
    const float depth = -1 / (2200 * unit);
    space.TransformMatrix(float4x4{1, 0, 0, 0, 0, 1, 0, 0, s.w / 2 * depth, s.h / 2 * depth, 1, depth, 0, 0, 0, 1});
    const auto before = s.old.Brush().as<CompositionSurfaceBrush>().Surface();
    // The first to open lie on top
    std::sort(panels.begin(), panels.end(), [](const Panel& a, const Panel& b) { return a.start > b.start; });
    const auto show = [&](const ContainerVisual& in, const CompositionBrush& brush, const ScalarKeyFrameAnimation& opacity, float2 size, float3 offset) {
        const auto visual = s.sprite(brush, size);
        visual.Offset(offset);
        visual.Opacity(0);
        visual.StartAnimation(L"Opacity", opacity);
        in.Children().InsertAtTop(visual);
        return visual;
    };
    for (const Panel& p : panels) {
        const auto& move = moves.at({p.across, p.down});
        for (const KeyFrameAnimation& animation : std::vector<KeyFrameAnimation>{turn, shade, metal, rim, light, dark, shrink, move}) {
            animation.DelayTime(s.part(p.start));
            animation.Duration(s.part(Share));
        }
        const float2 size{p.w, p.h};
        show(floor, black, dark, size, {p.x, p.y, 0});
        show(floor, glowAcross, light, size, {p.x, p.y, 0});
        show(floor, glowDown, light, size, {p.x, p.y, 0});
        show(floor, neon, light, size, {p.x, p.y, 0});

        const auto place = s.make.CreateContainerVisual(), panel = s.make.CreateContainerVisual();
        place.Offset({p.x, p.y, 0});
        space.Children().InsertAtTop(place);
        panel.Size(size);
        panel.CenterPoint({p.w / 2, p.h / 2, 0});
        panel.Offset({0, 0, -thick / 2});
        const float3 axis = chance(0, 1) < (p.w > p.h * 1.15f ? 0.75f : 0.3f) ? float3{1, 0, 0} : float3{0, 1, 0};
        panel.RotationAxis(axis);
        panel.BackfaceVisibility(CompositionBackfaceVisibility::Hidden);
        panel.StartAnimation(L"RotationAngleInDegrees", turn);
        panel.StartAnimation(L"Scale", shrink);
        panel.StartAnimation(L"Offset", move);
        place.Children().InsertAtTop(panel);
        for (const bool flat : {true, false})
            for (const float sign : {1.f, -1.f}) {
                const float deep = flat ? p.h : p.w;
                const auto rib = show(panel, steel, metal, flat ? float2{p.w, thick} : float2{thick, p.h},
                    {p.w / 2 + (flat ? 0 : sign * deep / 2), p.h / 2 - (flat ? sign * deep / 2 : 0), 0});
                rib.AnchorPoint({0.5f, 0.5f});
                rib.RotationAxis(flat ? float3{1, 0, 0} : float3{0, 1, 0});
                rib.RotationAngleInDegrees(90 * sign);
            }
        const auto face = [&](const ICompositionSurface& surface, bool back) {
            const auto picture = s.make.CreateSurfaceBrush(surface);
            picture.Stretch(CompositionStretch::None);
            picture.HorizontalAlignmentRatio(0);
            picture.VerticalAlignmentRatio(0);
            picture.Offset({-p.x, -p.y});
            const auto visual = s.sprite(picture, size);
            visual.CenterPoint({p.w / 2, p.h / 2, 0});
            visual.RotationAxis(axis);
            visual.RotationAngleInDegrees(back ? 180.f : 0.f);
            visual.Offset({0, 0, back ? -thick / 2 : thick / 2});
            show(visual, black, shade, size, {0, 0, 0});
            show(visual, edge, rim, size, {0, 0, 0});
            panel.Children().InsertAtTop(visual);
        };
        face(before, false);
        face(s.fresh.Surface(), true);
    }
    s.monitor.Children().InsertAtTop(floor);
    s.monitor.Children().InsertAtTop(space);
    // Whole once every panel is locked, without the cuts between them
    const auto whole = s.reveal();
    whole.Opacity(0);
    whole.StartAnimation(L"Opacity", frames<ScalarKeyFrameAnimation, float>(s, s.make.CreateScalarKeyFrameAnimation(), {{0.99f, 0, s.linear()}, {1, 1, s.linear()}}));
}

inline void play(const std::wstring& name, const Scene& s) {
    if (name == L"circle") circle(s);
    else if (name == L"circle_top") circleTop(s);
    else if (name == L"diamond") diamond(s);
    else if (name == L"split") split(s);
    else if (name == L"zoom") zoom(s);
    else if (name == L"hyperspeed") hyperspeed(s);
    else if (name == L"sweep") sweep(s);
    else if (name == L"drops") drops(s);
    else if (name == L"dive") dive(s);
    else if (name == L"transform") transform(s);
    else s.reveal();
}
} // namespace transitions
