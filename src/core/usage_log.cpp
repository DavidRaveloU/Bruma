#include "core/usage_log.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace bruma::core {

namespace {

// Digits only, at most `maxDigits` of them.
template <typename T>
bool ParseNumber(const std::wstring& line, size_t begin, size_t end, size_t maxDigits, T& out) {
    if (end <= begin || end - begin > maxDigits) return false;
    T value = 0;
    for (size_t i = begin; i < end; ++i) {
        if (line[i] < L'0' || line[i] > L'9') return false;
        value = value * 10 + (line[i] - L'0');
    }
    out = value;
    return true;
}

} // namespace

UsageCounts ParseUsage(const std::wstring& text) {
    UsageCounts out;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos) end = text.size();
        std::wstring line = text.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        if (line.empty() || line.size() > kMaxUsageLine) continue;

        const size_t tab = line.find(L'\t');
        if (tab == std::wstring::npos || tab == 0 || tab + 1 >= line.size()) continue;
        int count = 0;
        if (!ParseNumber(line, 0, tab, 9, count) || count <= 0) continue;

        // "<count>\t<last>\t<id>", or the older "<count>\t<id>".
        long long last = 0;
        size_t idAt = tab + 1;
        const size_t second = line.find(L'\t', tab + 1);
        if (second != std::wstring::npos && second + 1 < line.size() && ParseNumber(line, tab + 1, second, 12, last)) {
            idAt = second + 1;
        }
        UsageEntry& entry = out[line.substr(idAt)];
        entry.uses += count;
        entry.last = std::max(entry.last, last);
    }
    return out;
}

std::wstring FormatUsage(const UsageCounts& counts) {
    std::vector<std::pair<std::wstring, UsageEntry>> rows(counts.begin(), counts.end());
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
        return a.second.uses != b.second.uses ? a.second.uses > b.second.uses : a.first < b.first;
    });
    if (rows.size() > kMaxUsageEntries) rows.resize(kMaxUsageEntries);
    std::wstring out;
    for (const auto& [id, entry] : rows) {
        if (id.size() + 36 > kMaxUsageLine) continue;
        out += std::to_wstring(entry.uses) + L'\t' + std::to_wstring(entry.last) + L'\t' + id + L'\n';
    }
    return out;
}

void CountUse(UsageCounts& counts, const std::wstring& id, long long now) {
    if (id.empty() || id.find_first_of(L"\t\r\n") != std::wstring::npos) return;
    UsageEntry& entry = counts[id];
    ++entry.uses;
    entry.last = now;
    if (counts.size() <= kMaxUsageEntries) return;
    // Over the limit: drop the least used, never the entry just counted.
    auto weakest = counts.end();
    for (auto it = counts.begin(); it != counts.end(); ++it) {
        if (it->first == id) continue;
        if (weakest == counts.end() || it->second.uses < weakest->second.uses) weakest = it;
    }
    if (weakest != counts.end()) counts.erase(weakest);
}

int FrecencyScore(const UsageEntry& entry, long long now) {
    if (entry.uses <= 0) return 0;
    // An unknown time (an old log line) counts as 90 days ago, so it fades instead of staying on top.
    const long long last = entry.last > 0 ? entry.last : now - 90 * 86400;
    const double days = std::max(0LL, now - last) / 86400.0;
    const double decayed = entry.uses * std::pow(0.5, days / 30.0);
    return std::min(60, static_cast<int>(std::lround(decayed * 4.0)));
}

} // namespace bruma::core
