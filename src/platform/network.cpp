#include <winsock2.h>
#include <ws2tcpip.h>

#include <iphlpapi.h>
#include <netlistmgr.h>

#include <algorithm>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

#include "platform/network.h"

#include "core/log.h"

namespace bruma::platform {

namespace {

void FreeWlan(void* memory) {
    if (memory) WlanFreeMemory(memory);
}

bool IsFailure(core::ConnectionPhase phase) {
    return phase == core::ConnectionPhase::FailedAuth ||
           phase == core::ConnectionPhase::FailedNotFound ||
           phase == core::ConnectionPhase::FailedOther;
}

// SSIDs are raw 802.11 bytes with no declared encoding; Wi-Fi tooling writes
// them as UTF-8, and MultiByteToWideChar replaces invalid sequences instead of
// failing, so a malformed name still renders as something.
std::wstring SsidText(const DOT11_SSID& ssid) {
    if (ssid.uSSIDLength == 0) return {};

    const auto* bytes = reinterpret_cast<const char*>(ssid.ucSSID);
    const int length = static_cast<int>(ssid.uSSIDLength);
    const int size = MultiByteToWideChar(CP_UTF8, 0, bytes, length, nullptr, 0);
    if (size <= 0) return {};

    std::wstring text(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, bytes, length, text.data(), size);
    return text;
}

} // namespace

bool Network::Init() {
    DWORD version = 0;
    if (WlanOpenHandle(2, nullptr, &version, &wlan_) != ERROR_SUCCESS) {
        wlan_ = nullptr;
        core::Log(L"network: WlanOpenHandle failed (is the WLAN service running?)");
    } else {
        // ACM owns connection start/complete/fail and the reason code; MSM is
        // the only source that reports association and authentication progress.
        const DWORD sources = WLAN_NOTIFICATION_SOURCE_ACM | WLAN_NOTIFICATION_SOURCE_MSM;
        if (WlanRegisterNotification(wlan_, sources, FALSE, OnNotification, this, nullptr,
                                     nullptr) == ERROR_SUCCESS) {
            notificationsRegistered_ = true;
        } else {
            core::Log(L"network: WlanRegisterNotification failed");
        }
    }

    INetworkListManager* manager = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(NetworkListManager), nullptr, CLSCTX_ALL,
                                   IID_PPV_ARGS(&manager)))) {
        listManager_ = manager;
    } else {
        core::Log(L"network: NetworkListManager unavailable");
    }

    snapshot_ = {};
    Read(snapshot_);
    state_ = core::ClassifyLink(snapshot_);
    return wlan_ != nullptr || listManager_ != nullptr;
}

void Network::Shutdown() {
    if (wlan_) {
        // Stop the callback before the handle it was registered on goes away.
        if (notificationsRegistered_) {
            WlanRegisterNotification(wlan_, WLAN_NOTIFICATION_SOURCE_NONE, FALSE, nullptr,
                                     nullptr, nullptr, nullptr);
            notificationsRegistered_ = false;
        }
        WlanCloseHandle(wlan_, nullptr);
        wlan_ = nullptr;
    }
    if (listManager_) {
        listManager_->Release();
        listManager_ = nullptr;
    }
}

