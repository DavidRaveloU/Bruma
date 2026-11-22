#include "core/wifi_network.h"

#include <windows.h>

#include <algorithm>

namespace bruma::core {

namespace {

// Ordinal, case-insensitive: Windows' own list does not reorder "Cafe" and
// "cafe" between scans. Names that only differ in case still need a total
// order, so the case-sensitive compare settles them.
int CompareSsid(const std::wstring& a, const std::wstring& b) {
    const int sizeA = static_cast<int>(a.size());
    const int sizeB = static_cast<int>(b.size());

    const int folded = CompareStringOrdinal(a.data(), sizeA, b.data(), sizeB, TRUE);
    if (folded != CSTR_EQUAL) return folded;
    return CompareStringOrdinal(a.data(), sizeA, b.data(), sizeB, FALSE);
}

bool Before(const WifiNetwork& a, const WifiNetwork& b) {
    if (a.connected != b.connected) return a.connected;
    if (a.signalQuality != b.signalQuality) return a.signalQuality > b.signalQuality;
    return CompareSsid(a.ssid, b.ssid) == CSTR_LESS_THAN;
}

} // namespace

void OrderNetworks(std::vector<WifiNetwork>& networks) {
    std::stable_sort(networks.begin(), networks.end(), Before);
}

} // namespace bruma::core
