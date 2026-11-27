#include "ui/dock_layout.h"

#include <algorithm>

namespace bruma::ui {

D2D1_POINT_2F DockLayout::DotCentre(int i) const {
    const D2D1_RECT_F& rect = icon[static_cast<size_t>(i)];
    return {(rect.left + rect.right) / 2.0f, rect.bottom + kDockDotRowDip / 2.0f};
}

int DockLayout::ItemAt(float x, float y) const {
    if (icon.empty() || y < 0.0f || y > heightDip) return -1;
    for (size_t i = 0; i < icon.size(); ++i) {
        // Half a gap on each side, so a row of icons has no dead strip between them.
        const float left = icon[i].left - (i == 0 ? kDockPadXDip : kDockGapDip / 2.0f);
        const float right = icon[i].right + (i + 1 == icon.size() ? kDockPadXDip : kDockGapDip / 2.0f);
        if (x >= left && x < right) return static_cast<int>(i);
    }
    return -1;
}

DockLayout ComputeDockLayout(int itemCount, int pinnedCount, float availableWidthDip) {
    DockLayout layout;
    if (itemCount <= 0) return layout;
    pinnedCount = std::clamp(pinnedCount, 0, itemCount);
    const bool separator = pinnedCount > 0 && pinnedCount < itemCount;

    const float fixed = 2.0f * kDockPadXDip + (itemCount - 1) * kDockGapDip + (separator ? kDockSeparatorDip : 0.0f);
    const float fit = (availableWidthDip - fixed) / static_cast<float>(itemCount);
    layout.iconDip = std::clamp(fit, kDockMinIconDip, kDockIconDip);

    layout.widthDip = fixed + itemCount * layout.iconDip;
    layout.heightDip = kDockPadTopDip + layout.iconDip + kDockDotRowDip;

    float x = kDockPadXDip;
    for (int i = 0; i < itemCount; ++i) {
        if (separator && i == pinnedCount) {
            layout.separatorX = x - kDockGapDip / 2.0f + kDockSeparatorDip / 2.0f;
            x += kDockSeparatorDip;
        }
        layout.icon.push_back({x, kDockPadTopDip, x + layout.iconDip, kDockPadTopDip + layout.iconDip});
        x += layout.iconDip + kDockGapDip;
    }
    return layout;
}

} // namespace bruma::ui
