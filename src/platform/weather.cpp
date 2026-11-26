#include "platform/weather.h"

#include "platform/http.h"

#include <algorithm>
#include <charconv>
#include <iterator>
#include <string>
#include <vector>

namespace bruma::platform {

namespace {

constexpr DWORD kRefreshMs = 15 * 60 * 1000;
constexpr DWORD kRetryMs[] = {60 * 1000, 2 * 60 * 1000, 5 * 60 * 1000, 15 * 60 * 1000};
constexpr ULONGLONG kStaleMs = 2ull * 60 * 60 * 1000;
constexpr DWORD kFirstFetchDelayMs = 3000; // keep the bar's own start-up quick
// Looked up again every few readings (an hour), so a laptop that travelled follows.
constexpr int kReadingsPerLocation = 4;
constexpr size_t kMaxBody = 256 * 1024;

struct Reply {
    bool ok = false;
    std::string body;
};

Reply Get(const wchar_t* host, const std::wstring& path) {
    HttpReply reply = HttpGet(host, path, L"Bruma/1.0", kMaxBody);
    return Reply{reply.ok(), std::move(reply.body)};
}

// Two decimals, ASCII, whatever the user's locale: "4.61".
std::wstring Coordinate(double value) {
    char text[32];
    const auto result = std::to_chars(text, text + sizeof(text), value, std::chars_format::fixed, 2);
    return std::wstring(text, result.ptr);
}

std::wstring Widen(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                                         nullptr, 0);
    if (size <= 0) return {};
    std::wstring wide(static_cast<size_t>(size), L' ');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), size);
    return wide;
}

// The United States, Liberia and Myanmar measure in Fahrenheit; the locale knows.
bool WantsFahrenheit() {
    DWORD system = 0;
    GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IMEASURE | LOCALE_RETURN_NUMBER,
                    reinterpret_cast<LPWSTR>(&system), sizeof(system) / sizeof(wchar_t));
    return system == 1;
}

} // namespace

WeatherService::~WeatherService() {
    if (stop_) SetEvent(stop_);
    if (worker_.joinable()) worker_.join();
    if (stop_) CloseHandle(stop_);
}

void WeatherService::Start(const Place& place) {
    if (stop_) return;
    stop_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stop_) return;
    worker_ = std::thread([this, place] { Run(place); });
}

core::Weather WeatherService::Current() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (weather_.valid && GetTickCount64() - readAt_ > kStaleMs) return core::Weather{};
    return weather_;
}

void WeatherService::Run(Place place) {
    const bool fahrenheit = WantsFahrenheit();
    size_t failures = 0;
    int readings = 0;
    bool located = place.fixed;
    double latitude = place.latitude;
    double longitude = place.longitude;
    std::wstring placeName; // the city the IP gave; empty for a pinned place

    if (WaitForSingleObject(stop_, kFirstFetchDelayMs) == WAIT_OBJECT_0) return;

    for (;;) {
        bool ok = false;

        if (!located) {
            const Reply where = Get(L"ipwho.is", L"/?fields=success,city,latitude,longitude");
            std::string city;
            located = where.ok && core::ParseLocation(where.body, latitude, longitude, &city);
            if (located) placeName = Widen(city);
        }
        if (located) {
            const std::wstring path =
                L"/v1/forecast?latitude=" + Coordinate(latitude) + L"&longitude=" +
                Coordinate(longitude) +
                L"&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,"
                L"wind_speed_10m,is_day"
                L"&hourly=temperature_2m,weather_code,is_day&forecast_hours=6"
                L"&daily=weather_code,temperature_2m_max,temperature_2m_min&forecast_days=5"
                L"&timezone=auto" +
                (fahrenheit ? L"&temperature_unit=fahrenheit&wind_speed_unit=mph" : L"");
            const Reply forecast = Get(L"api.open-meteo.com", path);
            core::Weather reading;
            reading.fahrenheit = fahrenheit;
            reading.place = placeName;
            if (forecast.ok && core::ParseForecast(forecast.body, reading)) {
                std::lock_guard<std::mutex> lock(mutex_);
                weather_ = reading;
                readAt_ = GetTickCount64();
                ok = true;
            }
        }

        DWORD waitMs;
        if (ok) {
            failures = 0;
            waitMs = kRefreshMs;
            if (!place.fixed && ++readings >= kReadingsPerLocation) {
                readings = 0;
                located = false;
            }
        } else {
            waitMs = kRetryMs[(std::min)(failures, std::size(kRetryMs) - 1)];
            ++failures;
        }
        if (WaitForSingleObject(stop_, waitMs) == WAIT_OBJECT_0) return;
    }
}

} // namespace bruma::platform
