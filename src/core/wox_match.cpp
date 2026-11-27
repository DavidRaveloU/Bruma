#include "core/wox_match.h"

namespace bruma::core {

namespace {

// query.Split(' ', RemoveEmptyEntries)
std::vector<std::wstring> SplitWords(const std::wstring& s) {
    std::vector<std::wstring> out;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && s[i] == L' ') ++i;
        const size_t start = i;
        while (i < s.size() && s[i] != L' ') ++i;
        if (i > start) out.push_back(s.substr(start, i - start));
    }
    return out;
}

bool AllPreviousCharsMatched(size_t from, size_t count, const std::wstring& hay, const std::wstring& needle) {
    for (size_t k = 0; k < count; ++k) {
        if (hay[from + k] != needle[k]) return false;
    }
    return true;
}

// Index of the space closest before `first`, or -1.
long ClosestSpaceBefore(const std::vector<size_t>& spaces, size_t first) {
    long best = -1;
    for (const size_t s : spaces) {
        if (s < first && static_cast<long>(s) > best) best = static_cast<long>(s);
    }
    return best;
}

// CalculateSearchScore
int Score(const std::wstring& query, const std::wstring& text, size_t firstIndex, size_t matchLen, bool allContained) {
    constexpr int kWeight = 2;
    int score = static_cast<int>(100 * (query.size() + 1) * kWeight / ((1 + firstIndex) + kWeight * (matchLen + 1)));

    const long diff = static_cast<long>(text.size()) - static_cast<long>(query.size());
    if (diff < 5) score += 20;
    else if (diff < 10) score += 10;

    if (allContained) {
        size_t count = 0;
        for (const wchar_t c : query) count += c != L' ';
        constexpr size_t kThreshold = 4;
        score += count <= kThreshold ? static_cast<int>(count) * 10
                                     : static_cast<int>(kThreshold * 10 + (count - kThreshold) * 5);
    }
    if (query == text) score += 10;
    return score;
}

// One pass of FuzzyMatch starting at `from`.
WoxMatch MatchFrom(const std::vector<std::wstring>& words, const std::wstring& query, const std::wstring& text, size_t from) {
    WoxMatch out;
    if (words.empty() || from >= text.size()) return out;

    size_t wordIndex = 0;
    size_t charIndex = 0;
    long first = -1;
    long firstInWord = -1;
    size_t last = 0;
    bool matchedInPreviousLoop = false;
    bool allContained = true;
    bool matched = false;
    std::vector<unsigned> indices;
    std::vector<size_t> spaces;

    for (size_t i = from; i < text.size(); ++i) {
        if (text[i] == L' ' && wordIndex == 0) spaces.push_back(i);

        if (text[i] != words[wordIndex][charIndex]) {
            matchedInPreviousLoop = false;
            continue;
        }

        if (first < 0) first = static_cast<long>(i);

        if (charIndex == 0) {
            matchedInPreviousLoop = true;
            firstInWord = static_cast<long>(i);
        } else if (!matchedInPreviousLoop) {
            const long checkFrom = static_cast<long>(i) - static_cast<long>(charIndex);
            if (checkFrom >= 0 && AllPreviousCharsMatched(static_cast<size_t>(checkFrom), charIndex, text, words[wordIndex])) {
                matchedInPreviousLoop = true;
                if (wordIndex == 0) first = checkFrom;
                // Drop what this word already claimed, then re-add it as one run.
                std::vector<unsigned> kept;
                for (const unsigned v : indices) {
                    if (static_cast<long>(v) < firstInWord) kept.push_back(v);
                }
                for (size_t k = 0; k < charIndex; ++k) kept.push_back(static_cast<unsigned>(checkFrom + static_cast<long>(k)));
                indices = std::move(kept);
            }
        }

        last = i + 1;
        indices.push_back(static_cast<unsigned>(i));

        if (++charIndex == words[wordIndex].size()) {
            allContained = matchedInPreviousLoop && allContained;
            if (++wordIndex >= words.size()) {
                matched = true;
                break;
            }
            charIndex = 0;
        }
    }

    if (!matched) return out;

    const long space = ClosestSpaceBefore(spaces, static_cast<size_t>(first));
    out.score = Score(query, text, static_cast<size_t>(first - space - 1), last - static_cast<size_t>(first), allContained);
    out.indices = std::move(indices);
    return out;
}

} // namespace

WoxMatch WoxFuzzyMatch(const std::wstring& query, const std::wstring& text) {
    WoxMatch best;
    if (query.empty() || text.empty()) return best;
    const std::vector<std::wstring> words = SplitWords(query);
    if (words.empty()) return best;
    // Best match over every starting position, like the outer loop of FuzzyMatch.
    for (size_t start = 0; start < text.size(); ++start) {
        WoxMatch m = MatchFrom(words, query, text, start);
        if (m.score > best.score) best = std::move(m);
    }
    return best;
}

} // namespace bruma::core
