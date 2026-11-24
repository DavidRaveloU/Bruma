#include <winsock2.h>
#include <ws2tcpip.h>

#include <iphlpapi.h>
#include <netlistmgr.h>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string>
#include <unordered_map>
#include <thread>
#include <vector>

#include "platform/network.h"

#include "core/log.h"
#include "platform/focus.h"

namespace bruma::platform {

namespace {

void FreeWlan(void* memory) {
    if (memory) WlanFreeMemory(memory);
}

// wlanui.dll exports the profile editor and no import library is linked, so the
// symbol is resolved at run time and its prototype is repeated here: client
// version, profile name, interface GUID, owner window, start page, reserved and
// the out reason code.
using WlanUIEditProfileFn = DWORD(WINAPI*)(DWORD dwClientVersion, LPCWSTR wstrProfileName,
                                           const GUID* pInterfaceGuid, HWND hWnd,
                                           int wlStartPage, void* pReserved,
                                           DWORD* pWlanReasonCode);

// WLConnectionPage of WLAN_UI_PAGES: the editor opens on the connection tab.
constexpr int kConnectionPage = 0;

// What the adapter GUID holds while no WLAN interface has been enumerated.
const GUID kNoAdapter = {};

// One word per decision, so the log line reads as a sequence of outcomes.
const wchar_t* DecisionText(const core::AttemptDecision& decision) {
    switch (decision.action) {
    case core::AttemptAction::Ignore:
        return L"ignored";
    case core::AttemptAction::Disconnected:
        return L"disconnected";
    case core::AttemptAction::SetPhase:
    case core::AttemptAction::Connected:
    case core::AttemptAction::Failed:
        break;
    }
    return core::PhaseLabel(decision.phase);
}

const wchar_t* SourceText(unsigned long source) {
    if (source == WLAN_NOTIFICATION_SOURCE_ACM) return L"acm";
    if (source == WLAN_NOTIFICATION_SOURCE_MSM) return L"msm";
    return L"other";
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

void Network::Read(core::LinkSnapshot& snapshot) {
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
            // The properties sheet is opened by adapter GUID, and the networks
            // the panel lists come from these adapters. The first one is kept
            // once, so a later enumeration cannot retarget an already-shown menu.
            if (IsEqualGUID(adapterGuid_, kNoAdapter) && interfaces->dwNumberOfItems > 0) {
                adapterGuid_ = interfaces->InterfaceInfo[0].InterfaceGuid;
            }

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
    PendingNotification events[kMaxPendingEvents];
    std::size_t count = 0;
    {
        std::lock_guard<std::mutex> lock(notificationMutex_);
        count = pendingCount_;
        for (std::size_t i = 0; i < count; ++i) events[i] = pending_[i];
        pendingCount_ = 0;
    }
    for (std::size_t i = 0; i < count; ++i) ApplyEvent(events[i]);
}

// The only place a WLAN notification becomes a phase. Everything it decides is
// matched against the attempt the panel started, and every event is logged with
// source, code, reason and SSID so the sequence can be read back afterwards.
void Network::ApplyEvent(const PendingNotification& notification) {
    core::WlanEvent event;
    event.source = notification.source;
    event.code = notification.code;
    event.reason = notification.reason;
    event.ssid = SsidText(notification.ssid);
    event.interfaceGuid = notification.interfaceGuid;
    event.hasInterface = true;

    // The SDK leaves the SSID out of some events (a bare disconnect); the
    // attempt in progress is the only name that fits then.
    if (event.ssid.empty()) event.ssid = attempt_.ssid;

    // A completion is checked against the interface, not trusted as sent: WLAN
    // can report one for a profile that is already gone.
    bool linked = false;
    if (core::IsConnectionComplete(event)) {
        std::wstring joined;
        linked = QueryLink(event.interfaceGuid, &joined) &&
                 (joined.empty() || joined == event.ssid);
    }

    const core::AttemptDecision decision = core::DecideAttempt(attempt_, event, linked);

    core::Log(L"network: wlan source=%s code=%lu reason=%lu ssid=\"%s\" -> %s",
              SourceText(event.source), event.code, event.reason,
              event.ssid.empty() ? L"-" : event.ssid.c_str(), DecisionText(decision));

    switch (decision.action) {
    case core::AttemptAction::Ignore:
        return;
    case core::AttemptAction::SetPhase:
        SetPhase(decision.phase, event.ssid);
        return;
    case core::AttemptAction::Connected:
        SetPhase(core::ConnectionPhase::Connected, event.ssid);
        // Only the attempt's own SSID may turn the profile the form created
        // into a saved network; a completion for another one leaves it alone.
        if (!attempt_.ssid.empty() && event.ssid == attempt_.ssid) {
            ForgetCreatedProfile();
        }
        return;
    case core::AttemptAction::Failed: {
        // A wrong password must not leave the profile this form created behind:
        // the network would look saved and keep failing with no way to type the
        // key again. Other failures keep it, so Cancel can still remove it.
        const bool owned = attempt_.active;
        SetPhase(decision.phase, event.ssid);
        if (decision.phase == core::ConnectionPhase::FailedAuth) DeleteCreatedProfile();
        if (owned && attempt_.active) {
            // The panel's attempt is over. Its profile, if any, stays for
            // Cancel, but a completion still in flight for this SSID belongs to
            // the attempt that already failed.
            attempt_.active = false;
            attempt_.ignoreCompletion = true;
        }
        return;
    }
    case core::AttemptAction::Disconnected:
        // A failed attempt is usually torn down with a disconnect right after
        // it. The failure is what the user needs to see, so only a live
        // connection moves to Idle; a failure stays until the next attempt.
        if (!core::IsFailurePhase(connection_.phase)) {
            SetPhase(core::ConnectionPhase::Idle, L"");
        }
        return;
    }
}

void WINAPI Network::OnNotification(PWLAN_NOTIFICATION_DATA data, PVOID context) {
    auto* self = static_cast<Network*>(context);
    if (!data || !self) return;

    PendingNotification event;
    event.source = data->NotificationSource;
    event.code = data->NotificationCode;
    event.interfaceGuid = data->InterfaceGuid;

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

    // A new attempt replaces everything the previous one left behind,
    // including a completion that is still blocked.
    attempt_ = {};

    PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
    if (WlanEnumInterfaces(wlan_, nullptr, &interfaces) != ERROR_SUCCESS || !interfaces) {
        return false;
    }

    bool started = false;
    GUID startedGuid{};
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
        if (started) startedGuid = id;
    }

    FreeWlan(interfaces);

    // Watch only this attempt: notifications for another adapter or another
    // SSID can no longer move the strip.
    if (started) BeginAttempt(ssid, startedGuid, false);

    // Progress from here comes from the notification thread; this only makes
    // the strip react on the same tick as the click.
    SetPhase(started ? core::ConnectionPhase::Connecting : core::ConnectionPhase::FailedOther,
             ssid);
    return started;
}

bool Network::ConnectNew(const core::WifiNetwork& network, const std::wstring& key) {
    if (!wlan_ || network.ssid.empty()) return false;
    // WlanSetProfile rejects a secure profile with an empty key, and the reason
    // code would point at the profile rather than at the missing password.
    if (network.secure && key.empty()) return false;

    // A new attempt replaces everything the previous one left behind.
    attempt_ = {};

    std::wstring xml = core::BuildProfileXml(network.ssid, network.secure, key);

    PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
    if (WlanEnumInterfaces(wlan_, nullptr, &interfaces) != ERROR_SUCCESS || !interfaces) {
        return false;
    }

    bool started = false;
    for (DWORD i = 0; i < interfaces->dwNumberOfItems && !started; ++i) {
        const GUID& id = interfaces->InterfaceInfo[i].InterfaceGuid;

        // bOverwrite: the panel only offers this for a network without a profile,
        // but a profile created by a previous attempt that failed for another
        // reason may still be there with the old key.
        DWORD reason = 0;
        if (WlanSetProfile(wlan_, &id, WLAN_PROFILE_USER, xml.c_str(), nullptr, TRUE, nullptr,
                           &reason) != ERROR_SUCCESS) {
            wchar_t text[256] = L"";
            WlanReasonCodeToString(reason, static_cast<DWORD>(std::size(text)), text, nullptr);
            core::Log(L"network: WlanSetProfile for %s failed (%lu): %s", network.ssid.c_str(),
                      reason, text);
            continue;
        }

        // Remember what this call created before connecting: the attempt may
        // fail authentication on a later tick, and that is when the profile has
        // to go. The key is not kept anywhere.
        BeginAttempt(network.ssid, id, true);

        WLAN_CONNECTION_PARAMETERS parameters{};
        parameters.wlanConnectionMode = wlan_connection_mode_profile;
        parameters.strProfile = network.ssid.c_str();
        parameters.pDot11Ssid = nullptr;
        parameters.pDesiredBssidList = nullptr;
        parameters.dot11BssType = dot11_BSS_type_any;
        parameters.dwFlags = 0;

        started = WlanConnect(wlan_, &id, &parameters, nullptr) == ERROR_SUCCESS;
        // No attempt will ever report a failure, so the profile must not stay.
        if (!started) DeleteCreatedProfile();
    }

    FreeWlan(interfaces);

    // The document embeds the passphrase; wipe this copy before it is freed.
    SecureZeroMemory(xml.data(), xml.size() * sizeof(wchar_t));

    SetPhase(started ? core::ConnectionPhase::Connecting : core::ConnectionPhase::FailedOther,
             network.ssid);
    return started;
}

void Network::CancelCreatedProfile() { DeleteCreatedProfile(); }

// The user asked for this network to be forgotten, so its profile goes on every
// adapter that carries one: profiles are per interface, and leaving a copy on a
// second one would keep the network looking saved.
bool Network::ForgetProfile(const std::wstring& ssid) {
    if (!wlan_ || ssid.empty()) return false;

    PWLAN_INTERFACE_INFO_LIST interfaces = nullptr;
    if (WlanEnumInterfaces(wlan_, nullptr, &interfaces) != ERROR_SUCCESS || !interfaces) {
        return false;
    }

    bool removed = false;
    for (DWORD i = 0; i < interfaces->dwNumberOfItems; ++i) {
        const GUID& id = interfaces->InterfaceInfo[i].InterfaceGuid;
        const DWORD error = WlanDeleteProfile(wlan_, &id, ssid.c_str(), nullptr);
        if (error == ERROR_SUCCESS) {
            removed = true;
        } else if (error != ERROR_NOT_FOUND) {
            core::Log(L"network: WlanDeleteProfile for %s failed (%lu)", ssid.c_str(), error);
        }
    }

    FreeWlan(interfaces);

    // A profile the form created and still tracks is this one: it is gone now, so
    // the tracking goes too, or the Cancel that follows would only log a failure.
    if (attempt_.createdProfile && attempt_.ssid == ssid) {
        attempt_.createdProfile = false;
        attempt_.active = false;
        attempt_.ignoreCompletion = true;
    }

    if (removed) core::Log(L"network: forgot %s", ssid.c_str());
    return removed;
}

void Network::BeginAttempt(const std::wstring& ssid, const GUID& interfaceGuid,
                           bool createdProfile) {
    attempt_ = core::StartAttempt(ssid, interfaceGuid, createdProfile);
}

void Network::DeleteCreatedProfile() {
    if (!attempt_.createdProfile) return;

    if (wlan_) {
        const DWORD error = WlanDeleteProfile(wlan_, &attempt_.interfaceGuid,
                                              attempt_.ssid.c_str(), nullptr);
        if (error != ERROR_SUCCESS) {
            core::Log(L"network: WlanDeleteProfile for %s failed (%lu)", attempt_.ssid.c_str(),
                      error);
        }
    }

    // The profile is gone, so its join cannot finish any more. A completion
    // still in flight for this SSID belongs to an attempt that is over and must
    // not report Connected.
    attempt_.createdProfile = false;
    attempt_.active = false;
    attempt_.ignoreCompletion = true;
}

void Network::ForgetCreatedProfile() {
    // The join succeeded: the profile becomes the saved network and stays. Only
    // the tracking goes, so Windows may reconnect to it later.
    attempt_.createdProfile = false;
    attempt_.active = false;
    attempt_.ignoreCompletion = false;
}

bool Network::QueryLink(const GUID& interfaceGuid, std::wstring* ssid) const {
    if (ssid) ssid->clear();
    if (!wlan_) return false;

    DWORD querySize = 0;
    void* data = nullptr;
    if (WlanQueryInterface(wlan_, &interfaceGuid, wlan_intf_opcode_current_connection, nullptr,
                           &querySize, &data, nullptr) != ERROR_SUCCESS ||
        !data) {
        return false;
    }

    const auto* connection = static_cast<const WLAN_CONNECTION_ATTRIBUTES*>(data);
    const bool joined = connection->isState == wlan_interface_state_connected;
    if (joined && ssid) {
        *ssid = SsidText(connection->wlanAssociationAttributes.dot11Ssid);
    }
    FreeWlan(data);
    return joined;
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

// The native Wi-Fi profile editor, reached through wlanui.dll: it edits the
// settings of one saved profile on one adapter, which is what makes it the right
// dialog for a row's Properties item. The library is loaded per call so nothing
// links against wlanui.lib, and a missing library or export is a logged failure
// instead of a silent no-op.
// The profile editor is a modal dialog created on our thread, and Windows refuses
// to give it activation when the shell's flyout is the one that owns the
// foreground. A short watcher re-asserts the foreground once the dialog exists;
// without it the sheet is alive but deaf until the user clicks somewhere else.
namespace {

void WatchForProfileDialog() {
    for (int attempt = 0; attempt < 40; ++attempt) {
        std::this_thread::sleep_for(std::chrono::milliseconds(75));

        HWND found = nullptr;
        EnumWindows(
            [](HWND window, LPARAM param) -> BOOL {
                DWORD pid = 0;
                GetWindowThreadProcessId(window, &pid);
                if (pid != GetCurrentProcessId() || !IsWindowVisible(window)) return TRUE;

                wchar_t cls[64]{};
                GetClassNameW(window, cls, 64);
                if (wcscmp(cls, L"#32770") != 0) return TRUE;

                *reinterpret_cast<HWND*>(param) = window;
                return FALSE;
            },
            reinterpret_cast<LPARAM>(&found));

        if (found) {
            BringToFront(found);
            return;
        }
    }
}

} // namespace
bool Network::OpenProfileProperties(const std::wstring& profileName, HWND owner) {
    if (profileName.empty()) {
        core::Log(L"network: profile properties unavailable; the profile name is empty");
        return false;
    }

    // Profiles live on an adapter: without one there is no profile to edit.
    if (IsEqualGUID(adapterGuid_, kNoAdapter)) {
        core::Log(
            L"network: profile properties for %s unavailable; no WLAN interface was enumerated",
            profileName.c_str());
        return false;
    }

    const HMODULE library = LoadLibraryW(L"wlanui.dll");
    if (!library) {
        core::Log(L"network: wlanui.dll unavailable (%lu); cannot open %s", GetLastError(),
                  profileName.c_str());
        return false;
    }

    const auto edit = reinterpret_cast<WlanUIEditProfileFn>(
        GetProcAddress(library, "WlanUIEditProfile"));
    if (!edit) {
        FreeLibrary(library);
        core::Log(L"network: wlanui.dll has no WlanUIEditProfile; cannot open %s",
                  profileName.c_str());
        return false;
    }

    // The call blocks for the life of the dialog, so the attempt is logged
    // before it: a crash or a hung editor still leaves the profile named.
    core::Log(L"network: opening profile properties for %s", profileName.c_str());

    DWORD reason = 0;
    std::thread(WatchForProfileDialog).detach();
    const DWORD result =
        edit(1, profileName.c_str(), &adapterGuid_, owner, kConnectionPage, nullptr, &reason);
    FreeLibrary(library);

    if (result != ERROR_SUCCESS) {
        wchar_t text[256] = L"";
        WlanReasonCodeToString(reason, static_cast<DWORD>(std::size(text)), text, nullptr);
        core::Log(L"network: WlanUIEditProfile for %s failed (%lu) reason=%lu: %s",
                  profileName.c_str(), result, reason, text);
        return false;
    }

    core::Log(L"network: WlanUIEditProfile for %s returned (%lu) reason=%lu", profileName.c_str(),
              result, reason);
    return true;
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
