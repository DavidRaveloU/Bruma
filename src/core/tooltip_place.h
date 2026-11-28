#pragma once
#include <algorithm>

namespace bruma::core {

struct TipRect {
    int left = 0, top = 0, right = 0, bottom = 0;
};

// Where a tooltip of `width` x `height` goes for a control at `anchor`: centred under it, or
// above it when the bottom of `screen` would cut it off, and never past a side of `screen`.
// Everything is in pixels of the same space (screen coordinates).
inline TipRect PlaceTooltip(const TipRect& anchor, int width, int height, const TipRect& screen, int gap) {
    int x = (anchor.left + anchor.right - width) / 2;
    int y = anchor.bottom + gap;
    if (y + height > screen.bottom) y = anchor.top - gap - height;
    x = (std::max)(screen.left, (std::min)(x, screen.right - width)); // parentheses: windows.h defines min/max macros
    y = (std::max)(screen.top, y);
    return {x, y, x + width, y + height};
}

} // namespace bruma::core