void Network::Read(core::LinkSnapshot& snapshot) const {
    snapshot = {};

    // Medium detection comes from the adapters, not from NLM: connectivity flags
    // say whether traffic flows, not whether the link is wired or wireless.
    ULONG size = 0;
    if (GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                            GAA_FLAG_SKIP_DNS_SERVER,
                             nullptr, nullptr, &size) == ERROR_BUFFER_OVERFLOW) {
        std::vector<unsigned char> buffer(size);
        auto* addresses = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
        if (GetAdaptersAddresses(AF_UNSPEC,
                                 GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
                                     GAA_FLAG_SKIP_DNS_SERVER,
                                 nullptr, addresses, &size) == NO_ERROR) {
            for (auto* adapter = addresses; adapter; adapter = adapter->Next) {
                if (adapter->OperStatus != IfOperStatusUp) continue;
                if (adapter->IfType == IF_TYPE_IEEE80211) snapshot.wifiConnected = true;
                if (adapter->IfType == IF_TYPE_ETHERNET_CSMACD) snapshot.ethernetConnected = true;
            }
        }
    }

    if (wlan_) {
        PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
        if (WlanEnumInterfaces(wlan_, nullptr, &interfaces) == ERROR_SUCCESS && interfaces) {
            for (DWORD i = 0; i < interfaces->dwNumberOfItems; ++i) {
                const GUID& id = interfaces->InterfaceInfo[i].InterfaceGuid;

                DWORD querySize = 0;
                void* data = nullptr;
                if (WlanQueryInterface(wlan_, &id, wlan_intf_opcode_current_connection, nullptr,
                                       &querySize, &data, nullptr) == ERROR_SUCCESS &&
                    data) {
                    const auto* connection = static_cast<WLAN_CONNECTION_ATTRIBUTES*>(data);
                    if (connection->isState == wlan_interface_state_connected) {
                        snapshot.wifiConnected = true;
                    }
                    FreeWlan(data);
                }
            }
            FreeWlan(interfaces);
        }
    }

    if (listManager_) {
        auto* manager = static_cast<INetworkListManager*>(listManager_);
        NLM_CONNECTIVITY connectivity = NLM_CONNECTIVITY_DISCONNECTED;
        if (SUCCEEDED(manager->GetConnectivity(&connectivity))) {
            constexpr NLM_CONNECTIVITY kInternet =
                static_cast<NLM_CONNECTIVITY>(NLM_CONNECTIVITY_IPV4_INTERNET |
                                              NLM_CONNECTIVITY_IPV6_INTERNET);
            snapshot.internet = (connectivity & kInternet) != 0;
        }
    }
}

bool Network::Poll() {
    const core::ConnectionStatus previous = connection_;
    DrainNotifications();

    core::LinkSnapshot next{};
    Read(next);

    const core::LinkState nextState = core::ClassifyLink(next);
    const bool linkChanged = nextState != state_ || next.internet != snapshot_.internet ||
                             next.wifiConnected != snapshot_.wifiConnected ||
                             next.ethernetConnected != snapshot_.ethernetConnected;
    const bool connectionChanged =
        previous.phase != connection_.phase || previous.ssid != connection_.ssid;

    snapshot_ = next;
    state_ = nextState;
    return linkChanged || connectionChanged;
}

void Network::SetPhase(core::ConnectionPhase phase, const std::wstring& ssid) {
    connection_.phase = phase;
    connection_.ssid = ssid;
    connection_.detail.clear();
}

// Runs on the UI thread. Notification order is preserved so a burst that
// contains both start and complete ends in the final phase, not the first.
void Network::DrainNotifications() {
    WlanEvent events[kMaxPendingEvents];
    std::size_t count = 0;
    {
        std::lock_guard<std::mutex> lock(notificationMutex_);
        count = pendingCount_;
        for (std::size_t i = 0; i < count; ++i) events[i] = pending_[i];
        pendingCount_ = 0;
    }
    for (std::size_t i = 0; i < count; ++i) ApplyEvent(events[i]);
}

void Network::ApplyEvent(const WlanEvent& event) {
    std::wstring ssid = SsidText(event.ssid);
    if (ssid.empty()) ssid = connection_.ssid;

    // A failed attempt is usually torn down with a disconnect right after it.
    // The failure is what the user needs to see, so only a live connection
    // moves to Idle; a failure stays until the next connect or disconnect.
    const bool disconnected =
        (event.source == WLAN_NOTIFICATION_SOURCE_ACM &&
         event.code == wlan_notification_acm_disconnected) ||
        (event.source == WLAN_NOTIFICATION_SOURCE_MSM &&
         event.code == wlan_notification_msm_disconnected);
    if (disconnected) {
        if (!IsFailure(connection_.phase)) SetPhase(core::ConnectionPhase::Idle, L"");
        return;
    }

    if (event.source == WLAN_NOTIFICATION_SOURCE_ACM) {
        switch (event.code) {
        case wlan_notification_acm_connection_start:
            SetPhase(core::ConnectionPhase::Connecting, ssid);
            break;
        case wlan_notification_acm_connection_complete:
            SetPhase(core::ConnectionPhase::Connected, ssid);
            break;
        case wlan_notification_acm_connection_attempt_fail:
            SetPhase(core::ClassifyReason(event.reason), ssid);
            break;
        default:
            break;
        }
        return;
    }

    if (event.source == WLAN_NOTIFICATION_SOURCE_MSM) {
        switch (event.code) {
        case wlan_notification_msm_associating:
        case wlan_notification_msm_authenticating:
            SetPhase(core::ConnectionPhase::Authenticating, ssid);
            break;
        case wlan_notification_msm_connected:
            SetPhase(core::ConnectionPhase::Connected, ssid);
            break;
        default:
            break;
        }
    }
}

