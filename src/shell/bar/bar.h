#pragma once
#include <dwrite.h>
#include <wrl/client.h>

#include "gfx/surface.h"
#include "platform/audio.h"
#include "platform/network.h"
#include "ui/layout.h"

namespace bruma::shell {

// The floating top bar. Owns its text formats, the cached clock strings and
// the pointer state; all geometry comes from ui::ComputeBarLayout.
class Bar {
public:
    bool Init(gfx::Device& device, platform::Audio& audio, platform::Network& network);
    bool Paint(gfx::Device& device, gfx::Surface& surface);

    // Updates the clock; returns true when any rendered text changed.
    bool Tick();

    // Pointer input, in DIPs. Each returns true when something must be repainted.
    bool OnMouseMove(float xDip, float yDip);
    bool OnMouseLeave();
    bool OnClick(float xDip, float yDip);

    // Re-reads system state (mute). Returns true when the visible state changed.
    bool RefreshSystemState();

    // The volume slot: hover state and its pointer target in DIPs, which the
    // volume popover uses to anchor and to stay open.
    bool HoveringVolume() const;
    D2D1_RECT_F VolumeHitRectDip() const;

    // The network slot, for the Wi-Fi list panel.
    bool HoveringNetwork() const;
    D2D1_RECT_F NetworkHitRectDip() const;

private:
    ui::BarLayout Layout() const;
    int IndexAt(float xDip, float yDip) const;

    platform::Audio* audio_ = nullptr;
    platform::Network* network_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> ui_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> clock_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> icons_;

    wchar_t clockFull_[128] = L"";
    wchar_t clockShort_[64] = L"";

    float widthDip_ = 0.0f;
    float heightDip_ = 0.0f;
    int hoverIndex_ = -1;
};

} // namespace bruma::shell
