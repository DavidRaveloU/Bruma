#include "check.h"
#include "core/notification.h"

namespace {

using bruma::core::FormatAge;
using bruma::core::NotificationEntry;
using bruma::core::SameNotifications;
using bruma::core::SortNewestFirst;

constexpr long long kSecond = 10'000'000;
constexpr long long kMinute = 60 * kSecond;
constexpr long long kHour = 60 * kMinute;
constexpr long long kDay = 24 * kHour;

NotificationEntry Entry(unsigned id, long long time) {
    NotificationEntry entry;
    entry.id = id;
    entry.time = time;
    return entry;
}

} // namespace

void RunNotificationTests() {
    {
        std::vector<NotificationEntry> entries{Entry(1, 100), Entry(2, 300), Entry(3, 200)};
        SortNewestFirst(entries);
        CHECK(entries[0].id == 2 && entries[1].id == 3 && entries[2].id == 1);
    }
    {
        // The same time keeps a stable order: the higher id first.
        std::vector<NotificationEntry> entries{Entry(4, 500), Entry(9, 500), Entry(7, 500)};
        SortNewestFirst(entries);
        CHECK(entries[0].id == 9 && entries[1].id == 7 && entries[2].id == 4);
    }
    {
        const std::vector<NotificationEntry> a{Entry(1, 10), Entry(2, 20)};
        const std::vector<NotificationEntry> same{Entry(1, 10), Entry(2, 20)};
        const std::vector<NotificationEntry> shorter{Entry(1, 10)};
        const std::vector<NotificationEntry> other{Entry(1, 10), Entry(3, 20)};
        CHECK(SameNotifications(a, same));
        CHECK(!SameNotifications(a, shorter));
        CHECK(!SameNotifications(a, other));
        CHECK(SameNotifications({}, {}));
    }
    {
        bruma::core::DismissedFilter filter;
        filter.Add(2);
        filter.Add(2);
        // A stale read that still lists the dismissed id must not bring it back.
        std::vector<NotificationEntry> stale{Entry(1, 10), Entry(2, 20), Entry(3, 30)};
        filter.Apply(stale);
        CHECK(stale.size() == 2 && stale[0].id == 1 && stale[1].id == 3);
        // Still listed on the next read: still hidden.
        std::vector<NotificationEntry> again{Entry(1, 10), Entry(2, 20)};
        filter.Apply(again);
        CHECK(again.size() == 1 && again[0].id == 1);
        // Windows no longer lists it: forgotten, so a reused id is not hidden.
        std::vector<NotificationEntry> gone{Entry(1, 10)};
        filter.Apply(gone);
        CHECK(gone.size() == 1);
        std::vector<NotificationEntry> reused{Entry(1, 10), Entry(2, 40)};
        filter.Apply(reused);
        CHECK(reused.size() == 2);
    }
    {
        bruma::core::ArrivalTracker tracker;
        // Nothing is trusted before access is granted, and that read primes nothing.
        CHECK(tracker.Observe({Entry(1, 10)}, false).empty());
        // The first ready read is what was already waiting: never a toast.
        CHECK(tracker.Observe({Entry(1, 10), Entry(2, 20)}, true).empty());
        CHECK(tracker.Observe({Entry(1, 10), Entry(2, 20)}, true).empty());
        // A new id arrives once, newest first when several come together.
        const auto arrived =
            tracker.Observe({Entry(1, 10), Entry(2, 20), Entry(3, 30), Entry(4, 40)}, true);
        CHECK(arrived.size() == 2 && arrived[0].id == 4 && arrived[1].id == 3);
        CHECK(tracker.Observe({Entry(1, 10), Entry(2, 20), Entry(3, 30), Entry(4, 40)}, true)
                  .empty());
        // Dismissing is not an arrival.
        CHECK(tracker.Observe({Entry(4, 40)}, true).empty());
    }
    {
        const long long now = 1000 * kDay;
        CHECK(FormatAge(now, now) == L"now");
        CHECK(FormatAge(now, now - 59 * kSecond) == L"now");
        CHECK(FormatAge(now, now - kMinute) == L"1 min");
        CHECK(FormatAge(now, now - 59 * kMinute) == L"59 min");
        CHECK(FormatAge(now, now - kHour) == L"1 h");
        CHECK(FormatAge(now, now - 23 * kHour) == L"23 h");
        CHECK(FormatAge(now, now - kDay) == L"Yesterday");
        CHECK(FormatAge(now, now - 2 * kDay) == L"2 d");
        CHECK(FormatAge(now, now - 9 * kDay) == L"9 d");
        // Clock skew must not print a negative age.
        CHECK(FormatAge(now, now + 5 * kMinute) == L"now");
    }
}
