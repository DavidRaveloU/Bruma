#pragma once
#include <string>
#include <vector>

namespace bruma::core {

// The fuzzy matcher PowerToys Run uses (Wox's StringMatcher.FuzzyMatch and CalculateSearchScore),
// so results rank the way they do there. Every space-separated word of the query must appear in the
// text, in order; the score favours a match that spans a large part of the text and starts near a
// word boundary, so a short exact name beats a longer one that merely contains the query. Both
// strings are already folded (see Fold). 0 is no match.
struct WoxMatch {
    int score = 0;
    std::vector<unsigned> indices; // matched positions in the text, for highlighting
};

WoxMatch WoxFuzzyMatch(const std::wstring& query, const std::wstring& text);

} // namespace bruma::core
