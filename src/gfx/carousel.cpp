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

bool Carousel::MakeLayer(Device& device, Layer& layer, int widthPx, int heightPx, float x,
                         float y) {
    return SUCCEEDED(device.comp->CreateVisual(layer.visual.GetAddressOf())) &&
           SUCCEEDED(device.comp->CreateSurface(static_cast<UINT>(widthPx),
                                                static_cast<UINT>(heightPx),
                                                DXGI_FORMAT_B8G8R8A8_UNORM,
                                                DXGI_ALPHA_MODE_PREMULTIPLIED,
                                                layer.surface.GetAddressOf())) &&
           SUCCEEDED(layer.visual->SetContent(layer.surface.Get())) &&
           SUCCEEDED(layer.visual->SetOffsetX(x)) && SUCCEEDED(layer.visual->SetOffsetY(y));
}

bool Carousel::ClipTo(Device& device, IDCompositionVisual* visual, float left, float top,
                      float right, float bottom,
                      Microsoft::WRL::ComPtr<IDCompositionRectangleClip>& clip) {
    return SUCCEEDED(device.comp->CreateRectangleClip(clip.GetAddressOf())) &&
           SUCCEEDED(clip->SetLeft(left)) && SUCCEEDED(clip->SetTop(top)) &&
           SUCCEEDED(clip->SetRight(right)) && SUCCEEDED(clip->SetBottom(bottom)) &&
           SUCCEEDED(visual->SetClip(clip.Get()));
}

bool Carousel::Begin(Device& device, Surface& parent, const Setup& setup) {
    End(device);
    if (!device.comp || !parent.Root()) return false;

    leftPx_ = setup.viewportPx.left;
    topPx_ = setup.viewportPx.top;
    widthPx_ = setup.viewportPx.right - setup.viewportPx.left;
    pageHeightPx_ = (std::max)(setup.pageLayerHeightPx,
                               static_cast<int>(setup.viewportPx.bottom - setup.viewportPx.top));
    frameHeightPx_ = setup.frameHeightPx;
    capPx_ = setup.capPx;
    fromHeightPx_ = setup.fromHeightPx;
    dpi_ = setup.dpi > 0.0f ? setup.dpi : 96.0f;
    if (widthPx_ <= 0 || pageHeightPx_ <= 0 || capPx_ <= 0 || frameHeightPx_ <= capPx_) {
        return false;
    }

    parent_ = parent.Root();
    const float from = static_cast<float>(fromHeightPx_);
    const float cap = static_cast<float>(capPx_);
    const float width = static_cast<float>(widthPx_);

    // Order is paint order: the frame first, the pages above it. With no reference
    // visual, AddVisual(..., FALSE) puts the new one on top of its siblings.
    // Each clip is in its
    // own visual's space, and none of those visuals has an offset of its own.
    if (FAILED(device.comp->CreateVisual(viewport_.GetAddressOf())) ||
        !MakeLayer(device, body_, widthPx_, frameHeightPx_, 0.0f, 0.0f) ||
        !ClipTo(device, body_.visual.Get(), 0.0f, 0.0f, width, from - cap, bodyClip_) ||
        !MakeLayer(device, cap_, widthPx_, capPx_, 0.0f, from - cap) ||
        !ClipTo(device, viewport_.Get(), static_cast<float>(setup.viewportPx.left),
                static_cast<float>(setup.viewportPx.top),
                static_cast<float>(setup.viewportPx.right), from, viewportClip_) ||
        !MakeLayer(device, outgoing_, widthPx_, pageHeightPx_, static_cast<float>(leftPx_),
                   static_cast<float>(topPx_)) ||
        !MakeLayer(device, incoming_, widthPx_, pageHeightPx_,
                   static_cast<float>(leftPx_ + widthPx_), static_cast<float>(topPx_)) ||
        FAILED(viewport_->AddVisual(outgoing_.visual.Get(), FALSE, nullptr)) ||
        FAILED(viewport_->AddVisual(incoming_.visual.Get(), FALSE, nullptr)) ||
        FAILED(parent_->AddVisual(body_.visual.Get(), FALSE, nullptr)) ||
        FAILED(parent_->AddVisual(cap_.visual.Get(), FALSE, nullptr)) ||
        FAILED(parent_->AddVisual(viewport_.Get(), FALSE, nullptr))) {
        core::Log(L"gfx: carousel could not be set up");
        End(device);
        return false;
    }
    device.comp->Commit();
    return true;
}

bool Carousel::Run(Device& device, int direction, int durationMs, int toHeightPx) {
    if (!Active() || durationMs <= 0) return false;
    const double seconds = durationMs / 1000.0;
    const float width = static_cast<float>(widthPx_);
    const float left = static_cast<float>(leftPx_);
    const float step = direction >= 0 ? width : -width;
    const float from = static_cast<float>(fromHeightPx_);
    const float to = static_cast<float>(toHeightPx);
    const float cap = static_cast<float>(capPx_);

    const auto leaving = EaseOut(device, left, left - step, seconds);
    const auto arriving = EaseOut(device, left + step, left, seconds);
    const auto viewportBottom = EaseOut(device, from, to, seconds);
    const auto bodyBottom = EaseOut(device, from - cap, to - cap, seconds);
    const auto capTop = EaseOut(device, from - cap, to - cap, seconds);
    if (!leaving || !arriving || !viewportBottom || !bodyBottom || !capTop ||
        FAILED(outgoing_.visual->SetOffsetX(leaving.Get())) ||
        FAILED(incoming_.visual->SetOffsetX(arriving.Get())) ||
        FAILED(viewportClip_->SetBottom(viewportBottom.Get())) ||
        FAILED(bodyClip_->SetBottom(bodyBottom.Get())) ||
        FAILED(cap_.visual->SetOffsetY(capTop.Get()))) {
        return false;
    }
    device.comp->Commit();
    return true;
}

void Carousel::End(Device& device) {
    if (parent_) {
        if (viewport_) parent_->RemoveVisual(viewport_.Get());
        if (body_.visual) parent_->RemoveVisual(body_.visual.Get());
        if (cap_.visual) parent_->RemoveVisual(cap_.visual.Get());
    }
    body_ = Layer{};
    cap_ = Layer{};
    outgoing_ = Layer{};
    incoming_ = Layer{};
    bodyClip_.Reset();
    viewportClip_.Reset();
    viewport_.Reset();
    parent_.Reset();
    if (device.comp) device.comp->Commit();
}

} // namespace bruma::gfx
