#include "gfx/carousel.h"

#include <algorithm>

#include "core/log.h"

namespace bruma::gfx {

namespace {

// A value that eases out from `from` to `to` over `seconds`: the same out-cubic the panels
// open with, 1-(1-t/d)^3, written as the cubic in t the compositor evaluates.
Microsoft::WRL::ComPtr<IDCompositionAnimation> EaseOut(Device& device, float from, float to,
                                                       double seconds) {
    Microsoft::WRL::ComPtr<IDCompositionAnimation> animation;
    if (FAILED(device.comp->CreateAnimation(animation.GetAddressOf()))) return nullptr;
    const double delta = static_cast<double>(to) - static_cast<double>(from);
    const double d = seconds;
    if (FAILED(animation->AddCubic(0.0, from, static_cast<float>(delta * 3.0 / d),
                                   static_cast<float>(-delta * 3.0 / (d * d)),
                                   static_cast<float>(delta / (d * d * d)))) ||
        FAILED(animation->End(d, to))) {
        return nullptr;
    }
    return animation;
}

} // namespace

bool Carousel::MakeLayer(Device& device, Layer& layer) {
    if (FAILED(device.comp->CreateVisual(layer.visual.GetAddressOf())) ||
        FAILED(device.comp->CreateSurface(static_cast<UINT>(widthPx_),
                                          static_cast<UINT>(layerHeightPx_),
                                          DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_PREMULTIPLIED,
                                          layer.surface.GetAddressOf())) ||
        FAILED(layer.visual->SetContent(layer.surface.Get())) ||
        FAILED(layer.visual->SetOffsetX(static_cast<float>(leftPx_))) ||
        FAILED(layer.visual->SetOffsetY(static_cast<float>(topPx_)))) {
        return false;
    }
    return true;
}

bool Carousel::Begin(Device& device, Surface& parent, const RECT& viewportPx, int layerHeightPx,
                     float dpi) {
    End(device);
    if (!device.comp || !parent.Root()) return false;

    leftPx_ = viewportPx.left;
    topPx_ = viewportPx.top;
    widthPx_ = viewportPx.right - viewportPx.left;
    layerHeightPx_ = (std::max)(layerHeightPx, static_cast<int>(viewportPx.bottom - viewportPx.top));
    dpi_ = dpi > 0.0f ? dpi : 96.0f;
    if (widthPx_ <= 0 || layerHeightPx_ <= 0) return false;

    parent_ = parent.Root();

    // The clip is in the parent's pixels, and the viewport has no offset of its own, so
    // there is no doubt about which space it is in.
    Microsoft::WRL::ComPtr<IDCompositionRectangleClip> clip;
    if (FAILED(device.comp->CreateRectangleClip(clip.GetAddressOf())) ||
        FAILED(clip->SetLeft(static_cast<float>(viewportPx.left))) ||
        FAILED(clip->SetTop(static_cast<float>(viewportPx.top))) ||
        FAILED(clip->SetRight(static_cast<float>(viewportPx.right))) ||
        FAILED(clip->SetBottom(static_cast<float>(viewportPx.bottom))) ||
        FAILED(device.comp->CreateVisual(viewport_.GetAddressOf())) ||
        FAILED(viewport_->SetClip(clip.Get())) || !MakeLayer(device, outgoing_) ||
        !MakeLayer(device, incoming_) ||
        FAILED(viewport_->AddVisual(outgoing_.visual.Get(), TRUE, nullptr)) ||
        FAILED(viewport_->AddVisual(incoming_.visual.Get(), TRUE, nullptr)) ||
        FAILED(parent_->AddVisual(viewport_.Get(), TRUE, nullptr))) {
        core::Log(L"gfx: carousel could not be set up");
        End(device);
        return false;
    }
    // Until the slide runs, the incoming page waits off to the side, out of the clip.
    incoming_.visual->SetOffsetX(static_cast<float>(leftPx_ + widthPx_));
    device.comp->Commit();
    return true;
}

bool Carousel::Run(Device& device, int direction, int durationMs) {
    if (!Active() || durationMs <= 0) return false;
    const double seconds = durationMs / 1000.0;
    const float width = static_cast<float>(widthPx_);
    const float left = static_cast<float>(leftPx_);
    const float step = direction >= 0 ? width : -width;

    const auto leaving = EaseOut(device, left, left - step, seconds);
    const auto arriving = EaseOut(device, left + step, left, seconds);
    if (!leaving || !arriving || FAILED(outgoing_.visual->SetOffsetX(leaving.Get())) ||
        FAILED(incoming_.visual->SetOffsetX(arriving.Get()))) {
        return false;
    }
    device.comp->Commit();
    return true;
}

void Carousel::End(Device& device) {
    if (parent_ && viewport_) parent_->RemoveVisual(viewport_.Get());
    outgoing_ = Layer{};
    incoming_ = Layer{};
    viewport_.Reset();
    parent_.Reset();
    if (device.comp) device.comp->Commit();
}

} // namespace bruma::gfx
