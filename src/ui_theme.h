#pragma once

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

namespace ui {

// Dark Studio Hardware palette
inline constexpr COLORREF kColorRefBg         = RGB(12, 15, 14);
inline constexpr COLORREF kColorRefCard       = RGB(20, 25, 23);
inline constexpr COLORREF kColorRefControl    = RGB(27, 34, 31);
inline constexpr COLORREF kColorRefBorder     = RGB(35, 44, 40);
inline constexpr COLORREF kColorRefText       = RGB(233, 238, 235);
inline constexpr COLORREF kColorRefSubtle     = RGB(138, 152, 145);
inline constexpr COLORREF kColorRefDim        = RGB(94, 108, 101);
inline constexpr COLORREF kColorRefAccent     = RGB(124, 226, 167);
inline constexpr COLORREF kColorRefAccentDark = RGB(11, 20, 15);
inline constexpr COLORREF kColorRefWarning    = RGB(242, 201, 119);
inline constexpr COLORREF kColorRefError      = RGB(242, 129, 119);

namespace colors {
inline Gdiplus::Color Bg(BYTE a = 255)          { return Gdiplus::Color(a, 12, 15, 14); }
inline Gdiplus::Color Card(BYTE a = 255)        { return Gdiplus::Color(a, 20, 25, 23); }
inline Gdiplus::Color CardHover(BYTE a = 255)   { return Gdiplus::Color(a, 25, 31, 28); }
inline Gdiplus::Color Control(BYTE a = 255)     { return Gdiplus::Color(a, 27, 34, 31); }
inline Gdiplus::Color ControlHover(BYTE a = 255){ return Gdiplus::Color(a, 34, 43, 39); }
inline Gdiplus::Color Border(BYTE a = 255)      { return Gdiplus::Color(a, 35, 44, 40); }
inline Gdiplus::Color BorderStrong(BYTE a = 255){ return Gdiplus::Color(a, 54, 68, 61); }
inline Gdiplus::Color Divider(BYTE a = 255)     { return Gdiplus::Color(a, 30, 38, 34); }
inline Gdiplus::Color Track(BYTE a = 255)       { return Gdiplus::Color(a, 11, 14, 13); }
inline Gdiplus::Color Text(BYTE a = 255)        { return Gdiplus::Color(a, 233, 238, 235); }
inline Gdiplus::Color Subtle(BYTE a = 255)      { return Gdiplus::Color(a, 138, 152, 145); }
inline Gdiplus::Color Dim(BYTE a = 255)         { return Gdiplus::Color(a, 94, 108, 101); }
inline Gdiplus::Color Accent(BYTE a = 255)      { return Gdiplus::Color(a, 124, 226, 167); }
inline Gdiplus::Color AccentTop(BYTE a = 255)   { return Gdiplus::Color(a, 134, 234, 176); }
inline Gdiplus::Color AccentBottom(BYTE a = 255){ return Gdiplus::Color(a, 108, 216, 154); }
inline Gdiplus::Color AccentDeep(BYTE a = 255)  { return Gdiplus::Color(a, 69, 184, 122); }
inline Gdiplus::Color AccentDark(BYTE a = 255)  { return Gdiplus::Color(a, 11, 20, 15); }
inline Gdiplus::Color AccentTint(BYTE a = 255)  { return Gdiplus::Color(a, 26, 48, 36); }
inline Gdiplus::Color Warning(BYTE a = 255)     { return Gdiplus::Color(a, 242, 201, 119); }
inline Gdiplus::Color Error(BYTE a = 255)       { return Gdiplus::Color(a, 242, 129, 119); }
inline Gdiplus::Color ErrorTint(BYTE a = 255)   { return Gdiplus::Color(a, 54, 28, 26); }
inline Gdiplus::Color White(BYTE a = 255)       { return Gdiplus::Color(a, 255, 255, 255); }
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
void FillRoundedHorizontalGradient(
    Gdiplus::Graphics& g,
    const Gdiplus::RectF& rect,
    float radius,
    const Gdiplus::Color& leftColor,
    const Gdiplus::Color& rightColor);

void DrawGlowDot(
    Gdiplus::Graphics& g,
    float cx,
    float cy,
    float coreRadius,
    const Gdiplus::Color& color,
    bool glow = true);

void DrawMicIcon(Gdiplus::Graphics& g, float cx, float cy, float size, const Gdiplus::Color& color, float stroke = 1.5f);
void DrawChevronIcon(
    Gdiplus::Graphics& g,
    float cx,
    float cy,
    float size,
    bool up,
    const Gdiplus::Color& color,
    float stroke = 1.6f);
void DrawWaveIcon(Gdiplus::Graphics& g, float cx, float cy, float size, const Gdiplus::Color& color, float stroke = 1.8f);
void DrawStopIcon(Gdiplus::Graphics& g, float cx, float cy, float size, const Gdiplus::Color& color);
void DrawCheckIcon(Gdiplus::Graphics& g, float cx, float cy, float size, const Gdiplus::Color& color, float stroke = 1.8f);

inline Gdiplus::RectF ToRectF(const RECT& r) noexcept {
    return Gdiplus::RectF(
        static_cast<float>(r.left),
        static_cast<float>(r.top),
        static_cast<float>(r.right - r.left),
        static_cast<float>(r.bottom - r.top));
}

} // namespace ui