void WINAPI Network::OnNotification(PWLAN_NOTIFICATION_DATA data, PVOID context) {
    auto* self = static_cast<Network*>(context);
    if (!data || !self) return;

    WlanEvent event;
    event.source = data->NotificationSource;
    event.code = data->NotificationCode;

    if (data->NotificationSource == WLAN_NOTIFICATION_SOURCE_ACM) {
        // The trailing profile XML makes the struct variable length: only the
        // fixed part has to be present.
        constexpr DWORD kFixedSize =
            static_cast<DWORD>(offsetof(WLAN_CONNECTION_NOTIFICATION_DATA, strProfileXml));
        if (data->pData && data->dwDataSize >= kFixedSize) {
            const auto* connection =
                static_cast<const WLAN_CONNECTION_NOTIFICATION_DATA*>(data->pData);
            event.ssid = connection->dot11Ssid;
            event.reason = connection->wlanReasonCode;
        }
    } else if (data->NotificationSource == WLAN_NOTIFICATION_SOURCE_MSM) {
        if (data->pData && data->dwDataSize >= sizeof(WLAN_MSM_NOTIFICATION_DATA)) {
            const auto* msm = static_cast<const WLAN_MSM_NOTIFICATION_DATA*>(data->pData);
            event.ssid = msm->dot11Ssid;
            event.reason = msm->wlanReasonCode;
        }
    } else {
        // Only the two subscribed sources are understood; everything else is
        // dropped without touching the queue.
        return;
    }

    // WLAN service thread: no COM, no window calls. Copy the POD fields only.
    std::lock_guard<std::mutex> lock(self->notificationMutex_);
    if (self->pendingCount_ == kMaxPendingEvents) {
        for (std::size_t i = 1; i < kMaxPendingEvents; ++i) {
            self->pending_[i - 1] = self->pending_[i];
        }
        --self->pendingCount_;
    }
    self->pending_[self->pendingCount_] = event;
    ++self->pendingCount_;
}

bool Network::ConnectSaved(const std::wstring& ssid) {
    if (!wlan_ || ssid.empty()) return false;

    PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
    if (WlanEnumInterfaces(wlan_, nullptr, &interfaces) != ERROR_SUCCESS || !interfaces) {
        return false;
    }

    bool started = false;
    for (DWORD i = 0; i < interfaces->dwNumberOfItems && !started; ++i) {
        const GUID& id = interfaces->InterfaceInfo[i].InterfaceGuid;

        // Profiles are per adapter; connect on the one that actually has it.
        bool hasProfile = false;
        PWLAN_PROFILE_INFO_LIST profiles = nullptr;
        if (WlanGetProfileList(wlan_, &id, nullptr, &profiles) == ERROR_SUCCESS && profiles) {
            for (DWORD p = 0; p < profiles->dwNumberOfItems; ++p) {
                if (ssid == profiles->ProfileInfo[p].strProfileName) {
                    hasProfile = true;
                    break;
                }
            }
        }
        FreeWlan(profiles);
        if (!hasProfile) continue;

        WLAN_CONNECTION_PARAMETERS parameters{};
        parameters.wlanConnectionMode = wlan_connection_mode_profile;
        parameters.strProfile = ssid.c_str();
        parameters.pDot11Ssid = nullptr;
        parameters.pDesiredBssidList = nullptr;
        parameters.dot11BssType = dot11_BSS_type_any;
        parameters.dwFlags = 0;

        started = WlanConnect(wlan_, &id, &parameters, nullptr) == ERROR_SUCCESS;
    }

    FreeWlan(interfaces);

    // Progress from here comes from the notification thread; this only makes
    // the strip react on the same tick as the click.
    SetPhase(started ? core::ConnectionPhase::Connecting : core::ConnectionPhase::FailedOther,
             ssid);
    return started;
}

bool Network::DisconnectCurrent() {
    if (!wlan_) return false;

    PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
    if (WlanEnumInterfaces(wlan_, nullptr, &interfaces) != ERROR_SUCCESS || !interfaces) {
        return false;
    }

    bool disconnecting = false;
    for (DWORD i = 0; i < interfaces->dwNumberOfItems; ++i) {
        const GUID& id = interfaces->InterfaceInfo[i].InterfaceGuid;

        DWORD querySize = 0;
        void* data = nullptr;
        if (WlanQueryInterface(wlan_, &id, wlan_intf_opcode_current_connection, nullptr,
                               &querySize, &data, nullptr) != ERROR_SUCCESS ||
            !data) {
            continue;
        }

        const auto* connection = static_cast<const WLAN_CONNECTION_ATTRIBUTES*>(data);
        const bool live = connection->isState == wlan_interface_state_connected ||
                          connection->isState == wlan_interface_state_associating ||
                          connection->isState == wlan_interface_state_authenticating;
        FreeWlan(data);

        if (live && WlanDisconnect(wlan_, &id, nullptr) == ERROR_SUCCESS) disconnecting = true;
    }

    FreeWlan(interfaces);

    if (disconnecting) SetPhase(core::ConnectionPhase::Idle, L"");
    return disconnecting;
}

