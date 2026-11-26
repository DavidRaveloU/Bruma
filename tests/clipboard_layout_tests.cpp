#include "check.h"

#include "ui/clipboard_layout.h"

using bruma::ui::ClipboardLayout;
using bruma::ui::ComputeClipboardLayout;
using bruma::ui::kClipboardVisibleRows;

namespace {

bool Inside(const D2D1_RECT_F& r, const ClipboardLayout& l) {
    return r.left >= 0.0f && r.top >= 0.0f && r.right <= l.widthDip && r.bottom <= l.heightDip &&
           r.right > r.left && r.bottom > r.top;
}

} // namespace

void RunClipboardLayoutTests() {
    // Empty history: a message, no rows.
    const ClipboardLayout none = ComputeClipboardLayout(0);
    CHECK(none.rowCount == 0);
    CHECK(Inside(none.empty, none));
    CHECK(none.empty.top >= none.title.bottom);

    // With items: one row per item up to the visible limit, stacked, none overlapping,
    // each remove button inside its own row.
    for (int items = 1; items <= 25; ++items) {
        const ClipboardLayout l = ComputeClipboardLayout(items);
        CHECK(l.rowCount == (items < kClipboardVisibleRows ? items : kClipboardVisibleRows));
        CHECK(Inside(l.title, l));
        CHECK(Inside(l.clear, l));
        CHECK(l.title.right <= l.clear.left);
        for (int i = 0; i < l.rowCount; ++i) {
            CHECK(Inside(l.row[i], l));
            CHECK(Inside(l.remove[i], l));
            CHECK(l.remove[i].left >= l.row[i].left && l.remove[i].right <= l.row[i].right);
            CHECK(l.remove[i].top >= l.row[i].top && l.remove[i].bottom <= l.row[i].bottom);
            if (i == 0) {
                CHECK(l.row[0].top >= l.title.bottom);
            } else {
                CHECK(l.row[i].top >= l.row[i - 1].bottom);
            }
        }
    }

    // More items than rows does not make the page any taller.
    CHECK(ComputeClipboardLayout(kClipboardVisibleRows).heightDip ==
          ComputeClipboardLayout(25).heightDip);
    // Each extra row makes it taller.
    CHECK(ComputeClipboardLayout(2).heightDip > ComputeClipboardLayout(1).heightDip);
    // Nonsense counts fall back to the empty page.
    CHECK(ComputeClipboardLayout(-4).rowCount == 0);
}
