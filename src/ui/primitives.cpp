#include "ui/primitives.h"

#include <cwchar>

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
