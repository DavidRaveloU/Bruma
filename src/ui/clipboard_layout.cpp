#include "ui/clipboard_layout.h"

#include <algorithm>

#include "ui/island_layout.h"

namespace bruma::ui {

namespace {
constexpr float kInset = 16.0f;
constexpr float kHeaderTop = 14.0f;
constexpr float kHeaderHeight = 28.0f;
constexpr float kClearWidth = 56.0f;
constexpr float kClearHeight = 24.0f;
constexpr float kHeaderGap = 8.0f;
constexpr float kRowInset = 8.0f;
constexpr float kRowHeight = 36.0f;
constexpr float kRowGap = 2.0f;
constexpr float kRemoveSize = 24.0f;
constexpr float kRemoveInset = 6.0f;
constexpr float kEmptyHeight = 72.0f;
constexpr float kBottomInset = 12.0f;
} // namespace

ClipboardLayout ComputeClipboardLayout(int items) {
    ClipboardLayout layout;
    layout.widthDip = kIslandWidthDip;

    layout.title = D2D1::RectF(kInset, kHeaderTop, layout.widthDip - kInset - kClearWidth - kHeaderGap,
                               kHeaderTop + kHeaderHeight);
    const float clearTop = kHeaderTop + (kHeaderHeight - kClearHeight) * 0.5f;
    layout.clear = D2D1::RectF(layout.widthDip - kInset - kClearWidth, clearTop,
                               layout.widthDip - kInset, clearTop + kClearHeight);

    float bottom = layout.title.bottom + kHeaderGap;
    if (items <= 0) {
        layout.empty = D2D1::RectF(kInset, bottom, layout.widthDip - kInset, bottom + kEmptyHeight);
        bottom = layout.empty.bottom;
    } else {
        layout.rowCount = std::min(items, kClipboardVisibleRows);
        for (int i = 0; i < layout.rowCount; ++i) {
            layout.row[i] = D2D1::RectF(kRowInset, bottom, layout.widthDip - kRowInset,
                                        bottom + kRowHeight);
            const float removeTop = bottom + (kRowHeight - kRemoveSize) * 0.5f;
            layout.remove[i] =
                D2D1::RectF(layout.row[i].right - kRemoveInset - kRemoveSize, removeTop,
                            layout.row[i].right - kRemoveInset, removeTop + kRemoveSize);
            bottom += kRowHeight + kRowGap;
        }
        bottom -= kRowGap;
    }

    layout.heightDip = bottom + kBottomInset;
    return layout;
}

} // namespace bruma::ui
