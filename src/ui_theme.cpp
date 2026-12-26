#include "ui_theme.h"

#include <algorithm>

namespace ui {

GdiplusScope::GdiplusScope() noexcept {
    Gdiplus::GdiplusStartupInput input{};
    input.GdiplusVersion = 1;
    valid_ = (Gdiplus::GdiplusStartup(&token_, &input, nullptr) == Gdiplus::Ok);
}

GdiplusScope::~GdiplusScope() noexcept {
    if (valid_) {
        Gdiplus::GdiplusShutdown(token_);
    }
}

void AddRoundedRectPath(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& rect, float radius) {
    path.Reset();
    if (rect.Width <= 0.0f || rect.Height <= 0.0f) {
        return;
    }
    const float maxRadius = std::min(rect.Width, rect.Height) * 0.5f;
    const float r = std::clamp(radius, 0.0f, maxRadius);
    if (r <= 0.01f) {
        path.AddRectangle(rect);
        return;
    }
    const float d = r * 2.0f;
    path.AddArc(rect.X, rect.Y, d, d, 180.0f, 90.0f);
    path.AddArc(rect.X + rect.Width - d, rect.Y, d, d, 270.0f, 90.0f);
    path.AddArc(rect.X + rect.Width - d, rect.Y + rect.Height - d, d, d, 0.0f, 90.0f);
    path.AddArc(rect.X, rect.Y + rect.Height - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void FillRoundedRect(Gdiplus::Graphics& g, const Gdiplus::RectF& rect, float radius, const Gdiplus::Color& color) {
    if (rect.Width <= 0.0f || rect.Height <= 0.0f) {
        return;
    }
    Gdiplus::GraphicsPath path;
    AddRoundedRectPath(path, rect, radius);
    Gdiplus::SolidBrush brush(color);
    g.FillPath(&brush, &path);
}

void StrokeRoundedRect(
    Gdiplus::Graphics& g,
    const Gdiplus::RectF& rect,
    float radius,
    const Gdiplus::Color& color,
    float strokeWidth) {
    if (rect.Width <= strokeWidth || rect.Height <= strokeWidth) {
        return;
    }
    const float half = strokeWidth * 0.5f;
    const Gdiplus::RectF inset(rect.X + half, rect.Y + half, rect.Width - strokeWidth, rect.Height - strokeWidth);
    Gdiplus::GraphicsPath path;
    AddRoundedRectPath(path, inset, std::max(0.0f, radius - half));
    Gdiplus::Pen pen(color, strokeWidth);
    pen.SetAlignment(Gdiplus::PenAlignmentCenter);
    g.DrawPath(&pen, &path);
}

void FillRoundedVerticalGradient(
    Gdiplus::Graphics& g,
    const Gdiplus::RectF& rect,
    float radius,
    const Gdiplus::Color& topColor,
    const Gdiplus::Color& bottomColor) {
    if (rect.Width <= 0.0f || rect.Height <= 0.0f) {
        return;
    }
    Gdiplus::GraphicsPath path;
    AddRoundedRectPath(path, rect, radius);
    Gdiplus::LinearGradientBrush brush(
        Gdiplus::PointF(rect.X, rect.Y),
        Gdiplus::PointF(rect.X, rect.Y + rect.Height),
        topColor,
        bottomColor);
    brush.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
    g.FillPath(&brush, &path);
}

void DrawGlowDot(
    Gdiplus::Graphics& g,
    float cx,
    float cy,
    float coreRadius,
    const Gdiplus::Color& color,
    bool glow) {
    if (glow) {
        const float outer = coreRadius * 2.5f;
        Gdiplus::SolidBrush halo1(Gdiplus::Color(36, color.GetR(), color.GetG(), color.GetB()));
        g.FillEllipse(&halo1, cx - outer, cy - outer, outer * 2.0f, outer * 2.0f);
        const float mid = coreRadius * 1.65f;
        Gdiplus::SolidBrush halo2(Gdiplus::Color(70, color.GetR(), color.GetG(), color.GetB()));
        g.FillEllipse(&halo2, cx - mid, cy - mid, mid * 2.0f, mid * 2.0f);
    }
    Gdiplus::SolidBrush core(color);
    g.FillEllipse(&core, cx - coreRadius, cy - coreRadius, coreRadius * 2.0f, coreRadius * 2.0f);
}

void DrawFaderCap(
    Gdiplus::Graphics& g,
    float cx,
    float cy,
    float width,
    float height,
    bool active,
    bool dragging,
    float scale) {
    const float radius = 3.0f * scale;
    const Gdiplus::RectF cap(cx - width * 0.5f, cy - height * 0.5f, width, height);

    // Subtle grounded shadow
    const Gdiplus::RectF shadow(cap.X, cap.Y + 2.0f * scale, cap.Width, cap.Height);
    FillRoundedRect(g, shadow, radius, colors::Black(125));

    // Machined metallic body
    const Gdiplus::Color topCol = active ? Gdiplus::Color(255, 74, 74, 83) : Gdiplus::Color(255, 60, 60, 68);
    const Gdiplus::Color botCol = Gdiplus::Color(255, 32, 32, 38);
    FillRoundedVerticalGradient(g, cap, radius, topCol, botCol);

    // Top inner machined bevel highlight
    Gdiplus::Pen topHighlight(Gdiplus::Color(active ? 75 : 52, 255, 255, 255), 1.0f);
    g.DrawLine(&topHighlight, cap.X + 2.5f * scale, cap.Y + 1.2f, cap.X + cap.Width - 2.5f * scale, cap.Y + 1.2f);

    const Gdiplus::Color borderCol = dragging
        ? colors::Accent(190)
        : active ? Gdiplus::Color(255, 114, 114, 126) : Gdiplus::Color(255, 82, 82, 92);
    StrokeRoundedRect(g, cap, radius, borderCol, 1.0f);

    // Crisp center index notch
    const float notchW = std::max(1.5f, 1.6f * scale);
    const float notchTop = cap.Y + 5.0f * scale;
    const float notchBot = cap.Y + cap.Height - 5.0f * scale;
    const Gdiplus::Color notchCol = dragging ? colors::Accent() : colors::Text(230);
    Gdiplus::Pen notchPen(notchCol, notchW);
    notchPen.SetStartCap(Gdiplus::LineCapRound);
    notchPen.SetEndCap(Gdiplus::LineCapRound);
    g.DrawLine(&notchPen, cx, notchTop, cx, notchBot);
}

void DrawSlideSwitch(
    Gdiplus::Graphics& g,
    const Gdiplus::RectF& rect,
    float progress,
    bool hot,
    float scale) {
    // Minimalist industrial hardware slide switch matching DrawFaderCap:
    // dark recessed cavity + single hardware LED dot + machined metal slider block.
    const float p = std::clamp(progress, 0.0f, 1.0f);
    auto lerp = [p](float a, float b) { return a + (b - a) * p; };
    auto lerpByte = [p](int a, int b) {
        return static_cast<BYTE>(std::clamp(static_cast<int>(a + (b - a) * p + 0.5f), 0, 255));
    };

    const float slotRadius = 4.0f * scale;

    // 1. Subtle lower chassis chamfer highlight beneath the cavity
    Gdiplus::Pen bottomRim(Gdiplus::Color(20, 255, 255, 255), 1.0f);
    g.DrawLine(
        &bottomRim,
        rect.X + slotRadius,
        rect.Y + rect.Height + 0.6f,
        rect.X + rect.Width - slotRadius,
        rect.Y + rect.Height + 0.6f);

    // 2. Clean matte dark recessed cavity (#101013) with crisp border
    FillRoundedRect(g, rect, slotRadius, Gdiplus::Color(255, 16, 16, 19));
    StrokeRoundedRect(
        g, rect, slotRadius,
        hot ? Gdiplus::Color(255, 70, 70, 82) : Gdiplus::Color(255, 52, 52, 60),
        1.0f);

    const float pad = 2.0f * scale;
    const float thumbH = rect.Height - pad * 2.0f;
    const float thumbW = std::round(20.0f * scale);
    const float leftX = rect.X + pad;
    const float rightX = rect.X + rect.Width - pad - thumbW;
    const float thumbX = lerp(leftX, rightX);
    const Gdiplus::RectF thumb(thumbX, rect.Y + pad, thumbW, thumbH);
    const float thumbRadius = 3.0f * scale;
    const float cy = rect.Y + rect.Height * 0.5f;

    // 3. Hardware LED indicator dots smoothly crossfade in the exposed cavity space
    if (p < 0.99f) {
        const float dimAlpha = 1.0f - p;
        const float ledCx = (leftX + thumbW + rect.X + rect.Width) * 0.5f;
        const float dotR = 2.2f * scale;
        Gdiplus::SolidBrush dimLed(Gdiplus::Color(static_cast<BYTE>(255.0f * dimAlpha), 58, 58, 68));
        g.FillEllipse(&dimLed, ledCx - dotR, cy - dotR, dotR * 2.0f, dotR * 2.0f);
    }
    if (p > 0.01f) {
        const float ledCx = (rect.X + rightX) * 0.5f;
        const float coreR = 2.5f * scale;
        const float outerR = coreR * 2.5f;
        const float midR = coreR * 1.65f;
        Gdiplus::SolidBrush halo1(Gdiplus::Color(static_cast<BYTE>(36.0f * p), 255, 87, 34));
        g.FillEllipse(&halo1, ledCx - outerR, cy - outerR, outerR * 2.0f, outerR * 2.0f);
        Gdiplus::SolidBrush halo2(Gdiplus::Color(static_cast<BYTE>(70.0f * p), 255, 87, 34));
        g.FillEllipse(&halo2, ledCx - midR, cy - midR, midR * 2.0f, midR * 2.0f);
        Gdiplus::SolidBrush core(Gdiplus::Color(static_cast<BYTE>(255.0f * p), 255, 87, 34));
        g.FillEllipse(&core, ledCx - coreR, cy - coreR, coreR * 2.0f, coreR * 2.0f);
    }

    // 4. Subtle grounded shadow beneath the raised metal slider block
    const Gdiplus::RectF thumbShadow(thumb.X, thumb.Y + 1.2f * scale, thumb.Width, thumb.Height);
    FillRoundedRect(g, thumbShadow, thumbRadius, colors::Black(120));

    // 5. Machined metallic slider block (same material language as DrawFaderCap)
    const BYTE topR = lerpByte(hot ? 74 : 62, 74);
    const BYTE topG = lerpByte(hot ? 74 : 62, 74);
    const BYTE topB = lerpByte(hot ? 83 : 70, 83);
    const BYTE botR = lerpByte(36, 42);
    const BYTE botG = lerpByte(36, 42);
    const BYTE botB = lerpByte(42, 49);
    FillRoundedVerticalGradient(
        g, thumb, thumbRadius,
        Gdiplus::Color(255, topR, topG, topB),
        Gdiplus::Color(255, botR, botG, botB));

    // Top inner machined bevel highlight
    Gdiplus::Pen specular(Gdiplus::Color(lerpByte(52, 72), 255, 255, 255), 1.0f);
    g.DrawLine(
        &specular,
        thumb.X + 2.5f * scale,
        thumb.Y + 1.2f,
        thumb.X + thumb.Width - 2.5f * scale,
        thumb.Y + 1.2f);

    // Crisp outer rim
    const BYTE borderBase = lerpByte(hot ? 102 : 84, 102);
    const BYTE borderBlue = lerpByte(hot ? 114 : 96, 114);
    StrokeRoundedRect(g, thumb, thumbRadius, Gdiplus::Color(255, borderBase, borderBase, borderBlue), 1.0f);

    // Single razor-sharp center index notch (mirrors fader cap notch)
    const float nx = thumb.X + thumb.Width * 0.5f;
    const float nTop = thumb.Y + 4.0f * scale;
    const float nBot = thumb.Y + thumb.Height - 4.0f * scale;
    const Gdiplus::Color notchColor(
        lerpByte(210, 240),
        lerpByte(138, 245),
        lerpByte(138, 245),
        lerpByte(148, 247));
    Gdiplus::Pen notchPen(notchColor, std::max(1.4f, 1.5f * scale));
    notchPen.SetStartCap(Gdiplus::LineCapRound);
    notchPen.SetEndCap(Gdiplus::LineCapRound);
    g.DrawLine(&notchPen, nx, nTop, nx, nBot);
}

void DrawChevronIcon(
    Gdiplus::Graphics& g,
    float cx,
    float cy,
    float size,
    bool up,
    const Gdiplus::Color& color,
    float stroke) {
    Gdiplus::Pen pen(color, stroke);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);

    const float hw = size * 0.36f;
    const float hh = size * 0.19f;
    const float dir = up ? -1.0f : 1.0f;
    Gdiplus::PointF pts[3] = {
        {cx - hw, cy - hh * dir},
        {cx, cy + hh * dir},
        {cx + hw, cy - hh * dir},
    };
    g.DrawLines(&pen, pts, 3);
}

void DrawStopIcon(Gdiplus::Graphics& g, float cx, float cy, float size, const Gdiplus::Color& color) {
    const float side = size * 0.78f;
    const Gdiplus::RectF rect(cx - side * 0.5f, cy - side * 0.5f, side, side);
    FillRoundedRect(g, rect, side * 0.22f, color);
}

void DrawCheckIcon(Gdiplus::Graphics& g, float cx, float cy, float size, const Gdiplus::Color& color, float stroke) {
    Gdiplus::Pen pen(color, stroke);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);

    Gdiplus::PointF pts[3] = {
        {cx - size * 0.32f, cy + size * 0.02f},
        {cx - size * 0.08f, cy + size * 0.28f},
        {cx + size * 0.34f, cy - size * 0.26f},
    };
    g.DrawLines(&pen, pts, 3);
}

} // namespace ui
