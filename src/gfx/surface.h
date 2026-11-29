#pragma once
#include <windows.h>

#include <d2d1_3.h>

#include "gfx/device.h"

namespace bruma::gfx {

// Logs a failed step of drawing into a composition surface.
void LogDrawFailure(const wchar_t* stage, HRESULT hr);

// Draws into one DirectComposition surface: `fn(context, widthDip, heightDip)` gets a
// device context already targeted at it and sized in DIPs, cleared to transparent, so
// painting code never touches pixels. Shared by Surface and the carousel's layers.
template <class Fn>
bool DrawOnSurface(Device& device, IDCompositionSurface* surface, float dpi, int widthPx,
                   int heightPx, Fn&& fn) {
    if (!surface) return false;

    POINT offset{};
    Microsoft::WRL::ComPtr<IUnknown> object;
    HRESULT hr = surface->BeginDraw(nullptr, __uuidof(ID2D1DeviceContext),
                                     reinterpret_cast<void**>(object.GetAddressOf()), &offset);
    if (FAILED(hr)) {
        LogDrawFailure(L"BeginDraw", hr);
        return false;
    }

    Microsoft::WRL::ComPtr<ID2D1DeviceContext> context;
    hr = object.As(&context);
    if (FAILED(hr)) {
        LogDrawFailure(L"As(ID2D1DeviceContext)", hr);
        surface->EndDraw();
        return false;
    }

    const float scale = 96.0f / dpi;
    context->SetDpi(dpi, dpi);
    context->SetTransform(
        D2D1::Matrix3x2F::Translation(offset.x * scale, offset.y * scale));
    context->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

    fn(context.Get(), widthPx * scale, heightPx * scale);

    hr = context->EndDraw();
    context.Reset();
    if (FAILED(hr)) {
        LogDrawFailure(L"context EndDraw", hr);
        surface->EndDraw();
        return false;
    }
    hr = surface->EndDraw();
    if (FAILED(hr)) {
        LogDrawFailure(L"surface EndDraw", hr);
        return false;
    }

    device.comp->Commit();
    return true;
}

// A DirectComposition surface bound to one HWND: per-pixel alpha, no redirection
// bitmap, no WS_EX_LAYERED. Draw() hands you a device context already targeted at
// the surface and sized in DIPs, so painting code never touches pixels.
class Surface {
public:
    bool Attach(Device& device, HWND hwnd, int widthPx, int heightPx, float dpi);
    bool Resize(Device& device, int widthPx, int heightPx);
    bool Detach(Device& device);

    template <class Fn>
    bool Draw(Device& device, Fn&& fn) {
        return DrawOnSurface(device, surface_.Get(), dpi_, widthPx_, heightPx_, static_cast<Fn&&>(fn));
    }

    // The root visual, for effects that add child visuals over the surface (gfx::Carousel).
    IDCompositionVisual* Root() const { return visual_.Get(); }

    // Fades the whole surface and scales it about its top-right corner. It runs on
    // the compositor, so an animation never repaints the content.
    // `pivotX` is where along the width the scaling is anchored: 1 is the right
    // edge (the default, for panels that hang from the right), 0.5 the middle.
    bool SetMotion(Device& device, float opacity, float scale, float pivotX = 1.0f);

    // Opens (0 -> 1, ease-out) or closes (1 -> 0, ease-in) the surface over
    // `durationMs`, scaling from `scaleFrom` to 1. Both curves are cubics handed to
    // the compositor, which evaluates them without the app waking up: no timer, no
    // repaint (ADR 0003). The caller learns it is over from its own one-shot timer.
    bool Animate(Device& device, bool opening, int durationMs, float scaleFrom,
                 float pivotX = 1.0f);

    // Like Animate, but the surface slides in from (or out to) `offsetPx` to the
    // right instead of scaling. Used by banners that arrive on their own.
    bool Slide(Device& device, bool opening, int durationMs, float offsetPx);

    int WidthPx() const { return widthPx_; }
    // Moves the picture inside its window, in pixels (0, 0 is the window's top-left). A window that is
    // about to change size uses it so the old picture does not sit in a corner until the new one is drawn.
    bool SetOffset(Device& device, float xPx, float yPx);
    int HeightPx() const { return heightPx_; }
    bool Valid() const { return surface_ != nullptr; }

private:
    static void LogFailure(const wchar_t* stage, HRESULT hr);
    bool CreateSurface(Device& device, int widthPx, int heightPx);

    Microsoft::WRL::ComPtr<IDCompositionTarget> target_;
    Microsoft::WRL::ComPtr<IDCompositionVisual> visual_;
    Microsoft::WRL::ComPtr<IDCompositionSurface> surface_;
    float dpi_ = 96.0f;
    int widthPx_ = 0;
    int heightPx_ = 0;
};

} // namespace bruma::gfx
