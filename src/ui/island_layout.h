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

    // The tab row. Empty with a single widget: there is nothing to switch between.
    D2D1_RECT_F tab[kMaxIslandTabs]{};
    int tabCount = 0;

    // Where the page starts, under the tabs; its width is the panel's.
    float pageTop = 0.0f;
};

// Pure geometry, no GPU. `pageCount` is how many widgets the island hosts and
// `pageHeightDip` the height of the page being shown.
IslandLayout ComputeIslandLayout(int pageCount, float pageHeightDip);

} // namespace bruma::ui
