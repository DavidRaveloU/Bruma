#pragma once
#include <string>
#include <vector>

namespace bruma::core {

// The pure geometry of the screenshot overlay, in physical screen pixels (the virtual
// desktop, which can start at a negative coordinate). No window and no device, so it is
// tested; platform/ and shell/ only feed it.

struct SnipPoint {
    int x = 0;
    int y = 0;
};

struct SnipRect {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;

    int Width() const { return right - left; }
    int Height() const { return bottom - top; }
    bool Contains(SnipPoint p) const { return p.x >= left && p.x < right && p.y >= top && p.y < bottom; }
    bool operator==(const SnipRect&) const = default;
};

// A selection smaller than this on either side is a click, not a region.
inline constexpr int kSnipMinSide = 4;

// The rectangle between two corners, whichever way the drag went.
SnipRect NormalizeRect(SnipPoint a, SnipPoint b);

// The same, grown from `centre` so that `corner` is a corner (the Alt-drag of macOS).
SnipRect RectFromCentre(SnipPoint centre, SnipPoint corner);

// `rect` shifted and shrunk to lie inside `bounds`. Empty when they do not touch.
SnipRect ClampRect(SnipRect rect, SnipRect bounds);

// Whether the selection is big enough to capture.
bool UsableSelection(SnipRect rect);

// The first rectangle that holds `p`, or -1. `rects` is front to back, so the first hit is the
// window on top.
int RectAt(const std::vector<SnipRect>& rects, SnipPoint p);

// The monitor holding `p`; the nearest one when it lies outside all of them, so a pointer in a
// gap between screens still has one. -1 when there are none.
int MonitorAt(const std::vector<SnipRect>& monitors, SnipPoint p);

// "1280 x 720", the size shown next to the selection.
std::wstring SizeLabel(SnipRect rect);

// What the overlay can do, and the bar of buttons that picks it.
enum class SnipMode { Region, Window, Screen };

enum class SnipButton { Region, Window, Screen, Close };
inline constexpr int kSnipButtonCount = 4;

struct SnipBarLayout {
    SnipRect bar;
    SnipRect button[kSnipButtonCount];

    // The button under `p`, or -1.
    int ButtonAt(SnipPoint p) const;
};

// The bar centred near the bottom of `monitor`, sized for `scale` (1.0 at 96 DPI). It always
// lies inside the monitor, however small.
SnipBarLayout ComputeSnipBar(SnipRect monitor, float scale);

} // namespace bruma::core
