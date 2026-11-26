#include "check.h"

#include <initializer_list>

#include "ui/weather_layout.h"

using bruma::core::kWeatherDays;
using bruma::core::kWeatherHours;
using bruma::ui::ComputeWeatherLayout;
using bruma::ui::kWeatherStats;
using bruma::ui::WeatherCell;
using bruma::ui::WeatherLayout;

namespace {

bool Inside(const D2D1_RECT_F& r, const D2D1_RECT_F& outer) {
    return r.right > r.left && r.bottom > r.top && r.left >= outer.left && r.top >= outer.top &&
           r.right <= outer.right && r.bottom <= outer.bottom;
}

bool Apart(const D2D1_RECT_F& a, const D2D1_RECT_F& b) {
    return a.right <= b.left || b.right <= a.left || a.bottom <= b.top || b.bottom <= a.top;
}

D2D1_RECT_F Page(const WeatherLayout& l) {
    return D2D1::RectF(0.0f, 0.0f, l.widthDip, l.heightDip);
}

// Label, symbol and value sit one under the other inside the cell.
void CheckCell(const WeatherCell& c, bool withSymbol) {
    CHECK(Inside(c.label, c.whole));
    CHECK(Inside(c.value, c.whole));
    CHECK(Apart(c.label, c.value));
    if (withSymbol) {
        CHECK(Inside(c.symbol, c.whole));
        CHECK(Apart(c.label, c.symbol) && Apart(c.symbol, c.value));
        CHECK(c.label.bottom <= c.symbol.top && c.symbol.bottom <= c.value.top);
    }
}

} // namespace

void RunWeatherLayoutTests() {
    for (const bool stats : {false, true}) {
        for (int hours = -1; hours <= kWeatherHours + 2; ++hours) {
            for (int days = -1; days <= kWeatherDays + 2; ++days) {
                const WeatherLayout l = ComputeWeatherLayout(stats, hours, days);
                CHECK(l.heightDip > 0.0f);
                CHECK(l.hasStats == stats);
                CHECK(l.hourCount == (hours < 0 ? 0 : (hours > kWeatherHours ? kWeatherHours : hours)));
                CHECK(l.dayCount == (days < 0 ? 0 : (days > kWeatherDays ? kWeatherDays : days)));

                // The current reading: symbol, temperature, then the two lines of text.
                CHECK(Inside(l.symbol, Page(l)) && Inside(l.temperature, Page(l)));
                CHECK(Inside(l.condition, Page(l)) && Inside(l.place, Page(l)));
                CHECK(Apart(l.symbol, l.temperature) && Apart(l.temperature, l.condition));
                CHECK(Apart(l.condition, l.place));
                CHECK(l.symbol.right <= l.temperature.left && l.temperature.right <= l.condition.left);

                float cursor = l.symbol.bottom;
                if (stats) {
                    for (int i = 0; i < kWeatherStats; ++i) {
                        CHECK(Inside(l.stat[i].whole, Page(l)));
                        CHECK(l.stat[i].whole.top >= cursor);
                        CheckCell(l.stat[i], false);
                        if (i > 0) CHECK(l.stat[i - 1].whole.right <= l.stat[i].whole.left);
                    }
                    cursor = l.stat[0].whole.bottom;
                }

                if (l.hourCount > 0) {
                    CHECK(Inside(l.hoursBox, Page(l)) && l.hoursBox.top >= cursor);
                    for (int i = 0; i < l.hourCount; ++i) {
                        CHECK(Inside(l.hour[i].whole, l.hoursBox));
                        CheckCell(l.hour[i], true);
                        if (i > 0) CHECK(l.hour[i - 1].whole.right <= l.hour[i].whole.left);
                    }
                    cursor = l.hoursBox.bottom;
                }
                if (l.dayCount > 0) {
                    CHECK(Inside(l.daysBox, Page(l)) && l.daysBox.top >= cursor);
                    for (int i = 0; i < l.dayCount; ++i) {
                        CHECK(Inside(l.day[i].whole, l.daysBox));
                        CheckCell(l.day[i], true);
                        if (i > 0) CHECK(l.day[i - 1].whole.right <= l.day[i].whole.left);
                    }
                    cursor = l.daysBox.bottom;
                }
                CHECK(l.heightDip > cursor);
            }
        }
    }

    // Each part makes the page taller, and entries past what it shows change nothing.
    CHECK(ComputeWeatherLayout(true, 0, 0).heightDip > ComputeWeatherLayout(false, 0, 0).heightDip);
    CHECK(ComputeWeatherLayout(false, 1, 0).heightDip > ComputeWeatherLayout(false, 0, 0).heightDip);
    CHECK(ComputeWeatherLayout(false, 0, 1).heightDip > ComputeWeatherLayout(false, 0, 0).heightDip);
    CHECK(ComputeWeatherLayout(false, 99, 99).heightDip ==
          ComputeWeatherLayout(false, kWeatherHours, kWeatherDays).heightDip);
}
