#include "core/fs_list.h"

#include <cwchar>

#include <algorithm>
#include <cwctype>

#include "core/i18n.h"
#include "core/ordinal.h"
#include "core/spotlight_match.h"
#include "core/wox_match.h"

namespace bruma::core {
using i18n::Tr;
using i18n::TrMark;
namespace {

bool IsDigit(wchar_t c) { return c >= L'0' && c <= L'9'; }

// Compares two digit runs by value without converting them, so a run of any length is safe.
int CompareRuns(const std::wstring& a, std::size_t& i, const std::wstring& b, std::size_t& j) {
    std::size_t ie = i, je = j;
    while (ie < a.size() && IsDigit(a[ie])) ++ie;
    while (je < b.size() && IsDigit(b[je])) ++je;
    std::size_t is = i, js = j;
    while (is + 1 < ie && a[is] == L'0') ++is; // leading zeros do not count
    while (js + 1 < je && b[js] == L'0') ++js;
    i = ie;
    j = je;
    if (ie - is != je - js) return ie - is < je - js ? -1 : 1;
    const int c = a.compare(is, ie - is, b, js, je - js);
    return c < 0 ? -1 : (c > 0 ? 1 : 0);
}

template <typename T>
int Three(const T& a, const T& b) {
    return a < b ? -1 : (b < a ? 1 : 0);
}

} // namespace

std::wstring Extension(const std::wstring& name) {
    const std::size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos || dot == 0 || dot + 1 == name.size()) return {};
    std::wstring ext = name.substr(dot + 1);
    for (wchar_t& c : ext) c = static_cast<wchar_t>(std::towlower(c));
    return ext;
}

int NaturalCompare(const std::wstring& a, const std::wstring& b) {
    std::size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (IsDigit(a[i]) && IsDigit(b[j])) {
            const int c = CompareRuns(a, i, b, j);
            if (c != 0) return c;
            continue;
        }
        const wchar_t x = static_cast<wchar_t>(std::towlower(a[i]));
        const wchar_t y = static_cast<wchar_t>(std::towlower(b[j]));
        if (x != y) return x < y ? -1 : 1;
        ++i;
        ++j;
    }
    if (i < a.size()) return 1; // b ran out first: the shorter name comes first
    if (j < b.size()) return -1;
    return CompareOrdinal(a, b);
}

void SortEntries(std::vector<FsEntry>& entries, const SortSpec& spec) {
    std::stable_sort(entries.begin(), entries.end(), [&spec](const FsEntry& a, const FsEntry& b) {
        if (spec.folders != FolderOrder::Mixed && a.dir != b.dir) return a.dir == (spec.folders == FolderOrder::First);
        int c = 0;
        switch (spec.key) {
        case SortKey::Name: c = NaturalCompare(a.name, b.name); break;
        case SortKey::Size: c = Three(a.size, b.size); break;
        case SortKey::Modified: c = Three(a.modified, b.modified); break;
        case SortKey::Type: c = NaturalCompare(Extension(a.name), Extension(b.name)); break;
        }
        if (!spec.ascending) c = -c;
        if (c != 0) return c < 0;
        return spec.key != SortKey::Name && NaturalCompare(a.name, b.name) < 0; // equal on the key: by name, always ascending
    });
}

std::vector<FilterHit> FilterEntries(const std::vector<FsEntry>& entries, const std::wstring& query) {
    std::vector<FilterHit> hits;
    const std::wstring folded = Fold(query);
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (folded.empty()) {
            hits.push_back({i, 0, {}});
            continue;
        }
        WoxMatch match = WoxFuzzyMatch(folded, Fold(entries[i].name));
        if (match.score > 0) hits.push_back({i, match.score, std::move(match.indices)});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const FilterHit& a, const FilterHit& b) { return a.score > b.score; });
    return hits;
}

std::wstring FormatSize(unsigned long long bytes) {
    if (bytes < 1024) return std::to_wstring(bytes) + L" " + Tr(L"B");
    static const wchar_t* const units[] = {TrMark(L"KB"), TrMark(L"MB"), TrMark(L"GB"), TrMark(L"TB")};
    double value = static_cast<double>(bytes) / 1024.0;
    int unit = 0;
    while (value >= 1024.0 && unit < 3) {
        value /= 1024.0;
        ++unit;
    }
    wchar_t text[32];
    swprintf(text, 32, value < 10.0 ? L"%.1f %ls" : L"%.0f %ls", value, Tr(units[unit]));
    return text;
}

} // namespace bruma::core
