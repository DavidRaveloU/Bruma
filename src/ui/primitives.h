#pragma once
#include <d2d1_1.h>
#include <dwrite.h>

namespace bruma::ui {

D2D1_ROUNDED_RECT RoundedRect(const D2D1_RECT_F& rect, float radius);

void FillPill(ID2D1DeviceContext* context, ID2D1Brush* brush, const D2D1_ROUNDED_RECT& shape);

void StrokePill(ID2D1DeviceContext* context, ID2D1Brush* brush, const D2D1_ROUNDED_RECT& shape,
                float width);

// Draws text centered inside `rect`. The format must already be centered.
void DrawGlyph(ID2D1DeviceContext* context, const wchar_t* text, IDWriteTextFormat* format,
               ID2D1Brush* brush, const D2D1_RECT_F& rect);

void DrawDot(ID2D1DeviceContext* context, ID2D1Brush* brush, D2D1_POINT_2F center, float radius);

} // namespace bruma::ui
