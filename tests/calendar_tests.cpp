#include <string>

#include "check.h"
#include "core/calendar.h"

using namespace bruma::core;

namespace {

void DateMath() {
    CHECK(IsLeapYear(2024) && IsLeapYear(2000) && !IsLeapYear(1900) && !IsLeapYear(2026));
    CHECK(DaysInMonth(2024, 2) == 29 && DaysInMonth(2026, 2) == 28);
    CHECK(DaysInMonth(2026, 11) == 30 && DaysInMonth(2026, 12) == 31);

    // Known weekdays: 0 = Sunday.
    CHECK(DayOfWeek({1970, 1, 1}) == 4);   // Thursday
    CHECK(DayOfWeek({2000, 1, 1}) == 6);   // Saturday
    CHECK(DayOfWeek({2024, 2, 29}) == 4);  // Thursday
    CHECK(DayOfWeek({2026, 11, 25}) == 3); // Wednesday
    CHECK(DayOfWeek({1, 1, 1}) == 1);      // Monday in the proleptic calendar

    // Days cross month, year and leap-day boundaries both ways.
    CHECK(AddDays({2026, 11, 25}, 6) == (Date{2026, 12, 1}));
    CHECK(AddDays({2026, 12, 31}, 1) == (Date{2027, 1, 1}));
    CHECK(AddDays({2027, 1, 1}, -1) == (Date{2026, 12, 31}));
    CHECK(AddDays({2024, 2, 28}, 1) == (Date{2024, 2, 29}));
    CHECK(AddDays({2026, 2, 28}, 1) == (Date{2026, 3, 1}));
    CHECK(AddDays({2026, 11, 25}, 0) == (Date{2026, 11, 25}));
    CHECK(AddDays({2026, 11, 25}, 365 * 10) == (Date{2036, 11, 22})); // three leap days
    // The ends of the supported range hold.
    CHECK(AddDays({1, 1, 1}, -5) == (Date{1, 1, 1}));
    CHECK(AddDays({9999, 12, 31}, 5) == (Date{9999, 12, 31}));

    // Months keep the day when they can and clamp when they cannot.
    CHECK(AddMonths({2026, 1, 31}, 1) == (Date{2026, 2, 28}));
    CHECK(AddMonths({2024, 1, 31}, 1) == (Date{2024, 2, 29}));
    CHECK(AddMonths({2026, 12, 15}, 1) == (Date{2027, 1, 15}));
    CHECK(AddMonths({2026, 1, 15}, -1) == (Date{2025, 12, 15}));
    CHECK(AddMonths({2026, 5, 15}, 24) == (Date{2028, 5, 15}));
    CHECK(AddMonths({1, 1, 15}, -3) == (Date{1, 1, 15}));
    CHECK(AddMonths({9999, 12, 15}, 3) == (Date{9999, 12, 15}));
}

void Grid() {
    // November 2026 starts on a Sunday.
    const auto sunday = MonthGrid(2026, 11, 0);
    CHECK(sunday[0].date == (Date{2026, 11, 1}) && sunday[0].inMonth);
    CHECK(sunday[29].date == (Date{2026, 11, 30}) && sunday[29].inMonth);
    CHECK(sunday[30].date == (Date{2026, 12, 1}) && !sunday[30].inMonth);
    CHECK(sunday[41].date == (Date{2026, 12, 12}));

    // Weeks starting on Monday push the first of the month to the end of row one.
    const auto monday = MonthGrid(2026, 11, 1);
    CHECK(monday[0].date == (Date{2026, 10, 26}) && !monday[0].inMonth);
    CHECK(monday[6].date == (Date{2026, 11, 1}) && monday[6].inMonth);

    // Every month of a range lays out consistently: consecutive days, a weekday
    // column that matches, exactly the month's days marked in.
    for (int year : {1900, 2000, 2024, 2026}) {
        for (int month = 1; month <= 12; ++month) {
            for (int firstDay = 0; firstDay < 7; ++firstDay) {
                const auto grid = MonthGrid(year, month, firstDay);
                int inside = 0;
                for (int i = 0; i < 42; ++i) {
                    const GridCell& cell = grid[static_cast<size_t>(i)];
                    if (cell.inMonth) ++inside;
                    CHECK(DayOfWeek(cell.date) == (firstDay + i) % 7);
                    if (i > 0) CHECK(cell.date == AddDays(grid[static_cast<size_t>(i) - 1].date, 1));
                }
                CHECK(inside == DaysInMonth(year, month));
            }
        }
    }
}

void Names() {
    CHECK(std::wstring(MonthName(1)) == L"January" && std::wstring(MonthName(12)) == L"December");
    CHECK(std::wstring(MonthShort(11)) == L"Nov");
    CHECK(std::wstring(WeekdayShort(0)) == L"Su" && std::wstring(WeekdayShort(6)) == L"Sa");
    // Out-of-range asks never read past the tables.
    CHECK(std::wstring(MonthName(0)) == L"January" && std::wstring(MonthName(99)) == L"December");
}

void Navigation() {
    CalendarState state;
    state.Reset({2026, 11, 25});
    CHECK(state.view == CalendarView::Days && state.year == 2026 && state.month == 11);
    CHECK(state.selected == (Date{2026, 11, 25}) && state.today == state.selected);

    // Days page: months step, years jump, December rolls over.
    state.Step(1);
    CHECK(state.year == 2026 && state.month == 12);
    state.Step(1);
    CHECK(state.year == 2027 && state.month == 1);
    state.Step(-2);
    CHECK(state.year == 2026 && state.month == 11);
    state.StepYear(-1);
    CHECK(state.year == 2025 && state.month == 11);
    state.StepYear(1);
    state.StepYear(1);
    CHECK(state.year == 2027 && state.month == 11);

    // The title zooms out: days -> months -> years, and stays there.
    state.ZoomOut();
    CHECK(state.view == CalendarView::Months);
    state.ZoomOut();
    CHECK(state.view == CalendarView::Years);
    state.ZoomOut();
    CHECK(state.view == CalendarView::Years);

    // Years page steps by decade and shows twelve years around it.
    CHECK(state.YearPageStart() == 2019);
    state.Step(1);
    CHECK(state.year == 2037 && state.YearPageStart() == 2029);
    state.Step(-2);
    CHECK(state.year == 2017 && state.YearPageStart() == 2009);

    // Picking walks back down: year -> its months -> a month's days.
    state.PickYear(2031);
    CHECK(state.view == CalendarView::Months && state.year == 2031);
    state.Step(-1);
    CHECK(state.year == 2030 && state.view == CalendarView::Months);
    state.PickMonth(3);
    CHECK(state.view == CalendarView::Days && state.year == 2030 && state.month == 3);
    // StepYear only means something on the days page.
    state.ZoomOut();
    state.StepYear(1);
    CHECK(state.year == 2030);

    // Picking a day selects it; a day of a neighbouring month moves the page.
    state.PickMonth(3);
    state.PickDate({2030, 4, 2});
    CHECK(state.selected == (Date{2030, 4, 2}) && state.month == 4);
    CHECK(state.today == (Date{2026, 11, 25})); // picking never moves today

    // Keyboard movement follows the selection across months and returns to days.
    state.MoveSelection(-2);
    CHECK(state.selected == (Date{2030, 3, 31}) && state.month == 3);
    state.ZoomOut();
    state.MoveSelection(7);
    CHECK(state.view == CalendarView::Days && state.selected == (Date{2030, 4, 7}));

    // Today brings everything back, whatever page was up.
    state.ZoomOut();
    state.Reset(state.today);
    CHECK(state.view == CalendarView::Days && state.year == 2026 && state.month == 11);
    CHECK(state.selected == (Date{2026, 11, 25}));

    // Midnight changes today without touching what the user is looking at.
    state.PickDate({2030, 4, 2});
    state.SetToday({2026, 11, 26});
    CHECK(state.today == (Date{2026, 11, 26}) && state.selected == (Date{2030, 4, 2}));
}

void Limits() {
    CalendarState state;
    state.Reset({1, 1, 10});
    state.Step(-1);
    CHECK(state.year == 1 && state.month == 1);
    state.ZoomOut();
    state.Step(-1);
    CHECK(state.year == 1);
    state.Reset({9999, 12, 10});
    state.Step(1);
    CHECK(state.year == 9999 && state.month == 12);
    state.StepYear(1);
    CHECK(state.year == 9999);
    state.PickYear(12000);
    CHECK(state.year == 9999);
    state.PickMonth(14);
    CHECK(state.month == 12);
}

} // namespace

void RunCalendarTests() {
    DateMath();
    Grid();
    Names();
    Navigation();
    Limits();
}
