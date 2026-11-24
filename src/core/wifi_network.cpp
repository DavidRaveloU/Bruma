#include "core/wifi_network.h"

#include <algorithm>

#include "core/ordinal.h"

namespace bruma::core {

namespace {

bool Before(const WifiNetwork& a, const WifiNetwork& b) {
    if (a.connected != b.connected) return a.connected;
    if (a.signalQuality != b.signalQuality) return a.signalQuality > b.signalQuality;
    return CompareOrdinal(a.ssid, b.ssid) < 0;
}

} // namespace

void OrderNetworks(std::vector<WifiNetwork>& networks) {
    std::stable_sort(networks.begin(), networks.end(), Before);
}

} // namespace bruma::core
