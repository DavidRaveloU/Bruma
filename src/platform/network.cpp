#include <winsock2.h>
#include <ws2tcpip.h>

#include <iphlpapi.h>
#include <netlistmgr.h>

#include <algorithm>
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
    core::LinkSnapshot next{};
    Read(next);

    const core::LinkState nextState = core::ClassifyLink(next);
    const bool changed = nextState != state_ || next.internet != snapshot_.internet ||
                         next.wifiConnected != snapshot_.wifiConnected ||
                         next.ethernetConnected != snapshot_.ethernetConnected;

    snapshot_ = next;
    state_ = nextState;
    return changed;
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
