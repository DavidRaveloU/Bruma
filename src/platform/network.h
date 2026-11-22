#pragma once
#include <windows.h>

#include <string>
#include <unknwn.h>
#include <vector>
#include <wlanapi.h>

#include "core/link_state.h"
#include "core/wifi_network.h"

namespace bruma::platform {

// Reads the real link state: WLAN for Wi-Fi, NetworkListManager for internet
// reachability and for wired adapters.
class Network {
public:
    bool Init();
    void Shutdown();

    // Re-reads the state. Returns true when the classified state changed.
    bool Poll();

    core::LinkState State() const { return state_; }
    const core::LinkSnapshot& Snapshot() const { return snapshot_; }

    // Every network the WLAN adapters can see, one entry per SSID, already in
    // Windows' order. Empty when the WLAN service is unavailable: the panel can
    // then render without a list instead of failing to open.
    std::vector<core::WifiNetwork> Networks() const;

private:
    void Read(core::LinkSnapshot& snapshot) const;

    HANDLE wlan_ = nullptr;
    IUnknown* listManager_ = nullptr;
    core::LinkSnapshot snapshot_{};
    core::LinkState state_ = core::LinkState::Disconnected;
};

} // namespace bruma::platform
