#pragma once
#include <d2d1.h>

namespace bruma::ui {

inline constexpr float kIslandWidthDip = 380.0f;
inline constexpr int kMaxIslandTabs = 6;

// The expanded island's frame: a row of tabs on top, one per widget, and under it the
// page of the chosen widget. Rects are in the panel's own DIPs.
struct IslandLayout {
    float widthDip = 0.0f;
    float heightDip = 0.0f;

    // The tab row, one rect per page (empty for a page left out of it). No row with fewer
    // than two tabs: there is nothing to switch between.
    D2D1_RECT_F tab[kMaxIslandTabs]{};
    int tabCount = 0;

    // Where the page starts, under the tabs; its width is the panel's.
    float pageTop = 0.0f;
};

// Pure geometry, no GPU. `pageCount` is how many widgets the island hosts and
// `pageHeightDip` the height of the page being shown. Bit i of `tabMask` says whether page i
// has a tab: a page with nothing to offer (no music) is left out.
IslandLayout ComputeIslandLayout(int pageCount, float pageHeightDip, unsigned tabMask = ~0u);

} // namespace bruma::ui
