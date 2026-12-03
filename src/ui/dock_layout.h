#pragma once
#include <d2d1.h>

#include <vector>

namespace bruma::ui {

inline constexpr float kDockIconDip = 48.0f;
inline constexpr float kDockMinIconDip = 24.0f;
inline constexpr float kDockGapDip = 6.0f;
inline constexpr float kDockPadXDip = 18.0f;
inline constexpr float kDockPadTopDip = 10.0f;
// Room under the icons for the running dot.
inline constexpr float kDockDotRowDip = 14.0f;
inline constexpr float kDockSeparatorDip = 14.0f;
// Space between the Dock and the bottom of the screen, and the same above it.
inline constexpr float kDockMarginDip = 8.0f;
inline constexpr float kDockRadiusDip = 22.0f;
// The icon under the pointer grows to this many times its size, its neighbours less and less,
// until the pointer is kDockReachDip away.
inline constexpr float kDockMaxScale = 1.55f;
inline constexpr float kDockReachDip = 120.0f;
// Room the window keeps around the pill: to each side for the growth and the shadow, above it for
// the icons that rise and the name label.
inline constexpr float kDockSpreadDip = 110.0f;
inline constexpr float kDockRiseDip = 120.0f;
// The same room while the pointer is away: only the shadow.
inline constexpr float kDockIdleSideDip = 22.0f;
inline constexpr float kDockIdleTopDip = 12.0f;

// The Dock's pill and the icons in it, in the window's own DIPs.
struct DockLayout {
    float widthDip = 0.0f;
    float heightDip = 0.0f;
    float iconDip = 0.0f; // the size icons were given (smaller than kDockIconDip on a narrow screen)
    std::vector<D2D1_RECT_F> icon;
    // The thin line between the pinned apps and the others; x is negative when there is none.
    float separatorX = -1.0f;
    // Index of the first icon after the separator, or -1 when there is none.
    int separatorBefore = -1;
    // The Recycle Bin is the last icon and has a line of its own before it (none when it is alone).
    float trashSeparatorX = -1.0f;
    int trashBefore = -1;
    // Where the running dot of icon `i` is centred.
    D2D1_POINT_2F DotCentre(int i) const;
    // Which icon is at the point, or -1. The gaps between icons belong to the icon next to them,
    // so the pointer never falls through the row.
    int ItemAt(float x, float y) const;
};

// Pure geometry, no GPU. `pinnedCount` of the `itemCount` icons come first; a separator sits
// between them and the rest when both groups exist. The icons shrink, down to kDockMinIconDip,
// so that the whole Dock fits `availableWidthDip`. No items, no Dock (zero size). With `trash`, the
// last of the `itemCount` icons is the Recycle Bin: it is not counted among the apps and is set
// apart by its own separator. Without `divider` there is no line between the pinned apps and the rest.
DockLayout ComputeDockLayout(int itemCount, int pinnedCount, float availableWidthDip,
                             float iconDip = kDockIconDip, bool trash = false, bool divider = true);

// How big each icon is while the pointer is at `pointerX` (in the layout's own DIPs): 1 for every
// icon when it is negative, up to `maxScale` (kDockMaxScale by default) for the one closest to it,
// with a smooth fall-off.
std::vector<float> MagnifyScales(const DockLayout& layout, float pointerX, float maxScale = kDockMaxScale);

// The pill and the icons once each icon has its scale: the icons keep their baseline, grow upward,
// push their neighbours aside, and the pill widens about its centre.
struct DockFrame {
    float left = 0.0f;
    float right = 0.0f;
    float separatorX = -1.0f;
    float trashSeparatorX = -1.0f;
    std::vector<D2D1_RECT_F> icon;
    // The icon at (x, y), or -1; the gaps belong to the icon beside them.
    int ItemAt(float x, float y, float baselineDip) const;
};
DockFrame ArrangeFrame(const DockLayout& layout, const std::vector<float>& scales);

// What the Dock takes from the bottom of the screen: itself plus a margin above and below.
inline float DockReservedDip(const DockLayout& layout) { return layout.heightDip + 2.0f * kDockMarginDip; }

} // namespace bruma::ui
