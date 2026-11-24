#include "check.h"

#include <windows.h>

#include <wlanapi.h>

#include <string>

#include "core/wifi_connection.h"

using bruma::core::AttemptAction;
using bruma::core::AttemptDecision;
using bruma::core::BuildProfileXml;
using bruma::core::ClassifyReason;
using bruma::core::ConnectionAttempt;
using bruma::core::ConnectionPhase;
using bruma::core::DecideAttempt;
using bruma::core::IsConnectionComplete;
using bruma::core::IsFailurePhase;
using bruma::core::PhaseLabel;
using bruma::core::StartAttempt;
using bruma::core::WlanEvent;

namespace {

bool Has(const std::wstring& text, const std::wstring& part) {
    return text.find(part) != std::wstring::npos;
}

GUID Guid(unsigned long id) {
    GUID guid{};
    guid.Data1 = id;
    return guid;
}

ConnectionAttempt ActiveAttempt(const std::wstring& ssid) {
    return StartAttempt(ssid, Guid(1), false);
}

WlanEvent Acm(unsigned long code, std::wstring ssid, unsigned long reason = 0) {
    WlanEvent event;
    event.source = WLAN_NOTIFICATION_SOURCE_ACM;
    event.code = code;
    event.ssid = ssid;
    event.reason = reason;
    event.interfaceGuid = Guid(1);
    event.hasInterface = true;
    return event;
}

WlanEvent Msm(unsigned long code, std::wstring ssid) {
    WlanEvent event;
    event.source = WLAN_NOTIFICATION_SOURCE_MSM;
    event.code = code;
    event.ssid = ssid;
    event.interfaceGuid = Guid(1);
    event.hasInterface = true;
    return event;
}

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

void SecureProfileIsWpa2Psk() {
    // What Windows needs to join a WPA2 network with a typed passphrase: the
    // SSID in both places, PSK/AES, an unprotected passphrase key.
    const std::wstring xml = BuildProfileXml(L"HomeNet", true, L"correct horse battery");
    CHECK(Has(xml, L"<?xml version=\"1.0\"?>"));
    CHECK(Has(xml, L"<WLANProfile "
                   L"xmlns=\"http://www.microsoft.com/networking/WLAN/profile/v1\">"));
    CHECK(Has(xml, L"<name>HomeNet</name>"));
    CHECK(Has(xml, L"<SSID><name>HomeNet</name></SSID>"));
    CHECK(Has(xml, L"<connectionType>ESS</connectionType>"));
    CHECK(Has(xml, L"<authentication>WPA2PSK</authentication>"));
    CHECK(Has(xml, L"<encryption>AES</encryption>"));
    CHECK(Has(xml, L"<keyType>passPhrase</keyType>"));
    CHECK(Has(xml, L"<protected>false</protected>"));
    CHECK(Has(xml, L"<keyMaterial>correct horse battery</keyMaterial>"));
    CHECK(!Has(xml, L"<authentication>open</authentication>"));
    CHECK(Has(xml, L"</WLANProfile>"));
}

void OpenProfileHasNoKey() {
    // An open network is joined without a key, so neither the key nor a
    // sharedKey section may appear: WLAN rejects a key on an open profile.
    const std::wstring xml = BuildProfileXml(L"Cafe", false, L"ignored-secret");
    CHECK(Has(xml, L"<name>Cafe</name>"));
    CHECK(Has(xml, L"<authentication>open</authentication>"));
    CHECK(Has(xml, L"<encryption>none</encryption>"));
    CHECK(!Has(xml, L"sharedKey"));
    CHECK(!Has(xml, L"keyMaterial"));
    CHECK(!Has(xml, L"ignored-secret"));
    CHECK(!Has(xml, L"WPA2PSK"));
}

void ProfileXmlEscapesMetacharacters() {
    // A password is user input: the five XML metacharacters must survive as
    // text, not break the document or inject elements.
    const std::wstring xml =
        BuildProfileXml(L"Tom & Jerry <5G> \"x\"", true, L"pa&ss<w>o\"rd'1");
    CHECK(Has(xml, L"Tom &amp; Jerry &lt;5G&gt; &quot;x&quot;"));
    CHECK(Has(xml, L"<keyMaterial>pa&amp;ss&lt;w&gt;o&quot;rd&apos;1</keyMaterial>"));
    CHECK(!Has(xml, L"Tom & Jerry"));
    CHECK(!Has(xml, L"<5G>"));
}

void ProfileXmlLeavesOrdinaryTextAlone() {
    // Escaping is not blanket quoting: plain ASCII, spaces and non-ASCII UTF-16
    // reach WLAN unchanged.
    const std::wstring xml = BuildProfileXml(L"Casa de Pe\u00f1a", true, L"clave segura 01");
    CHECK(Has(xml, L"<name>Casa de Pe\u00f1a</name>"));
    CHECK(Has(xml, L"<keyMaterial>clave segura 01</keyMaterial>"));
    CHECK(!Has(xml, L"&amp;"));
}

void CompletionBelongsToTheAttempt() {
    // Only a completion for the attempt's own SSID, confirmed by the link
    // query, may report Connected.
    const ConnectionAttempt attempt = ActiveAttempt(L"Home");
    const AttemptDecision joined =
        DecideAttempt(attempt, Acm(wlan_notification_acm_connection_complete, L"Home"), true);
    CHECK(joined.action == AttemptAction::Connected);
    CHECK(joined.phase == ConnectionPhase::Connected);

    // Somebody else's network finishing is not this attempt.
    CHECK(DecideAttempt(attempt,
                        Acm(wlan_notification_acm_connection_complete, L"Neighbour"), true)
              .action == AttemptAction::Ignore);

    // A notification may arrive without an SSID; then it can only mean the
    // attempt in progress.
    CHECK(DecideAttempt(attempt, Acm(wlan_notification_acm_connection_complete, L""), true)
              .action == AttemptAction::Connected);

    // Notified as complete but the interface is not joined: never Connected.
    const AttemptDecision refused =
        DecideAttempt(attempt, Acm(wlan_notification_acm_connection_complete, L"Home"), false);
    CHECK(refused.action == AttemptAction::Failed);
    CHECK(refused.phase == ConnectionPhase::FailedOther);

    // The MSM equivalent of the same moment counts too.
    CHECK(DecideAttempt(attempt, Msm(wlan_notification_msm_connected, L"Home"), true).action ==
          AttemptAction::Connected);
}

void OnlyTwoCodesCompleteAConnection() {
    // Progress and failure codes are never mistaken for a join.
    CHECK(IsConnectionComplete(Acm(wlan_notification_acm_connection_complete, L"Home")));
    CHECK(IsConnectionComplete(Msm(wlan_notification_msm_connected, L"Home")));
    CHECK(!IsConnectionComplete(Acm(wlan_notification_acm_connection_start, L"Home")));
    CHECK(!IsConnectionComplete(Acm(wlan_notification_acm_connection_attempt_fail, L"Home")));
    CHECK(!IsConnectionComplete(Acm(wlan_notification_acm_disconnected, L"Home")));
    CHECK(!IsConnectionComplete(Msm(wlan_notification_msm_authenticating, L"Home")));
}

void CompletionIgnoresOtherInterfaces() {
    // Profiles and connections are per adapter: the same SSID on another
    // adapter is a different attempt.
    const ConnectionAttempt attempt = ActiveAttempt(L"Home");
    WlanEvent other = Acm(wlan_notification_acm_connection_complete, L"Home");
    other.interfaceGuid = Guid(2);
    CHECK(DecideAttempt(attempt, other, true).action == AttemptAction::Ignore);
}

void LateCompletionAfterCleanupIsIgnored() {
    // The form created a profile, it was deleted, and the attempt is over. A
    // completion still in flight for that SSID belongs to it.
    ConnectionAttempt dead;
    dead.ssid = L"Home";
    dead.ignoreCompletion = true;
    CHECK(DecideAttempt(dead, Acm(wlan_notification_acm_connection_complete, L"Home"), true)
              .action == AttemptAction::Ignore);
    CHECK(DecideAttempt(dead, Msm(wlan_notification_msm_connected, L"Home"), true).action ==
          AttemptAction::Ignore);

    // Another network is not the dead attempt.
    CHECK(DecideAttempt(dead, Acm(wlan_notification_acm_connection_complete, L"Cafe"), true)
              .action == AttemptAction::Connected);
}

void NewAttemptClearsTheOldBlock() {
    // The next submit starts a clean attempt: the deleted profile's SSID can
    // complete again, because the new profile is the one being joined.
    ConnectionAttempt dead;
    dead.ssid = L"Home";
    dead.ignoreCompletion = true;
    CHECK(DecideAttempt(dead, Acm(wlan_notification_acm_connection_complete, L"Home"), true)
              .action == AttemptAction::Ignore);

    const ConnectionAttempt attempt = ActiveAttempt(L"Home");
    CHECK(attempt.active);
    CHECK(!attempt.ignoreCompletion);
    CHECK(DecideAttempt(attempt, Acm(wlan_notification_acm_connection_complete, L"Home"), true)
              .action == AttemptAction::Connected);

    // A form attempt is tracked as the owner of its profile.
    const ConnectionAttempt created = StartAttempt(L"Home", Guid(1), true);
    CHECK(created.createdProfile);
}

void FailuresEndTheAttempt() {
    const ConnectionAttempt attempt = ActiveAttempt(L"Home");

    const AttemptDecision wrongPassword = DecideAttempt(
        attempt, Acm(wlan_notification_acm_connection_attempt_fail, L"Home",
                     WLAN_REASON_CODE_SECURITY_FAILURE),
        false);
    CHECK(wrongPassword.action == AttemptAction::Failed);
    CHECK(wrongPassword.phase == ConnectionPhase::FailedAuth);

    // A failure event carrying the success reason still cannot claim Connected.
    const AttemptDecision odd =
        DecideAttempt(attempt,
                      Acm(wlan_notification_acm_connection_attempt_fail, L"Home",
                          WLAN_REASON_CODE_SUCCESS),
                      false);
    CHECK(odd.action == AttemptAction::Failed);
    CHECK(odd.phase != ConnectionPhase::Connected);

    // Another SSID's failure is ignored while this attempt runs.
    CHECK(DecideAttempt(attempt,
                        Acm(wlan_notification_acm_connection_attempt_fail, L"Neighbour",
                            WLAN_REASON_CODE_SECURITY_FAILURE),
                        false)
              .action == AttemptAction::Ignore);
}

void ProgressFollowsTheAttempt() {
    const ConnectionAttempt attempt = ActiveAttempt(L"Home");

    const AttemptDecision start = DecideAttempt(
        attempt, Acm(wlan_notification_acm_connection_start, L"Home"), false);
    CHECK(start.action == AttemptAction::SetPhase);
    CHECK(start.phase == ConnectionPhase::Connecting);

    const AttemptDecision auth =
        DecideAttempt(attempt, Msm(wlan_notification_msm_authenticating, L"Home"), false);
    CHECK(auth.action == AttemptAction::SetPhase);
    CHECK(auth.phase == ConnectionPhase::Authenticating);

    CHECK(DecideAttempt(attempt, Msm(wlan_notification_msm_associating, L"Home"), false).phase ==
          ConnectionPhase::Authenticating);

    // Another network starting is not this attempt.
    CHECK(DecideAttempt(attempt, Acm(wlan_notification_acm_connection_start, L"Neighbour"), false)
              .action == AttemptAction::Ignore);
}

void DisconnectStillReportsIdle() {
    const ConnectionAttempt none;
    const AttemptDecision gone =
        DecideAttempt(none, Acm(wlan_notification_acm_disconnected, L"Home"), false);
    CHECK(gone.action == AttemptAction::Disconnected);
    CHECK(gone.phase == ConnectionPhase::Idle);

    // Another adapter going down is not this attempt's result.
    const ConnectionAttempt attempt = ActiveAttempt(L"Home");
    WlanEvent other = Acm(wlan_notification_acm_disconnected, L"Home");
    other.interfaceGuid = Guid(2);
    CHECK(DecideAttempt(attempt, other, false).action == AttemptAction::Ignore);
}

void JoinsThePanelDidNotStartStillShow() {
    // Windows may join a saved profile on its own; the strip followed those
    // before and still does, as long as the query agrees.
    const ConnectionAttempt none;
    CHECK(DecideAttempt(none, Acm(wlan_notification_acm_connection_complete, L"Home"), true)
              .action == AttemptAction::Connected);
    CHECK(DecideAttempt(none, Acm(wlan_notification_acm_connection_complete, L"Home"), false)
              .action == AttemptAction::Ignore);
}

void FailurePhasesAreExplicit() {
    CHECK(IsFailurePhase(ConnectionPhase::FailedAuth));
    CHECK(IsFailurePhase(ConnectionPhase::FailedNotFound));
    CHECK(IsFailurePhase(ConnectionPhase::FailedOther));
    CHECK(!IsFailurePhase(ConnectionPhase::Idle));
    CHECK(!IsFailurePhase(ConnectionPhase::Connecting));
    CHECK(!IsFailurePhase(ConnectionPhase::Authenticating));
    CHECK(!IsFailurePhase(ConnectionPhase::Connected));
}

} // namespace

void RunWifiConnectionTests() {
    SuccessIsConnected();
    SecurityFailuresAskForAPassword();
    MissingNetworksAreNotFound();
    EverythingElseIsOther();
    LabelsReadAsEnglish();
    IdleHasNoLabel();
    SecureProfileIsWpa2Psk();
    OpenProfileHasNoKey();
    ProfileXmlEscapesMetacharacters();
    ProfileXmlLeavesOrdinaryTextAlone();
    CompletionBelongsToTheAttempt();
    OnlyTwoCodesCompleteAConnection();
    CompletionIgnoresOtherInterfaces();
    LateCompletionAfterCleanupIsIgnored();
    NewAttemptClearsTheOldBlock();
    FailuresEndTheAttempt();
    ProgressFollowsTheAttempt();
    DisconnectStillReportsIdle();
    JoinsThePanelDidNotStartStillShow();
    FailurePhasesAreExplicit();
}
