#pragma once
#include <array>

namespace bruma::core {

// A proleptic Gregorian date. Pure value type: no clock, no locale.
struct Date {
    int year = 1970;
    int month = 1; // 1-12
    int day = 1;   // 1-31

    friend bool operator==(const Date& a, const Date& b) {
        return a.year == b.year && a.month == b.month && a.day == b.day;
    }
    friend bool operator!=(const Date& a, const Date& b) { return !(a == b); }
};

inline constexpr int kMinYear = 1;
inline constexpr int kMaxYear = 9999;

bool IsLeapYear(int year);
int DaysInMonth(int year, int month);
// 0 = Sunday ... 6 = Saturday.
int DayOfWeek(const Date& date);

// Moves by whole days or months, staying inside [kMinYear, kMaxYear]. Months keep
// the day when they can and otherwise land on the last day (31 Jan + 1 month).
Date AddDays(const Date& date, int days);
Date AddMonths(const Date& date, int months);

// One cell of the month grid.
struct GridCell {
    Date date;
    bool inMonth = false;
};

// Six rows of seven days: the month plus the days of its neighbours that fill the
// first and last week. `firstDay` is the weekday the row starts on (0 = Sunday).
std::array<GridCell, 42> MonthGrid(int year, int month, int firstDay);

const wchar_t* MonthName(int month);   // "January"
const wchar_t* MonthShort(int month);  // "Jan"
const wchar_t* WeekdayShort(int day);  // 0 = "Su" ... 6 = "Sa"

// Which of the calendar's three pages is up, and where it stands. Pure, so every
// way of moving around is tested without a window.
enum class CalendarView { Days, Months, Years };

struct CalendarState {
    CalendarView view = CalendarView::Days;
    int year = 1970;  // the year (Days, Months) or the decade's year (Years) on show
    int month = 1;    // the month on show
    Date today;
    Date selected;

    // Back to today: days page, today's month, today selected.
    void Reset(const Date& now);
    // Today changed under an open calendar (midnight): moves `today` only.
    void SetToday(const Date& now) { today = now; }

    // Previous/next page: a month on Days, a year on Months, ten years on Years.
    void Step(int direction);
    // Days page only: a whole year at a time.
    void StepYear(int direction);
    // Clicking the title: Days -> Months -> Years; Years stays.
    void ZoomOut();
    // Years page: the first of the twelve years shown (a decade plus one on each side).
    int YearPageStart() const;

    // Picking from the Months page lands on that month's days; from the Years page
    // on that year's months.
    void PickMonth(int month);
    void PickYear(int year);
    // Picking a day selects it; one from a neighbouring month also shows that month.
    void PickDate(const Date& date);
    // Keyboard: moves the selection by days and shows its month.
    void MoveSelection(int days);
};

} // namespace bruma::core
