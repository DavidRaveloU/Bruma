#include "ui/control_center_layout.h"

#include <algorithm>

namespace bruma::ui {

namespace {

constexpr int kMaxRows = 32;

float ColumnLeft(int col) {
    return kControlPaddingDip + static_cast<float>(col) * (kControlCellWidthDip + kControlGapDip);
}

float RowTop(int row) {
    return kControlPaddingDip + static_cast<float>(row) * (kControlRowHeightDip + kControlGapDip);
}

} // namespace

ControlCenterLayout ComputeControlCenterLayout(const core::ControlModule* modules, int count) {
    ControlCenterLayout layout;
    layout.widthDip = ColumnLeft(core::kControlColumns) - kControlGapDip + kControlPaddingDip;

    bool taken[kMaxRows][core::kControlColumns] = {};
    int usedRows = 0;

    for (int i = 0; i < count; ++i) {
        // A module wider than the grid or taller than the table can never fit;
        // clamp it so one bad entry cannot hide the rest.
        const int cols = std::clamp(modules[i].cols, 1, core::kControlColumns);
        const int rows = std::clamp(modules[i].rows, 1, kMaxRows);

        int placedRow = -1;
        int placedCol = -1;
        for (int row = 0; row + rows <= kMaxRows && placedRow < 0; ++row) {
            for (int col = 0; col + cols <= core::kControlColumns; ++col) {
                bool free = true;
                for (int r = row; r < row + rows && free; ++r) {
                    for (int c = col; c < col + cols; ++c) {
                        if (taken[r][c]) {
                            free = false;
                            break;
                        }
                    }
                }
                if (free) {
                    placedRow = row;
                    placedCol = col;
                    break;
                }
            }
        }

        if (placedRow < 0) {
            layout.modules.push_back(D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f));
            continue;
        }

        for (int r = placedRow; r < placedRow + rows; ++r) {
            for (int c = placedCol; c < placedCol + cols; ++c) taken[r][c] = true;
        }
        usedRows = std::max(usedRows, placedRow + rows);

        const float left = ColumnLeft(placedCol);
        const float top = RowTop(placedRow);
        layout.modules.push_back(
            D2D1::RectF(left, top,
                        ColumnLeft(placedCol + cols) - kControlGapDip,
                        RowTop(placedRow + rows) - kControlGapDip));
    }

    const float modulesBottom =
        usedRows == 0 ? kControlPaddingDip : RowTop(usedRows) - kControlGapDip;
    layout.notifications = ComputeNotificationListLayout(
        kControlPaddingDip, modulesBottom + kControlGapDip, layout.widthDip - 2.0f * kControlPaddingDip);
    layout.heightDip = layout.notifications.bounds.bottom + kControlPaddingDip;
    return layout;
}

int ControlCenterLayout::ModuleAt(float xDip, float yDip) const {
    for (size_t i = 0; i < modules.size(); ++i) {
        const D2D1_RECT_F& r = modules[i];
        if (xDip >= r.left && xDip < r.right && yDip >= r.top && yDip < r.bottom) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

} // namespace bruma::ui
