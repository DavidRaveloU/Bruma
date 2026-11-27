#include "core/spotlight_match.h"

#include <algorithm>
#include <vector>

namespace bruma::core {

namespace {

constexpr int kWhole = 1000;
constexpr int kPrefix = 800;
constexpr int kWordPrefix = 650;
constexpr int kAllWords = 560;
constexpr int kInitials = 500;
constexpr int kSubstring = 300;
constexpr int kMaxUses = 20;
constexpr int kUseWeight = 6;

wchar_t FoldChar(wchar_t c) {
    switch (c) {
    case L'á': case L'à': case L'ä': case L'â': case L'ã': case L'å':
    case L'Á': case L'À': case L'Ä': case L'Â': case L'Ã': case L'Å':
        return L'a';
    case L'é': case L'è': case L'ë': case L'ê':
    case L'É': case L'È': case L'Ë': case L'Ê':
        return L'e';
    case L'í': case L'ì': case L'ï': case L'î':
    case L'Í': case L'Ì': case L'Ï': case L'Î':
        return L'i';
    case L'ó': case L'ò': case L'ö': case L'ô': case L'õ':
    case L'Ó': case L'Ò': case L'Ö': case L'Ô': case L'Õ':
        return L'o';
    case L'ú': case L'ù': case L'ü': case L'û':
    case L'Ú': case L'Ù': case L'Ü': case L'Û':
        return L'u';
    case L'ñ': case L'Ñ': return L'n';
    case L'ç': case L'Ç': return L'c';
    default: break;
    }
    if (c >= L'A' && c <= L'Z') return static_cast<wchar_t>(c - L'A' + L'a');
    return c;
}

bool IsWordChar(wchar_t c) { return (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c > 127; }

std::vector<std::wstring> Words(const std::wstring& text) {
    std::vector<std::wstring> out;
    std::wstring current;
    for (const wchar_t c : text) {
        if (IsWordChar(c)) {
            current += c;
        } else if (!current.empty()) {
            out.push_back(std::move(current));
            current.clear();
        }
    }
    if (!current.empty()) out.push_back(std::move(current));
    return out;
}

bool StartsWith(const std::wstring& text, const std::wstring& prefix) {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

// Longer names lose a little, so "Code" beats "Code Helper" for "co".
int ShortBonus(const std::wstring& name) {
    const int length = static_cast<int>(name.size());
    return std::max(0, 40 - length);
}

} // namespace

std::wstring Fold(const std::wstring& text) {
    std::wstring out = text;
    for (wchar_t& c : out) c = FoldChar(c);
    return out;
}

int MatchScore(const std::wstring& name, const std::wstring& query) {
    if (query.empty() || name.empty()) return 0;
    if (name == query) return kWhole;
    if (StartsWith(name, query)) return kPrefix + ShortBonus(name);

    const std::vector<std::wstring> nameWords = Words(name);
    const std::vector<std::wstring> queryWords = Words(query);

    // The query is the start of a later word ("studio" for "visual studio code").
    for (size_t i = 1; i < nameWords.size(); ++i) {
        if (StartsWith(nameWords[i], query)) return kWordPrefix + ShortBonus(name);
    }
    // Every typed word starts some word of the name ("code visual" finds "visual studio code").
    if (queryWords.size() > 1) {
        bool all = true;
        for (const std::wstring& q : queryWords) {
            bool found = false;
            for (const std::wstring& w : nameWords) {
                if (StartsWith(w, q)) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                all = false;
                break;
            }
        }
        if (all) return kAllWords + ShortBonus(name);
    }
    // Initials: "vsc" is Visual Studio Code. Needs two letters and a name of several words.
    if (query.size() >= 2 && nameWords.size() >= 2 && query.find(L' ') == std::wstring::npos) {
        std::wstring initials;
        for (const std::wstring& w : nameWords) initials += w[0];
        if (StartsWith(initials, query)) return kInitials + ShortBonus(name);
    }
    if (name.find(query) != std::wstring::npos) return kSubstring + ShortBonus(name);
    return 0;
}

int RankScore(int matchScore, int uses) {
    if (matchScore <= 0) return 0;
    return matchScore + std::min(std::max(uses, 0), kMaxUses) * kUseWeight;
}

} // namespace bruma::core
