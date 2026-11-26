#pragma once
#include <d2d1.h>

#include <vector>

namespace bruma::ui {

inline constexpr float kTrayPanelWidthDip = 260.0f;
inline constexpr float kTrayRowHeightDip = 32.0f;
inline constexpr float kTrayPanelInsetDip = 6.0f;
inline constexpr float kTrayToggleWidthDip = 28.0f;
inline constexpr float kTrayRowIconDip = 14.0f;
inline constexpr float kTrayRowPadDip = 8.0f;
// The panel has no scrolling yet: past this many rows the rest are not listed.
inline constexpr int kTrayMaxRows = 16;

// One row: the icon, its name and the switch that puts it on the bar or takes it off.
struct TrayRow {
    D2D1_RECT_F row{};
    D2D1_RECT_F icon{};
    D2D1_RECT_F label{};
    D2D1_RECT_F toggle{};
};

// Everything the tray panel paints, in DIPs. Pure math, no window or device.
struct TrayPanelLayout {
    float widthDip = 0.0f;
    float heightDip = 0.0f;
    std::vector<TrayRow> rows;
    // Where the "nothing here" line goes when there are no rows.
    D2D1_RECT_F empty{};

    // The row under the point, or -1. The switch counts as part of its row.
    int RowAt(float xDip, float yDip) const;
    // The row whose switch is under the point, or -1.
    int ToggleAt(float xDip, float yDip) const;
};

TrayPanelLayout ComputeTrayPanelLayout(int rowCount);

} // namespace bruma::ui
