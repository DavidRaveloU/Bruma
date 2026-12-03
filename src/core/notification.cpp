#include "core/notification.h"

#include <algorithm>

#include "core/i18n.h"

namespace bruma::core {

using i18n::Format;
using i18n::Tr;

namespace {

constexpr long long kTicksPerSecond = 10'000'000;
constexpr long long kMinute = 60;
constexpr long long kHour = 60 * kMinute;
constexpr long long kDay = 24 * kHour;

} // namespace

void SortNewestFirst(std::vector<NotificationEntry>& entries) {
    std::sort(entries.begin(), entries.end(),
              [](const NotificationEntry& a, const NotificationEntry& b) {
                  if (a.time != b.time) return a.time > b.time;
                  return a.id > b.id;
              });
}

bool SameNotifications(const std::vector<NotificationEntry>& a,
                       const std::vector<NotificationEntry>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].id != b[i].id) return false;
    }
    return true;
}

void DismissedFilter::Add(unsigned id) {
    if (std::find(ids_.begin(), ids_.end(), id) == ids_.end()) ids_.push_back(id);
}

void DismissedFilter::Apply(std::vector<NotificationEntry>& items) {
    std::vector<unsigned> stillListed;
    for (const unsigned id : ids_) {
        const bool listed = std::any_of(items.begin(), items.end(),
                                        [id](const NotificationEntry& e) { return e.id == id; });
        if (listed) stillListed.push_back(id);
    }
    ids_ = std::move(stillListed);
    items.erase(std::remove_if(items.begin(), items.end(),
                               [this](const NotificationEntry& e) {
                                   return std::find(ids_.begin(), ids_.end(), e.id) != ids_.end();
                               }),
                items.end());
}

std::vector<NotificationEntry> ArrivalTracker::Observe(const std::vector<NotificationEntry>& items,
                                                       bool ready) {
    if (!ready) return {};

    std::vector<NotificationEntry> arrived;
    if (primed_) {
        for (const NotificationEntry& entry : items) {
            if (std::find(seen_.begin(), seen_.end(), entry.id) == seen_.end()) {
                arrived.push_back(entry);
            }
        }
        SortNewestFirst(arrived);
    }
    primed_ = true;

    // Only what is still listed is remembered, so the set never outgrows the list.
    seen_.clear();
    for (const NotificationEntry& entry : items) seen_.push_back(entry.id);
    return arrived;
}

std::wstring FormatAge(long long nowTime, long long thenTime) {
    const long long seconds = (nowTime - thenTime) / kTicksPerSecond;
    if (seconds < kMinute) return Tr(L"now");
    if (seconds < kHour) return Format(Tr(L"{0} min"), {std::to_wstring(seconds / kMinute)});
    if (seconds < kDay) return Format(Tr(L"{0} h"), {std::to_wstring(seconds / kHour)});
    if (seconds < 2 * kDay) return Tr(L"Yesterday");
    return Format(Tr(L"{0} d"), {std::to_wstring(seconds / kDay)});
}

} // namespace bruma::core
