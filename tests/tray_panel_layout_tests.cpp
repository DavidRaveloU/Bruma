#include "check.h"
#include "ui/tray_panel_layout.h"

using bruma::ui::ComputeTrayPanelLayout;
using bruma::ui::TrayPanelLayout;
namespace ui = bruma::ui;

void RunTrayPanelLayoutTests() {
    {
        // Nothing in the tray still draws a panel, with a line saying so.
        const TrayPanelLayout layout = ComputeTrayPanelLayout(0);
        CHECK(layout.rows.empty());
        CHECK(layout.empty.bottom > layout.empty.top);
        CHECK_NEAR(layout.heightDip,
                   ui::kTrayPanelInsetDip * 2.0f + ui::kTrayRowHeightDip, 0.001);
        CHECK(layout.RowAt(20.0f, 20.0f) == -1);
    }
    for (const int count : {1, 2, 5, ui::kTrayMaxRows}) {
        // Rows stack without gaps or overlap, inside the panel, with the switch at the
        // right end and the label between the icon and the switch.
        const TrayPanelLayout layout = ComputeTrayPanelLayout(count);
        CHECK(static_cast<int>(layout.rows.size()) == count);
        CHECK_NEAR(layout.heightDip,
                   ui::kTrayPanelInsetDip * 2.0f + ui::kTrayRowHeightDip * count, 0.001);
        float previousBottom = ui::kTrayPanelInsetDip;
        for (int i = 0; i < count; ++i) {
            const ui::TrayRow& row = layout.rows[static_cast<size_t>(i)];
            CHECK_NEAR(row.row.top, previousBottom, 0.001);
            previousBottom = row.row.bottom;
            CHECK(row.row.left >= 0.0f && row.row.right <= layout.widthDip);
            CHECK(row.icon.left >= row.row.left && row.icon.right <= row.label.left);
            CHECK(row.label.right <= row.toggle.left);
            CHECK(row.toggle.right <= row.row.right);
            CHECK(row.label.right > row.label.left);

            // Pointing at the row, its switch and its icon each find that row.
            const float mid = (row.row.top + row.row.bottom) * 0.5f;
            CHECK(layout.RowAt((row.icon.left + row.icon.right) * 0.5f, mid) == i);
            CHECK(layout.RowAt((row.toggle.left + row.toggle.right) * 0.5f, mid) == i);
            CHECK(layout.ToggleAt((row.toggle.left + row.toggle.right) * 0.5f, mid) == i);
            CHECK(layout.ToggleAt((row.icon.left + row.icon.right) * 0.5f, mid) == -1);
        }
        CHECK(previousBottom + ui::kTrayPanelInsetDip <= layout.heightDip + 0.001f);
    }
    {
        // Past the cap the rest are not listed, and the panel stops growing.
        const TrayPanelLayout capped = ComputeTrayPanelLayout(ui::kTrayMaxRows + 10);
        CHECK(static_cast<int>(capped.rows.size()) == ui::kTrayMaxRows);
        CHECK_NEAR(capped.heightDip, ComputeTrayPanelLayout(ui::kTrayMaxRows).heightDip, 0.001);
        // A negative count is nothing, not a crash.
        CHECK(ComputeTrayPanelLayout(-3).rows.empty());
    }
    {
        // The gutter around the rows belongs to no row.
        const TrayPanelLayout layout = ComputeTrayPanelLayout(3);
        CHECK(layout.RowAt(1.0f, 40.0f) == -1);
        CHECK(layout.RowAt(100.0f, 1.0f) == -1);
        CHECK(layout.RowAt(100.0f, layout.heightDip - 1.0f) == -1);
    }
}
