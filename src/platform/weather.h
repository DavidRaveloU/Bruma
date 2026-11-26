#pragma once
#include <mutex>
#include <thread>

#include <windows.h>

#include "core/weather.h"

namespace bruma::platform {

// The weather for the island, fetched on a worker thread so the bar never waits on the
// network. The place comes from the caller or, without one, from the public IP
// (ipwho.is, no key); the reading from Open-Meteo (open-meteo.com, free for personal
// use, no key), refreshed every 15 minutes (its model updates at that pace), retried
// after a failure with a growing delay. Coordinates are rounded to two decimals
// (about a kilometre) before they leave the machine. Nothing else is sent.
class WeatherService {
public:
    WeatherService() = default;
    ~WeatherService();
    WeatherService(const WeatherService&) = delete;
    WeatherService& operator=(const WeatherService&) = delete;

    // `place` pins the location; without it the IP decides. Safe to call once.
    struct Place {
        bool fixed = false;
        double latitude = 0.0;
        double longitude = 0.0;
    };
    void Start(const Place& place);

    // The last good reading, or an invalid one before the first, or after two hours
    // without a new one (a stale temperature is worse than none). UI thread; cheap.
    core::Weather Current() const;

private:
    void Run(Place place);

    mutable std::mutex mutex_;
    core::Weather weather_;
    ULONGLONG readAt_ = 0; // GetTickCount64 of the last good reading
    HANDLE stop_ = nullptr;
    std::thread worker_;
};

} // namespace bruma::platform
