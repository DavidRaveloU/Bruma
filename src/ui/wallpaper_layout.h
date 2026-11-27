#pragma once
#include <d2d1.h>

#include "ui/island_layout.h"

namespace bruma::ui {

inline constexpr int kWallpaperColumns = 2;
inline constexpr int kWallpaperRows = 3;
inline constexpr int kWallpaperPerPage = kWallpaperColumns * kWallpaperRows;

// The wallpaper page's geometry, relative to the page's own top-left corner and as wide
// as the panel: a header with the paging buttons, a grid of 16:9 thumbnails, and a line
// of text under it naming one.
struct WallpaperLayout {
    float widthDip = 0.0f;
    float heightDip = 0.0f;

    D2D1_RECT_F title{};
    D2D1_RECT_F counter{}; // "1/3"
    D2D1_RECT_F prev{};
    D2D1_RECT_F next{};

    D2D1_RECT_F cell[kWallpaperPerPage]{};
    int cellCount = 0;

    D2D1_RECT_F caption{};
    // The message shown instead of the grid when the folder holds no images.
    D2D1_RECT_F empty{};
};

// Pure geometry, no GPU. `images` is how many thumbnails this page shows (0 to
// kWallpaperPerPage).
WallpaperLayout ComputeWallpaperLayout(int images);

} // namespace bruma::ui
