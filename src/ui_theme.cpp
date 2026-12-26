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

void FillRoundedHorizontalGradient(
    Gdiplus::Graphics& g,
    const Gdiplus::RectF& rect,
    float radius,
    const Gdiplus::Color& leftColor,
    const Gdiplus::Color& rightColor) {
    if (rect.Width <= 0.0f || rect.Height <= 0.0f) {
        return;
    }
    Gdiplus::GraphicsPath path;
    AddRoundedRectPath(path, rect, radius);
    Gdiplus::LinearGradientBrush brush(
        Gdiplus::PointF(rect.X, rect.Y),
        Gdiplus::PointF(rect.X + rect.Width, rect.Y),
        leftColor,
        rightColor);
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
        const float outer = coreRadius * 2.4f;
        Gdiplus::SolidBrush halo1(Gdiplus::Color(32, color.GetR(), color.GetG(), color.GetB()));
        g.FillEllipse(&halo1, cx - outer, cy - outer, outer * 2.0f, outer * 2.0f);
        const float mid = coreRadius * 1.65f;
        Gdiplus::SolidBrush halo2(Gdiplus::Color(60, color.GetR(), color.GetG(), color.GetB()));
        g.FillEllipse(&halo2, cx - mid, cy - mid, mid * 2.0f, mid * 2.0f);
    }
    Gdiplus::SolidBrush core(color);
    g.FillEllipse(&core, cx - coreRadius, cy - coreRadius, coreRadius * 2.0f, coreRadius * 2.0f);
}

void DrawMicIcon(Gdiplus::Graphics& g, float cx, float cy, float size, const Gdiplus::Color& color, float stroke) {
    Gdiplus::Pen pen(color, stroke);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);

    const float capW = size * 0.36f;
    const float capH = size * 0.56f;
    const Gdiplus::RectF capsule(cx - capW * 0.5f, cy - size * 0.44f, capW, capH);
    Gdiplus::GraphicsPath capPath;
    AddRoundedRectPath(capPath, capsule, capW * 0.5f);
    g.DrawPath(&pen, &capPath);

    const float cradleW = size * 0.68f;
    const float cradleH = size * 0.52f;
    const float cradleY = cy - size * 0.24f;
    g.DrawArc(&pen, cx - cradleW * 0.5f, cradleY, cradleW, cradleH, 0.0f, 180.0f);

    const float stemTop = cradleY + cradleH;
    const float stemBottom = cy + size * 0.44f;
    g.DrawLine(&pen, cx, stemTop, cx, stemBottom);
    g.DrawLine(&pen, cx - size * 0.22f, stemBottom, cx + size * 0.22f, stemBottom);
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

    const float hw = size * 0.38f;
    const float hh = size * 0.20f;
    const float dir = up ? -1.0f : 1.0f;
    Gdiplus::PointF pts[3] = {
        {cx - hw, cy - hh * dir},
        {cx, cy + hh * dir},
        {cx + hw, cy - hh * dir},
    };
    g.DrawLines(&pen, pts, 3);
}

void DrawWaveIcon(Gdiplus::Graphics& g, float cx, float cy, float size, const Gdiplus::Color& color, float stroke) {
    Gdiplus::Pen pen(color, stroke);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);

    const float step = size * 0.26f;
    const float heights[5] = {0.18f, 0.40f, 0.52f, 0.34f, 0.16f};
    for (int i = 0; i < 5; ++i) {
        const float x = cx + static_cast<float>(i - 2) * step;
        const float h = size * heights[i];
        g.DrawLine(&pen, x, cy - h, x, cy + h);
    }
}

void DrawStopIcon(Gdiplus::Graphics& g, float cx, float cy, float size, const Gdiplus::Color& color) {
    const float side = size * 0.72f;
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
