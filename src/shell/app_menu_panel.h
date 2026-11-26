#pragma once
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include <vector>

#include "core/window_menu.h"
#include "gfx/surface.h"
#include "shell/panel_motion.h"
#include "platform/foreground_app.h"
#include "shell/panel.h"
#include "ui/power_panel_layout.h"

namespace bruma::shell {

// Menu opened by the focused app's name in the bar: minimize, maximize or restore,
// and close the window that has the focus. The window is the one ForegroundApp
// remembered, which survives this panel taking the foreground. Rows use the same
// geometry as the power panel's list (ui::ComputePowerPanelLayout, no question).
class AppMenuPanel : public Panel {
public:
    bool Create(gfx::Device& device, HINSTANCE instance, const platform::ForegroundApp& app);

    // The menu hangs from the left edge of the name, just below the bar. Refuses to
    // open when no window has the focus (the desktop, the shell's own hosts).
    bool Show(float dpi, const RECT& iconPx, const RECT& barPx) override;
    void Hide() override;
    bool Visible() const override { return visible_; }
    HWND Handle() const override { return hwnd_; }
    void Tick() override {}

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);

    void Paint();
    void Run(int row);
    float Dpi() const;

    gfx::Device* device_ = nullptr;
    const platform::ForegroundApp* app_ = nullptr;
    gfx::Surface surface_;
    PanelMotion motion_;
    HWND hwnd_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> label_;

    HWND target_ = nullptr;
    std::vector<core::WindowAction> actions_;
    ui::PowerPanelLayout layout_;
    int hover_ = -1;
    bool trackingLeave_ = false;
    bool visible_ = false;
};

} // namespace bruma::shell
