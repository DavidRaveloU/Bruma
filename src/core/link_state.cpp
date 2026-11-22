#include "core/link_state.h"

namespace bruma::core {

LinkState ClassifyLink(const LinkSnapshot& snapshot) {
    if (snapshot.wifiConnected) {
        return snapshot.internet ? LinkState::Wifi : LinkState::NoInternet;
    }

    // Internet reachability implies a link exists even when the adapter probe
    // could not identify the medium; wired is the only remaining realistic case
    // once Wi-Fi is known to be down.
    if (snapshot.ethernetConnected || snapshot.internet) {
        return snapshot.internet ? LinkState::Ethernet : LinkState::NoInternet;
    }

    return LinkState::Disconnected;
}

} // namespace bruma::core
