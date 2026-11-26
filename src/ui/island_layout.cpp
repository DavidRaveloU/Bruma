#include "ui/island_layout.h"

#include <algorithm>

namespace bruma::ui {

namespace {
constexpr float kTabsTop = 12.0f;
constexpr float kTabWidth = 40.0f;
constexpr float kTabHeight = 28.0f;
constexpr float kTabGap = 8.0f;
} // namespace

IslandLayout ComputeIslandLayout(int pageCount, float pageHeightDip) {
    IslandLayout layout;
    layout.widthDip = kIslandWidthDip;

    if (pageCount >= 2) {
        layout.tabCount = std::min(pageCount, kMaxIslandTabs);
        const float count = static_cast<float>(layout.tabCount);
        const float rowWidth = kTabWidth * count + kTabGap * (count - 1.0f);
        float x = (layout.widthDip - rowWidth) * 0.5f;
        for (int i = 0; i < layout.tabCount; ++i) {
            layout.tab[i] = D2D1::RectF(x, kTabsTop, x + kTabWidth, kTabsTop + kTabHeight);
            x += kTabWidth + kTabGap;
        }
        layout.pageTop = kTabsTop + kTabHeight;
    }

    layout.heightDip = layout.pageTop + pageHeightDip;
    return layout;
}

} // namespace bruma::ui
