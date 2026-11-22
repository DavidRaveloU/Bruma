#include "check.h"

#include <string>
#include <vector>

#include "core/wifi_network.h"

using bruma::core::OrderNetworks;
using bruma::core::WifiNetwork;

namespace {

WifiNetwork Make(const wchar_t* ssid, int quality, bool connected = false) {
    WifiNetwork network;
    network.ssid = ssid;
    network.signalQuality = quality;
    network.connected = connected;
    return network;
}

std::vector<std::wstring> Ssids(const std::vector<WifiNetwork>& networks) {
    std::vector<std::wstring> order;
    order.reserve(networks.size());
    for (const WifiNetwork& network : networks) order.push_back(network.ssid);
    return order;
}

void ConnectedFirst() {
    // The connected network leads even when every other one is stronger.
    std::vector<WifiNetwork> networks{
        Make(L"strong", 95),
        Make(L"connected", 12, true),
        Make(L"medium", 60),
    };
    OrderNetworks(networks);

    const std::vector<std::wstring> order = Ssids(networks);
    CHECK(order.size() == 3);
    CHECK(order[0] == L"connected");
    CHECK(order[1] == L"strong");
    CHECK(order[2] == L"medium");

    // Sorting must not rewrite what the row shows.
    CHECK(networks[0].connected);
    CHECK(networks[0].signalQuality == 12);
}

void SignalDescending() {
    std::vector<WifiNetwork> networks{
        Make(L"low", 5),
        Make(L"top", 99),
        Make(L"mid", 48),
        Make(L"bottom", 0),
    };
    OrderNetworks(networks);

    const std::vector<std::wstring> order = Ssids(networks);
    CHECK(order[0] == L"top");
    CHECK(order[1] == L"mid");
    CHECK(order[2] == L"low");
    CHECK(order[3] == L"bottom");
}

void TieBreakBySsid() {
    // Equal signal: ordinal, case-insensitive ascending, so "Bravo" and "alpha"
    // do not swap places between refreshes.
    std::vector<WifiNetwork> networks{
        Make(L"delta", 50),
        Make(L"Bravo", 50),
        Make(L"alpha", 50),
    };
    OrderNetworks(networks);

    const std::vector<std::wstring> order = Ssids(networks);
    CHECK(order[0] == L"alpha");
    CHECK(order[1] == L"Bravo");
    CHECK(order[2] == L"delta");
}

void CaseOnlyTiesAreStable() {
    // Names that differ only in case fold to the same place; the order still has
    // to be a total one, identical no matter how the driver listed them.
    std::vector<WifiNetwork> first{Make(L"beta", 40), Make(L"Beta", 40)};
    std::vector<WifiNetwork> second{Make(L"Beta", 40), Make(L"beta", 40)};

    OrderNetworks(first);
    OrderNetworks(second);
    CHECK(Ssids(first) == Ssids(second));
}

void OrderIsIdempotent() {
    std::vector<WifiNetwork> networks{
        Make(L"a", 10), Make(L"connected", 3, true), Make(L"B", 10), Make(L"c", 90),
    };
    OrderNetworks(networks);
    const std::vector<std::wstring> once = Ssids(networks);

    OrderNetworks(networks);
    CHECK(Ssids(networks) == once);
}

void EmptyAndSingle() {
    std::vector<WifiNetwork> empty;
    OrderNetworks(empty);
    CHECK(empty.empty());

    std::vector<WifiNetwork> single{Make(L"only", 70)};
    OrderNetworks(single);
    CHECK(single.size() == 1);
    CHECK(single[0].ssid == L"only");
    CHECK(single[0].signalQuality == 70);

    // One connected network with nothing to compare against stays put.
    std::vector<WifiNetwork> connectedOnly{Make(L"home", 8, true)};
    OrderNetworks(connectedOnly);
    CHECK(connectedOnly.size() == 1);
    CHECK(connectedOnly[0].ssid == L"home");
}

} // namespace

void RunWifiOrderTests() {
    ConnectedFirst();
    SignalDescending();
    TieBreakBySsid();
    CaseOnlyTiesAreStable();
    OrderIsIdempotent();
    EmptyAndSingle();
}
