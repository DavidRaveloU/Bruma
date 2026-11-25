#include "check.h"

#include <vector>

#include "core/bluetooth_refresh.h"

using bruma::core::kPollsBetweenRescans;
using bruma::core::kSettlePolls;
using bruma::core::ListRefresh;

// --- ListRefresh: when the paired list is re-read ---------------------------
//
// The report this suite exists for: with a controller paired, switching the
// radio off and on again connects the controller at once, but the row takes
// seconds to come back. Measured with tools/bt_probe: SetAdapterOn(true) marked
// the list dirty, the next poll read an empty list (Windows had not enumerated
// the pairings yet) and that read consumed the only reason to read again, so the
// row returned with the periodic rescan — 12.7 s after the switch, on the bar's
// 250 ms timer. A radio that just came back is the one case where a single read
// at once is wrong, and the policy has to keep reading until it settles.

namespace {

void AnEventIsReadAtOnce() {
    // A watcher report or a finished pairing/removal is news about the list.
    ListRefresh refresh;
    CHECK(refresh.Due(true));
    CHECK(refresh.Due(true));

    // And an event after a quiet stretch still reads, whatever the cadence was.
    for (unsigned poll = 0; poll < kPollsBetweenRescans; ++poll) (void)refresh.Due(false);
    CHECK(refresh.Due(true));
}

void WithNoNewsTheListIsReadOnTheBackstopCadence() {
    // A watcher that stopped (the radio cycle stops it) or a change it missed
    // must not freeze the rows: the backstop re-reads on its own.
    ListRefresh refresh;
    std::vector<unsigned> readsAt;
    for (unsigned poll = 1; poll <= kPollsBetweenRescans * 2; ++poll) {
        if (refresh.Due(false)) readsAt.push_back(poll);
    }

    CHECK(readsAt.size() == 2);
    CHECK(readsAt.size() == 2 && readsAt[0] == kPollsBetweenRescans);
    CHECK(readsAt.size() == 2 && readsAt[1] == kPollsBetweenRescans * 2);
}

void ARadioThatJustCameBackIsReadEveryPoll() {
    // The regression itself: the read right after the switch finds nothing, and
    // the *next* poll reads again instead of waiting for the backstop.
    ListRefresh refresh;
    refresh.RadioTurnedOn();
    CHECK(refresh.Due(false));  // the read that answers with nothing
    CHECK(refresh.Due(false));  // one bar tick later: the row is here

    // The whole window reads, not only its first poll.
    unsigned reads = 2;
    for (unsigned poll = 2; poll < kSettlePolls; ++poll) {
        if (refresh.Due(false)) ++reads;
    }
    CHECK(reads == kSettlePolls);
}

void TheSettleWindowIsBounded() {
    // A machine with nothing paired must not enumerate Windows forever: once the
    // window closes, the cadence is the backstop again.
    ListRefresh refresh;
    refresh.RadioTurnedOn();
    for (unsigned poll = 0; poll < kSettlePolls; ++poll) (void)refresh.Due(false);

    unsigned reads = 0;
    for (unsigned poll = 0; poll < kPollsBetweenRescans - 1; ++poll) {
        if (refresh.Due(false)) ++reads;
    }
    CHECK(reads == 0);

    // ... and the backstop still lands, so the window ending is not a silence.
    CHECK(refresh.Due(false));
}

void ASecondRadioCycleSettlesAgain() {
    ListRefresh refresh;
    refresh.RadioTurnedOn();
    for (unsigned poll = 0; poll < kSettlePolls + 5; ++poll) (void)refresh.Due(false);

    // Off and on again: the settle window is the switch's, not the first one's.
    refresh.RadioTurnedOn();
    CHECK(refresh.Due(false));
    CHECK(refresh.Due(false));

    unsigned reads = 0;
    for (unsigned poll = 0; poll < kSettlePolls - 2; ++poll) {
        if (refresh.Due(false)) ++reads;
    }
    CHECK(reads == kSettlePolls - 2);
}

void AnEventDuringTheSettleReadsAndDoesNotExtendIt() {
    // A watcher report while the radio settles is a read on top of the window,
    // and the window is a duration, not a number of reads: a busy device cannot
    // stretch it and keep the panel enumerating indefinitely.
    ListRefresh refresh;
    refresh.RadioTurnedOn();
    CHECK(refresh.Due(true));

    unsigned reads = 0;
    for (unsigned poll = 0; poll < kSettlePolls; ++poll) {
        if (refresh.Due(false)) ++reads;
    }
    CHECK(reads == kSettlePolls);

    unsigned after = 0;
    for (unsigned poll = 0; poll < kPollsBetweenRescans - 1; ++poll) {
        if (refresh.Due(false)) ++after;
    }
    CHECK(after == 0);
}

void AWindowShorterThanTheBackstopIsSensible() {
    // The policy is only useful if the settle window is much shorter than the
    // backstop: a window that matched it would just be the old behaviour.
    CHECK(kSettlePolls > 0);
    CHECK(kSettlePolls < kPollsBetweenRescans);
}

} // namespace

void RunBluetoothRefreshTests() {
    AnEventIsReadAtOnce();
    WithNoNewsTheListIsReadOnTheBackstopCadence();
    ARadioThatJustCameBackIsReadEveryPoll();
    TheSettleWindowIsBounded();
    ASecondRadioCycleSettlesAgain();
    AnEventDuringTheSettleReadsAndDoesNotExtendIt();
    AWindowShorterThanTheBackstopIsSensible();
}
