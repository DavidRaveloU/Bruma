#pragma once
#include <map>
#include <string>

namespace bruma::core {

// How often each result was opened from Spotlight, kept on disk so the ranking learns. One
// line per entry, "<count><tab><id>". Pure text in and out, so it is tested; the file is read
// and written by the caller.
using UsageCounts = std::map<std::wstring, int>;

// Entries kept at most; the least used go first. A log that grows without bound is a bug.
inline constexpr size_t kMaxUsageEntries = 500;
// A line longer than this is not one of ours and is skipped, not parsed.
inline constexpr size_t kMaxUsageLine = 1024;

// Bad lines (no tab, no number, empty id, too long) are skipped; repeated ids add up.
UsageCounts ParseUsage(const std::wstring& text);

// At most kMaxUsageEntries lines, most used first (ties by id), so the output is stable.
std::wstring FormatUsage(const UsageCounts& counts);

// One more use of `id`; trims the table when it is over the limit.
void CountUse(UsageCounts& counts, const std::wstring& id);

} // namespace bruma::core
