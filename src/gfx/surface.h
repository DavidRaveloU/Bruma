#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <dcomp.h>
#include <d2d1_1.h>
#include <d2d1_3.h>
#include <wrl/client.h>

namespace gfx {

using Microsoft::WRL::ComPtr;

// Debug tracing used while bringing the compositor up.
void LogStage(const wchar_t* what, HRESULT hr);

// Process-wide GPU/composition device.
struct Device {
    ComPtr<ID3D11Device>        d3d;
    ComPtr<IDXGIDevice>         dxgi;
    ComPtr<ID2D1Factory1>       d2dFactory;
    ComPtr<ID2D1Device>         d2dDevice;
    ComPtr<IDCompositionDevice> comp;

    bool Create();
};

// A DirectComposition surface bound to one HWND (per-pixel alpha, no redirection bitmap).
// Draw() gives you a device context already targeted at the surface, in DIPs.
class Surface {
public:
    bool Attach(Device& dev, HWND hwnd, int pxW, int pxH, float dpi);
    bool Resize(Device& dev, int pxW, int pxH);
    bool Detach(Device& dev);

    template <class Fn>
    bool Draw(Device& dev, Fn&& fn) {
        if (!surface_) return false;

        POINT offset{};
        ComPtr<IUnknown> obj;
        const RECT full{0, 0, pxW_, pxH_};
        HRESULT hr = surface_->BeginDraw(&full, __uuidof(ID2D1DeviceContext),
                                         reinterpret_cast<void**>(obj.GetAddressOf()), &offset);
        if (FAILED(hr)) {
            LogStage(L"BeginDraw", hr);
            return false;
        }

        ComPtr<ID2D1DeviceContext> ctx;
        hr = obj.As(&ctx);
        if (FAILED(hr)) {
            LogStage(L"As(ID2D1DeviceContext)", hr);
            surface_->EndDraw();
            return false;
        }

        const float scale = 96.0f / dpi_;
        ctx->SetDpi(dpi_, dpi_);
        ctx->SetTransform(D2D1::Matrix3x2F::Translation(offset.x * scale, offset.y * scale));
        ctx->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

        fn(ctx.Get(), pxW_ * scale, pxH_ * scale);

        hr = ctx->EndDraw();
        ctx.Reset();
        if (FAILED(hr)) {
            LogStage(L"ctx.EndDraw", hr);
            surface_->EndDraw();
            return false;
        }
        hr = surface_->EndDraw();
        if (FAILED(hr)) {
            LogStage(L"surface.EndDraw", hr);
            return false;
        }

        dev.comp->Commit();
        return true;
    }

    int  WidthPx()  const { return pxW_; }
    int  HeightPx() const { return pxH_; }
    bool Valid()    const { return surface_ != nullptr; }

private:
    bool CreateSurface(Device& dev, int pxW, int pxH);

    ComPtr<IDCompositionTarget> target_;
    ComPtr<IDCompositionVisual> visual_;
    ComPtr<IDCompositionSurface> surface_;
    float dpi_ = 96.0f;
    int   pxW_ = 0;
    int   pxH_ = 0;
};

} // namespace gfx
