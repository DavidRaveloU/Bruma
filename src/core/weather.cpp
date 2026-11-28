#include "core/weather.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <vector>

#include "core/i18n.h"

namespace bruma::core {

using i18n::Tr;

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

// The text just inside `[` of `"key": [` at or past `from`, up to the closing `]`.
std::string_view ArrayBody(std::string_view json, size_t from, std::string_view key) {
    const std::string needle = "\"" + std::string(key) + "\"";
    size_t at = json.find(needle, from);
    if (at == std::string_view::npos) return {};
    at = json.find_first_not_of(" :", at + needle.size());
    if (at == std::string_view::npos || json[at] != '[') return {};
    const size_t end = json.find(']', at);
    if (end == std::string_view::npos) return {};
    return json.substr(at + 1, end - at - 1);
}

// `[1.5, null, 3]`: a number per entry, NaN for anything that is not one, so the
// entries of parallel arrays stay lined up.
std::vector<double> NumberArray(std::string_view json, size_t from, std::string_view key) {
    std::vector<double> values;
    std::string_view body = ArrayBody(json, from, key);
    while (!body.empty()) {
        const size_t comma = body.find(',');
        std::string_view item = body.substr(0, comma);
        while (!item.empty() && item.front() == ' ') item.remove_prefix(1);
        double value = std::nan("");
        const auto result = std::from_chars(item.data(), item.data() + item.size(), value);
        if (result.ec != std::errc{}) value = std::nan("");
        values.push_back(value);
        if (comma == std::string_view::npos) break;
        body.remove_prefix(comma + 1);
    }
    return values;
}

// `["2026-11-26T09:00", ...]`: the text of each quoted entry.
std::vector<std::string_view> TextArray(std::string_view json, size_t from, std::string_view key) {
    std::vector<std::string_view> values;
    std::string_view body = ArrayBody(json, from, key);
    for (;;) {
        const size_t open = body.find('"');
        if (open == std::string_view::npos) break;
        const size_t close = body.find('"', open + 1);
        if (close == std::string_view::npos) break;
        values.push_back(body.substr(open + 1, close - open - 1));
        body.remove_prefix(close + 1);
    }
    return values;
}

bool ToInt(std::string_view text, int& out) {
    return std::from_chars(text.data(), text.data() + text.size(), out).ec == std::errc{};
}

int Rounded(double value) {
    return static_cast<int>(std::lround(value));
}

// "2026-11-26T09:00" -> hour 9.
bool HourOf(std::string_view stamp, int& hour) {
    return stamp.size() >= 13 && ToInt(stamp.substr(11, 2), hour) && hour >= 0 && hour <= 23;
}

// "2026-11-26" -> a date.
bool DateOf(std::string_view text, Date& date) {
    return text.size() >= 10 && ToInt(text.substr(0, 4), date.year) &&
           ToInt(text.substr(5, 2), date.month) && ToInt(text.substr(8, 2), date.day) &&
           date.month >= 1 && date.month <= 12 && date.day >= 1 && date.day <= 31;
}

void ReadHours(std::string_view json, Weather& out) {
    const size_t at = json.find("\"hourly\":");
    if (at == std::string_view::npos) return;
    const auto times = TextArray(json, at, "time");
    const auto temperatures = NumberArray(json, at, "temperature_2m");
    const auto codes = NumberArray(json, at, "weather_code");
    const auto days = NumberArray(json, at, "is_day");

    const size_t room = (std::min)({times.size(), temperatures.size(), codes.size(),
                                    static_cast<size_t>(kWeatherHours)});
    for (size_t i = 0; i < room; ++i) {
        WeatherHour entry;
        if (!HourOf(times[i], entry.hour) || !std::isfinite(temperatures[i]) ||
            !std::isfinite(codes[i])) {
            break;
        }
        entry.temperature = Rounded(temperatures[i]);
        entry.code = static_cast<int>(codes[i]);
        entry.day = i >= days.size() || days[i] != 0.0;
        out.hours[static_cast<size_t>(out.hourCount++)] = entry;
    }
}

void ReadDays(std::string_view json, Weather& out) {
    const size_t at = json.find("\"daily\":");
    if (at == std::string_view::npos) return;
    const auto dates = TextArray(json, at, "time");
    const auto codes = NumberArray(json, at, "weather_code");
    const auto highs = NumberArray(json, at, "temperature_2m_max");
    const auto lows = NumberArray(json, at, "temperature_2m_min");

    const size_t room = (std::min)({dates.size(), codes.size(), highs.size(), lows.size(),
                                    static_cast<size_t>(kWeatherDays)});
    for (size_t i = 0; i < room; ++i) {
        WeatherDay entry;
        if (!DateOf(dates[i], entry.date) || !std::isfinite(codes[i]) ||
            !std::isfinite(highs[i]) || !std::isfinite(lows[i])) {
            break;
        }
        entry.code = static_cast<int>(codes[i]);
        entry.high = Rounded(highs[i]);
        entry.low = Rounded(lows[i]);
        out.days[static_cast<size_t>(out.dayCount++)] = entry;
    }
}

// The string after `"key":`, with the escapes a JSON string can carry, as UTF-8.
bool FindString(std::string_view json, std::string_view key, std::string& out) {
    const std::string needle = "\"" + std::string(key) + "\"";
    size_t at = json.find(needle);
    if (at == std::string_view::npos) return false;
    at = json.find_first_not_of(" :", at + needle.size());
    if (at == std::string_view::npos || json[at] != '"') return false;

    std::string text;
    for (++at; at < json.size() && json[at] != '"'; ++at) {
        char c = json[at];
        if (c != '\\') {
            text.push_back(c);
            continue;
        }
        if (++at >= json.size()) return false;
        c = json[at];
        if (c == 'u') {
            unsigned code = 0;
            if (at + 4 >= json.size() ||
                std::from_chars(json.data() + at + 1, json.data() + at + 5, code, 16).ec !=
                    std::errc{}) {
                return false;
            }
            at += 4;
            if (code < 0x80) {
                text.push_back(static_cast<char>(code));
            } else if (code < 0x800) {
                text.push_back(static_cast<char>(0xC0 | (code >> 6)));
                text.push_back(static_cast<char>(0x80 | (code & 0x3F)));
            } else {
                text.push_back(static_cast<char>(0xE0 | (code >> 12)));
                text.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                text.push_back(static_cast<char>(0x80 | (code & 0x3F)));
            }
        } else if (c == 'n' || c == 't' || c == 'r') {
            text.push_back(' ');
        } else {
            text.push_back(c); // \" \\ \/
        }
    }
    if (at >= json.size()) return false;
    out = text;
    return true;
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

    Weather reading;
    reading.valid = true;
    reading.temperature = Rounded(temperature);
    reading.code = static_cast<int>(code);
    reading.day = day != 0.0;

    double feels = 0.0;
    double humidity = 0.0;
    double wind = 0.0;
    if (FindNumber(json, current, "apparent_temperature", feels) &&
        FindNumber(json, current, "relative_humidity_2m", humidity) &&
        FindNumber(json, current, "wind_speed_10m", wind)) {
        reading.details = true;
        reading.feelsLike = Rounded(feels);
        reading.humidity = Rounded(humidity);
        reading.wind = Rounded(wind);
    }
    ReadHours(json, reading);
    ReadDays(json, reading);

    // The service's own fields (unit, place) are kept from the reading it replaces.
    reading.fahrenheit = out.fahrenheit;
    reading.place = out.place;
    out = reading;
    return true;
}

bool ParseLocation(std::string_view json, double& latitude, double& longitude,
                   std::string* city) {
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
    if (city && !FindString(json, "city", *city)) city->clear();
    return true;
}

const wchar_t* WeatherSymbol(int code, bool day) {
    if (code == 0 || code == 1) return day ? L"\u2600" : L"\u263E"; // clear, mostly clear
    if (code >= 95) return L"\u26A1";                       // thunderstorm
    if (code >= 85) return L"\u2744";                       // snow showers
    if (code >= 80) return L"\u2602";                       // rain showers
    if (code >= 71 && code <= 77) return L"\u2744";         // snow
    if (code >= 51 && code <= 67) return L"\u2602";         // drizzle, rain
    if (code == 45 || code == 48) return L"\u2248";         // fog
    return L"\u2601";                                       // partly cloudy, overcast
}

const wchar_t* WeatherDescription(int code) {
    switch (code) {
    case 0: return Tr(L"Clear sky");
    case 1: return Tr(L"Mostly clear");
    case 2: return Tr(L"Partly cloudy");
    case 3: return Tr(L"Overcast");
    case 45:
    case 48: return Tr(L"Fog");
    case 51: return Tr(L"Light drizzle");
    case 53: return Tr(L"Drizzle");
    case 55: return Tr(L"Heavy drizzle");
    case 56:
    case 57: return Tr(L"Freezing drizzle");
    case 61: return Tr(L"Light rain");
    case 63: return Tr(L"Rain");
    case 65: return Tr(L"Heavy rain");
    case 66:
    case 67: return Tr(L"Freezing rain");
    case 71: return Tr(L"Light snow");
    case 73: return Tr(L"Snow");
    case 75: return Tr(L"Heavy snow");
    case 77: return Tr(L"Snow grains");
    case 80: return Tr(L"Light showers");
    case 81: return Tr(L"Showers");
    case 82: return Tr(L"Heavy showers");
    case 85:
    case 86: return Tr(L"Snow showers");
    case 95: return Tr(L"Thunderstorm");
    case 96:
    case 99: return Tr(L"Thunderstorm, hail");
    default: return Tr(L"Cloudy");
    }
}

std::wstring FormatTemperature(int degrees) {
    return std::to_wstring(degrees) + L"\u00B0";
}

std::wstring IdleIslandText(const std::wstring& date, const Weather& weather) {
    if (!weather.valid) return date;
    return date + L"  \u00B7  " + WeatherSymbol(weather.code, weather.day) + L" " +
           FormatTemperature(weather.temperature);
}

} // namespace bruma::core
