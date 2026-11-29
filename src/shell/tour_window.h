#pragma once
#include <windows.h>

#include <memory>

namespace bruma::gfx {
struct Device;
}
namespace bruma::platform {
class SettingsStore;
}

namespace bruma::shell {

// The first-run tour: a window of steps (core/tour.h), each with a small drawn preview of one piece of Bruma and
// the settings that piece has. Like the settings window it applies nothing itself: every choice goes through
// SettingsStore::Change, so the running shell follows at once. Finishing or skipping writes `tour.done` and
// nothing else.
//
// UI thread only (the thread that created the Device).
class TourWindow {
public:
    TourWindow();
    ~TourWindow();
    TourWindow(const TourWindow&) = delete;
    TourWindow& operator=(const TourWindow&) = delete;

    bool Start(HINSTANCE instance, gfx::Device& device, platform::SettingsStore& settings);
    void Stop();

    // Shows the window on its first step.
    void Open();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::shell
