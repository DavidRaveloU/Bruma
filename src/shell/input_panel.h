#pragma once
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include <vector>

#include "gfx/surface.h"
#include "platform/input_language.h"
#include "shell/panel.h"
#include "shell/panel_motion.h"
#include "ui/power_panel_layout.h"

namespace bruma::shell {

// The keyboard layout menu opened by the bar's keyboard icon: one row per installed layout
// with a tick on the one in use, then a row that opens Windows' language settings (where
// layouts are added). A click on a layout switches the window that was being typed into.
// It is a list of rows like the power menu, so it takes its geometry from the same layout.
class InputPanel : public Panel {
public:
    bool Create(gfx::Device& device, HINSTANCE instance);

    bool Show(float dpi, const RECT& iconPx, const RECT& barPx) override;
    void Hide() override;
    bool Visible() const override { return visible_; }
    HWND Handle() const override { return hwnd_; }
    void Tick() override {}

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);

    void Paint();
    void Choose(int row);
    float Dpi() const;

    gfx::Device* device_ = nullptr;
    gfx::Surface surface_;
    PanelMotion motion_;
    HWND hwnd_ = nullptr;
    // The window that had focus when the panel opened: the one a choice switches.
    HWND target_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> label_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> icons_;

    std::vector<platform::InputLayout> layouts_;
    // One row per layout, then the settings row.
    ui::PowerPanelLayout layout_;

    int hover_ = -1;
    bool trackingLeave_ = false;
    bool visible_ = false;
};

} // namespace bruma::shell
