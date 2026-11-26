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

// Fills `disc` with `bitmap`, scaled to the disc's bounding square. For round avatars.
void FillEllipseWithBitmap(ID2D1DeviceContext* context, ID2D1Bitmap* bitmap,
                           const D2D1_ELLIPSE& disc);

void DrawDot(ID2D1DeviceContext* context, ID2D1Brush* brush, D2D1_POINT_2F center, float radius);

// An arc covering `fraction` (0..1) of a circle, from 12 o'clock clockwise: the share of
// a countdown still to go. `cap` may be null (butt ends).
void DrawRing(ID2D1DeviceContext* context, ID2D1StrokeStyle* cap, D2D1_POINT_2F center,
              float radius, float fraction, ID2D1Brush* brush, float width);

// Draws a diagonal slash from the bottom-left to the top-right of `rect`, inset by
// `inset` on every side so it stays clear of whatever the rect contains.
void DrawSlash(ID2D1DeviceContext* context, ID2D1Brush* brush, const D2D1_RECT_F& rect,
               float width, float inset);

} // namespace bruma::ui
