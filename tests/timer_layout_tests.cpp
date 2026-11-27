#include "check.h"

#include <initializer_list>

#include "ui/timer_layout.h"

using bruma::ui::ComputeTimerLayout;
using bruma::ui::kTimerPresets;
using bruma::ui::kTimerRows;
using bruma::ui::TimerLayout;

namespace {

bool Inside(const D2D1_RECT_F& r, const D2D1_RECT_F& outer) {
    return r.right > r.left && r.bottom > r.top && r.left >= outer.left && r.top >= outer.top &&
           r.right <= outer.right && r.bottom <= outer.bottom;
}

bool Apart(const D2D1_RECT_F& a, const D2D1_RECT_F& b) {
    return a.right <= b.left || b.right <= a.left || a.bottom <= b.top || b.bottom <= a.top;
}

D2D1_RECT_F Page(const TimerLayout& l) {
    return D2D1::RectF(0.0f, 0.0f, l.widthDip, l.heightDip);
}

} // namespace

void RunTimerLayoutTests() {
    // Every combination of rows and composer keeps everything on the page.
    for (int rows = 0; rows <= kTimerRows + 3; ++rows) {
        for (const bool composer : {false, true}) {
            const TimerLayout l = ComputeTimerLayout(rows, composer);
            CHECK(l.rowCount == (rows < kTimerRows ? rows : kTimerRows));
            CHECK(l.hasComposer == composer);
            CHECK(l.heightDip > 0.0f);

            for (int i = 0; i < l.rowCount; ++i) {
                const auto& r = l.row[i];
                CHECK(Inside(r.row, Page(l)));
                for (const D2D1_RECT_F* part : {&r.ring, &r.time, &r.label, &r.minus, &r.plus,
                                                &r.snooze, &r.remove}) {
                    CHECK(Inside(*part, r.row));
                }
                // Nothing in a row overlaps anything else that can be clicked.
                CHECK(Apart(r.ring, r.time) && Apart(r.ring, r.label));
                CHECK(Apart(r.time, r.label));
                CHECK(Apart(r.minus, r.plus) && Apart(r.plus, r.remove));
                CHECK(Apart(r.time, r.minus) && Apart(r.label, r.minus));
                CHECK(Apart(r.snooze, r.ring) && Apart(r.snooze, r.remove));
                CHECK(r.snooze.left == r.minus.left && r.snooze.right == r.plus.right);
                if (i > 0) CHECK(r.row.top >= l.row[i - 1].row.bottom);
            }

            if (composer) {
                const auto& c = l.composer;
                CHECK(Inside(c.display, Page(l)));
                for (int i = 0; i < 3; ++i) {
                    CHECK(Inside(c.segment[i], c.display));
                    if (i > 0) CHECK(c.segment[i - 1].right < c.segment[i].left);
                }
                CHECK(Inside(c.labelField, Page(l)));
                CHECK(Inside(c.start, Page(l)));
                CHECK(Apart(c.display, c.labelField) && Apart(c.labelField, c.start));
                for (int i = 0; i < kTimerPresets; ++i) {
                    CHECK(Inside(c.preset[i], Page(l)));
                    CHECK(Apart(c.preset[i], c.display) && Apart(c.preset[i], c.labelField));
                    if (i > 0) CHECK(c.preset[i - 1].right < c.preset[i].left);
                }
                // Below the rows, top to bottom: time, chips, label, Start.
                if (l.rowCount > 0) CHECK(c.display.top > l.row[l.rowCount - 1].row.bottom);
                CHECK(Inside(c.hint, Page(l)) && Apart(c.hint, c.display) && Apart(c.hint, c.preset[0]));
                CHECK(c.hint.top >= c.display.bottom && c.preset[0].top >= c.hint.bottom);
                CHECK(c.labelField.top >= c.preset[0].bottom);
                CHECK(c.start.top >= c.labelField.bottom);
            }
        }
    }

    // Each row and the composer make the page taller.
    CHECK(ComputeTimerLayout(1, true).heightDip > ComputeTimerLayout(0, true).heightDip);
    CHECK(ComputeTimerLayout(3, true).heightDip > ComputeTimerLayout(2, true).heightDip);
    CHECK(ComputeTimerLayout(2, true).heightDip > ComputeTimerLayout(2, false).heightDip);
    // Rows past the limit change nothing.
    CHECK(ComputeTimerLayout(kTimerRows + 5, false).heightDip ==
          ComputeTimerLayout(kTimerRows, false).heightDip);
    CHECK(ComputeTimerLayout(-2, true).rowCount == 0);
}