std::vector<core::WifiNetwork> Network::Networks() const {
    std::vector<core::WifiNetwork> networks;
    if (!wlan_) return networks;

    PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
    if (WlanEnumInterfaces(wlan_, nullptr, &interfaces) != ERROR_SUCCESS || !interfaces) {
        return networks;
    }

    // SSID -> position in `networks`: the same name from another BSSID or
    // adapter updates one entry instead of repeating it.
    std::unordered_map<std::wstring, size_t> index;

    for (DWORD i = 0; i < interfaces->dwNumberOfItems; ++i) {
        const GUID& id = interfaces->InterfaceInfo[i].InterfaceGuid;

        // Saved profiles are per interface: a profile name matching the SSID is
        // what makes a network connectable without asking for a password.
        std::vector<std::wstring> profiles;
        PWLAN_PROFILE_INFO_LIST profileList = nullptr;
        if (WlanGetProfileList(wlan_, &id, nullptr, &profileList) == ERROR_SUCCESS &&
            profileList) {
            profiles.reserve(profileList->dwNumberOfItems);
            for (DWORD p = 0; p < profileList->dwNumberOfItems; ++p) {
                profiles.emplace_back(profileList->ProfileInfo[p].strProfileName);
            }
        }
        FreeWlan(profileList);

        std::wstring connectedSsid;
        DWORD querySize = 0;
        void* data = nullptr;
        if (WlanQueryInterface(wlan_, &id, wlan_intf_opcode_current_connection, nullptr,
                               &querySize, &data, nullptr) == ERROR_SUCCESS &&
            data) {
            const auto* connection = static_cast<const WLAN_CONNECTION_ATTRIBUTES*>(data);
            if (connection->isState == wlan_interface_state_connected) {
                connectedSsid = SsidText(connection->wlanAssociationAttributes.dot11Ssid);
            }
        }
        FreeWlan(data);

        PWLAN_AVAILABLE_NETWORK_LIST available = nullptr;
        if (WlanGetAvailableNetworkList(
                wlan_, &id,
                WLAN_AVAILABLE_NETWORK_INCLUDE_ALL_ADHOC_PROFILES |
                    WLAN_AVAILABLE_NETWORK_INCLUDE_ALL_MANUAL_HIDDEN_PROFILES,
                nullptr, &available) != ERROR_SUCCESS ||
            !available) {
            continue;
        }

        for (DWORD n = 0; n < available->dwNumberOfItems; ++n) {
            const WLAN_AVAILABLE_NETWORK& entry = available->Network[n];

            core::WifiNetwork network;
            network.ssid = SsidText(entry.dot11Ssid);
            // Hidden networks publish no SSID; there is nothing to list or name.
            if (network.ssid.empty()) continue;

            network.signalQuality = static_cast<int>(entry.wlanSignalQuality);
            network.secure = entry.bSecurityEnabled != FALSE;
            network.connected = !connectedSsid.empty() && network.ssid == connectedSsid;
            network.hasProfile =
                std::find(profiles.begin(), profiles.end(), network.ssid) != profiles.end();

            const auto found = index.find(network.ssid);
            if (found == index.end()) {
                index.emplace(network.ssid, networks.size());
                networks.push_back(std::move(network));
                continue;
            }

            // Keep the strongest signal, but never lose a flag that only the
            // weaker duplicate carried.
            core::WifiNetwork& kept = networks[found->second];
            kept.signalQuality = std::max(kept.signalQuality, network.signalQuality);
            kept.secure = kept.secure || network.secure;
            kept.connected = kept.connected || network.connected;
            kept.hasProfile = kept.hasProfile || network.hasProfile;
        }
        FreeWlan(available);
    }

    FreeWlan(interfaces);

    // Driver order changes between scans; Windows' order does not.
    core::OrderNetworks(networks);
    return networks;
}

} // namespace bruma::platform
