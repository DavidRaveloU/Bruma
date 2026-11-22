#include "core/wifi_connection.h"

#include <windows.h>

#include <wlanapi.h>

namespace bruma::core {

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

const wchar_t* PhaseLabel(ConnectionPhase phase) {
    switch (phase) {
    case ConnectionPhase::Connecting:
        return L"Connecting\u2026";
    case ConnectionPhase::Authenticating:
        return L"Authenticating\u2026";
    case ConnectionPhase::Connected:
        return L"Connected";
    case ConnectionPhase::FailedAuth:
        return L"Incorrect password";
    case ConnectionPhase::FailedNotFound:
        return L"Network not available";
    case ConnectionPhase::FailedOther:
        return L"Couldn't connect";
    case ConnectionPhase::Idle:
        break;
    }
    return L"";
}

} // namespace bruma::core
