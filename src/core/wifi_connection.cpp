#include "core/wifi_connection.h"

#include <windows.h>

#include <wlanapi.h>

#include <cstring>

#include "core/i18n.h"

namespace bruma::core {

using i18n::Tr;

namespace {

// XML 1.0 escaping for text nodes and attributes. '&' is replaced first implicitly
// because the output of each branch is never rescanned.
std::wstring EscapeXml(const std::wstring& text) {
    std::wstring escaped;
    escaped.reserve(text.size());
    for (const wchar_t c : text) {
        switch (c) {
        case L'&':
            escaped += L"&amp;";
            break;
        case L'<':
            escaped += L"&lt;";
            break;
        case L'>':
            escaped += L"&gt;";
            break;
        case L'"':
            escaped += L"&quot;";
            break;
        case L'\'':
            escaped += L"&apos;";
            break;
        default:
            escaped += c;
            break;
        }
    }
    return escaped;
}

} // namespace

ConnectionPhase ClassifyReason(unsigned long reasonCode) {
    // Only constants that exist in wlanapi.h are named here, so the mapping
    // follows the SDK instead of remembered numbers.
    switch (reasonCode) {
    case WLAN_REASON_CODE_SUCCESS:
        return ConnectionPhase::Connected;

    // Security/authentication: the saved key does not match the network, or the
    // key exchange never finished.
    case WLAN_REASON_CODE_SECURITY_FAILURE:
    case WLAN_REASON_CODE_SECURITY_TIMEOUT:
    case WLAN_REASON_CODE_START_SECURITY_FAILURE:
    case WLAN_REASON_CODE_PRE_SECURITY_FAILURE:
    case WLAN_REASON_CODE_ROAMING_SECURITY_FAILURE:
    case WLAN_REASON_CODE_ADHOC_SECURITY_FAILURE:
    case WLAN_REASON_CODE_KEY_MISMATCH:
    case WLAN_REASON_CODE_TOO_MANY_SECURITY_ATTEMPTS:
    case WLAN_REASON_CODE_MSMSEC_PSK_MISMATCH_SUSPECTED:
    case WLAN_REASON_CODE_MSMSEC_AUTH_START_TIMEOUT:
    case WLAN_REASON_CODE_MSMSEC_AUTH_SUCCESS_TIMEOUT:
    case WLAN_REASON_CODE_MSMSEC_KEY_START_TIMEOUT:
    case WLAN_REASON_CODE_MSMSEC_KEY_SUCCESS_TIMEOUT:
        return ConnectionPhase::FailedAuth;

    // The target network was not there to join.
    case WLAN_REASON_CODE_NETWORK_NOT_AVAILABLE:
    case WLAN_REASON_CODE_NOT_VISIBLE:
    case WLAN_REASON_CODE_ASSOCIATION_TIMEOUT:
    case WLAN_REASON_CODE_NO_VISIBLE_AP:
        return ConnectionPhase::FailedNotFound;

    default:
        return ConnectionPhase::FailedOther;
    }
}

bool IsFailurePhase(ConnectionPhase phase) {
    return phase == ConnectionPhase::FailedAuth || phase == ConnectionPhase::FailedNotFound ||
           phase == ConnectionPhase::FailedOther;
}

const wchar_t* PhaseLabel(ConnectionPhase phase) {
    switch (phase) {
    case ConnectionPhase::Connecting:
        return Tr(L"Connecting\u2026");
    case ConnectionPhase::Authenticating:
        return Tr(L"Authenticating\u2026");
    case ConnectionPhase::Connected:
        return Tr(L"Connected");
    case ConnectionPhase::FailedAuth:
        return Tr(L"Incorrect password");
    case ConnectionPhase::FailedNotFound:
        return Tr(L"Network not available");
    case ConnectionPhase::FailedOther:
        return Tr(L"Couldn't connect");
    case ConnectionPhase::Idle:
        break;
    }
    return L"";
}

ConnectionAttempt StartAttempt(const std::wstring& ssid, const GUID& interfaceGuid,
                               bool createdProfile) {
    ConnectionAttempt attempt;
    attempt.active = true;
    attempt.createdProfile = createdProfile;
    attempt.ssid = ssid;
    attempt.interfaceGuid = interfaceGuid;
    attempt.hasInterface = true;
    return attempt;
}

bool IsConnectionComplete(const WlanEvent& event) {
    return (event.source == WLAN_NOTIFICATION_SOURCE_ACM &&
            event.code == wlan_notification_acm_connection_complete) ||
           (event.source == WLAN_NOTIFICATION_SOURCE_MSM &&
            event.code == wlan_notification_msm_connected);
}

namespace {

bool SameGuid(const GUID& left, const GUID& right) {
    return left.Data1 == right.Data1 && left.Data2 == right.Data2 &&
           left.Data3 == right.Data3 &&
           std::memcmp(left.Data4, right.Data4, sizeof(left.Data4)) == 0;
}

bool IsDisconnect(const WlanEvent& event) {
    return (event.source == WLAN_NOTIFICATION_SOURCE_ACM &&
            event.code == wlan_notification_acm_disconnected) ||
           (event.source == WLAN_NOTIFICATION_SOURCE_MSM &&
            event.code == wlan_notification_msm_disconnected);
}

bool IsAttemptFailure(const WlanEvent& event) {
    return event.source == WLAN_NOTIFICATION_SOURCE_ACM &&
           event.code == wlan_notification_acm_connection_attempt_fail;
}

AttemptDecision Phase(ConnectionPhase phase) {
    AttemptDecision decision;
    decision.action = AttemptAction::SetPhase;
    decision.phase = phase;
    return decision;
}

} // namespace

AttemptDecision DecideAttempt(const ConnectionAttempt& attempt, const WlanEvent& event,
                              bool linked) {
    // While an attempt runs, a notification for another adapter or another
    // network is somebody else's join and must not touch this one.
    if (attempt.active && attempt.hasInterface && event.hasInterface &&
        !SameGuid(attempt.interfaceGuid, event.interfaceGuid)) {
        return {};
    }
    if (attempt.active && !event.ssid.empty() && attempt.ssid != event.ssid) {
        return {};
    }

    // The profile the form created is gone, so its join cannot finish: a
    // completion still in flight for that SSID belongs to an attempt that is
    // already over. An event without an SSID can only mean that attempt too.
    if (attempt.ignoreCompletion && IsConnectionComplete(event) &&
        (event.ssid.empty() || event.ssid == attempt.ssid)) {
        return {};
    }

    if (IsConnectionComplete(event)) {
        AttemptDecision decision;
        if (linked) {
            decision.action = AttemptAction::Connected;
            decision.phase = ConnectionPhase::Connected;
        } else if (attempt.active) {
            // Notified as complete while the query says the interface is not
            // joined: the attempt is over and it did not connect.
            decision.action = AttemptAction::Failed;
            decision.phase = ConnectionPhase::FailedOther;
        }
        return decision;
    }

    if (IsDisconnect(event)) {
        AttemptDecision decision;
        decision.action = AttemptAction::Disconnected;
        decision.phase = ConnectionPhase::Idle;
        return decision;
    }

    if (IsAttemptFailure(event)) {
        const ConnectionPhase phase = ClassifyReason(event.reason);
        AttemptDecision decision;
        decision.action = AttemptAction::Failed;
        // A failure event can never report the phase success maps to.
        decision.phase = phase == ConnectionPhase::Connected ? ConnectionPhase::FailedOther
                                                             : phase;
        return decision;
    }

    if (event.source == WLAN_NOTIFICATION_SOURCE_ACM &&
        event.code == wlan_notification_acm_connection_start) {
        return Phase(ConnectionPhase::Connecting);
    }
    if (event.source == WLAN_NOTIFICATION_SOURCE_MSM &&
        (event.code == wlan_notification_msm_associating ||
         event.code == wlan_notification_msm_authenticating)) {
        return Phase(ConnectionPhase::Authenticating);
    }

    return {};
}

std::wstring BuildProfileXml(const std::wstring& ssid, bool secure, const std::wstring& key) {
    const std::wstring name = EscapeXml(ssid);
    std::wstring xml = L"<?xml version=\"1.0\"?>\n"
                       L"<WLANProfile "
                       L"xmlns=\"http://www.microsoft.com/networking/WLAN/profile/v1\">\n";
    xml += L"<name>" + name + L"</name>\n";
    xml += L"<SSIDConfig><SSID><name>" + name + L"</name></SSID></SSIDConfig>\n";
    xml += L"<connectionType>ESS</connectionType>\n";
    // Automatic: the profile is saved, so Windows may join it again later
    // without the panel asking for the key a second time.
    xml += L"<connectionMode>auto</connectionMode>\n";
    xml += L"<MSM>\n<security>\n<authEncryption>\n";

    if (secure) {
        xml += L"<authentication>WPA2PSK</authentication>\n";
        xml += L"<encryption>AES</encryption>\n";
        xml += L"<useOneX>false</useOneX>\n";
        xml += L"</authEncryption>\n<sharedKey>\n";
        xml += L"<keyType>passPhrase</keyType>\n";
        // Not encrypted with DPAPI: WlanSetProfile accepts the key as typed.
        xml += L"<protected>false</protected>\n";
        xml += L"<keyMaterial>" + EscapeXml(key) + L"</keyMaterial>\n";
        xml += L"</sharedKey>\n";
    } else {
        xml += L"<authentication>open</authentication>\n";
        xml += L"<encryption>none</encryption>\n";
        xml += L"<useOneX>false</useOneX>\n";
        xml += L"</authEncryption>\n";
    }

    xml += L"</security>\n</MSM>\n</WLANProfile>";
    return xml;
}

} // namespace bruma::core
