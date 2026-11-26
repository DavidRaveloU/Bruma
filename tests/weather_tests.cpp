#include "check.h"

#include <string>

#include "core/weather.h"

using bruma::core::FormatTemperature;
using bruma::core::IdleIslandText;
using bruma::core::ParseForecast;
using bruma::core::ParseLocation;
using bruma::core::Weather;
using bruma::core::WeatherSymbol;

void RunWeatherTests() {
    // A real Open-Meteo answer: the units block comes first and must not be read.
    const std::string forecast =
        "{\"latitude\":4.6,\"current_units\":{\"time\":\"iso8601\",\"temperature_2m\":\"\xC2\xB0"
        "C\",\"weather_code\":\"wmo code\",\"is_day\":\"\"},\"current\":{\"time\":\"2026-11-26T08:45\","
        "\"interval\":900,\"temperature_2m\":17.3,\"weather_code\":1,\"is_day\":1}}";
    Weather w;
    CHECK(ParseForecast(forecast, w));
    CHECK(w.valid && w.temperature == 17 && w.code == 1 && w.day);

    // Halves round away from zero, below zero too; night is is_day 0.
    CHECK(ParseForecast("{\"current\":{\"temperature_2m\":-2.5,\"weather_code\":71,\"is_day\":0}}", w));
    CHECK(w.temperature == -3 && w.code == 71 && !w.day);
    CHECK(ParseForecast("{\"current\":{\"temperature_2m\":18.5,\"weather_code\":0,\"is_day\":1}}", w));
    CHECK(w.temperature == 19);

    // A missing is_day means day; a missing reading means no weather at all.
    CHECK(ParseForecast("{\"current\":{\"temperature_2m\":10,\"weather_code\":3}}", w) && w.day);
    Weather untouched;
    CHECK(!ParseForecast("{\"current\":{\"weather_code\":3}}", untouched));
    CHECK(!ParseForecast("{\"current\":{\"temperature_2m\":10}}", untouched));
    CHECK(!ParseForecast("{\"error\":true,\"reason\":\"rate limit\"}", untouched));
    CHECK(!ParseForecast("", untouched));
    CHECK(!ParseForecast("{\"current_units\":{\"temperature_2m\":\"C\"}}", untouched));
    CHECK(!untouched.valid);

    // ipwho.is pretty-prints, so spaces around the colon are normal.
    double lat = 0.0;
    double lon = 0.0;
    CHECK(ParseLocation("{\n    \"success\": true,\n    \"latitude\": 10.4653847,\n"
                        "    \"longitude\": -73.253099\n}", lat, lon));
    CHECK_NEAR(lat, 10.4653847, 1e-9);
    CHECK_NEAR(lon, -73.253099, 1e-9);
    CHECK(ParseLocation("{\"success\":true,\"latitude\":-33.9,\"longitude\":151.2}", lat, lon));
    CHECK_NEAR(lat, -33.9, 1e-9);

    double keepLat = 1.0;
    double keepLon = 2.0;
    CHECK(!ParseLocation("{\"success\":false,\"message\":\"limit\"}", keepLat, keepLon));
    CHECK(!ParseLocation("{\"success\":true,\"latitude\":10.0}", keepLat, keepLon));
    CHECK(!ParseLocation("{\"success\":true,\"latitude\":95,\"longitude\":0}", keepLat, keepLon));
    CHECK(!ParseLocation("{\"success\":true,\"latitude\":0,\"longitude\":181}", keepLat, keepLon));
    CHECK(!ParseLocation("{\"latitude\":10,\"longitude\":10}", keepLat, keepLon));
    CHECK(keepLat == 1.0 && keepLon == 2.0);

    // Every WMO code in the Open-Meteo table maps to something, and the families agree.
    CHECK(std::wstring(WeatherSymbol(0, true)) == L"☀");
    CHECK(std::wstring(WeatherSymbol(0, false)) == L"☾");
    for (const int code : {1, 2, 3}) CHECK(std::wstring(WeatherSymbol(code, true)) == L"☁");
    for (const int code : {45, 48}) CHECK(std::wstring(WeatherSymbol(code, true)) == L"≈");
    for (const int code : {51, 53, 55, 56, 57, 61, 63, 65, 66, 67, 80, 81, 82}) {
        CHECK(std::wstring(WeatherSymbol(code, true)) == L"☂");
    }
    for (const int code : {71, 73, 75, 77, 85, 86}) {
        CHECK(std::wstring(WeatherSymbol(code, true)) == L"❄");
    }
    for (const int code : {95, 96, 99}) CHECK(std::wstring(WeatherSymbol(code, true)) == L"⚡");
    CHECK(std::wstring(WeatherSymbol(-1, true)) == L"☁");

    CHECK(FormatTemperature(18) == L"18°");
    CHECK(FormatTemperature(-3) == L"-3°");
    CHECK(FormatTemperature(0) == L"0°");

    // No reading, no weather: the island is the date alone.
    CHECK(IdleIslandText(L"Thu 26", Weather{}) == L"Thu 26");
    Weather cloudy;
    cloudy.valid = true;
    cloudy.temperature = 18;
    cloudy.code = 3;
    CHECK(IdleIslandText(L"Thu 26", cloudy) == L"Thu 26  ·  ☁ 18°");
}
