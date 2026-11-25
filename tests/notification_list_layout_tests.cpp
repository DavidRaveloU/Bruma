#include "check.h"
#include "ui/notification_list_layout.h"

namespace {

using namespace bruma::ui;

constexpr float kPitch = kNotificationRowDip + kNotificationGapDip;

} // namespace

void RunNotificationListLayoutTests() {
    const NotificationListLayout layout = ComputeNotificationListLayout(16.0f, 100.0f, 300.0f);

    {
        // The header sits on top of the list, and the clear button inside the header.
        CHECK_NEAR(layout.header.top, 100.0f, 0.01);
        CHECK_NEAR(layout.list.top, layout.header.bottom, 0.01);
        CHECK_NEAR(layout.list.bottom - layout.list.top,
                   kNotificationVisibleRows * kPitch - kNotificationGapDip, 0.01);
        CHECK(layout.clearAll.right <= layout.header.right);
        CHECK(layout.clearAll.left >= layout.header.left);
        CHECK_NEAR(layout.bounds.bottom, layout.list.bottom, 0.01);
    }
    {
        // Rows stack down the list, and scrolling moves them up without a second
        // offset anywhere else.
        const D2D1_RECT_F first = layout.Row(0, 0.0f);
        const D2D1_RECT_F second = layout.Row(1, 0.0f);
        CHECK_NEAR(first.top, layout.list.top, 0.01);
        CHECK_NEAR(second.top - first.top, kPitch, 0.01);
        CHECK_NEAR(layout.Row(1, 20.0f).top, second.top - 20.0f, 0.01);
    }
    {
        // Scroll range: nothing to scroll when the rows fit, and the last row's
        // bottom lines up with the viewport at the maximum.
        CHECK_NEAR(layout.ClampScroll(50.0f, 0), 0.0f, 0.001);
        CHECK_NEAR(layout.ClampScroll(50.0f, kNotificationVisibleRows), 0.0f, 0.001);
        CHECK_NEAR(layout.ClampScroll(-5.0f, 10), 0.0f, 0.001);
        const float max = layout.ClampScroll(10000.0f, 10);
        CHECK(max > 0.0f);
        CHECK_NEAR(layout.Row(9, max).bottom, layout.list.bottom, 0.01);
    }
    {
        // Hit testing: a row, its close button, the gap, the header, a row scrolled
        // out of the viewport.
        const D2D1_RECT_F row = layout.Row(1, 0.0f);
        const D2D1_RECT_F close = layout.Close(1, 0.0f);
        CHECK(layout.RowAt(row.left + 4.0f, row.top + 4.0f, 0.0f, 5) == 1);
        CHECK(layout.RowAt(row.left + 4.0f, row.bottom + 1.0f, 0.0f, 5) == -1);
        CHECK(layout.RowAt(row.left + 4.0f, layout.header.top + 2.0f, 0.0f, 5) == -1);
        CHECK(layout.CloseAt((close.left + close.right) * 0.5f, (close.top + close.bottom) * 0.5f,
                             0.0f, 5) == 1);
        CHECK(layout.CloseAt(row.left + 4.0f, row.top + 4.0f, 0.0f, 5) == -1);
        // Row 9 does not exist in a list of 5.
        CHECK(layout.RowAt(row.left + 4.0f, layout.list.bottom - 1.0f, 5000.0f, 5) == -1);
        // A row scrolled above the viewport cannot be hit through the header.
        CHECK(layout.RowAt(row.left + 4.0f, layout.header.top + 2.0f, 200.0f, 10) == -1);
    }
    {
        // The close button stays inside its row.
        for (int i = 0; i < 6; ++i) {
            const D2D1_RECT_F row = layout.Row(i, 0.0f);
            const D2D1_RECT_F close = layout.Close(i, 0.0f);
            CHECK(close.left >= row.left && close.right <= row.right);
            CHECK(close.top >= row.top && close.bottom <= row.bottom);
        }
    }
}
