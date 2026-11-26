#include "ui/tray_panel_layout.h"

#include <algorithm>

namespace bruma::ui {

namespace {

bool Inside(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

} // namespace

int TrayPanelLayout::RowAt(float xDip, float yDip) const {
    for (size_t i = 0; i < rows.size(); ++i) {
        if (Inside(rows[i].row, xDip, yDip)) return static_cast<int>(i);
    }
    return -1;
}

int TrayPanelLayout::ToggleAt(float xDip, float yDip) const {
    for (size_t i = 0; i < rows.size(); ++i) {
        if (Inside(rows[i].toggle, xDip, yDip)) return static_cast<int>(i);
    }
    return -1;
}

TrayPanelLayout ComputeTrayPanelLayout(int rowCount) {
    TrayPanelLayout out;
    out.widthDip = kTrayPanelWidthDip;

    const int shown = std::clamp(rowCount, 0, kTrayMaxRows);
    const float left = kTrayPanelInsetDip;
    const float right = kTrayPanelWidthDip - kTrayPanelInsetDip;

    float top = kTrayPanelInsetDip;
    for (int i = 0; i < shown; ++i) {
        TrayRow row;
        row.row = D2D1::RectF(left, top, right, top + kTrayRowHeightDip);
        const float mid = top + kTrayRowHeightDip * 0.5f;
        row.icon = D2D1::RectF(left + kTrayRowPadDip, mid - kTrayRowIconDip * 0.5f,
                               left + kTrayRowPadDip + kTrayRowIconDip,
                               mid + kTrayRowIconDip * 0.5f);
        row.toggle = D2D1::RectF(right - kTrayToggleWidthDip, top, right, top + kTrayRowHeightDip);
        row.label = D2D1::RectF(row.icon.right + kTrayRowPadDip, top,
                                row.toggle.left - kTrayRowPadDip * 0.5f,
                                top + kTrayRowHeightDip);
        out.rows.push_back(row);
        top += kTrayRowHeightDip;
    }

    if (shown == 0) {
        out.empty = D2D1::RectF(left, top, right, top + kTrayRowHeightDip);
        top += kTrayRowHeightDip;
    }
    out.heightDip = top + kTrayPanelInsetDip;
    return out;
}

} // namespace bruma::ui
