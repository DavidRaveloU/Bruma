#pragma once

namespace bruma::core {

// How often the paired list is re-read.
//
// The list moves on its own: Windows reports changes through a device watcher,
// and a pairing or a removal finishes on a worker thread. Both are news, and
// news reads at once. Two situations are not news:
//
//  - Nothing happened. The list still re-reads every kPollsBetweenRescans polls,
//    so a watcher that stopped, or a change it missed, cannot freeze the rows
//    forever. Forty polls is ten seconds of the bar's timer.
//  - The radio just came back. Windows enumerates the pairings again a moment
//    later, and the read taken right after the switch answers with *nothing*:
//    measured on this machine, the read at once found zero devices and the row
//    was back 750 ms later. Without a settle window that row waits for the
//    periodic rescan — 12.7 s measured on the bar's timer — which is the
//    "the controller connects at once but shows up seconds later" report.
//    While the radio settles the list is read on every poll, bounded by
//    kSettlePolls so a machine with nothing paired does not enumerate Windows
//    forever.
constexpr unsigned kPollsBetweenRescans = 40;
constexpr unsigned kSettlePolls = 12;

class ListRefresh {
public:
    // The radio was switched on: the paired list is about to be repopulated.
    void RadioTurnedOn();

    // One poll. `event` is a watcher report, a finished pairing or a finished
    // removal. True when the paired list has to be read again now.
    bool Due(bool event);

private:
    unsigned pollsSinceRead_ = 0;
    unsigned settlePollsLeft_ = 0;
};

} // namespace bruma::core
