#include "ui/power_panel_layout.h"

namespace bruma::ui {

int PowerPanelLayout::RowAt(float xDip, float yDip) const {
    for (size_t i = 0; i < rows.size(); ++i) {
        const D2D1_RECT_F& row = rows[i];
        if (xDip >= row.left && xDip < row.right && yDip >= row.top && yDip < row.bottom) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

PowerPanelLayout ComputePowerPanelLayout(int actionCount, bool confirming) {
    PowerPanelLayout layout;
    layout.widthDip = kPowerPanelWidthDip;

    if (confirming) {
        const float titleTop = kPowerInsetDip + 2.0f;
        layout.title = D2D1::RectF(kPowerInsetDip * 2.0f, titleTop,
                                   layout.widthDip - kPowerInsetDip * 2.0f,
                                   titleTop + kPowerTitleHeightDip);
        const float top = layout.title.bottom + kPowerInsetDip;
        const float middle = layout.widthDip * 0.5f;
        layout.cancel = D2D1::RectF(kPowerInsetDip, top, middle - kPowerInsetDip * 0.5f,
                                    top + kPowerButtonHeightDip);
        layout.confirm = D2D1::RectF(middle + kPowerInsetDip * 0.5f, top,
                                     layout.widthDip - kPowerInsetDip,
                                     top + kPowerButtonHeightDip);
        layout.heightDip = layout.cancel.bottom + kPowerInsetDip;
        return layout;
    }

    float top = kPowerInsetDip;
    for (int i = 0; i < actionCount; ++i) {
        layout.rows.push_back(D2D1::RectF(kPowerInsetDip, top, layout.widthDip - kPowerInsetDip,
                                          top + kPowerRowHeightDip));
        top += kPowerRowHeightDip;
    }
    layout.heightDip = top + kPowerInsetDip;
    return layout;
}

} // namespace bruma::ui
