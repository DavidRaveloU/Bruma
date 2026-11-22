#include "gfx/surface.h"

#include "core/log.h"

namespace bruma::gfx {

void Surface::LogFailure(const wchar_t* stage, HRESULT hr) {
    core::Log(L"gfx: %s failed 0x%08lX", stage, static_cast<unsigned long>(hr));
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
