#include "core/battery.h"

#include <algorithm>
#include <cwctype>

#include "core/i18n.h"

namespace bruma::core {

using i18n::Format;
using i18n::Tr;

namespace {

constexpr unsigned kAcOnline = 1;
constexpr unsigned kFlagCharging = 8;
constexpr unsigned kFlagNoBattery = 128;
constexpr unsigned kFlagUnknown = 255;
constexpr unsigned kPercentUnknown = 255;
constexpr unsigned long kLifeUnknown = 0xFFFFFFFFul;

// Where a known plan sits in the "least to most power" order; others come after.
int KnownRank(const std::string& id) {
    static const char* const kOrder[] = {
        "a1841308-3541-4fab-bc81-f71556f20b4a", // Power saver
        "381b4222-f694-41f0-9685-ff5bb260df2e", // Balanced
        "8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c", // High performance
        "e9a42b02-d5df-448d-aa00-03f14749eb61", // Ultimate performance
    };
    for (int i = 0; i < 4; ++i) {
        if (id == kOrder[i]) return i;
    }
    return 4;
}

std::wstring Lower(std::wstring text) {
    for (wchar_t& c : text) c = static_cast<wchar_t>(std::towlower(c));
    return text;
}

} // namespace

BatteryState BatteryFromRaw(unsigned acLine, unsigned flag, unsigned percent,
                            unsigned long lifeSeconds) {
    BatteryState state;
    state.onAc = acLine == kAcOnline;
    if (flag == kFlagNoBattery || flag == kFlagUnknown || percent > 100) return state;

    state.present = true;
    state.percent = static_cast<int>(percent);
    state.charging = (flag & kFlagCharging) != 0;
    // The time left only means something while the battery is the one supplying power.
    if (!state.onAc && lifeSeconds != kLifeUnknown) {
        state.minutesLeft = static_cast<int>(lifeSeconds / 60);
    }
    return state;
}

BatteryState BatteryForDisplay(const BatteryState& state) {
    if (state.present) return state;
    BatteryState shown;
    shown.present = true;
    shown.percent = 100;
    shown.onAc = true;
    return shown;
}

std::wstring BatteryTitle(const BatteryState& state) {
    if (!state.present) return {};
    return std::to_wstring(state.percent) + L"%";
}

std::wstring BatteryStatus(const BatteryState& state) {
    if (!state.present) return state.onAc ? Tr(L"No battery · plugged in") : Tr(L"No battery");
    if (state.charging) return Tr(L"Charging");
    if (state.onAc) return state.percent >= 100 ? Tr(L"Fully charged") : Tr(L"Plugged in");
    if (state.minutesLeft < 0) return Tr(L"On battery");

    const int hours = state.minutesLeft / 60;
    const int minutes = state.minutesLeft % 60;
    if (hours == 0) return Format(Tr(L"{0} min remaining"), {std::to_wstring(minutes)});
    return Format(Tr(L"{0} h {1} min remaining"), {std::to_wstring(hours), std::to_wstring(minutes)});
}

std::vector<PowerPlan> OrderPlans(std::vector<PowerPlan> plans) {
    std::stable_sort(plans.begin(), plans.end(), [](const PowerPlan& a, const PowerPlan& b) {
        const int rankA = KnownRank(a.id);
        const int rankB = KnownRank(b.id);
        if (rankA != rankB) return rankA < rankB;
        return Lower(a.name) < Lower(b.name);
    });
    return plans;
}

} // namespace bruma::core
