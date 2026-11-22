#pragma once

namespace bruma::core {

// What the network icon should show. Kept pure so it can be unit tested
// without touching WLAN, COM or the shell.
enum class LinkState {
    Disconnected,
    Ethernet,
    Wifi,
    NoInternet,
};

struct LinkSnapshot {
    bool wifiConnected = false;
    bool ethernetConnected = false;
    bool internet = false;
};

// A link that exists but cannot reach the internet is not the same thing as
// no link at all: the first still deserves a "connected" icon with a problem
// marker, the second reads as offline.
LinkState ClassifyLink(const LinkSnapshot& snapshot);

} // namespace bruma::core
