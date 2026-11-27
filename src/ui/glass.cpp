#include "ui/glass.h"

#include <wrl/client.h>

#include "ui/primitives.h"

namespace bruma::ui {

namespace {

using Microsoft::WRL::ComPtr;

ComPtr<ID2D1LinearGradientBrush> Vertical(ID2D1DeviceContext* context, float top, float bottom, D2D1_COLOR_F from,
                                          D2D1_COLOR_F to) {
    const D2D1_GRADIENT_STOP stops[2] = {{0.0f, from}, {1.0f, to}};
    ComPtr<ID2D1GradientStopCollection> collection;
    ComPtr<ID2D1LinearGradientBrush> brush;
    context->CreateGradientStopCollection(stops, 2, collection.GetAddressOf());
    if (collection) {
        context->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, top), D2D1::Point2F(0, bottom)), collection.Get(),
            brush.GetAddressOf());
    }
    return brush;
}

} // namespace

void DrawGlass(ID2D1DeviceContext* context, const D2D1_RECT_F& rect, float radius) {
    if (ComPtr<ID2D1LinearGradientBrush> body =
            Vertical(context, rect.top, rect.bottom, D2D1::ColorF(0x23394A, 0.76f), D2D1::ColorF(0x0A141B, 0.90f))) {
        FillPill(context, body.Get(), RoundedRect(rect, radius));
    }
    const D2D1_RECT_F inset = D2D1::RectF(rect.left + 0.5f, rect.top + 0.5f, rect.right - 0.5f, rect.bottom - 0.5f);
    if (ComPtr<ID2D1LinearGradientBrush> rim =
            Vertical(context, rect.top, rect.bottom, D2D1::ColorF(0xFFFFFF, 0.40f), D2D1::ColorF(0xFFFFFF, 0.07f))) {
        StrokePill(context, rim.Get(), RoundedRect(inset, radius), 1.0f);
    }
    ComPtr<ID2D1SolidColorBrush> light;
    context->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f), light.GetAddressOf());
    if (light) {
        context->DrawLine(D2D1::Point2F(rect.left + radius, rect.top + 1.5f),
                          D2D1::Point2F(rect.right - radius, rect.top + 1.5f), light.Get(), 1.0f);
    }
}

void DrawGlassShadow(ID2D1DeviceContext* context, const D2D1_RECT_F& rect, float radius, float strength, float drop) {
    ComPtr<ID2D1SolidColorBrush> ink;
    context->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, strength), ink.GetAddressOf());
    if (!ink) return;
    for (int k = 9; k >= 0; --k) {
        const float grow = k * 2.4f;
        FillPill(context, ink.Get(),
                 RoundedRect(D2D1::RectF(rect.left - grow, rect.top - grow * 0.5f + drop, rect.right + grow,
                                         rect.bottom + grow * 0.8f + drop),
                             radius + grow));
    }
}

} // namespace bruma::ui
