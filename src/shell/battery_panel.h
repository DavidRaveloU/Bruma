#pragma once
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include <vector>

#include "core/battery.h"
#include "gfx/surface.h"
#include "shell/panel_motion.h"
#include "platform/battery.h"
#include "shell/panel.h"
#include "ui/battery_panel_layout.h"

namespace bruma::shell {

// Floating panel opened from the bar's battery slot: the battery's charge and what
// it is doing, and under it the Windows power plans with a dot on the active one;
// clicking another switches to it. On a desktop there is no battery and the header
// says so. Owns a topmost window and its own per-pixel-alpha surface; every rect
// inside comes from ui::ComputeBatteryPanelLayout.
class BatteryPanel : public Panel {
public:
    bool Create(gfx::Device& device, HINSTANCE instance, platform::Battery& battery);

    bool Show(float dpi, const RECT& iconPx, const RECT& barPx) override;
    void Hide() override;
    bool Visible() const override { return visible_; }
    HWND Handle() const override { return hwnd_; }
    // While open, follows the battery and any plan change made outside Bruma.
    void Tick() override;

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);

    void Paint();
    // Re-reads the plans; true when they differ from what is shown.
    bool ReadPlans();
    void Relayout();
    float Dpi() const;

    gfx::Device* device_ = nullptr;
    gfx::Surface surface_;
    PanelMotion motion_;
    HWND hwnd_ = nullptr;
    platform::Battery* battery_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> label_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> title_;

    std::vector<core::PowerPlan> plans_;
    core::BatteryState shown_;
    ui::BatteryPanelLayout layout_;

    int hover_ = -1;
    int ticks_ = 0;
    bool trackingLeave_ = false;
    bool visible_ = false;
};

} // namespace bruma::shell
