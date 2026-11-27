#pragma once
#include <d2d1.h>

#include <vector>

namespace bruma::ui {

inline constexpr float kDockIconDip = 48.0f;
inline constexpr float kDockMinIconDip = 24.0f;
inline constexpr float kDockGapDip = 6.0f;
inline constexpr float kDockPadXDip = 10.0f;
inline constexpr float kDockPadTopDip = 8.0f;
// Room under the icons for the running dot.
inline constexpr float kDockDotRowDip = 14.0f;
inline constexpr float kDockSeparatorDip = 14.0f;
// Space between the Dock and the bottom of the screen, and the same above it.
inline constexpr float kDockMarginDip = 8.0f;
inline constexpr float kDockRadiusDip = 18.0f;

// The Dock's pill and the icons in it, in the window's own DIPs.
struct DockLayout {
    float widthDip = 0.0f;
    float heightDip = 0.0f;
    float iconDip = 0.0f; // the size icons were given (smaller than kDockIconDip on a narrow screen)
    std::vector<D2D1_RECT_F> icon;
    // The thin line between the pinned apps and the others; x is negative when there is none.
    float separatorX = -1.0f;
    // Where the running dot of icon `i` is centred.
    D2D1_POINT_2F DotCentre(int i) const;
    // Which icon is at the point, or -1. The gaps between icons belong to the icon next to them,
    // so the pointer never falls through the row.
    int ItemAt(float x, float y) const;
};

// Pure geometry, no GPU. `pinnedCount` of the `itemCount` icons come first; a separator sits
// between them and the rest when both groups exist. The icons shrink, down to kDockMinIconDip,
// so that the whole Dock fits `availableWidthDip`. No items, no Dock (zero size).
DockLayout ComputeDockLayout(int itemCount, int pinnedCount, float availableWidthDip);

// What the Dock takes from the bottom of the screen: itself plus a margin above and below.
inline float DockReservedDip(const DockLayout& layout) { return layout.heightDip + 2.0f * kDockMarginDip; }

} // namespace bruma::ui
