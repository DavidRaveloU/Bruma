#pragma once
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include <functional>
#include <string>
#include <vector>

#include "core/tray_registry.h"
#include "gfx/surface.h"
#include "shell/panel_motion.h"
#include "shell/panel.h"
#include "shell/tray_images.h"
#include "ui/tray_panel_layout.h"

namespace bruma::shell {

// What the panel shows about one tray icon.
struct TrayPanelEntry {
    core::TrayId id;
    HICON icon = nullptr;
    std::wstring label;
    bool onBar = true; // false when the user took it off the bar
};

// Floating list of every icon apps have put in the tray, opened from the bar's
// "more" button. Clicking a row clicks the icon (the app's own window or menu
// follows), and the switch at the right end puts it on the bar or takes it off.
// Owns a topmost window and its own per-pixel-alpha surface; every rect inside
// comes from ui::ComputeTrayPanelLayout.
class TrayPanel : public Panel {
public:
    using Provider = std::function<std::vector<TrayPanelEntry>()>;
    // `button` is WM_LBUTTONUP or WM_RBUTTONUP.
    using ClickHandler = std::function<void(const core::TrayId&, UINT button)>;
    using ToggleHandler = std::function<void(const core::TrayId&)>;

    bool Create(gfx::Device& device, HINSTANCE instance);

    void SetProvider(Provider provider) { provider_ = std::move(provider); }
    void SetClickHandler(ClickHandler handler) { onClick_ = std::move(handler); }
    void SetToggleHandler(ToggleHandler handler) { onToggle_ = std::move(handler); }

    // Re-reads the entries; the open panel resizes and repaints to match.
    void Refresh();

    bool Show(float dpi, const RECT& iconPx, const RECT& barPx) override;
    void Hide() override;
    bool Visible() const override { return visible_; }
    HWND Handle() const override { return hwnd_; }
    void Tick() override {}

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);

    void Paint();
    void Relayout();
    float Dpi() const;

    gfx::Device* device_ = nullptr;
    gfx::Surface surface_;
    PanelMotion motion_;
    HWND hwnd_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> label_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> glyph_;

    Provider provider_;
    ClickHandler onClick_;
    ToggleHandler onToggle_;

    std::vector<TrayPanelEntry> entries_;
    ui::TrayPanelLayout layout_;
    TrayImages images_;

    int hover_ = -1;
    bool trackingLeave_ = false;
    bool visible_ = false;
};

} // namespace bruma::shell
