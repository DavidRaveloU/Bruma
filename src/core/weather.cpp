#include "core/weather.h"

#include <charconv>
#include <cmath>

namespace bruma::core {

namespace {

// The number after `"key":` at or past `from`, with any spaces around the colon.
bool FindNumber(std::string_view json, size_t from, std::string_view key, double& out) {
    const std::string needle = "\"" + std::string(key) + "\"";
    size_t at = json.find(needle, from);
    if (at == std::string_view::npos) return false;
    at += needle.size();
    while (at < json.size() && (json[at] == ' ' || json[at] == ':')) ++at;
    if (at >= json.size()) return false;
    const char* begin = json.data() + at;
    const auto result = std::from_chars(begin, json.data() + json.size(), out);
    return result.ec == std::errc{} && std::isfinite(out);
}

} // namespace

bool ParseForecast(std::string_view json, Weather& out) {
    // `"current":` with its colon, so the `"current_units"` block before it never matches.
    const size_t current = json.find("\"current\":");
    if (current == std::string_view::npos) return false;

    double temperature = 0.0;
    double code = 0.0;
    if (!FindNumber(json, current, "temperature_2m", temperature) ||
        !FindNumber(json, current, "weather_code", code)) {
        return false;
    }
    double day = 1.0;
    FindNumber(json, current, "is_day", day);

    out.valid = true;
    out.temperature = static_cast<int>(std::lround(temperature));
    out.code = static_cast<int>(code);
    out.day = day != 0.0;
    return true;
}

bool ParseLocation(std::string_view json, double& latitude, double& longitude) {
    const size_t success = json.find("\"success\"");
    if (success == std::string_view::npos) return false;
    const size_t value = json.find_first_not_of(" :", success + 9);
    if (value == std::string_view::npos || json.compare(value, 4, "true") != 0) return false;

    double lat = 0.0;
    double lon = 0.0;
    if (!FindNumber(json, 0, "latitude", lat) || !FindNumber(json, 0, "longitude", lon)) {
        return false;
    }
    if (lat < -90.0 || lat > 90.0 || lon < -180.0 || lon > 180.0) return false;
    latitude = lat;
    longitude = lon;
    return true;
}

const wchar_t* WeatherSymbol(int code, bool day) {
    if (code == 0) return day ? L"☀" : L"☾";
    if (code >= 95) return L"⚡";                       // thunderstorm
    if (code >= 85) return L"❄";                       // snow showers
    if (code >= 80) return L"☂";                       // rain showers
    if (code >= 71 && code <= 77) return L"❄";         // snow
    if (code >= 51 && code <= 67) return L"☂";         // drizzle, rain
    if (code == 45 || code == 48) return L"≈";         // fog
    return L"☁";                                       // partly cloudy, overcast
}

std::wstring FormatTemperature(int degrees) {
    return std::to_wstring(degrees) + L"°";
}

std::wstring IdleIslandText(const std::wstring& date, const Weather& weather) {
    if (!weather.valid) return date;
    return date + L"  ·  " + WeatherSymbol(weather.code, weather.day) + L" " +
           FormatTemperature(weather.temperature);
}

} // namespace bruma::core
