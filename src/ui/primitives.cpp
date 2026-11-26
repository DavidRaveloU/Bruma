#include "ui/primitives.h"

#include <cwchar>

#include <wrl/client.h>

namespace bruma::ui {

D2D1_ROUNDED_RECT RoundedRect(const D2D1_RECT_F& rect, float radius) {
    return D2D1::RoundedRect(rect, radius, radius);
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

} // namespace bruma::ui
