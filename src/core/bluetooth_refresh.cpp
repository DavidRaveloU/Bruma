#include "core/bluetooth_refresh.h"

namespace bruma::core {

void ListRefresh::RadioTurnedOn() {
    // A fresh window per cycle: the radio that came back is a radio whose
    // pairings Windows is about to enumerate again.
    settlePollsLeft_ = kSettlePolls;
}

bool ListRefresh::Due(bool event) {
    // News reads at once, and it is also what the backstop counts from.
    if (event) {
        pollsSinceRead_ = 0;
        return true;
    }

    // Settling: every poll reads, because the read at once is the one that
    // answers with nothing. The window is fixed, not stretched by events, so a
    // busy radio cannot keep the panel enumerating indefinitely.
    if (settlePollsLeft_ > 0) {
        --settlePollsLeft_;
        pollsSinceRead_ = 0;
        return true;
    }

    // Nothing happened for a while: re-read anyway, so a watcher that stopped or
    // a change it missed cannot freeze the list.
    if (pollsSinceRead_ + 1 >= kPollsBetweenRescans) {
        pollsSinceRead_ = 0;
        return true;
    }

    ++pollsSinceRead_;
    return false;
}

} // namespace bruma::core
