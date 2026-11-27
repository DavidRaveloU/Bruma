#include "ui/wallpaper_layout.h"

#include <algorithm>
#include <cmath>

namespace bruma::ui {

namespace {
constexpr float kInset = 16.0f;
constexpr float kHeaderTop = 14.0f;
constexpr float kHeaderHeight = 28.0f;
constexpr float kButton = 24.0f;
constexpr float kButtonGap = 2.0f;
constexpr float kCounterWidth = 40.0f;
constexpr float kGap = 8.0f;
constexpr float kCaptionHeight = 22.0f;
constexpr float kBottomInset = 10.0f;
constexpr float kEmptyHeight = 72.0f;
} // namespace

WallpaperLayout ComputeWallpaperLayout(int images) {
    WallpaperLayout layout;
    layout.widthDip = kIslandWidthDip;
    layout.cellCount = std::clamp(images, 0, kWallpaperPerPage);

    const float buttonTop = kHeaderTop + (kHeaderHeight - kButton) * 0.5f;
    layout.next = D2D1::RectF(layout.widthDip - kInset - kButton, buttonTop, layout.widthDip - kInset,
                              buttonTop + kButton);
    layout.prev = D2D1::RectF(layout.next.left - kButtonGap - kButton, buttonTop,
                              layout.next.left - kButtonGap, buttonTop + kButton);
    layout.counter = D2D1::RectF(layout.prev.left - kCounterWidth, kHeaderTop, layout.prev.left,
                                 kHeaderTop + kHeaderHeight);
    layout.title = D2D1::RectF(kInset, kHeaderTop, layout.counter.left - kGap, kHeaderTop + kHeaderHeight);

    float bottom = layout.title.bottom + kGap;
    if (layout.cellCount == 0) {
        layout.empty = D2D1::RectF(kInset, bottom, layout.widthDip - kInset, bottom + kEmptyHeight);
        bottom = layout.empty.bottom;
    } else {
        const float cellWidth =
            (layout.widthDip - 2.0f * kInset - kGap * (kWallpaperColumns - 1)) / kWallpaperColumns;
        const float cellHeight = std::floor(cellWidth * 9.0f / 16.0f);
        for (int i = 0; i < layout.cellCount; ++i) {
            const int column = i % kWallpaperColumns;
            const int row = i / kWallpaperColumns;
            const float left = kInset + static_cast<float>(column) * (cellWidth + kGap);
            const float top = bottom + static_cast<float>(row) * (cellHeight + kGap);
            layout.cell[i] = D2D1::RectF(left, top, left + cellWidth, top + cellHeight);
        }
        const int rows = (layout.cellCount + kWallpaperColumns - 1) / kWallpaperColumns;
        bottom += static_cast<float>(rows) * (cellHeight + kGap);
        layout.caption = D2D1::RectF(kInset, bottom - kGap + 4.0f, layout.widthDip - kInset,
                                     bottom - kGap + 4.0f + kCaptionHeight);
        bottom = layout.caption.bottom;
    }

    layout.heightDip = bottom + kBottomInset;
    return layout;
}

} // namespace bruma::ui
