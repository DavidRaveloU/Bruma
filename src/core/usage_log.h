#pragma once
#include <map>
#include <string>

namespace bruma::core {

// How often, and when last, each result was opened from Spotlight, kept on disk so the ranking
// learns. One line per entry, "<count><tab><last><tab><id>"; an older "<count><tab><id>" line is
// read with no time. Pure text in and out, so it is tested; the file is read and written by the
// caller.
struct UsageEntry {
    int uses = 0;
    long long last = 0; // unix seconds of the latest use; 0 when unknown
    bool operator==(const UsageEntry&) const = default;
};
using UsageCounts = std::map<std::wstring, UsageEntry>;

// Entries kept at most; the least used go first. A log that grows without bound is a bug.
inline constexpr size_t kMaxUsageEntries = 500;
// A line longer than this is not one of ours and is skipped, not parsed.
inline constexpr size_t kMaxUsageLine = 1024;

// Bad lines (no tab, no number, empty id, too long) are skipped; repeated ids add up.
UsageCounts ParseUsage(const std::wstring& text);

// At most kMaxUsageEntries lines, most used first (ties by id), so the output is stable.
std::wstring FormatUsage(const UsageCounts& counts);

// One more use of `id` at time `now`; trims the table when it is over the limit.
void CountUse(UsageCounts& counts, const std::wstring& id, long long now);

// The ranking bonus from usage: frequent and recent results rise, with a 30-day half-life (the
// count is halved for every 30 days since the last use). Between 0 and 60, so it only reorders
// results whose match quality is already close. Never used: 0.
int FrecencyScore(const UsageEntry& entry, long long now);

} // namespace bruma::core
