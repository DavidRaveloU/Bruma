#pragma once
#include <guiddef.h>

#include <string>

namespace bruma::core {

// What a connection attempt is doing right now, as reported by the WLAN
// service. Idle means no attempt and no live connection the panel started.
enum class ConnectionPhase {
    Idle,
    Connecting,
    Authenticating,
    Connected,
    FailedAuth,
    FailedNotFound,
    FailedOther,
};

struct ConnectionStatus {
    ConnectionPhase phase = ConnectionPhase::Idle;
    std::wstring ssid;
    // Optional extra text for the strip. The panel currently renders only the
    // phase label and the SSID, so this stays empty unless a caller fills it.
    std::wstring detail;
};

// Maps a WLAN_REASON_CODE_* failure onto the phase the panel shows. Success
// maps to Connected; security/authentication failures map to FailedAuth;
// missing networks and failed associations map to FailedNotFound; anything
// else is FailedOther.
ConnectionPhase ClassifyReason(unsigned long reasonCode);

// True for FailedAuth, FailedNotFound and FailedOther: the phases a failed
// attempt ends in. Idle and the in-progress phases are not failures.
bool IsFailurePhase(ConnectionPhase phase);

// Short English label for the status strip; empty for Idle.
const wchar_t* PhaseLabel(ConnectionPhase phase);

// The connection attempt the panel is driving. Matching a notification against
// it is what keeps a join for another network, or a completion still in flight
// after the form's profile was deleted, from reporting this attempt's result.
struct ConnectionAttempt {
    bool active = false;
    // True while the profile the password form created for this attempt exists.
    bool createdProfile = false;
    // That profile was deleted, so the attempt is over: a later completion for
    // `ssid` belongs to it and is ignored until the next attempt.
    bool ignoreCompletion = false;
    std::wstring ssid;
    GUID interfaceGuid{};
    bool hasInterface = false;
};

// Starts watching one attempt. Whatever the previous attempt left behind (a
// blocked completion, the created profile) is cleared. Profiles are per
// adapter, so the interface the connection was started on is part of it.
ConnectionAttempt StartAttempt(const std::wstring& ssid, const GUID& interfaceGuid,
                               bool createdProfile);

// One WLAN notification, reduced to the fields the decision needs. The SDK
// reuses its own event memory, so only copies of these fields are kept.
struct WlanEvent {
    unsigned long source = 0;
    unsigned long code = 0;
    unsigned long reason = 0;
    std::wstring ssid;
    GUID interfaceGuid{};
    bool hasInterface = false;
};

// What the caller does with one notification.
enum class AttemptAction {
    Ignore,       // another interface, another SSID, or a dead attempt
    SetPhase,     // show `phase` and keep waiting
    Connected,    // the attempt finished and the link query confirmed it
    Failed,       // the attempt is over and failed; `phase` says why
    Disconnected, // the link went away; a shown failure stays
};

struct AttemptDecision {
    AttemptAction action = AttemptAction::Ignore;
    ConnectionPhase phase = ConnectionPhase::Idle;
};

// True for the two codes that mean a join finished: ACM connection_complete and
// the MSM connected that reports the same moment. No other code is success.
bool IsConnectionComplete(const WlanEvent& event);

// What one notification means for `attempt`. While an attempt is active,
// events for another interface or another SSID are ignored. A completion only
// becomes Connected when `linked` says the query found the event's SSID joined
// on that interface; otherwise an active attempt fails rather than reporting a
// connection nobody has. With no attempt active a completion still moves the
// strip when the query agrees, so a join Windows started on its own is shown.
AttemptDecision DecideAttempt(const ConnectionAttempt& attempt, const WlanEvent& event,
                              bool linked);

// WLAN profile document for a network the user just typed a key for. The SSID
// and the key are XML-escaped, so a password may contain & < > " ' safely.
// Open networks ignore `key` and get no sharedKey section at all.
std::wstring BuildProfileXml(const std::wstring& ssid, bool secure, const std::wstring& key);

} // namespace bruma::core
