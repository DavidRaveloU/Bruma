#include "check.h"

#include <string>

#include "core/weather.h"

using bruma::core::FormatTemperature;
using bruma::core::IdleIslandText;
using bruma::core::ParseForecast;
using bruma::core::ParseLocation;
using bruma::core::Weather;
using bruma::core::WeatherDescription;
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
    CHECK(std::wstring(WeatherSymbol(0, true)) == L"\u2600");
    CHECK(std::wstring(WeatherSymbol(0, false)) == L"\u263E");
    CHECK(std::wstring(WeatherSymbol(1, true)) == L"\u2600");
    CHECK(std::wstring(WeatherSymbol(1, false)) == L"\u263E");
    for (const int code : {2, 3}) CHECK(std::wstring(WeatherSymbol(code, true)) == L"\u2601");
    for (const int code : {45, 48}) CHECK(std::wstring(WeatherSymbol(code, true)) == L"\u2248");
    for (const int code : {51, 53, 55, 56, 57, 61, 63, 65, 66, 67, 80, 81, 82}) {
        CHECK(std::wstring(WeatherSymbol(code, true)) == L"\u2602");
    }
    for (const int code : {71, 73, 75, 77, 85, 86}) {
        CHECK(std::wstring(WeatherSymbol(code, true)) == L"\u2744");
    }
    for (const int code : {95, 96, 99}) CHECK(std::wstring(WeatherSymbol(code, true)) == L"\u26A1");
    CHECK(std::wstring(WeatherSymbol(-1, true)) == L"\u2601");

    CHECK(FormatTemperature(18) == L"18\u00B0");
    CHECK(FormatTemperature(-3) == L"-3\u00B0");
    CHECK(FormatTemperature(0) == L"0\u00B0");

    // No reading, no weather: the island is the date alone.
    CHECK(IdleIslandText(L"Thu 26", Weather{}) == L"Thu 26");
    Weather cloudy;
    cloudy.valid = true;
    cloudy.temperature = 18;
    cloudy.code = 3;
    CHECK(IdleIslandText(L"Thu 26", cloudy) == L"Thu 26  \u00B7  \u2601 18\u00B0");

    // The full answer the weather page reads: details, six hours, five days.
    const std::string full =
        "{\"current_units\":{\"temperature_2m\":\"C\"},\"current\":{\"time\":\"2026-11-26T09:00\","
        "\"temperature_2m\":30.7,\"apparent_temperature\":34.7,\"relative_humidity_2m\":57,"
        "\"weather_code\":0,\"wind_speed_10m\":5.6,\"is_day\":1},"
        "\"hourly_units\":{\"time\":\"iso8601\"},\"hourly\":{\"time\":[\"2026-11-26T09:00\","
        "\"2026-11-26T10:00\",\"2026-11-26T11:00\",\"2026-11-26T12:00\",\"2026-11-26T13:00\","
        "\"2026-11-26T14:00\"],\"temperature_2m\":[30.7,32.1,33.6,34.5,34.9,34.7],"
        "\"weather_code\":[0,0,1,2,3,61],\"is_day\":[1,1,1,1,1,0]},"
        "\"daily\":{\"time\":[\"2026-11-26\",\"2026-11-27\",\"2026-11-28\",\"2026-11-29\","
        "\"2026-11-30\"],\"weather_code\":[1,53,51,51,3],"
        "\"temperature_2m_max\":[34.9,36.0,36.3,35.1,35.9],"
        "\"temperature_2m_min\":[25.1,26.1,26.6,25.1,25.5]}}";
    Weather f;
    f.fahrenheit = true;
    f.place = L"Valledupar";
    CHECK(ParseForecast(full, f));
    CHECK(f.valid && f.temperature == 31 && f.details);
    CHECK(f.feelsLike == 35 && f.humidity == 57 && f.wind == 6);
    // The service's own fields survive a new reading.
    CHECK(f.fahrenheit && f.place == L"Valledupar");
    CHECK(f.hourCount == 6);
    CHECK(f.hours[0].hour == 9 && f.hours[0].temperature == 31 && f.hours[0].code == 0);
    CHECK(f.hours[5].hour == 14 && f.hours[5].code == 61 && !f.hours[5].day);
    CHECK(f.dayCount == 5);
    const bruma::core::Date first{2026, 11, 26};
    const bruma::core::Date last{2026, 11, 30};
    CHECK(f.days[0].date == first);
    CHECK(f.days[1].high == 36 && f.days[1].low == 26 && f.days[1].code == 53);
    CHECK(f.days[4].date == last);

    // Without the extras the reading is still good: just no details, hours or days.
    Weather bare;
    CHECK(ParseForecast("{\"current\":{\"temperature_2m\":10,\"weather_code\":3}}", bare));
    CHECK(!bare.details && bare.hourCount == 0 && bare.dayCount == 0);

    // Part of the details is none of them; a hole in a list ends it there.
    Weather part;
    CHECK(ParseForecast("{\"current\":{\"temperature_2m\":10,\"weather_code\":3,"
                        "\"apparent_temperature\":9}}", part));
    CHECK(!part.details);
    Weather holes;
    CHECK(ParseForecast("{\"current\":{\"temperature_2m\":10,\"weather_code\":3},\"hourly\":"
                        "{\"time\":[\"2026-11-26T09:00\",\"2026-11-26T10:00\"],"
                        "\"temperature_2m\":[11.2,null],\"weather_code\":[1,1]}}", holes));
    CHECK(holes.hourCount == 1 && holes.hours[0].temperature == 11);

    // More entries than the page shows are cut, not overrun.
    std::string many = "{\"current\":{\"temperature_2m\":1,\"weather_code\":0},\"hourly\":{\"time\":[";
    std::string temps;
    std::string codes;
    for (int i = 0; i < 24; ++i) {
        many += std::string(i ? "," : "") + "\"2026-11-26T" + (i < 10 ? "0" : "") +
                std::to_string(i) + ":00\"";
        temps += std::string(i ? "," : "") + std::to_string(i);
        codes += std::string(i ? "," : "") + "0";
    }
    many += "],\"temperature_2m\":[" + temps + "],\"weather_code\":[" + codes + "]}}";
    Weather cut;
    CHECK(ParseForecast(many, cut));
    CHECK(cut.hourCount == bruma::core::kWeatherHours && cut.hours[5].hour == 5);

    // The city of an ipwho.is answer, with the escapes a JSON string can carry.
    std::string city;
    CHECK(ParseLocation("{\"success\":true,\"city\":\"Valledupar\",\"latitude\":10.4,"
                        "\"longitude\":-73.2}", lat, lon, &city));
    CHECK(city == "Valledupar");
    CHECK(ParseLocation("{\"success\":true,\"city\":\"Bogot\\u00e1\",\"latitude\":4.6,"
                        "\"longitude\":-74.1}", lat, lon, &city));
    CHECK(city == "Bogot\xC3\xA1");
    CHECK(ParseLocation("{\"success\":true,\"latitude\":4.6,\"longitude\":-74.1}", lat, lon, &city));
    CHECK(city.empty());

    CHECK(std::wstring(WeatherDescription(0)) == L"Clear sky");
    CHECK(std::wstring(WeatherDescription(61)) == L"Light rain");
    CHECK(std::wstring(WeatherDescription(96)) == L"Thunderstorm, hail");
    CHECK(std::wstring(WeatherDescription(999)) == L"Cloudy");
}
