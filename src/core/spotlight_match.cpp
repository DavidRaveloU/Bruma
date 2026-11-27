#include "core/spotlight_match.h"

#include <algorithm>
#include <vector>

namespace bruma::core {

namespace {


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

} // namespace

std::wstring Fold(const std::wstring& text) {
    std::wstring out = text;
    for (wchar_t& c : out) c = FoldChar(c);
    return out;
}

} // namespace bruma::core
