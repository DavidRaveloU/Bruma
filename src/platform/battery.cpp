#include "platform/battery.h"

#include <windows.h>

#include <objbase.h>

#include <powrprof.h>

#include <algorithm>
#include <cwctype>

#include "core/log.h"

namespace bruma::platform {

namespace {

bool SameState(const core::BatteryState& a, const core::BatteryState& b) {
    return a.present == b.present && a.percent == b.percent && a.onAc == b.onAc &&
           a.charging == b.charging && a.minutesLeft == b.minutesLeft;
}

// "{381B4222-...}" without the braces, lower case: how plans are named in the model.
std::string GuidText(const GUID& guid) {
    wchar_t text[64]{};
    if (StringFromGUID2(guid, text, 64) == 0) return {};
    std::string id;
    for (const wchar_t* c = text; *c; ++c) {
        if (*c == L'{' || *c == L'}') continue;
        id += static_cast<char>(std::towlower(*c));
    }
    return id;
}

bool ParseGuid(const std::string& id, GUID& out) {
    std::wstring text = L"{";
    for (const char c : id) text += static_cast<wchar_t>(c);
    text += L"}";
    return CLSIDFromString(text.c_str(), &out) == S_OK;
}

std::wstring FriendlyName(const GUID& scheme) {
    DWORD size = 0;
    if (PowerReadFriendlyName(nullptr, &scheme, nullptr, nullptr, nullptr, &size) !=
            ERROR_SUCCESS ||
        size < sizeof(wchar_t)) {
        return {};
    }
    std::vector<wchar_t> buffer(size / sizeof(wchar_t) + 1, L'\0');
    if (PowerReadFriendlyName(nullptr, &scheme, nullptr, nullptr,
                              reinterpret_cast<PUCHAR>(buffer.data()), &size) != ERROR_SUCCESS) {
        return {};
    }
    return buffer.data();
}

} // namespace

bool Battery::Poll() {
    core::BatteryState next;
    if (simulating_) {
        next = simulated_;
    } else {
        SYSTEM_POWER_STATUS status{};
        if (!GetSystemPowerStatus(&status)) return false;
        next = core::BatteryFromRaw(status.ACLineStatus, status.BatteryFlag,
                                    status.BatteryLifePercent, status.BatteryLifeTime);
    }
    if (read_ && SameState(next, state_)) return false;
    state_ = next;
    read_ = true;
    return true;
}

void Battery::Simulate(const core::BatteryState& state) {
    simulated_ = state;
    simulating_ = true;
}

std::vector<core::PowerPlan> ListPowerPlans() {
    std::vector<core::PowerPlan> plans;

    GUID* activeGuid = nullptr;
    GUID active{};
    bool haveActive = false;
    if (PowerGetActiveScheme(nullptr, &activeGuid) == ERROR_SUCCESS && activeGuid) {
        active = *activeGuid;
        haveActive = true;
        LocalFree(activeGuid);
    }

    for (ULONG index = 0;; ++index) {
        GUID scheme{};
        DWORD size = sizeof(scheme);
        const DWORD result = PowerEnumerate(nullptr, nullptr, nullptr, ACCESS_SCHEME, index,
                                            reinterpret_cast<UCHAR*>(&scheme), &size);
        if (result == ERROR_NO_MORE_ITEMS) break;
        if (result != ERROR_SUCCESS) {
            core::Log(L"power: PowerEnumerate failed %lu", result);
            break;
        }

        core::PowerPlan plan;
        plan.id = GuidText(scheme);
        plan.name = FriendlyName(scheme);
        plan.active = haveActive && IsEqualGUID(scheme, active);
        // A plan with no name cannot be offered: the user could not tell it apart.
        if (!plan.id.empty() && !plan.name.empty()) plans.push_back(std::move(plan));
    }
    return core::OrderPlans(std::move(plans));
}

bool ActivatePowerPlan(const std::string& id) {
    GUID scheme{};
    if (!ParseGuid(id, scheme)) return false;
    const DWORD result = PowerSetActiveScheme(nullptr, &scheme);
    if (result != ERROR_SUCCESS) {
        core::Log(L"power: PowerSetActiveScheme failed %lu", result);
        return false;
    }
    return true;
}

} // namespace bruma::platform
