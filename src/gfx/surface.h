#pragma once
#include <windows.h>

#include <d2d1_3.h>

#include "gfx/device.h"

namespace bruma::gfx {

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
        if (!surface_) return false;

        POINT offset{};
        Microsoft::WRL::ComPtr<IUnknown> object;
        HRESULT hr = surface_->BeginDraw(nullptr, __uuidof(ID2D1DeviceContext),
                                         reinterpret_cast<void**>(object.GetAddressOf()), &offset);
        if (FAILED(hr)) {
            LogFailure(L"BeginDraw", hr);
            return false;
        }

        Microsoft::WRL::ComPtr<ID2D1DeviceContext> context;
        hr = object.As(&context);
        if (FAILED(hr)) {
            LogFailure(L"As(ID2D1DeviceContext)", hr);
            surface_->EndDraw();
            return false;
        }

        const float scale = 96.0f / dpi_;
        context->SetDpi(dpi_, dpi_);
        context->SetTransform(
            D2D1::Matrix3x2F::Translation(offset.x * scale, offset.y * scale));
        context->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

        fn(context.Get(), widthPx_ * scale, heightPx_ * scale);

        hr = context->EndDraw();
        context.Reset();
        if (FAILED(hr)) {
            LogFailure(L"context EndDraw", hr);
            surface_->EndDraw();
            return false;
        }
        hr = surface_->EndDraw();
        if (FAILED(hr)) {
            LogFailure(L"surface EndDraw", hr);
            return false;
        }

        device.comp->Commit();
        return true;
    }

    int WidthPx() const { return widthPx_; }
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
