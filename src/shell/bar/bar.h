#pragma once
#include <dwrite.h>
#include <wrl/client.h>

#include "gfx/surface.h"
#include "platform/audio.h"
#include "platform/network.h"
#include "shell/slot.h"
#include "ui/layout.h"

namespace bruma::shell {

// The floating top bar. Owns its text formats, the cached clock strings and
// the pointer state; all geometry comes from ui::ComputeBarLayout.
class Bar {
public:
    using Slot = shell::Slot;

    bool Init(gfx::Device& device, platform::Audio& audio, platform::Network& network);
    bool Paint(gfx::Device& device, gfx::Surface& surface);

    // Updates the clock; returns true when any rendered text changed.
    bool Tick();

    // Pointer input, in DIPs. Each returns true when something must be repainted.
    bool OnMouseMove(float xDip, float yDip);
    bool OnMouseLeave();

    // Which panel slot, if any, the point falls on. In DIPs.
    Slot SlotAt(float xDip, float yDip) const;

    // Re-reads the system state (volume and capture mute). Returns true when the
    // visible state changed.
    bool RefreshSystemState();

    // Whether the notification history holds anything; shown as a dot on the
    // Control Center icon. Returns true when that changed.
    bool SetUnread(bool unread);

    // A slot's pointer target in DIPs, which its panel uses to centre itself under
    // the icon. Empty when the slot is not on the bar at this width.
    D2D1_RECT_F HitRectDip(Slot slot) const;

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
    bool hoverPower_ = false;
    bool unread_ = false;
};

} // namespace bruma::shell
