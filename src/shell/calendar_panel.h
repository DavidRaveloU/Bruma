#pragma once
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include "core/calendar.h"
#include "gfx/surface.h"
#include "shell/panel_motion.h"
#include "shell/panel.h"
#include "ui/calendar_layout.h"

namespace bruma::shell {

// Floating calendar opened from the bar's clock: a month of days with arrows for
// month and year, and a title that zooms out to the months and then the years of a
// decade, so any date is a few clicks away. Keyboard and mouse wheel navigate too.
// Owns a topmost window and its own per-pixel-alpha surface; the state machine is
// core::CalendarState and every rect comes from ui::ComputeCalendarLayout.
class CalendarPanel : public Panel {
public:
    bool Create(gfx::Device& device, HINSTANCE instance);

    bool Show(float dpi, const RECT& iconPx, const RECT& barPx) override;
    void Hide() override;
    bool Visible() const override { return visible_; }
    HWND Handle() const override { return hwnd_; }
    // While open, notices the day changing at midnight.
    void Tick() override;

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);

    void Paint();
    void Click(const ui::CalendarHit& hit);
    bool Key(WPARAM key);
    void Wheel(int delta, bool control);
    // The state changed: the page may have too, so the layout follows.
    void Refresh();
    float Dpi() const;

    gfx::Device* device_ = nullptr;
    gfx::Surface surface_;
    PanelMotion motion_;
    HWND hwnd_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> cell_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> title_;

    core::CalendarState state_;
    ui::CalendarLayout layout_;
    int firstDay_ = 0; // weekday the rows start on, from the user's locale (0 = Sunday)

    ui::CalendarHit hover_;
    int wheel_ = 0;
    bool trackingLeave_ = false;
    bool visible_ = false;
};

} // namespace bruma::shell
