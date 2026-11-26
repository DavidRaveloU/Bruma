#include "check.h"
#include "core/battery.h"

using bruma::core::BatteryForDisplay;
using bruma::core::BatteryFromRaw;
using bruma::core::BatteryState;
using bruma::core::BatteryStatus;
using bruma::core::BatteryTitle;
using bruma::core::OrderPlans;
using bruma::core::PowerPlan;

namespace {

constexpr unsigned long kUnknownLife = 0xFFFFFFFFul;

PowerPlan Plan(const char* id, const wchar_t* name, bool active = false) {
    PowerPlan plan;
    plan.id = id;
    plan.name = name;
    plan.active = active;
    return plan;
}

} // namespace

void RunBatteryTests() {
    {
        // A desktop reports no battery: nothing to show but the plug.
        const BatteryState tower = BatteryFromRaw(1, 128, 255, kUnknownLife);
        CHECK(!tower.present);
        CHECK(tower.onAc);
        CHECK(!tower.Low());
        CHECK(BatteryTitle(tower).empty());
        CHECK(BatteryStatus(tower) == L"No battery · plugged in");
    }
    {
        // The bar always shows a battery: a desktop reads as full and plugged in.
        const BatteryState shown = BatteryForDisplay(BatteryFromRaw(1, 128, 255, kUnknownLife));
        CHECK(shown.present && shown.percent == 100 && shown.onAc && !shown.charging);
        CHECK(!shown.Low());
        CHECK(BatteryTitle(shown) == L"100%");
        // A real battery is shown as it is.
        const BatteryState real = BatteryFromRaw(0, 1, 42, 3600);
        CHECK(BatteryForDisplay(real).percent == 42 && !BatteryForDisplay(real).onAc);
    }
    {
        // Unknown flag or percent never invents a battery.
        CHECK(!BatteryFromRaw(255, 255, 255, kUnknownLife).present);
        CHECK(!BatteryFromRaw(0, 1, 255, kUnknownLife).present);
        CHECK(!BatteryFromRaw(0, 1, 101, kUnknownLife).present);
        CHECK(BatteryStatus(BatteryFromRaw(255, 255, 255, kUnknownLife)) == L"No battery");
    }
    {
        // On battery with a time estimate.
        const BatteryState state = BatteryFromRaw(0, 1, 78, 7800);
        CHECK(state.present && !state.onAc && !state.charging);
        CHECK(state.percent == 78 && state.minutesLeft == 130);
        CHECK(BatteryTitle(state) == L"78%");
        CHECK(BatteryStatus(state) == L"2 h 10 min remaining");
        CHECK(!state.Low());
    }
    {
        // Under an hour reads in minutes; no estimate says so plainly.
        CHECK(BatteryStatus(BatteryFromRaw(0, 1, 30, 2700)) == L"45 min remaining");
        CHECK(BatteryStatus(BatteryFromRaw(0, 1, 30, kUnknownLife)) == L"On battery");
        CHECK(BatteryFromRaw(0, 1, 30, kUnknownLife).minutesLeft == -1);
    }
    {
        // Charging, plugged in, full.
        const BatteryState charging = BatteryFromRaw(1, 9, 40, kUnknownLife);
        CHECK(charging.charging && charging.onAc);
        CHECK(BatteryStatus(charging) == L"Charging");
        CHECK(BatteryStatus(BatteryFromRaw(1, 1, 80, kUnknownLife)) == L"Plugged in");
        CHECK(BatteryStatus(BatteryFromRaw(1, 1, 100, kUnknownLife)) == L"Fully charged");
        // A time estimate from the charger's side would be meaningless.
        CHECK(BatteryFromRaw(1, 1, 80, 3600).minutesLeft == -1);
    }
    {
        // Low is only a warning while the battery is the one supplying power.
        CHECK(BatteryFromRaw(0, 5, 20, kUnknownLife).Low());
        CHECK(!BatteryFromRaw(0, 1, 21, kUnknownLife).Low());
        CHECK(!BatteryFromRaw(1, 9, 5, kUnknownLife).Low());
        CHECK(BatteryFromRaw(0, 1, 0, kUnknownLife).Low());
    }
    {
        // Plans read from least to most power; the rest follow by name.
        const std::vector<PowerPlan> ordered = OrderPlans(
            {Plan("8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c", L"High performance"),
             Plan("11111111-0000-0000-0000-000000000000", L"zeta"),
             Plan("a1841308-3541-4fab-bc81-f71556f20b4a", L"Power saver"),
             Plan("22222222-0000-0000-0000-000000000000", L"Alpha"),
             Plan("381b4222-f694-41f0-9685-ff5bb260df2e", L"Balanced", true),
             Plan("e9a42b02-d5df-448d-aa00-03f14749eb61", L"Ultimate Performance")});
        CHECK(ordered.size() == 6);
        CHECK(ordered[0].name == L"Power saver");
        CHECK(ordered[1].name == L"Balanced" && ordered[1].active);
        CHECK(ordered[2].name == L"High performance");
        CHECK(ordered[3].name == L"Ultimate Performance");
        CHECK(ordered[4].name == L"Alpha");
        CHECK(ordered[5].name == L"zeta");
        CHECK(OrderPlans({}).empty());
    }
}
