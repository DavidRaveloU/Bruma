#pragma once
#include <string>

namespace bruma::core {

// Ordinal comparison for user-visible names, the way Windows orders its own
// lists: case-insensitive first, then case-sensitive to keep names that differ
// only in case in a fixed place. Returns <0, 0 or >0, like strcmp, so a caller
// can compare once and use the sign.
int CompareOrdinal(const std::wstring& a, const std::wstring& b);

} // namespace bruma::core
