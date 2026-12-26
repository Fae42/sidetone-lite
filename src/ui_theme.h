#pragma once

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

namespace ui {

// Teenage Engineering / Dieter Rams matte industrial graphite palette
inline constexpr COLORREF kColorRefBg          = RGB(22, 22, 24);
inline constexpr COLORREF kColorRefDisplay     = RGB(14, 14, 16);
inline constexpr COLORREF kColorRefKeycap      = RGB(32, 32, 36);
inline constexpr COLORREF kColorRefBorder      = RGB(42, 42, 47);
inline constexpr COLORREF kColorRefText        = RGB(245, 245, 247);
inline constexpr COLORREF kColorRefSubtle      = RGB(138, 138, 148);
inline constexpr COLORREF kColorRefDim         = RGB(92, 92, 102);
inline constexpr COLORREF kColorRefAccent      = RGB(255, 87, 34);   // #FF5722 signal orange
inline constexpr COLORREF kColorRefKeycapLight = RGB(239, 239, 242); // #EFEFF2 off-white keycap
inline constexpr COLORREF kColorRefKeycapText  = RGB(20, 20, 22);

namespace colors {
inline Gdiplus::Color Bg(BYTE a = 255)             { return Gdiplus::Color(a, 22, 22, 24); }
inline Gdiplus::Color Display(BYTE a = 255)        { return Gdiplus::Color(a, 14, 14, 16); }
inline Gdiplus::Color DisplayBorder(BYTE a = 255)  { return Gdiplus::Color(a, 37, 37, 42); }
inline Gdiplus::Color Keycap(BYTE a = 255)         { return Gdiplus::Color(a, 32, 32, 36); }
inline Gdiplus::Color KeycapHover(BYTE a = 255)    { return Gdiplus::Color(a, 40, 40, 46); }
inline Gdiplus::Color KeycapPress(BYTE a = 255)    { return Gdiplus::Color(a, 26, 26, 30); }
inline Gdiplus::Color KeycapBorder(BYTE a = 255)   { return Gdiplus::Color(a, 50, 50, 56); }
inline Gdiplus::Color KeycapBevel(BYTE a = 255)    { return Gdiplus::Color(a, 14, 14, 16); }
inline Gdiplus::Color KeycapLightTop(BYTE a = 255) { return Gdiplus::Color(a, 246, 246, 248); }
inline Gdiplus::Color KeycapLightBot(BYTE a = 255) { return Gdiplus::Color(a, 226, 226, 230); }
inline Gdiplus::Color KeycapLightHot(BYTE a = 255) { return Gdiplus::Color(a, 255, 255, 255); }
inline Gdiplus::Color Border(BYTE a = 255)         { return Gdiplus::Color(a, 42, 42, 47); }
inline Gdiplus::Color BorderStrong(BYTE a = 255)   { return Gdiplus::Color(a, 68, 68, 77); }
inline Gdiplus::Color Track(BYTE a = 255)          { return Gdiplus::Color(a, 11, 11, 13); }
inline Gdiplus::Color LedOff(BYTE a = 255)         { return Gdiplus::Color(a, 29, 29, 33); }
inline Gdiplus::Color LedOn(BYTE a = 255)          { return Gdiplus::Color(a, 239, 239, 242); }
inline Gdiplus::Color TickMinor(BYTE a = 255)      { return Gdiplus::Color(a, 58, 58, 66); }
inline Gdiplus::Color TickMajor(BYTE a = 255)      { return Gdiplus::Color(a, 122, 122, 132); }
inline Gdiplus::Color Text(BYTE a = 255)           { return Gdiplus::Color(a, 245, 245, 247); }
inline Gdiplus::Color Subtle(BYTE a = 255)         { return Gdiplus::Color(a, 138, 138, 148); }
inline Gdiplus::Color Dim(BYTE a = 255)            { return Gdiplus::Color(a, 92, 92, 102); }
inline Gdiplus::Color Accent(BYTE a = 255)         { return Gdiplus::Color(a, 255, 87, 34); }
inline Gdiplus::Color TrackFill(BYTE a = 255)      { return Gdiplus::Color(a, 184, 184, 194); } // #B8B8C2 neutral silver
inline Gdiplus::Color White(BYTE a = 255)          { return Gdiplus::Color(a, 255, 255, 255); }
inline Gdiplus::Color Black(BYTE a = 255)          { return Gdiplus::Color(a, 0, 0, 0); }
} // namespace colors

class GdiplusScope {
public:
    GdiplusScope() noexcept;
    ~GdiplusScope() noexcept;
    GdiplusScope(const GdiplusScope&) = delete;
    GdiplusScope& operator=(const GdiplusScope&) = delete;
    bool valid() const noexcept { return valid_; }

private:
    ULONG_PTR token_ = 0;
    bool valid_ = false;
};

void AddRoundedRectPath(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect, float radius);
void FillRoundedRect(Gdiplus::Graphics& g, const Gdiplus::RectF& rect, float radius, const Gdiplus::Color& color);
void StrokeRoundedRect(
    Gdiplus::Graphics& g,
    const Gdiplus::RectF& rect,
    float radius,
    const Gdiplus::Color& color,
    float strokeWidth = 1.0f);
void FillRoundedVerticalGradient(
    Gdiplus::Graphics& g,
    const Gdiplus::RectF& rect,
    float radius,
    const Gdiplus::Color& topColor,
    const Gdiplus::Color& bottomColor);
void DrawGlowDot(
    Gdiplus::Graphics& g,
    float cx,
    float cy,
    float coreRadius,
    const Gdiplus::Color& color,
    bool glow = true);
void DrawFaderCap(
    Gdiplus::Graphics& g,
    float cx,
    float cy,
    float width,
    float height,
    bool active,
    bool dragging,
    float scale);
void DrawSlideSwitch(
    Gdiplus::Graphics& g,
    const Gdiplus::RectF& rect,
    float progress,
    bool hot,
    float scale);
void DrawChevronIcon(
    Gdiplus::Graphics& g,
    float cx,
    float cy,
    float size,
    bool up,
    const Gdiplus::Color& color,
    float stroke = 1.5f);
void DrawStopIcon(Gdiplus::Graphics& g, float cx, float cy, float size, const Gdiplus::Color& color);
void DrawCheckIcon(Gdiplus::Graphics& g, float cx, float cy, float size, const Gdiplus::Color& color, float stroke = 1.7f);

inline Gdiplus::RectF ToRectF(const RECT& r) noexcept {
    return Gdiplus::RectF(
        static_cast<float>(r.left),
        static_cast<float>(r.top),
        static_cast<float>(r.right - r.left),
        static_cast<float>(r.bottom - r.top));
}

} // namespace ui
