#pragma once
#include <string>
#include <vector>

namespace bruma::core {

// One toast as the Control Center lists it. `time` is a FILETIME value (100 ns
// ticks since 1601), which is what Windows reports and what FormatAge expects.
struct NotificationEntry {
    unsigned id = 0;
    std::wstring app;
    // The id Windows knows the sending app by; what opens it again.
    std::wstring aumid;
    std::wstring title;
    std::wstring body;
    long long time = 0;
};

// Newest first; entries with the same time keep the higher id first, so the order
// is stable between reads.
void SortNewestFirst(std::vector<NotificationEntry>& entries);

// True when both lists hold the same notifications in the same order. Text never
// changes under an id, so ids are enough and a poll can skip a repaint.
bool SameNotifications(const std::vector<NotificationEntry>& a,
                       const std::vector<NotificationEntry>& b);

// "now", "5 min", "2 h", "Yesterday", "3 d". A time in the future reads as "now".
std::wstring FormatAge(long long nowTime, long long thenTime);

// Remembers what the user dismissed until Windows stops listing it. A read that
// started before the dismissal can come back after it with the notification still
// in it, and without this it would reappear for a moment.
class DismissedFilter {
public:
    void Add(unsigned id);

    // Drops dismissed entries from `items`, then forgets the ids that Windows no
    // longer lists, so the set never outgrows what is really pending.
    void Apply(std::vector<NotificationEntry>& items);

private:
    std::vector<unsigned> ids_;
};

// Tells which notifications a read brought that no earlier read had, so a toast is
// shown once and never for what was already waiting at startup.
class ArrivalTracker {
public:
    // `ready` is false until the first trustworthy read (access granted). Reads
    // before that are ignored; the first ready read only primes the tracker.
    // Returns the new entries, newest first.
    std::vector<NotificationEntry> Observe(const std::vector<NotificationEntry>& items,
                                           bool ready);

private:
    std::vector<unsigned> seen_;
    bool primed_ = false;
};

} // namespace bruma::core
