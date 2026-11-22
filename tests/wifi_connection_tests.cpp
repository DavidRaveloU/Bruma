#include "check.h"

#include <windows.h>

#include <wlanapi.h>

#include <string>

#include "core/wifi_connection.h"

using bruma::core::ClassifyReason;
using bruma::core::ConnectionPhase;
using bruma::core::PhaseLabel;

namespace {

void SuccessIsConnected() {
    // A connection that ends well reports the success reason code.
    CHECK(ClassifyReason(WLAN_REASON_CODE_SUCCESS) == ConnectionPhase::Connected);
}

void SecurityFailuresAskForAPassword() {
    // Security and authentication failures: the saved key does not match.
    CHECK(ClassifyReason(WLAN_REASON_CODE_SECURITY_FAILURE) == ConnectionPhase::FailedAuth);
    CHECK(ClassifyReason(WLAN_REASON_CODE_SECURITY_TIMEOUT) == ConnectionPhase::FailedAuth);
    CHECK(ClassifyReason(WLAN_REASON_CODE_START_SECURITY_FAILURE) ==
          ConnectionPhase::FailedAuth);
    CHECK(ClassifyReason(WLAN_REASON_CODE_PRE_SECURITY_FAILURE) == ConnectionPhase::FailedAuth);
    CHECK(ClassifyReason(WLAN_REASON_CODE_ROAMING_SECURITY_FAILURE) ==
          ConnectionPhase::FailedAuth);
    CHECK(ClassifyReason(WLAN_REASON_CODE_ADHOC_SECURITY_FAILURE) == ConnectionPhase::FailedAuth);
    CHECK(ClassifyReason(WLAN_REASON_CODE_KEY_MISMATCH) == ConnectionPhase::FailedAuth);
    CHECK(ClassifyReason(WLAN_REASON_CODE_TOO_MANY_SECURITY_ATTEMPTS) ==
          ConnectionPhase::FailedAuth);
    CHECK(ClassifyReason(WLAN_REASON_CODE_MSMSEC_PSK_MISMATCH_SUSPECTED) ==
          ConnectionPhase::FailedAuth);
    CHECK(ClassifyReason(WLAN_REASON_CODE_MSMSEC_AUTH_START_TIMEOUT) ==
          ConnectionPhase::FailedAuth);
    CHECK(ClassifyReason(WLAN_REASON_CODE_MSMSEC_KEY_SUCCESS_TIMEOUT) ==
          ConnectionPhase::FailedAuth);
}

void MissingNetworksAreNotFound() {
    // The network is out of range or the association never completed.
    CHECK(ClassifyReason(WLAN_REASON_CODE_NETWORK_NOT_AVAILABLE) ==
          ConnectionPhase::FailedNotFound);
    CHECK(ClassifyReason(WLAN_REASON_CODE_NOT_VISIBLE) == ConnectionPhase::FailedNotFound);
    CHECK(ClassifyReason(WLAN_REASON_CODE_ASSOCIATION_TIMEOUT) == ConnectionPhase::FailedNotFound);
    CHECK(ClassifyReason(WLAN_REASON_CODE_NO_VISIBLE_AP) == ConnectionPhase::FailedNotFound);
}

void EverythingElseIsOther() {
    // Known codes that are neither security nor reachability failures, and a
    // code Windows has no name for.
    CHECK(ClassifyReason(WLAN_REASON_CODE_UNKNOWN) == ConnectionPhase::FailedOther);
    CHECK(ClassifyReason(WLAN_REASON_CODE_ASSOCIATION_FAILURE) == ConnectionPhase::FailedOther);
    CHECK(ClassifyReason(WLAN_REASON_CODE_USER_CANCELLED) == ConnectionPhase::FailedOther);
    CHECK(ClassifyReason(WLAN_REASON_CODE_SCAN_CALL_FAIL) == ConnectionPhase::FailedOther);
    CHECK(ClassifyReason(0xDEADBEEFul) == ConnectionPhase::FailedOther);
}

void LabelsReadAsEnglish() {
    CHECK(std::wstring(PhaseLabel(ConnectionPhase::Connecting)) == L"Connecting\u2026");
    CHECK(std::wstring(PhaseLabel(ConnectionPhase::Authenticating)) == L"Authenticating\u2026");
    CHECK(std::wstring(PhaseLabel(ConnectionPhase::Connected)) == L"Connected");
    CHECK(std::wstring(PhaseLabel(ConnectionPhase::FailedAuth)) == L"Incorrect password");
    CHECK(std::wstring(PhaseLabel(ConnectionPhase::FailedNotFound)) == L"Network not available");
    CHECK(std::wstring(PhaseLabel(ConnectionPhase::FailedOther)) == L"Couldn't connect");
}

void IdleHasNoLabel() {
    // The strip is not painted while idle, so there is nothing to show.
    CHECK(std::wstring(PhaseLabel(ConnectionPhase::Idle)).empty());
}

} // namespace

void RunWifiConnectionTests() {
    SuccessIsConnected();
    SecurityFailuresAskForAPassword();
    MissingNetworksAreNotFound();
    EverythingElseIsOther();
    LabelsReadAsEnglish();
    IdleHasNoLabel();
}
