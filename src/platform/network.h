#pragma once
#include <windows.h>

#include <cstddef>
#include <mutex>
#include <string>
#include <unknwn.h>
#include <vector>
#include <wlanapi.h>

#include "core/link_state.h"
#include "core/wifi_connection.h"
#include "core/wifi_network.h"

namespace bruma::platform {

// Reads the real link state: WLAN for Wi-Fi, NetworkListManager for internet
// reachability and for wired adapters. Also owns the connection state machine:
// the WLAN service reports it asynchronously, Poll() applies what arrived.
class Network {
public:
    bool Init();
    void Shutdown();

    // Re-reads the state. Returns true when the classified state or the
    // connection phase changed.
    bool Poll();

    core::LinkState State() const { return state_; }
    const core::LinkSnapshot& Snapshot() const { return snapshot_; }

    // Every network the WLAN adapters can see, one entry per SSID, already in
    // Windows' order. Empty when the WLAN service is unavailable: the panel can
    // then render without a list instead of failing to open.
    std::vector<core::WifiNetwork> Networks() const;

    // Joins a network that already has a saved profile on one of the adapters.
    // Only profile mode is supported: creating a profile needs the password
    // flow and belongs to a later unit.
    bool ConnectSaved(const std::wstring& ssid);

    // Leaves the current Wi-Fi connection, if any.
    bool DisconnectCurrent();

    // Last phase reported for the connection the panel drives. Updated on the
    // UI thread only; the notification callback never touches it.
    const core::ConnectionStatus& Connection() const { return connection_; }

private:
    // What the callback copies out of a WLAN notification. The SDK may reuse
    // the event memory after the callback returns, so only POD copies survive.
    struct WlanEvent {
        unsigned long source = 0;
        unsigned long code = 0;
        unsigned long reason = 0;
        DOT11_SSID ssid{};
    };

    static void WINAPI OnNotification(PWLAN_NOTIFICATION_DATA data, PVOID context);

    void Read(core::LinkSnapshot& snapshot) const;
    void DrainNotifications();
    void ApplyEvent(const WlanEvent& event);
    void SetPhase(core::ConnectionPhase phase, const std::wstring& ssid);

    HANDLE wlan_ = nullptr;
    IUnknown* listManager_ = nullptr;
    core::LinkSnapshot snapshot_{};
    core::LinkState state_ = core::LinkState::Disconnected;

    // Notifications arrive on a WLAN service thread: the mutex guards the queue,
    // and the UI thread drains it from Poll(). Native events are cheap and can
    // arrive in bursts, so a small ring keeps the transitions in order.
    static constexpr std::size_t kMaxPendingEvents = 8;
    std::mutex notificationMutex_;
    WlanEvent pending_[kMaxPendingEvents];
    std::size_t pendingCount_ = 0;
    bool notificationsRegistered_ = false;

    core::ConnectionStatus connection_{};
};

} // namespace bruma::platform
