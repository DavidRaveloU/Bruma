#pragma once
#include <string>
#include <vector>

namespace bruma::core {

// One visible Wi-Fi network, one entry per SSID. Signal is the WLAN percentage
// (0..100), not RSSI.
struct WifiNetwork {
    std::wstring ssid;
    int signalQuality = 0;
    bool secure = false;
    bool connected = false;
    bool hasProfile = false;
};

// Windows' list order: the connected network first, then descending signal, and
// ties broken by SSID (ordinal, case-insensitive) so the order survives a
// refresh without flickering.
void OrderNetworks(std::vector<WifiNetwork>& networks);

} // namespace bruma::core
