#pragma once
#include <string>
#include <vector>

#include "core/battery.h"

namespace bruma::platform {

// The machine's battery. Cheap enough to read on the bar's tick (one
// GetSystemPowerStatus call); UI thread only.
class Battery {
public:
    // Reads the state. Returns true when it differs from the last one.
    bool Poll();
    const core::BatteryState& State() const { return state_; }

    // Pretends there is this battery, for trying the bar on a machine without one.
    // Poll then reports it instead of the real state.
    void Simulate(const core::BatteryState& state);

private:
    core::BatteryState state_;
    core::BatteryState simulated_;
    bool simulating_ = false;
    bool read_ = false;
};

// The Windows power plans, ordered least to most power, with the active one marked.
// Reads the registry, so call it when a panel opens rather than on a timer.
std::vector<core::PowerPlan> ListPowerPlans();

// Makes `id` (a plan's GUID as ListPowerPlans gives it) the active plan.
bool ActivatePowerPlan(const std::string& id);

} // namespace bruma::platform
