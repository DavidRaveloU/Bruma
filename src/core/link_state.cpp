#include "core/link_state.h"

namespace bruma::core {

LinkState ClassifyLink(const LinkSnapshot& snapshot) {
    // Wired is asked first: when both links are up the machine routes over the
    // cable, so the icon must show Ethernet instead of the Wi-Fi radio that
    // happens to be joined as well.
    if (snapshot.ethernetConnected) {
        return snapshot.internet ? LinkState::Ethernet : LinkState::NoInternet;
    }

    if (snapshot.wifiConnected) {
        return snapshot.internet ? LinkState::Wifi : LinkState::NoInternet;
    }

    // Internet reachability implies a link exists even when the adapter probe
    // could not identify the medium; wired is the only remaining realistic case
    // once the Wi-Fi probe is down too.
    if (snapshot.internet) return LinkState::Ethernet;

    return LinkState::Disconnected;
}

} // namespace bruma::core
