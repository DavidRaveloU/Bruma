#pragma once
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

// Short English label for the status strip; empty for Idle.
const wchar_t* PhaseLabel(ConnectionPhase phase);

} // namespace bruma::core
