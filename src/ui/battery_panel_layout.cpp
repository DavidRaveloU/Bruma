#include "ui/battery_panel_layout.h"

#include <algorithm>

namespace bruma::ui {

int BatteryPanelLayout::RowAt(float xDip, float yDip) const {
    for (size_t i = 0; i < rows.size(); ++i) {
        const D2D1_RECT_F& row = rows[i];
        if (xDip >= row.left && xDip < row.right && yDip >= row.top && yDip < row.bottom) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

BatteryPanelLayout ComputeBatteryPanelLayout(int planCount) {
    BatteryPanelLayout out;
    out.widthDip = kBatteryPanelWidthDip;

    const float left = kBatteryInsetDip;
    const float right = kBatteryPanelWidthDip - kBatteryInsetDip;
    const float padX = 8.0f;

    // Header: the battery and its percentage on one line, the status under them.
    const float top = kBatteryInsetDip;
    const float lineMid = top + 20.0f;
    out.icon = D2D1::RectF(left + padX, lineMid - kBatteryIconHeightDip * 0.5f,
                           left + padX + kBatteryIconWidthDip,
                           lineMid + kBatteryIconHeightDip * 0.5f);
    out.title = D2D1::RectF(out.icon.right + 10.0f, lineMid - 12.0f, right - padX, lineMid + 12.0f);
    out.status = D2D1::RectF(left + padX, top + 36.0f, right - padX, top + 52.0f);

    float bottom = top + kBatteryHeaderHeightDip;
    const int count = std::max(planCount, 0);
    if (count > 0) {
        bottom += kBatteryListGapDip;
        for (int i = 0; i < count; ++i) {
            out.rows.push_back(D2D1::RectF(left, bottom, right, bottom + kBatteryRowHeightDip));
            bottom += kBatteryRowHeightDip;
        }
    }
    out.heightDip = bottom + kBatteryInsetDip;
    return out;
}

} // namespace bruma::ui
