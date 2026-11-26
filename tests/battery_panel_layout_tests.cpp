#include "check.h"
#include "ui/battery_panel_layout.h"

using bruma::ui::BatteryPanelLayout;
using bruma::ui::ComputeBatteryPanelLayout;
namespace ui = bruma::ui;

void RunBatteryPanelLayoutTests() {
    {
        // With no plans the header still stands on its own.
        const BatteryPanelLayout layout = ComputeBatteryPanelLayout(0);
        CHECK(layout.rows.empty());
        CHECK_NEAR(layout.heightDip, ui::kBatteryInsetDip * 2.0f + ui::kBatteryHeaderHeightDip,
                   0.001);
        CHECK(layout.RowAt(100.0f, 100.0f) == -1);
        CHECK(ComputeBatteryPanelLayout(-2).rows.empty());
    }
    for (const int count : {1, 3, 6}) {
        const BatteryPanelLayout layout = ComputeBatteryPanelLayout(count);
        CHECK(static_cast<int>(layout.rows.size()) == count);
        CHECK_NEAR(layout.heightDip,
                   ui::kBatteryInsetDip * 2.0f + ui::kBatteryHeaderHeightDip +
                       ui::kBatteryListGapDip + ui::kBatteryRowHeightDip * count,
                   0.001);

        // The header pieces sit inside the panel and above the list.
        CHECK(layout.icon.left >= 0.0f && layout.icon.right <= layout.title.left);
        CHECK(layout.title.right <= layout.widthDip);
        CHECK(layout.status.top >= layout.icon.bottom);
        CHECK(layout.status.bottom <= layout.rows[0].top);

        // Rows stack without gaps or overlap and each is found at its centre.
        float previousBottom = layout.rows[0].top;
        for (int i = 0; i < count; ++i) {
            const D2D1_RECT_F& row = layout.rows[static_cast<size_t>(i)];
            CHECK_NEAR(row.top, previousBottom, 0.001);
            previousBottom = row.bottom;
            CHECK(row.left >= 0.0f && row.right <= layout.widthDip);
            CHECK(layout.RowAt((row.left + row.right) * 0.5f, (row.top + row.bottom) * 0.5f) == i);
        }
        CHECK(previousBottom + ui::kBatteryInsetDip <= layout.heightDip + 0.001f);

        // The header is not a row, and neither is the gutter below the list.
        CHECK(layout.RowAt(layout.title.left, layout.title.top) == -1);
        CHECK(layout.RowAt(100.0f, layout.heightDip - 1.0f) == -1);
    }
}
