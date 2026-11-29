#include "gfx/surface.h"

#include "core/log.h"

namespace bruma::gfx {

void LogDrawFailure(const wchar_t* stage, HRESULT hr) {
    core::Log(L"gfx: %s failed 0x%08lX", stage, static_cast<unsigned long>(hr));
}

void Surface::LogFailure(const wchar_t* stage, HRESULT hr) {
    LogDrawFailure(stage, hr);
}

bool Surface::Attach(Device& device, HWND hwnd, int widthPx, int heightPx, float dpi) {
    dpi_ = dpi > 0.0f ? dpi : 96.0f;
    target_.Reset();
    visual_.Reset();
    surface_.Reset();

    if (FAILED(device.comp->CreateTargetForHwnd(hwnd, TRUE, target_.GetAddressOf()))) {
        return false;
    }
    if (FAILED(device.comp->CreateVisual(visual_.GetAddressOf()))) return false;
    if (FAILED(target_->SetRoot(visual_.Get()))) return false;

    return CreateSurface(device, widthPx, heightPx);
}

bool Surface::Resize(Device& device, int widthPx, int heightPx) {
    if (widthPx == widthPx_ && heightPx == heightPx_ && surface_) return true;
    if (!visual_) return false;
    return CreateSurface(device, widthPx, heightPx);
}

bool Surface::CreateSurface(Device& device, int widthPx, int heightPx) {
    surface_.Reset();
    widthPx_ = widthPx > 0 ? widthPx : 0;
    heightPx_ = heightPx > 0 ? heightPx : 0;
    if (widthPx_ == 0 || heightPx_ == 0) return true;

    if (FAILED(device.comp->CreateSurface(static_cast<UINT>(widthPx_),
                                          static_cast<UINT>(heightPx_),
                                          DXGI_FORMAT_B8G8R8A8_UNORM,
                                          DXGI_ALPHA_MODE_PREMULTIPLIED,
                                          surface_.GetAddressOf()))) {
        LogFailure(L"CreateSurface", E_FAIL);
        return false;
    }
    if (FAILED(visual_->SetContent(surface_.Get()))) return false;
    device.comp->Commit();
    return true;
}

bool Surface::SetOffset(Device& device, float xPx, float yPx) {
    if (!visual_ || !device.comp) return false;
    if (FAILED(visual_->SetOffsetX(xPx)) || FAILED(visual_->SetOffsetY(yPx))) return false;
    return SUCCEEDED(device.comp->Commit());
}

bool Surface::SetMotion(Device& device, float opacity, float scale, float pivotX) {
    if (!visual_ || !device.comp) return false;

    Microsoft::WRL::ComPtr<IDCompositionVisual3> visual3;
    if (FAILED(visual_.As(&visual3))) return false;
    if (FAILED(visual3->SetOpacity(opacity))) return false;
    const D2D1_MATRIX_3X2_F transform = D2D1::Matrix3x2F::Scale(
        scale, scale, D2D1::Point2F(static_cast<float>(widthPx_) * pivotX, 0.0f));
    // The base interface owns the 2D matrix overload; Visual3 hides it.
    if (FAILED(visual_->SetTransform(transform))) return false;
    device.comp->Commit();
    return true;
}

bool Surface::Animate(Device& device, bool opening, int durationMs, float scaleFrom,
                      float pivotX) {
    if (!visual_ || !device.comp || durationMs <= 0) return false;

    Microsoft::WRL::ComPtr<IDCompositionVisual3> visual3;
    if (FAILED(visual_.As(&visual3))) return false;

    // Time in DComp is seconds, so each curve is a cubic in seconds:
    // out-cubic 1-(1-t/d)^3 on the way in, and 1-(t/d)^3 on the way out.
    const double d = durationMs / 1000.0;
    const float c0 = opening ? 0.0f : 1.0f;
    const float c1 = opening ? static_cast<float>(3.0 / d) : 0.0f;
    const float c2 = opening ? static_cast<float>(-3.0 / (d * d)) : 0.0f;
    const float c3 = static_cast<float>((opening ? 1.0 : -1.0) / (d * d * d));
    const float end = opening ? 1.0f : 0.0f;
    const float k = 1.0f - scaleFrom;

    Microsoft::WRL::ComPtr<IDCompositionAnimation> opacity;
    Microsoft::WRL::ComPtr<IDCompositionAnimation> scale;
    Microsoft::WRL::ComPtr<IDCompositionScaleTransform> transform;
    if (FAILED(device.comp->CreateAnimation(opacity.GetAddressOf())) ||
        FAILED(device.comp->CreateAnimation(scale.GetAddressOf())) ||
        FAILED(device.comp->CreateScaleTransform(transform.GetAddressOf()))) {
        return false;
    }
    if (FAILED(opacity->AddCubic(0.0, c0, c1, c2, c3)) || FAILED(opacity->End(d, end)) ||
        FAILED(scale->AddCubic(0.0, scaleFrom + k * c0, k * c1, k * c2, k * c3)) ||
        FAILED(scale->End(d, scaleFrom + k * end))) {
        return false;
    }

    if (FAILED(transform->SetScaleX(scale.Get())) || FAILED(transform->SetScaleY(scale.Get())) ||
        FAILED(transform->SetCenterX(static_cast<float>(widthPx_) * pivotX)) ||
        FAILED(transform->SetCenterY(0.0f))) {
        return false;
    }
    if (FAILED(visual_->SetTransform(transform.Get())) ||
        FAILED(visual3->SetOpacity(opacity.Get()))) {
        return false;
    }
    device.comp->Commit();
    return true;
}

bool Surface::Slide(Device& device, bool opening, int durationMs, float offsetPx) {
    if (!visual_ || !device.comp || durationMs <= 0) return false;

    Microsoft::WRL::ComPtr<IDCompositionVisual3> visual3;
    if (FAILED(visual_.As(&visual3))) return false;

    // Same easing as Animate: out-cubic on the way in, in-cubic on the way out. The
    // offset is the distance left to travel, so it is 1 - progress on the way in.
    const double d = durationMs / 1000.0;
    const float f0 = opening ? 0.0f : 1.0f;
    const float f1 = opening ? static_cast<float>(3.0 / d) : 0.0f;
    const float f2 = opening ? static_cast<float>(-3.0 / (d * d)) : 0.0f;
    const float f3 = static_cast<float>((opening ? 1.0 : -1.0) / (d * d * d));
    const float fadeEnd = opening ? 1.0f : 0.0f;
    const float o0 = opening ? offsetPx : 0.0f;
    const float o1 = opening ? static_cast<float>(-3.0 * offsetPx / d) : 0.0f;
    const float o2 = opening ? static_cast<float>(3.0 * offsetPx / (d * d)) : 0.0f;
    const float o3 = static_cast<float>((opening ? -1.0 : 1.0) * offsetPx / (d * d * d));
    const float offsetEnd = opening ? 0.0f : offsetPx;

    Microsoft::WRL::ComPtr<IDCompositionAnimation> opacity;
    Microsoft::WRL::ComPtr<IDCompositionAnimation> offset;
    Microsoft::WRL::ComPtr<IDCompositionTranslateTransform> transform;
    if (FAILED(device.comp->CreateAnimation(opacity.GetAddressOf())) ||
        FAILED(device.comp->CreateAnimation(offset.GetAddressOf())) ||
        FAILED(device.comp->CreateTranslateTransform(transform.GetAddressOf()))) {
        return false;
    }
    if (FAILED(opacity->AddCubic(0.0, f0, f1, f2, f3)) || FAILED(opacity->End(d, fadeEnd)) ||
        FAILED(offset->AddCubic(0.0, o0, o1, o2, o3)) || FAILED(offset->End(d, offsetEnd))) {
        return false;
    }
    if (FAILED(transform->SetOffsetX(offset.Get())) || FAILED(transform->SetOffsetY(0.0f))) {
        return false;
    }
    if (FAILED(visual_->SetTransform(transform.Get())) ||
        FAILED(visual3->SetOpacity(opacity.Get()))) {
        return false;
    }
    device.comp->Commit();
    return true;
}

bool Surface::Detach(Device& device) {
    surface_.Reset();
    if (visual_) visual_->SetContent(nullptr);
    visual_.Reset();
    target_.Reset();
    widthPx_ = 0;
    heightPx_ = 0;
    if (device.comp) device.comp->Commit();
    return true;
}

} // namespace bruma::gfx
