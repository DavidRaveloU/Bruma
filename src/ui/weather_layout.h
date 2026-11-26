#pragma once
#include <d2d1.h>

#include "core/weather.h"

namespace bruma::ui {

// One cell of the weather page: a small label on top, an optional symbol and the value
// under it. A cell without a symbol (the stats) leaves `symbol` empty.
struct WeatherCell {
    D2D1_RECT_F whole{};
    D2D1_RECT_F label{};
    D2D1_RECT_F symbol{};
    D2D1_RECT_F value{};
};

inline constexpr int kWeatherStats = 4; // feels like, humidity, wind, today's high and low

// The weather page's geometry, relative to the page's own top-left corner and as wide
// as the panel: the current reading on top, then the stats, the next hours and the
// next days, each part only when the page has its data.
struct WeatherLayout {
    float widthDip = 0.0f;
    float heightDip = 0.0f;

    D2D1_RECT_F symbol{};
    D2D1_RECT_F temperature{};
    D2D1_RECT_F condition{};
    D2D1_RECT_F place{};

    bool hasStats = false;
    WeatherCell stat[kWeatherStats]{};

    int hourCount = 0;
    D2D1_RECT_F hoursBox{};
    WeatherCell hour[core::kWeatherHours]{};

    int dayCount = 0;
    D2D1_RECT_F daysBox{};
    WeatherCell day[core::kWeatherDays]{};
};

// Pure geometry, no GPU. `hours` and `days` are how many entries there are to list; more
// than the page shows are ignored.
WeatherLayout ComputeWeatherLayout(bool stats, int hours, int days);

} // namespace bruma::ui
