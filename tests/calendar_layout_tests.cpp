#include "check.h"
#include "ui/calendar_layout.h"

using bruma::core::CalendarView;
using bruma::ui::CalendarHit;
using bruma::ui::CalendarLayout;
using bruma::ui::CalendarTarget;
using bruma::ui::ComputeCalendarLayout;

namespace {

bool Contains(const D2D1_RECT_F& outer, const D2D1_RECT_F& inner) {
    return inner.left >= outer.left - 0.001f && inner.right <= outer.right + 0.001f &&
           inner.top >= outer.top - 0.001f && inner.bottom <= outer.bottom + 0.001f;
}

D2D1_POINT_2F Centre(const D2D1_RECT_F& r) {
    return D2D1::Point2F((r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f);
}

} // namespace

void RunCalendarLayoutTests() {
    const CalendarLayout days = ComputeCalendarLayout(CalendarView::Days);
    const CalendarLayout months = ComputeCalendarLayout(CalendarView::Months);
    const CalendarLayout years = ComputeCalendarLayout(CalendarView::Years);

    // Switching pages never resizes the panel.
    CHECK_NEAR(days.widthDip, months.widthDip, 0.001);
    CHECK_NEAR(days.heightDip, months.heightDip, 0.001);
    CHECK_NEAR(days.heightDip, years.heightDip, 0.001);

    // Grid shapes: seven columns of six weeks, or three columns of four.
    CHECK(days.CellCount() == 42 && months.CellCount() == 12 && years.CellCount() == 12);

    for (const CalendarLayout* layout : {&days, &months, &years}) {
        const D2D1_RECT_F panel = D2D1::RectF(0.0f, 0.0f, layout->widthDip, layout->heightDip);
        for (const D2D1_RECT_F& rect :
             {layout->prevYear, layout->prev, layout->title, layout->next, layout->nextYear,
              layout->grid, layout->today}) {
            CHECK(Contains(panel, rect));
        }

        // Header pieces keep their order and never overlap.
        CHECK(layout->prevYear.right <= layout->prev.left);
        CHECK(layout->prev.right <= layout->title.left);
        CHECK(layout->title.right <= layout->next.left);
        CHECK(layout->next.right <= layout->nextYear.left);
        // The grid sits under the header and above the footer button.
        CHECK(layout->grid.top >= layout->prev.bottom);
        CHECK(layout->grid.bottom <= layout->today.top);

        // Cells tile the grid with no gap or overlap, and each is hit at its centre.
        for (int i = 0; i < layout->CellCount(); ++i) {
            const D2D1_RECT_F cell = layout->CellRect(i);
            CHECK(Contains(layout->grid, cell));
            const D2D1_POINT_2F c = Centre(cell);
            const CalendarHit hit = layout->At(c.x, c.y);
            CHECK(hit.target == CalendarTarget::Cell && hit.index == i);
            if (i % layout->columns > 0) {
                CHECK_NEAR(cell.left, layout->CellRect(i - 1).right, 0.001);
            }
            if (i >= layout->columns) {
                CHECK_NEAR(cell.top, layout->CellRect(i - layout->columns).bottom, 0.001);
            }
        }
        CHECK_NEAR(layout->CellRect(layout->CellCount() - 1).right, layout->grid.right, 0.001);
        CHECK_NEAR(layout->CellRect(layout->CellCount() - 1).bottom, layout->grid.bottom, 0.001);

        // Header buttons and the footer are found at their centres.
        const D2D1_POINT_2F prev = Centre(layout->prev);
        const D2D1_POINT_2F next = Centre(layout->next);
        const D2D1_POINT_2F title = Centre(layout->title);
        const D2D1_POINT_2F today = Centre(layout->today);
        CHECK(layout->At(prev.x, prev.y).target == CalendarTarget::Prev);
        CHECK(layout->At(next.x, next.y).target == CalendarTarget::Next);
        CHECK(layout->At(title.x, title.y).target == CalendarTarget::Title);
        CHECK(layout->At(today.x, today.y).target == CalendarTarget::Today);

        // Outside everything hits nothing.
        CHECK(layout->At(-1.0f, -1.0f).target == CalendarTarget::None);
        CHECK(layout->At(layout->widthDip + 1.0f, 10.0f).target == CalendarTarget::None);
    }

    // The year buttons only exist on the Days page.
    const D2D1_POINT_2F prevYear = Centre(days.prevYear);
    const D2D1_POINT_2F nextYear = Centre(days.nextYear);
    CHECK(days.At(prevYear.x, prevYear.y).target == CalendarTarget::PrevYear);
    CHECK(days.At(nextYear.x, nextYear.y).target == CalendarTarget::NextYear);
    CHECK(months.At(prevYear.x, prevYear.y).target == CalendarTarget::None);
    CHECK(years.At(nextYear.x, nextYear.y).target == CalendarTarget::None);

    // Days page: weekday labels line up over the grid's columns.
    for (int column = 0; column < 7; ++column) {
        const D2D1_RECT_F label = days.WeekdayRect(column);
        const D2D1_RECT_F cell = days.CellRect(column);
        CHECK_NEAR(label.left, cell.left, 0.001);
        CHECK_NEAR(label.right, cell.right, 0.001);
        CHECK(label.bottom <= days.grid.top + 0.001f);
    }
    // A click on the weekday row is not a cell.
    const D2D1_POINT_2F weekday = Centre(days.WeekdayRect(2));
    CHECK(days.At(weekday.x, weekday.y).target == CalendarTarget::None);
}
