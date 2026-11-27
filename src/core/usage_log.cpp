#include "core/usage_log.h"

#include <algorithm>
#include <vector>

namespace bruma::core {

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
        bool digits = true;
        for (size_t i = 0; i < tab; ++i) {
            if (line[i] < L'0' || line[i] > L'9' || i > 8) {
                digits = false;
                break;
            }
            count = count * 10 + (line[i] - L'0');
        }
        if (!digits || count <= 0) continue;
        out[line.substr(tab + 1)] += count;
    }
    return out;
}

std::wstring FormatUsage(const UsageCounts& counts) {
    std::vector<std::pair<std::wstring, int>> rows(counts.begin(), counts.end());
    std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
        return a.second != b.second ? a.second > b.second : a.first < b.first;
    });
    if (rows.size() > kMaxUsageEntries) rows.resize(kMaxUsageEntries);
    std::wstring out;
    for (const auto& [id, count] : rows) {
        if (id.size() + 12 > kMaxUsageLine) continue;
        out += std::to_wstring(count) + L'\t' + id + L'\n';
    }
    return out;
}

void CountUse(UsageCounts& counts, const std::wstring& id) {
    if (id.empty() || id.find_first_of(L"\t\r\n") != std::wstring::npos) return;
    ++counts[id];
    if (counts.size() <= kMaxUsageEntries) return;
    // Over the limit: drop the least used, never the entry just counted.
    auto weakest = counts.end();
    for (auto it = counts.begin(); it != counts.end(); ++it) {
        if (it->first == id) continue;
        if (weakest == counts.end() || it->second < weakest->second) weakest = it;
    }
    if (weakest != counts.end()) counts.erase(weakest);
}

} // namespace bruma::core
