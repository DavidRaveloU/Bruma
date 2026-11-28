#include "core/names.h"
#include "core/i18n.h"

#include <cwctype>
#include <vector>

namespace bruma::core {

using core::i18n::Tr;

namespace {

std::wstring Trim(const std::wstring& text) {
    size_t first = 0;
    size_t last = text.size();
    while (first < last && std::iswspace(text[first])) ++first;
    while (last > first && std::iswspace(text[last - 1])) --last;
    return text.substr(first, last - first);
}

bool Contains(const std::wstring& text, const wchar_t* part) {
    return text.find(part) != std::wstring::npos;
}

// A name this long would fill the pill and is not a name an app gave itself.
constexpr size_t kLongestName = 40;

// shortcut: ASCII and Latin-1 letters only (Spanish, Portuguese, French...); the C
// locale's towupper leaves accents alone. Other scripts keep their letter as it is.
wchar_t Upper(wchar_t c) {
    if (c >= L'a' && c <= L'z') return static_cast<wchar_t>(c - 0x20);
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return static_cast<wchar_t>(c - 0x20);
    return c;
}

bool Usable(const std::wstring& name) { return !name.empty() && name.size() <= kLongestName; }

} // namespace

std::wstring PickAppName(const std::wstring& productName, const std::wstring& fileDescription,
                         const std::wstring& exeStem) {
    const std::wstring product = Trim(productName);
    const std::wstring description = Trim(fileDescription);

    // Windows' own programs share one product name for the whole system.
    if (Usable(product) && !Contains(product, L"Operating System")) return product;
    if (Usable(description)) return description;

    std::wstring stem = Trim(exeStem);
    if (stem.empty()) return L"";
    stem[0] = Upper(stem[0]);
    return stem;
}

std::wstring Initials(const std::wstring& name) {
    std::vector<std::wstring> words;
    std::wstring word;
    for (const wchar_t c : name) {
        if (std::iswalnum(c)) {
            word += c;
        } else if (!word.empty()) {
            words.push_back(word);
            word.clear();
        }
    }
    if (!word.empty()) words.push_back(word);
    if (words.empty()) return L"?";

    std::wstring out(1, Upper(words.front()[0]));
    if (words.size() > 1) out += Upper(words.back()[0]);
    return out;
}

std::wstring AccountLabel(const std::wstring& principal) {
    return principal.find(L'@') != std::wstring::npos ? Tr(L"Online account") : Tr(L"Local account");
}

} // namespace bruma::core
