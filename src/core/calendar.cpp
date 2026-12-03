#include "core/calendar.h"

#include <algorithm>

#include "core/i18n.h"

namespace bruma::core {

namespace {

constexpr int kMonthDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

using i18n::TrMark;

const wchar_t* const kMonthNames[12] = {
    TrMark(L"January"), TrMark(L"February"), TrMark(L"March"),     TrMark(L"April"),
    TrMark(L"May"),     TrMark(L"June"),     TrMark(L"July"),      TrMark(L"August"),
    TrMark(L"September"), TrMark(L"October"), TrMark(L"November"), TrMark(L"December")};
const wchar_t* const kMonthShorts[12] = {
    TrMark(L"Jan"), TrMark(L"Feb"), TrMark(L"Mar"), TrMark(L"Apr"), TrMark(L"May"), TrMark(L"Jun"),
    TrMark(L"Jul"), TrMark(L"Aug"), TrMark(L"Sep"), TrMark(L"Oct"), TrMark(L"Nov"), TrMark(L"Dec")};
const wchar_t* const kWeekdays[7] = {TrMark(L"Su"), TrMark(L"Mo"), TrMark(L"Tu"), TrMark(L"We"),
                                     TrMark(L"Th"), TrMark(L"Fr"), TrMark(L"Sa")};

// Days since 1970-01-01 (Howard Hinnant's civil-date algorithms), so adding days is
// plain integer arithmetic.
long long DaysFromCivil(int year, int month, int day) {
    const long long y = month <= 2 ? year - 1 : year;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const long long yoe = y - era * 400;
    const long long doy = (153LL * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

Date CivilFromDays(long long z) {
    z += 719468;
    const long long era = (z >= 0 ? z : z - 146096) / 146097;
    const long long doe = z - era * 146097;
    const long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const long long mp = (5 * doy + 2) / 153;
    Date date;
    date.day = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
    date.month = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
    date.year = static_cast<int>(yoe + era * 400 + (date.month <= 2 ? 1 : 0));
    return date;
}

int ClampYear(int year) { return std::clamp(year, kMinYear, kMaxYear); }

} // namespace

bool IsLeapYear(int year) { return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0; }

int DaysInMonth(int year, int month) {
    const int clamped = std::clamp(month, 1, 12);
    return kMonthDays[clamped - 1] + (clamped == 2 && IsLeapYear(year) ? 1 : 0);
}

int DayOfWeek(const Date& date) {
    // 1970-01-01 was a Thursday.
    const long long days = DaysFromCivil(date.year, date.month, date.day);
    return static_cast<int>(((days + 4) % 7 + 7) % 7);
}

Date AddDays(const Date& date, int days) {
    const Date moved = CivilFromDays(DaysFromCivil(date.year, date.month, date.day) + days);
    if (moved.year < kMinYear) return Date{kMinYear, 1, 1};
    if (moved.year > kMaxYear) return Date{kMaxYear, 12, 31};
    return moved;
}

Date AddMonths(const Date& date, int months) {
    const long long lowest = static_cast<long long>(kMinYear) * 12;
    const long long highest = static_cast<long long>(kMaxYear) * 12 + 11;
    const long long total = std::clamp(
        static_cast<long long>(date.year) * 12 + (date.month - 1) + months, lowest, highest);
    Date out;
    out.year = static_cast<int>(total / 12);
    out.month = static_cast<int>(total % 12) + 1;
    out.day = std::min(date.day, DaysInMonth(out.year, out.month));
    return out;
}

std::array<GridCell, 42> MonthGrid(int year, int month, int firstDay) {
    const Date first{year, month, 1};
    const int offset = ((DayOfWeek(first) - firstDay) % 7 + 7) % 7;
    const Date start = AddDays(first, -offset);

    std::array<GridCell, 42> grid{};
    for (int i = 0; i < 42; ++i) {
        grid[static_cast<size_t>(i)].date = AddDays(start, i);
        grid[static_cast<size_t>(i)].inMonth =
            grid[static_cast<size_t>(i)].date.year == year &&
            grid[static_cast<size_t>(i)].date.month == month;
    }
    return grid;
}

const wchar_t* MonthName(int month) { return i18n::Tr(kMonthNames[std::clamp(month, 1, 12) - 1]); }
const wchar_t* MonthShort(int month) { return i18n::Tr(kMonthShorts[std::clamp(month, 1, 12) - 1]); }
const wchar_t* WeekdayShort(int day) { return i18n::Tr(kWeekdays[std::clamp(day, 0, 6)]); }

void CalendarState::Reset(const Date& now) {
    view = CalendarView::Days;
    today = now;
    selected = now;
    year = now.year;
    month = now.month;
}

void CalendarState::Step(int direction) {
    switch (view) {
    case CalendarView::Days: {
        const Date moved = AddMonths(Date{year, month, 1}, direction);
        year = moved.year;
        month = moved.month;
        break;
    }
    case CalendarView::Months:
        year = ClampYear(year + direction);
        break;
    case CalendarView::Years:
        year = ClampYear(year + 10 * direction);
        break;
    }
}

void CalendarState::StepYear(int direction) {
    if (view != CalendarView::Days) return;
    year = ClampYear(year + direction);
}

void CalendarState::ZoomOut() {
    if (view == CalendarView::Days) view = CalendarView::Months;
    else if (view == CalendarView::Months) view = CalendarView::Years;
}

int CalendarState::YearPageStart() const { return year / 10 * 10 - 1; }

void CalendarState::PickMonth(int picked) {
    month = std::clamp(picked, 1, 12);
    view = CalendarView::Days;
}

void CalendarState::PickYear(int picked) {
    year = ClampYear(picked);
    view = CalendarView::Months;
}

void CalendarState::PickDate(const Date& date) {
    selected = date;
    year = date.year;
    month = date.month;
}

void CalendarState::MoveSelection(int days) {
    PickDate(AddDays(selected, days));
    view = CalendarView::Days;
}

} // namespace bruma::core
