#include "ui/calendar_layout.h"

namespace bruma::ui {

namespace {

constexpr float kHeaderGap = 2.0f;
constexpr float kTitleGap = 6.0f;
constexpr float kBelowHeader = 4.0f;
constexpr float kAboveFooter = 8.0f;
constexpr float kTodayWidth = 112.0f;

bool Inside(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x < r.right && y >= r.top && y < r.bottom;
}

} // namespace

CalendarLayout ComputeCalendarLayout(core::CalendarView view) {
    CalendarLayout out;
    out.view = view;
    out.widthDip = kCalendarWidthDip;

    const float left = kCalendarInsetDip;
    const float right = kCalendarWidthDip - kCalendarInsetDip;
    const float top = kCalendarInsetDip;

    // Header: year-back and month-back on the left, forward on the right, the
    // title taking what is left between them.
    const float bottom = top + kCalendarHeaderHeightDip;
    const auto button = [&](float x) { return D2D1::RectF(x, top, x + kCalendarButtonDip, bottom); };
    out.prevYear = button(left);
    out.prev = button(out.prevYear.right + kHeaderGap);
    out.nextYear = button(right - kCalendarButtonDip);
    out.next = button(out.nextYear.left - kHeaderGap - kCalendarButtonDip);
    out.title = D2D1::RectF(out.prev.right + kTitleGap, top, out.next.left - kTitleGap, bottom);

    // The weekday row is always reserved: on the other pages its room goes to
    // taller cells, so the panel never changes size.
    const float weekdayTop = bottom + kBelowHeader;
    const float dayGridTop = weekdayTop + kCalendarWeekdayHeightDip;
    const float gridBottom = dayGridTop + kCalendarRowHeightDip * 6.0f;
    out.weekdays = D2D1::RectF(left, weekdayTop, right, dayGridTop);

    if (view == core::CalendarView::Days) {
        out.columns = 7;
        out.rows = 6;
        out.grid = D2D1::RectF(left, dayGridTop, right, gridBottom);
    } else {
        out.columns = 3;
        out.rows = 4;
        out.grid = D2D1::RectF(left, weekdayTop, right, gridBottom);
    }

    const float footerTop = gridBottom + kAboveFooter;
    const float middle = (left + right) * 0.5f;
    out.today = D2D1::RectF(middle - kTodayWidth * 0.5f, footerTop, middle + kTodayWidth * 0.5f,
                            footerTop + kCalendarFooterHeightDip);
    out.heightDip = out.today.bottom + kCalendarInsetDip;
    return out;
}

D2D1_RECT_F CalendarLayout::CellRect(int index) const {
    const float cellWidth = (grid.right - grid.left) / static_cast<float>(columns);
    const float cellHeight = (grid.bottom - grid.top) / static_cast<float>(rows);
    const int column = index % columns;
    const int row = index / columns;
    return D2D1::RectF(grid.left + cellWidth * static_cast<float>(column),
                       grid.top + cellHeight * static_cast<float>(row),
                       grid.left + cellWidth * static_cast<float>(column + 1),
                       grid.top + cellHeight * static_cast<float>(row + 1));
}

D2D1_RECT_F CalendarLayout::WeekdayRect(int column) const {
    const float cellWidth = (weekdays.right - weekdays.left) / 7.0f;
    return D2D1::RectF(weekdays.left + cellWidth * static_cast<float>(column), weekdays.top,
                       weekdays.left + cellWidth * static_cast<float>(column + 1), weekdays.bottom);
}

CalendarHit CalendarLayout::At(float xDip, float yDip) const {
    CalendarHit hit;
    const bool days = view == core::CalendarView::Days;
    if (days && Inside(prevYear, xDip, yDip)) hit.target = CalendarTarget::PrevYear;
    else if (days && Inside(nextYear, xDip, yDip)) hit.target = CalendarTarget::NextYear;
    else if (Inside(prev, xDip, yDip)) hit.target = CalendarTarget::Prev;
    else if (Inside(next, xDip, yDip)) hit.target = CalendarTarget::Next;
    else if (Inside(title, xDip, yDip)) hit.target = CalendarTarget::Title;
    else if (Inside(today, xDip, yDip)) hit.target = CalendarTarget::Today;
    else if (Inside(grid, xDip, yDip)) {
        const float cellWidth = (grid.right - grid.left) / static_cast<float>(columns);
        const float cellHeight = (grid.bottom - grid.top) / static_cast<float>(rows);
        const int column = static_cast<int>((xDip - grid.left) / cellWidth);
        const int row = static_cast<int>((yDip - grid.top) / cellHeight);
        hit.target = CalendarTarget::Cell;
        hit.index = row * columns + column;
    }
    return hit;
}

} // namespace bruma::ui
