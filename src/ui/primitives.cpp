#include "ui/primitives.h"

#include <cmath>
#include <cwchar>

#include <wrl/client.h>

#include "ui/theme.h"

namespace bruma::ui {

D2D1_ROUNDED_RECT RoundedRect(const D2D1_RECT_F& rect, float radius) {
    const float scaled = radius * theme::CornerScale();
    return D2D1::RoundedRect(rect, scaled, scaled);
}

void FillPill(ID2D1DeviceContext* context, ID2D1Brush* brush, const D2D1_ROUNDED_RECT& shape) {
    if (context && brush) context->FillRoundedRectangle(shape, brush);
}

void StrokePill(ID2D1DeviceContext* context, ID2D1Brush* brush, const D2D1_ROUNDED_RECT& shape,
                float width) {
    if (context && brush) context->DrawRoundedRectangle(shape, brush, width);
}

void DrawGlyph(ID2D1DeviceContext* context, const wchar_t* text, IDWriteTextFormat* format,
               ID2D1Brush* brush, const D2D1_RECT_F& rect) {
    if (!context || !text || !*text || !format || !brush) return;
    context->DrawTextW(text, static_cast<UINT32>(wcslen(text)), format, rect, brush);
}

void FillEllipseWithBitmap(ID2D1DeviceContext* context, ID2D1Bitmap* bitmap,
                           const D2D1_ELLIPSE& disc) {
    if (!context || !bitmap) return;
    Microsoft::WRL::ComPtr<ID2D1BitmapBrush1> brush;
    if (FAILED(context->CreateBitmapBrush(
            bitmap,
            D2D1::BitmapBrushProperties1(D2D1_EXTEND_MODE_CLAMP, D2D1_EXTEND_MODE_CLAMP,
                                         D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC),
            brush.GetAddressOf()))) {
        return;
    }
    const D2D1_SIZE_F size = bitmap->GetSize();
    const float scale = disc.radiusX * 2.0f / size.width;
    brush->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) *
                        D2D1::Matrix3x2F::Translation(disc.point.x - disc.radiusX,
                                                      disc.point.y - disc.radiusY));
    context->FillEllipse(disc, brush.Get());
}

void DrawDot(ID2D1DeviceContext* context, ID2D1Brush* brush, D2D1_POINT_2F center, float radius) {
    if (!context || !brush) return;
    context->FillEllipse(D2D1::Ellipse(center, radius, radius), brush);
}

void DrawSlash(ID2D1DeviceContext* context, ID2D1Brush* brush, const D2D1_RECT_F& rect,
               float width, float inset) {
    if (!context || !brush) return;
    context->DrawLine(D2D1::Point2F(rect.left + inset, rect.bottom - inset),
                      D2D1::Point2F(rect.right - inset, rect.top + inset), brush, width);
}

void DrawRing(ID2D1DeviceContext* context, ID2D1StrokeStyle* cap, D2D1_POINT_2F center,
              float radius, float fraction, ID2D1Brush* brush, float width) {
    if (fraction <= 0.0f) return;
    if (fraction >= 0.999f) {
        context->DrawEllipse(D2D1::Ellipse(center, radius, radius), brush, width);
        return;
    }
    Microsoft::WRL::ComPtr<ID2D1Factory> factory;
    context->GetFactory(factory.GetAddressOf());
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> path;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (!factory || FAILED(factory->CreatePathGeometry(path.GetAddressOf())) ||
        FAILED(path->Open(sink.GetAddressOf()))) {
        return;
    }
    constexpr float kPi = 3.14159265f;
    const float angle = fraction * 2.0f * kPi;
    sink->BeginFigure(D2D1::Point2F(center.x, center.y - radius), D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddArc(D2D1::ArcSegment(
        D2D1::Point2F(center.x + radius * std::sin(angle), center.y - radius * std::cos(angle)),
        D2D1::SizeF(radius, radius), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE,
        angle > kPi ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL));
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    if (SUCCEEDED(sink->Close())) context->DrawGeometry(path.Get(), brush, width, cap);
}

} // namespace bruma::ui
