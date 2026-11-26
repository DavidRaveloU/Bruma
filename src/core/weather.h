#pragma once
#include <array>
#include <string>
#include <string_view>

#include "core/calendar.h"

namespace bruma::core {

// How many hours and days the island's weather page lists.
inline constexpr int kWeatherHours = 6;
inline constexpr int kWeatherDays = 5;

struct WeatherHour {
    int hour = 0; // 0-23, local time at the place
    int temperature = 0;
    int code = 0;
    bool day = true;
    bool operator==(const WeatherHour&) const = default;
};

struct WeatherDay {
    Date date;
    int high = 0;
    int low = 0;
    int code = 0;
    bool operator==(const WeatherDay&) const = default;
};

// What the island shows of the weather. Temperatures are whole degrees in whichever
// unit the service asked for (`fahrenheit`), the wind in km/h, or mph when Fahrenheit.
// The code is a WMO condition code. Pure data.
struct Weather {
    bool valid = false;
    int temperature = 0;
    int code = 0;
    bool day = true;

    // Present only when the answer carried them; the page hides what is missing.
    bool details = false;
    int feelsLike = 0;
    int humidity = 0; // percent
    int wind = 0;

    int hourCount = 0;
    std::array<WeatherHour, kWeatherHours> hours{};
    int dayCount = 0;
    std::array<WeatherDay, kWeatherDays> days{};

    // Filled in by the service, not by the parser.
    bool fahrenheit = false;
    std::wstring place;

    bool operator==(const Weather&) const = default;
};

// Reads an Open-Meteo forecast (https://open-meteo.com/en/docs): the `current` block
// (temperature_2m, weather_code, is_day and, when there, apparent_temperature,
// relative_humidity_2m, wind_speed_10m) and the `hourly` and `daily` blocks when they
// are there. False when the text has no usable current reading, so a half-sent or
// error answer never shows as zero degrees.
bool ParseForecast(std::string_view json, Weather& out);

// Reads the latitude and longitude of an ipwho.is answer, and the city when `city` is
// given (UTF-8; empty when the answer has none). False unless it says "success": true
// and both numbers are on Earth.
bool ParseLocation(std::string_view json, double& latitude, double& longitude,
                   std::string* city = nullptr);

// One monochrome symbol for a WMO code: sun or moon, cloud, fog, rain, snow, storm.
const wchar_t* WeatherSymbol(int code, bool day);

// "Partly cloudy", "Light rain": what a WMO code says in words.
const wchar_t* WeatherDescription(int code);

// 18 becomes "18" and the degree sign. ParseForecast already rounded to whole degrees (halves away from zero).
std::wstring FormatTemperature(int degrees);

// What the idle island says: the date, then the weather when there is one.
std::wstring IdleIslandText(const std::wstring& date, const Weather& weather);

} // namespace bruma::core
