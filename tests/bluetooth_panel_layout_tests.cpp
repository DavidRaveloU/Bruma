#include "check.h"

#include "ui/bluetooth_panel_layout.h"

using bruma::ui::BluetoothPanelInput;
using bruma::ui::BluetoothPanelLayout;
using bruma::ui::ComputeBluetoothPanelLayout;

namespace {

constexpr float kWidth = 300.0f;
constexpr float kRowDip = 44.0f;
constexpr float kVisibleRows = 4.0f;
constexpr float kListHeight = kRowDip * kVisibleRows;
constexpr float kEpsilon = 0.01f;

bool IsEmpty(const D2D1_RECT_F& rect) {
    return rect.right <= rect.left || rect.bottom <= rect.top;
}

bool Inside(const D2D1_RECT_F& outer, const D2D1_RECT_F& inner) {
    return inner.left >= outer.left - kEpsilon && inner.right <= outer.right + kEpsilon &&
           inner.top >= outer.top - kEpsilon && inner.bottom <= outer.bottom + kEpsilon;
}

bool SameRect(const D2D1_RECT_F& a, const D2D1_RECT_F& b) {
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

BluetoothPanelLayout Layout(float width, int rows, bool scanOpen = false, bool message = false) {
    BluetoothPanelInput input;
    input.widthDip = width;
    input.rowCount = rows;
    input.scanOpen = scanOpen;
    input.message = message;
    return ComputeBluetoothPanelLayout(input);
}

BluetoothPanelLayout Layout(int rows, bool scanOpen = false, bool message = false) {
    return Layout(kWidth, rows, scanOpen, message);
}

// --- Paired list -------------------------------------------------------------

void IdleLayoutReservesHeaderListAndFooter() {
    const BluetoothPanelLayout layout = Layout(0);

    CHECK(layout.visibleRows == 4);
    // 40 header + 4 x 44 list + 44 footer: the panel never resizes as devices
    // come and go, so a row cannot jump while the pointer is on it.
    CHECK_NEAR(layout.heightDip, 260.0, kEpsilon);
    CHECK_NEAR(layout.heightDip, layout.panel.bottom, kEpsilon);

    CHECK_NEAR(layout.header.top, 0.0, kEpsilon);
    CHECK_NEAR(layout.header.bottom, 40.0, kEpsilon);
    CHECK(Inside(layout.header, layout.title));
    CHECK(!IsEmpty(layout.title));

    CHECK_NEAR(layout.list.top, layout.header.bottom, kEpsilon);
    CHECK_NEAR(layout.list.bottom - layout.list.top, kListHeight, kEpsilon);

    // The footer starts where the list ends: no gap the paint would leave black.
    CHECK_NEAR(layout.footer.top, layout.list.bottom, kEpsilon);
    CHECK_NEAR(layout.footer.bottom, layout.heightDip, kEpsilon);
    CHECK(Inside(layout.footer, layout.button));
    CHECK(!IsEmpty(layout.button));

    // The scan-only pieces do not exist in the paired list.
    CHECK(IsEmpty(layout.scanTitle));
    CHECK(IsEmpty(layout.message));
}

void SwitchSitsInTheHeaderWithAThumbSizedTarget() {
    const BluetoothPanelLayout layout = Layout(2);

    CHECK(Inside(layout.header, layout.switchTrack));
    CHECK(layout.switchTrack.right <= kWidth - 8.0f);
    CHECK(layout.switchTrack.bottom > layout.switchTrack.top);

    // The track is smaller than the 26 DIP minimum, so the target grows around
    // it without ever leaving the header.
    CHECK(Inside(layout.header, layout.switchHit));
    CHECK(layout.switchHit.top <= layout.switchTrack.top);
    CHECK(layout.switchHit.bottom >= layout.switchTrack.bottom);
    CHECK(layout.switchHit.right >= layout.switchTrack.right);
}

// --- Scan view ---------------------------------------------------------------

void ScanLayoutAddsATitleAndPushesTheListDown() {
    const BluetoothPanelLayout idle = Layout(0);
    const BluetoothPanelLayout scan = Layout(0, true, false);

    CHECK(!IsEmpty(scan.scanTitle));
    CHECK(Inside(scan.header, scan.scanTitle) == false);
    CHECK_NEAR(scan.scanTitle.top, idle.header.bottom, kEpsilon);
    CHECK_NEAR(scan.list.top, scan.scanTitle.bottom, kEpsilon);
    CHECK(IsEmpty(scan.message));

    // The list keeps its four rows; the panel is one title taller, nothing more.
    CHECK_NEAR(scan.list.bottom - scan.list.top, kListHeight, kEpsilon);
    CHECK_NEAR(scan.heightDip, idle.heightDip + 24.0, kEpsilon);
    CHECK_NEAR(scan.heightDip, scan.panel.bottom, kEpsilon);
}

void FailureLineGrowsTheScanViewWithoutCoveringARow() {
    const BluetoothPanelLayout clean = Layout(3, true, false);
    const BluetoothPanelLayout failed = Layout(3, true, true);

    CHECK(IsEmpty(clean.message));
    CHECK(!IsEmpty(failed.message));

    // The reason sits between the title and the list, and the list moved down by
    // exactly the line plus its gap: it never overlays the first row.
    CHECK(failed.message.top >= failed.scanTitle.bottom);
    CHECK(failed.message.bottom <= failed.list.top);
    CHECK_NEAR(failed.list.top, clean.list.top + 24.0, kEpsilon);
    CHECK_NEAR(failed.heightDip, clean.heightDip + 24.0, kEpsilon);
    CHECK_NEAR(failed.list.bottom - failed.list.top, kListHeight, kEpsilon);
}

// --- Rows and scroll ---------------------------------------------------------

void IdleMessageSitsBetweenHeaderAndList() {
    // A failed removal is reported in the paired list, above the rows and below
    // the header, so growing the panel never hides the device it is about.
    const BluetoothPanelLayout clean = Layout(2);
    const BluetoothPanelLayout withMessage = Layout(2, false, true);

    CHECK(IsEmpty(clean.message));
    CHECK(!IsEmpty(withMessage.message));
    CHECK(withMessage.message.top >= clean.header.bottom);
    CHECK(withMessage.message.bottom <= withMessage.list.top);
    CHECK_NEAR(withMessage.list.top, clean.list.top + 24.0, kEpsilon);
    CHECK_NEAR(withMessage.heightDip, clean.heightDip + 24.0, kEpsilon);
    CHECK_NEAR(withMessage.list.bottom - withMessage.list.top, kListHeight, kEpsilon);
    // No scan title in the paired list: the message hangs from the header.
    CHECK(IsEmpty(withMessage.scanTitle));
}

void RowsFillTheViewportTopDown() {
    const BluetoothPanelLayout layout = Layout(9);

    const D2D1_RECT_F first = layout.Row(0, 0.0f);
    CHECK_NEAR(first.top, layout.list.top, kEpsilon);
    CHECK_NEAR(first.bottom - first.top, kRowDip, kEpsilon);
    CHECK(first.left >= layout.list.left);
    CHECK(first.right <= layout.list.right);

    const D2D1_RECT_F last = layout.Row(3, 0.0f);
    CHECK_NEAR(last.bottom, layout.list.bottom, kEpsilon);

    // The scroll offset is part of the rect: the paint and the hit test both
    // read the same one and nobody adds it twice.
    const D2D1_RECT_F scrolled = layout.Row(0, 30.0f);
    CHECK_NEAR(scrolled.top, layout.list.top - 30.0, kEpsilon);
}

void ScrollRangeFollowsTheRowCount() {
    CHECK_NEAR(Layout(0).scrollMaxDip, 0.0, kEpsilon);
    CHECK_NEAR(Layout(4).scrollMaxDip, 0.0, kEpsilon);
    // Six rows beyond the viewport, one row each.
    CHECK_NEAR(Layout(10).scrollMaxDip, 6.0 * kRowDip, kEpsilon);

    const BluetoothPanelLayout layout = Layout(10);
    CHECK_NEAR(layout.ClampScroll(-20.0f, 10), 0.0, kEpsilon);
    CHECK_NEAR(layout.ClampScroll(50.0f, 10), 50.0, kEpsilon);
    CHECK_NEAR(layout.ClampScroll(9999.0f, 10), layout.scrollMaxDip, kEpsilon);
}

void ThumbIsProportionalAndStaysGrabbable() {
    // Nothing to scroll: no thumb at all, so the paint never shows a bar that
    // does nothing.
    CHECK(IsEmpty(Layout(2).ScrollThumb(0.0f)));

    const BluetoothPanelLayout layout = Layout(40);
    const D2D1_RECT_F track = layout.ScrollTrack();
    const D2D1_RECT_F thumb = layout.ScrollThumb(0.0f);

    CHECK(!IsEmpty(thumb));
    CHECK(thumb.top >= track.top - kEpsilon);
    CHECK(thumb.bottom <= track.bottom + kEpsilon);
    CHECK(thumb.bottom - thumb.top >= 16.0f - kEpsilon);
    CHECK(thumb.bottom - thumb.top < track.bottom - track.top);
    CHECK_NEAR(thumb.top, track.top, kEpsilon);

    // At the end of the range the thumb sits at the end of the track, so the bar
    // never lies about how much is left.
    const D2D1_RECT_F atEnd = layout.ScrollThumb(layout.scrollMaxDip);
    CHECK_NEAR(atEnd.bottom, track.bottom, kEpsilon);

    // The grab band is wider than the 3 DIP thumb, or it is unhittable.
    const D2D1_RECT_F hit = layout.ScrollHit();
    CHECK(hit.left < thumb.left);
    CHECK(hit.right > thumb.right);
    CHECK_NEAR(hit.top, track.top, kEpsilon);
    CHECK_NEAR(hit.bottom, track.bottom, kEpsilon);
}

void RowAtOnlyAnswersInsideTheViewport() {
    const BluetoothPanelLayout layout = Layout(10);
    const float midX = (layout.list.left + layout.list.right) * 0.5f;

    CHECK(layout.RowAt(midX, layout.list.top + 2.0f, 0.0f, 10) == 0);
    CHECK(layout.RowAt(midX, layout.list.top + 46.0f, 0.0f, 10) == 1);
    CHECK(layout.RowAt(midX, layout.list.bottom - 2.0f, 0.0f, 10) == 3);

    // Header, footer and the padding between them are not rows.
    CHECK(layout.RowAt(midX, layout.header.top + 2.0f, 0.0f, 10) == -1);
    CHECK(layout.RowAt(midX, layout.footer.top + 2.0f, 0.0f, 10) == -1);
    CHECK(layout.RowAt(layout.panel.left + 1.0f, layout.list.top + 2.0f, 0.0f, 10) == -1);

    // The scroll moves the rows under the pointer, and a row scrolled past the
    // end of the list is not hittable just because its index exists.
    CHECK(layout.RowAt(midX, layout.list.top + 2.0f, 44.0f, 10) == 1);
    CHECK(layout.RowAt(midX, layout.list.top + 2.0f, 44.0f, 10) != 0);
    CHECK(layout.RowAt(midX, layout.list.bottom - 2.0f, layout.scrollMaxDip, 10) == 9);
    CHECK(layout.RowAt(midX, layout.list.bottom - 2.0f, layout.scrollMaxDip, 4) == -1);
}

void ScanRowsUseTheSameViewport() {
    const BluetoothPanelLayout layout = Layout(2, true, true);
    const float midX = (layout.list.left + layout.list.right) * 0.5f;

    CHECK(layout.RowAt(midX, layout.list.top + 1.0f, 0.0f, 2) == 0);
    CHECK(layout.RowAt(midX, layout.scanTitle.top + 1.0f, 0.0f, 2) == -1);
    CHECK(layout.RowAt(midX, layout.message.top + 1.0f, 0.0f, 2) == -1);
}

// --- Invariants --------------------------------------------------------------

// Every width the panel could be asked for, including a narrow monitor at 300 %
// scaling. Nothing may leave the panel, overlap the footer or the header, or
// stop being hittable.
void CheckInvariants(float width) {
    for (int mode = 0; mode < 4; ++mode) {
        const bool scanOpen = (mode & 1) != 0;
        const bool message = (mode & 2) != 0;
        const BluetoothPanelLayout layout = Layout(width, 7, scanOpen, message);

        CHECK(layout.panel.left == 0.0f);
        CHECK_NEAR(layout.panel.right, width, kEpsilon);
        CHECK_NEAR(layout.panel.bottom, layout.heightDip, kEpsilon);

        CHECK(Inside(layout.panel, layout.header));
        CHECK(Inside(layout.panel, layout.list));
        CHECK(Inside(layout.panel, layout.footer));
        CHECK(Inside(layout.panel, layout.button));
        CHECK(Inside(layout.header, layout.switchHit));
        CHECK(Inside(layout.panel, layout.title));
        CHECK_NEAR(layout.list.bottom - layout.list.top, kListHeight, kEpsilon);
        CHECK_NEAR(layout.footer.top, layout.list.bottom, kEpsilon);
        CHECK(layout.header.bottom <= layout.list.top);
        CHECK(layout.title.right <= layout.switchTrack.left);

        if (scanOpen) {
            CHECK(Inside(layout.panel, layout.scanTitle));
            CHECK(layout.scanTitle.bottom <= layout.list.top);
        } else {
            CHECK(IsEmpty(layout.scanTitle));
        }

        if (message) {
            CHECK(Inside(layout.panel, layout.message));
            CHECK(layout.message.bottom <= layout.list.top);
        } else {
            CHECK(IsEmpty(layout.message));
        }

        // Rows stay inside the list's horizontal bounds at every width.
        const D2D1_RECT_F row = layout.Row(0, 0.0f);
        CHECK(row.left >= layout.list.left);
        CHECK(row.right <= layout.list.right);
        CHECK(!SameRect(row, D2D1::RectF()));
    }
}

void PropertyAcrossAllWidths() {
    for (float width = 260.0f; width <= 480.0f; width += 4.0f) {
        CheckInvariants(width);
    }
}

} // namespace

void RunBluetoothPanelLayoutTests() {
    IdleLayoutReservesHeaderListAndFooter();
    SwitchSitsInTheHeaderWithAThumbSizedTarget();
    ScanLayoutAddsATitleAndPushesTheListDown();
    FailureLineGrowsTheScanViewWithoutCoveringARow();
    IdleMessageSitsBetweenHeaderAndList();
    RowsFillTheViewportTopDown();
    ScrollRangeFollowsTheRowCount();
    ThumbIsProportionalAndStaysGrabbable();
    RowAtOnlyAnswersInsideTheViewport();
    ScanRowsUseTheSameViewport();
    PropertyAcrossAllWidths();
}
