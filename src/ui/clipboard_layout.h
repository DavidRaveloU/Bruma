#pragma once
#include <d2d1.h>

namespace bruma::ui {

// How many history rows the page shows at once; older items stay in the history and
// come into view as newer ones are removed.
inline constexpr int kClipboardVisibleRows = 6;

// The clipboard page's geometry, relative to the page's own top-left corner and as
// wide as the panel.
struct ClipboardLayout {
    float widthDip = 0.0f;
    float heightDip = 0.0f;

    D2D1_RECT_F title{};
    D2D1_RECT_F clear{}; // the "Clear" button in the header

    // One entry per visible item: the row, and the remove button inside it.
    D2D1_RECT_F row[kClipboardVisibleRows]{};
    D2D1_RECT_F remove[kClipboardVisibleRows]{};
    int rowCount = 0;

    // The message shown instead of rows when the history is empty.
    D2D1_RECT_F empty{};
};

// Pure geometry, no GPU. `items` is how many items the history holds; at most
// kClipboardVisibleRows get a row.
ClipboardLayout ComputeClipboardLayout(int items);

} // namespace bruma::ui
