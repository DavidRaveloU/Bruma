#include "core/ordinal.h"

#include <windows.h>

namespace bruma::core {

namespace {

// CompareStringOrdinal answers with a rank, not a distance: map it to a sign so
// two comparisons can be combined without the caller knowing about CSTR_*.
int Sign(int comparison) {
    if (comparison == CSTR_LESS_THAN) return -1;
    if (comparison == CSTR_EQUAL) return 0;
    if (comparison == CSTR_GREATER_THAN) return 1;
    return 0; // The call itself failed; treat it as "no opinion".
}

} // namespace

int CompareOrdinal(const std::wstring& a, const std::wstring& b) {
    const int sizeA = static_cast<int>(a.size());
    const int sizeB = static_cast<int>(b.size());

    const int folded = CompareStringOrdinal(a.data(), sizeA, b.data(), sizeB, TRUE);
    if (folded != CSTR_EQUAL) return Sign(folded);
    return Sign(CompareStringOrdinal(a.data(), sizeA, b.data(), sizeB, FALSE));
}

} // namespace bruma::core
