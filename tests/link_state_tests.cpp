#include "check.h"

#include "core/link_state.h"

using bruma::core::ClassifyLink;
using bruma::core::LinkSnapshot;
using bruma::core::LinkState;

namespace {

void States() {
    CHECK(ClassifyLink(LinkSnapshot{}) == LinkState::Disconnected);

    // Internet reachability implies a link exists even if the adapter probe
    // could not name the medium; Wi-Fi is known to be down, so it reads wired.
    CHECK(ClassifyLink(LinkSnapshot{false, false, true}) == LinkState::Ethernet);

    CHECK(ClassifyLink(LinkSnapshot{true, false, true}) == LinkState::Wifi);
    CHECK(ClassifyLink(LinkSnapshot{false, true, true}) == LinkState::Ethernet);

    CHECK(ClassifyLink(LinkSnapshot{true, false, false}) == LinkState::NoInternet);
    CHECK(ClassifyLink(LinkSnapshot{false, true, false}) == LinkState::NoInternet);

    // Both up: Ethernet wins, because that is the link the machine routes over.
    CHECK(ClassifyLink(LinkSnapshot{true, true, true}) == LinkState::Ethernet);
    CHECK(ClassifyLink(LinkSnapshot{true, true, false}) == LinkState::NoInternet);
}

} // namespace

void RunLinkStateTests() { States(); }
