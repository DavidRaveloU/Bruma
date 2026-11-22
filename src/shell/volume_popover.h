#pragma once
#include <windows.h>

#include "gfx/surface.h"
#include "platform/audio.h"

namespace bruma::shell {

// Floating volume slider, shown while the pointer rests on the bar's volume slot.
// Owns a topmost no-activate window and its own per-pixel-alpha surface: every
// rect inside is in DIPs, and only the window placement uses pixels.
class VolumePopover {
public:
    bool Create(gfx::Device& device, HINSTANCE instance, platform::Audio& audio);

    // `dpi` and both rects are screen pixels: the volume slot's pointer target and
    // the bar window. The panel is centred on the slot, just below the bar.
    bool Show(float dpi, const RECT& iconPx, const RECT& barPx);
    void Hide();
    bool Visible() const { return visible_; }

    // Driven by the bar's existing 250 ms timer: hides the panel once the pointer
    // left the icon and the panel, and repaints when the level changed elsewhere.
    void Tick();

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);

    void Paint();
    void SetLevelAt(float xDip, float widthDip);
    // What the panel paints: the stored level, or 0 while the endpoint is muted.
    float VisibleLevel() const;
    bool PointInside(const POINT& point) const;
    float Dpi() const;

    gfx::Device* device_ = nullptr;
    platform::Audio* audio_ = nullptr;
    gfx::Surface surface_;
    HWND hwnd_ = nullptr;

    RECT iconPx_{};
    RECT barPx_{};
    float paintLevel_ = 0.0f;
    bool visible_ = false;
    bool dragging_ = false;
};

} // namespace bruma::shell
