#pragma once
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include <vector>

#include "core/power_action.h"
#include "gfx/surface.h"
#include "shell/panel_motion.h"
#include "shell/panel.h"
#include "ui/power_panel_layout.h"

namespace bruma::shell {

// Floating menu opened by the bar's power button: lock, sleep, hibernate, sign out,
// restart and shut down. The ones that can lose work (core::NeedsConfirmation) turn
// the panel into a question with Cancel and the action itself; Escape steps back to
// the list before it closes the panel. Owns a topmost window and its own
// per-pixel-alpha surface; every rect inside comes from ui::ComputePowerPanelLayout.
class PowerPanel : public Panel {
public:
    bool Create(gfx::Device& device, HINSTANCE instance);

    // `dpi` and both rects are screen pixels. The panel hangs from the button's right
    // edge, just below the bar, and takes the foreground.
    bool Show(float dpi, const RECT& iconPx, const RECT& barPx) override;
    void Hide() override;
    bool Visible() const override { return visible_; }
    HWND Handle() const override { return hwnd_; }
    void Tick() override {}

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);

    void Paint();
    // Applies the layout for the current view, resizing the window to it.
    void Relayout();
    void Choose(int row);
    void Run(core::PowerAction action);
    int HitAt(float xDip, float yDip) const;
    float Dpi() const;

    gfx::Device* device_ = nullptr;
    gfx::Surface surface_;
    PanelMotion motion_;
    HWND hwnd_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> label_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> center_;

    std::vector<core::PowerAction> actions_;
    ui::PowerPanelLayout layout_;
    bool confirming_ = false;
    core::PowerAction pending_ = core::PowerAction::Lock;

    // The row under the pointer in the list; 0 = Cancel and 1 = the action in the
    // question. -1 when none.
    int hover_ = -1;
    bool trackingLeave_ = false;
    bool visible_ = false;
};

} // namespace bruma::shell
