#pragma once
#include <d2d1.h>

#include "core/calendar.h"

namespace bruma::ui {

inline constexpr float kCalendarWidthDip = 280.0f;
inline constexpr float kCalendarInsetDip = 12.0f;
inline constexpr float kCalendarHeaderHeightDip = 36.0f;
inline constexpr float kCalendarButtonDip = 28.0f;
inline constexpr float kCalendarWeekdayHeightDip = 22.0f;
inline constexpr float kCalendarRowHeightDip = 32.0f;
inline constexpr float kCalendarFooterHeightDip = 32.0f;

enum class CalendarTarget {
    None,
    PrevYear, // Days page only: a whole year back
    Prev,     // a month, a year or a decade back, by page
    Title,    // zooms out
    Next,
    NextYear,
    Cell,     // a day (Days page) or a month or year (the other two)
    Today,    // footer button
};

struct CalendarHit {
    CalendarTarget target = CalendarTarget::None;
    int index = -1; // the cell, for CalendarTarget::Cell
};

// Everything the calendar panel paints, in DIPs. Pure math, no window or device.
// The panel keeps one size on every page, so switching pages never moves it: the
// Days page puts a weekday row over a 7x6 grid; Months and Years use the same room
// for a 3x4 grid.
struct CalendarLayout {
    core::CalendarView view = core::CalendarView::Days;
    float widthDip = 0.0f;
    float heightDip = 0.0f;

    D2D1_RECT_F prevYear{}, prev{}, title{}, next{}, nextYear{};
    D2D1_RECT_F weekdays{}; // the weekday labels' row, Days page only
    D2D1_RECT_F grid{};     // the cells' area
    D2D1_RECT_F today{};    // footer button

    int columns = 7;
    int rows = 6;

    int CellCount() const { return columns * rows; }
    D2D1_RECT_F CellRect(int index) const;
    // The weekday label's rect for column 0..6.
    D2D1_RECT_F WeekdayRect(int column) const;
    CalendarHit At(float xDip, float yDip) const;
};

CalendarLayout ComputeCalendarLayout(core::CalendarView view);

} // namespace bruma::ui
