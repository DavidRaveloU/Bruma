#pragma once
#include <string>
#include <vector>

namespace bruma::core {

// What the bar and its panel say about the machine's power.
struct BatteryState {
    bool present = false; // a desktop has none
    int percent = 0;      // 0-100, meaningful when present
    bool onAc = false;    // plugged in
    bool charging = false;
    int minutesLeft = -1; // on battery only; -1 when Windows cannot tell

    // Low enough to be worth a warning colour: not on the charger and at or below it.
    bool Low() const { return present && !onAc && percent <= kLowPercent; }

    static constexpr int kLowPercent = 20;
};

// Builds the state from what GetSystemPowerStatus reports, so the odd values it uses
// for "unknown" are read in one place: ACLineStatus (0 off, 1 on, 255 unknown),
// BatteryFlag (8 charging, 128 no battery, 255 unknown), BatteryLifePercent (255
// unknown), BatteryLifeTime in seconds (0xFFFFFFFF unknown).
BatteryState BatteryFromRaw(unsigned acLine, unsigned flag, unsigned percent,
                            unsigned long lifeSeconds);

// What the bar and the panel header draw. A desktop has no battery, but the bar
// still shows one, full and on the charger: the same place always says the same kind
// of thing. The status line keeps telling the truth from the real state.
BatteryState BatteryForDisplay(const BatteryState& state);

// "78%", or an empty string without a battery.
std::wstring BatteryTitle(const BatteryState& state);
// One line under the title: "Charging", "Plugged in", "2 h 10 min remaining",
// "On battery". Without a battery it says so.
std::wstring BatteryStatus(const BatteryState& state);

// A Windows power plan (Balanced, Power saver...). `id` is its GUID in lower case
// without braces.
struct PowerPlan {
    std::string id;
    std::wstring name;
    bool active = false;
};

// Power saver, Balanced, High performance and Ultimate performance first, in that
// order (the way a slider from least to most power reads), then any other plan by
// name. Windows lists them in whatever order the registry holds.
std::vector<PowerPlan> OrderPlans(std::vector<PowerPlan> plans);

} // namespace bruma::core
