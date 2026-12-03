#include "ui/dock_layout.h"

#include <algorithm>
#include <cmath>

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

DockLayout ComputeDockLayout(int itemCount, int pinnedCount, float availableWidthDip, float iconDip, bool trash, bool divider) {
    DockLayout layout;
    if (itemCount <= 0) return layout;
    const int apps = itemCount - (trash ? 1 : 0);
    pinnedCount = std::clamp(pinnedCount, 0, apps);
    const bool separator = divider && pinnedCount > 0 && pinnedCount < apps;
    const bool trashSeparator = trash && apps > 0;

    const float fixed = 2.0f * kDockPadXDip + (itemCount - 1) * kDockGapDip + (separator ? kDockSeparatorDip : 0.0f) +
                        (trashSeparator ? kDockSeparatorDip : 0.0f);
    const float fit = (availableWidthDip - fixed) / static_cast<float>(itemCount);
    layout.iconDip = std::clamp(fit, kDockMinIconDip, (std::max)(iconDip, kDockMinIconDip));

    layout.widthDip = fixed + itemCount * layout.iconDip;
    layout.heightDip = kDockPadTopDip + layout.iconDip + kDockDotRowDip;

    float x = kDockPadXDip;
    for (int i = 0; i < itemCount; ++i) {
        if (separator && i == pinnedCount) {
            layout.separatorX = x - kDockGapDip / 2.0f + kDockSeparatorDip / 2.0f;
            layout.separatorBefore = i;
            x += kDockSeparatorDip;
        }
        if (trashSeparator && i == apps) {
            layout.trashSeparatorX = x - kDockGapDip / 2.0f + kDockSeparatorDip / 2.0f;
            layout.trashBefore = i;
            x += kDockSeparatorDip;
        }
        layout.icon.push_back({x, kDockPadTopDip, x + layout.iconDip, kDockPadTopDip + layout.iconDip});
        x += layout.iconDip + kDockGapDip;
    }
    return layout;
}

std::vector<float> MagnifyScales(const DockLayout& layout, float pointerX, float maxScale) {
    std::vector<float> scales(layout.icon.size(), 1.0f);
    if (pointerX < 0.0f) return scales;
    for (size_t i = 0; i < scales.size(); ++i) {
        const float distance = std::fabs((layout.icon[i].left + layout.icon[i].right) / 2.0f - pointerX);
        if (distance >= kDockReachDip) continue;
        const float c = std::cos(distance / kDockReachDip * 1.5707963f);
        scales[i] = 1.0f + (maxScale - 1.0f) * c * c;
    }
    return scales;
}

DockFrame ArrangeFrame(const DockLayout& layout, const std::vector<float>& scales) {
    DockFrame frame;
    const size_t count = layout.icon.size();
    if (count == 0 || scales.size() != count) return frame;

    float total = 2.0f * kDockPadXDip + (count - 1) * kDockGapDip + (layout.separatorBefore >= 0 ? kDockSeparatorDip : 0.0f) +
                  (layout.trashBefore >= 0 ? kDockSeparatorDip : 0.0f);
    for (float s : scales) total += layout.iconDip * s;
    frame.left = (layout.widthDip - total) / 2.0f;
    frame.right = frame.left + total;

    float x = frame.left + kDockPadXDip;
    for (size_t i = 0; i < count; ++i) {
        if (static_cast<int>(i) == layout.separatorBefore) {
            frame.separatorX = x - kDockGapDip / 2.0f + kDockSeparatorDip / 2.0f;
            x += kDockSeparatorDip;
        }
        if (static_cast<int>(i) == layout.trashBefore) {
            frame.trashSeparatorX = x - kDockGapDip / 2.0f + kDockSeparatorDip / 2.0f;
            x += kDockSeparatorDip;
        }
        const float size = layout.iconDip * scales[i];
        const float bottom = layout.icon[i].bottom;
        frame.icon.push_back({x, bottom - size, x + size, bottom});
        x += size + kDockGapDip;
    }
    return frame;
}

int DockFrame::ItemAt(float x, float y, float baselineDip) const {
    if (icon.empty() || y > baselineDip + kDockDotRowDip) return -1;
    for (size_t i = 0; i < icon.size(); ++i) {
        const float left = icon[i].left - (i == 0 ? kDockPadXDip : kDockGapDip / 2.0f);
        const float right = icon[i].right + (i + 1 == icon.size() ? kDockPadXDip : kDockGapDip / 2.0f);
        if (x >= left && x < right && y >= icon[i].top) return static_cast<int>(i);
    }
    return -1;
}

} // namespace bruma::ui
