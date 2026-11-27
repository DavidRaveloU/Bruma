#pragma once
#include <windows.h>

#include <cstdint>
#include <vector>

namespace bruma::platform {

// A picture of part of the screen: top-down BGRA, fully opaque, in physical pixels. `x` and `y`
// are where its top-left corner sits on the virtual desktop, which can be negative.
struct Frame {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> bgra;

    bool Valid() const { return width > 0 && height > 0 && bgra.size() == static_cast<size_t>(width) * height * 4; }
};

// The whole virtual desktop, every monitor, as it is now (what DWM composed: other apps'
// windows, the bar, an open menu). The process is per-monitor DPI aware, so coordinates are
// physical pixels. An invalid Frame when the screen could not be read.
Frame CaptureVirtualDesktop();

// The part of `frame` inside `area` (virtual-desktop coordinates); invalid when they do not touch.
Frame CropFrame(const Frame& frame, RECT area);

// Each monitor's rectangle, and the visible top-level windows front to back (what a window
// capture can pick): not minimized, not cloaked, not this process's own, with their real frame
// bounds rather than the invisible resize border.
std::vector<RECT> MonitorRects();
std::vector<RECT> VisibleWindowRects();

} // namespace bruma::platform
