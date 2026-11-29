#include "check.h"

#include "ui/dock_layout.h"

using namespace bruma::ui;

void RunDockLayoutTests() {
    // The Recycle Bin is the last icon, behind a line of its own; it never counts as a pinned or open app.
    {
        const DockLayout bin = ComputeDockLayout(5, 2, 1920.0f, kDockIconDip, true);
        CHECK(bin.icon.size() == 5 && bin.separatorBefore == 2 && bin.trashBefore == 4);
        CHECK(bin.separatorX > bin.icon[1].right && bin.separatorX < bin.icon[2].left);
        CHECK(bin.trashSeparatorX > bin.icon[3].right && bin.trashSeparatorX < bin.icon[4].left);
        CHECK_NEAR(bin.widthDip, 2 * kDockPadXDip + 5 * kDockIconDip + 4 * kDockGapDip + 2 * kDockSeparatorDip, 0.01f);
        CHECK(ComputeDockLayout(1, 0, 1920.0f, kDockIconDip, true).trashSeparatorX < 0.0f); // alone: no line
        CHECK(ComputeDockLayout(3, 0, 1920.0f, kDockIconDip, true).separatorX < 0.0f);      // no pinned: only the bin's line
        const DockFrame frame = ArrangeFrame(bin, std::vector<float>(5, 1.0f));
        CHECK_NEAR(frame.trashSeparatorX, bin.trashSeparatorX, 0.01f);
        // The line between pinned and open apps is optional; the bin keeps its own.
        const DockLayout flat = ComputeDockLayout(5, 2, 1920.0f, kDockIconDip, true, false);
        CHECK(flat.separatorX < 0.0f && flat.trashBefore == 4);
        CHECK_NEAR(flat.widthDip, bin.widthDip - kDockSeparatorDip, 0.01f);
        // Without the bin the layout is what it always was.
        CHECK(ComputeDockLayout(5, 2, 1920.0f).trashBefore < 0);
    }
    // How far the icon under the pointer grows is the caller's choice.
    {
        const DockLayout row = ComputeDockLayout(5, 0, 1920.0f);
        const float centre = (row.icon[2].left + row.icon[2].right) / 2.0f;
        CHECK_NEAR(MagnifyScales(row, centre, 1.2f)[2], 1.2f, 0.001f);
        CHECK_NEAR(MagnifyScales(row, centre, 1.0f)[2], 1.0f, 0.001f);
        CHECK_NEAR(MagnifyScales(row, centre)[2], kDockMaxScale, 0.001f);
    }
    // Nothing to show, no Dock.
    CHECK(ComputeDockLayout(0, 0, 1920.0f).widthDip == 0.0f);
    CHECK(ComputeDockLayout(0, 0, 1920.0f).icon.empty());

    // One group: full-size icons in a row, no separator, the pill fits them with padding.
    const DockLayout one = ComputeDockLayout(5, 5, 1920.0f);
    CHECK(one.icon.size() == 5 && one.iconDip == kDockIconDip && one.separatorX < 0.0f);
    CHECK_NEAR(one.widthDip, 2 * kDockPadXDip + 5 * kDockIconDip + 4 * kDockGapDip, 0.01f);
    CHECK_NEAR(one.icon[0].left, kDockPadXDip, 0.01f);
    CHECK_NEAR(one.icon[4].right, one.widthDip - kDockPadXDip, 0.01f);
    CHECK_NEAR(one.heightDip, kDockPadTopDip + kDockIconDip + kDockDotRowDip, 0.01f);

    // No pins, or only pins: still no separator.
    CHECK(ComputeDockLayout(4, 0, 1920.0f).separatorX < 0.0f);
    CHECK(ComputeDockLayout(4, 4, 1920.0f).separatorX < 0.0f);

    // Both groups: a separator between the last pin and the first other icon, which makes the pill wider.
    const DockLayout two = ComputeDockLayout(5, 2, 1920.0f);
    CHECK(two.separatorX > two.icon[1].right && two.separatorX < two.icon[2].left);
    CHECK_NEAR(two.widthDip, one.widthDip + kDockSeparatorDip, 0.01f);

    // Icons keep their order and never overlap.
    for (size_t i = 1; i < two.icon.size(); ++i) CHECK(two.icon[i].left >= two.icon[i - 1].right + kDockGapDip - 0.01f);

    // A narrow screen: icons shrink so the Dock fits, down to the minimum and no further.
    const DockLayout narrow = ComputeDockLayout(12, 4, 400.0f);
    CHECK(narrow.iconDip < kDockIconDip && narrow.iconDip >= kDockMinIconDip);
    CHECK(narrow.widthDip <= 400.0f + 0.01f);
    const DockLayout tiny = ComputeDockLayout(30, 5, 200.0f);
    CHECK(tiny.iconDip == kDockMinIconDip);

    // A sweep of screen widths and counts: always inside the width unless the minimum is reached.
    for (float width = 320.0f; width <= 4096.0f; width += 97.0f) {
        for (int count = 1; count <= 24; ++count) {
            const DockLayout layout = ComputeDockLayout(count, count / 3, width);
            CHECK(static_cast<int>(layout.icon.size()) == count);
            CHECK(layout.iconDip >= kDockMinIconDip && layout.iconDip <= kDockIconDip);
            if (layout.iconDip > kDockMinIconDip) CHECK(layout.widthDip <= width + 0.01f);
        }
    }

    // A pinned count out of range is clamped, not trusted.
    CHECK(ComputeDockLayout(3, 9, 1920.0f).separatorX < 0.0f);
    CHECK(ComputeDockLayout(3, -2, 1920.0f).separatorX < 0.0f);

    // The running dot sits under the middle of its icon.
    const D2D1_POINT_2F dot = two.DotCentre(1);
    CHECK_NEAR(dot.x, (two.icon[1].left + two.icon[1].right) / 2.0f, 0.01f);
    CHECK(dot.y > two.icon[1].bottom && dot.y < two.heightDip);

    // Hit testing: the middle of each icon is that icon, the gaps go to a neighbour, outside is none.
    for (size_t i = 0; i < two.icon.size(); ++i) {
        const float x = (two.icon[i].left + two.icon[i].right) / 2.0f;
        CHECK(two.ItemAt(x, two.icon[i].top + 4.0f) == static_cast<int>(i));
    }
    CHECK(two.ItemAt(two.icon[0].right + kDockGapDip / 4.0f, 20.0f) == 0);
    CHECK(two.ItemAt(-1.0f, 20.0f) == -1);
    CHECK(two.ItemAt(two.widthDip + 1.0f, 20.0f) == -1);
    CHECK(two.ItemAt(30.0f, -1.0f) == -1);
    CHECK(two.ItemAt(30.0f, two.heightDip + 1.0f) == -1);
    CHECK(ComputeDockLayout(0, 0, 100.0f).ItemAt(5.0f, 5.0f) == -1);

    // What the Dock takes from the screen.
    CHECK_NEAR(DockReservedDip(one), one.heightDip + 2 * kDockMarginDip, 0.01f);

    // Magnification: nothing grows without a pointer, the nearest icon grows most, far icons stay.
    const DockLayout row = ComputeDockLayout(7, 3, 1920.0f);
    for (float s : MagnifyScales(row, -1.0f)) CHECK(s == 1.0f);
    const float centre3 = (row.icon[3].left + row.icon[3].right) / 2.0f;
    const std::vector<float> grown = MagnifyScales(row, centre3);
    CHECK_NEAR(grown[3], kDockMaxScale, 0.001f);
    CHECK(grown[2] > 1.0f && grown[2] < grown[3] && grown[4] > 1.0f && grown[4] < grown[3]);
    CHECK(grown[0] == 1.0f && grown[6] == 1.0f);
    CHECK(MagnifyScales(row, centre3 + 5.0f)[3] < grown[3]);

    // The arranged frame: scale 1 is the plain layout; growth stays centred, ordered and overlap-free.
    const DockFrame plain = ArrangeFrame(row, std::vector<float>(7, 1.0f));
    CHECK_NEAR(plain.left, 0.0f, 0.01f);
    CHECK_NEAR(plain.right, row.widthDip, 0.01f);
    for (size_t i = 0; i < 7; ++i) CHECK_NEAR(plain.icon[i].left, row.icon[i].left, 0.01f);
    CHECK_NEAR(plain.separatorX, row.separatorX, 0.01f);
    const DockFrame big = ArrangeFrame(row, grown);
    CHECK(big.right - big.left > row.widthDip);
    CHECK_NEAR(big.left + big.right, row.widthDip, 0.01f);
    CHECK_NEAR(big.icon[3].bottom, row.icon[3].bottom, 0.01f);
    CHECK_NEAR(big.icon[3].bottom - big.icon[3].top, kDockIconDip * kDockMaxScale, 0.01f);
    for (size_t i = 1; i < 7; ++i) CHECK(big.icon[i].left >= big.icon[i - 1].right + kDockGapDip - 0.01f);
    CHECK(big.separatorX > big.icon[2].right && big.separatorX < big.icon[3].left);

    // Hit testing on the frame follows the grown icons.
    for (size_t i = 0; i < 7; ++i) {
        const float x = (big.icon[i].left + big.icon[i].right) / 2.0f;
        CHECK(big.ItemAt(x, big.icon[i].top + 2.0f, row.icon[0].bottom) == static_cast<int>(i));
    }
    CHECK(big.ItemAt(big.left - 40.0f, 30.0f, row.icon[0].bottom) == -1);
    CHECK(big.ItemAt(centre3, row.icon[0].bottom + 40.0f, row.icon[0].bottom) == -1);
}
