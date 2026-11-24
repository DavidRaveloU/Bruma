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
    bool ConnectSaved(const std::wstring& ssid);

    // Deletes every saved profile named `ssid`, on each adapter that has one, so
    // the network stops reading as saved everywhere it was stored. Returns true
    // when at least one profile was removed.
    bool ForgetProfile(const std::wstring& ssid);

    // Creates a user profile for a network that has none and joins it. `key` is
    // the passphrase for a secure network and ignored for an open one. The
    // adapter the profile landed on is remembered: when the attempt fails
    // authentication, that profile is deleted again so a mis-typed password does
    // not leave a broken saved network behind.
    bool ConnectNew(const core::WifiNetwork& network, const std::wstring& key);

    // Drops the profile ConnectNew created, if it is still pending. The panel
    // calls this when the user cancels, so nothing stays saved.
    void CancelCreatedProfile();

    // Leaves the current Wi-Fi connection, if any.
    bool DisconnectCurrent();

    // Opens the native Wi-Fi profile editor for the saved profile named
    // `profileName`, modal to `owner`. The dialog edits that one profile, the
    // way "Manage known networks" does. Returns false when the editor cannot be
    // reached at all.
    bool OpenProfileProperties(const std::wstring& profileName, HWND owner = nullptr);

    // Last phase reported for the connection the panel drives. Updated on the
    // UI thread only; the notification callback never touches it.
    const core::ConnectionStatus& Connection() const { return connection_; }

private:
    // What the callback copies out of a WLAN notification. The SDK may reuse
    // the event memory after the callback returns, so only POD copies survive.
    struct PendingNotification {
        unsigned long source = 0;
        unsigned long code = 0;
        unsigned long reason = 0;
        DOT11_SSID ssid{};
        GUID interfaceGuid{};
    };

    static void WINAPI OnNotification(PWLAN_NOTIFICATION_DATA data, PVOID context);

    void Read(core::LinkSnapshot& snapshot);
    void DrainNotifications();
    void ApplyEvent(const PendingNotification& notification);
    void SetPhase(core::ConnectionPhase phase, const std::wstring& ssid);

    // Whether `interfaceGuid` is joined, and to which SSID. A completion is
    // only believed after this query agrees.
    bool QueryLink(const GUID& interfaceGuid, std::wstring* ssid) const;

    // Starts watching one attempt on the adapter it was started on.
    void BeginAttempt(const std::wstring& ssid, const GUID& interfaceGuid, bool createdProfile);

    // Undo the profile ConnectNew created: delete it and stop watching the
    // attempt. Later completions for its SSID are ignored. Called when the
    // attempt failed authentication, or when the user cancels.
    void DeleteCreatedProfile();

    // Keep the profile but stop tracking it: the join succeeded, so Windows may
    // reconnect to it later. The password itself is never stored here.
    void ForgetCreatedProfile();

    HANDLE wlan_ = nullptr;
    IUnknown* listManager_ = nullptr;

    // No adapter means no properties sheet to open: the zero GUID is the
    // "unavailable" value this keeps until a WLAN interface is enumerated.
    GUID adapterGuid_{};

    core::LinkSnapshot snapshot_{};
    core::LinkState state_ = core::LinkState::Disconnected;

    // Notifications arrive on a WLAN service thread: the mutex guards the queue,
    // and the UI thread drains it from Poll(). Native events are cheap and can
    // arrive in bursts, so a small ring keeps the transitions in order.
    static constexpr std::size_t kMaxPendingEvents = 8;
    std::mutex notificationMutex_;
    PendingNotification pending_[kMaxPendingEvents];
    std::size_t pendingCount_ = 0;
    bool notificationsRegistered_ = false;

    core::ConnectionStatus connection_{};

    // The one attempt the panel is driving. Profiles are per adapter, so the
    // interface GUID is part of the identity. The key never leaves ConnectNew:
    // only the SSID and the GUID are kept.
    core::ConnectionAttempt attempt_{};
};

} // namespace bruma::platform
