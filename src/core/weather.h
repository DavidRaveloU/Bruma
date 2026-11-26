#pragma once
#include <string>
#include <string_view>

namespace bruma::core {

// What the island shows of the weather: the temperature in whichever unit the
// service asked for, the WMO condition code and whether the sun is up. Pure data.
struct Weather {
    bool valid = false;
    int temperature = 0;
    int code = 0;
    bool day = true;

    friend bool operator==(const Weather& a, const Weather& b) {
        return a.valid == b.valid && a.temperature == b.temperature && a.code == b.code &&
               a.day == b.day;
    }
};

// Reads the `current` block of an Open-Meteo forecast
// (https://open-meteo.com/en/docs): temperature_2m, weather_code and is_day. False when
// the text has no usable reading, so a half-sent or error answer never shows as "0°".
bool ParseForecast(std::string_view json, Weather& out);

// Reads the latitude and longitude of an ipwho.is answer. False unless it says
// "success": true and both numbers are on Earth.
bool ParseLocation(std::string_view json, double& latitude, double& longitude);

// One monochrome symbol for a WMO code: sun or moon, cloud, fog, rain, snow, storm.
const wchar_t* WeatherSymbol(int code, bool day);

// "18°" for 18. ParseForecast already rounded to whole degrees (halves away from zero).
std::wstring FormatTemperature(int degrees);

// What the idle island says: the date, then the weather when there is one.
std::wstring IdleIslandText(const std::wstring& date, const Weather& weather);

} // namespace bruma::core
