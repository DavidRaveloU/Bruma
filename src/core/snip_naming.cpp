#include "core/snip_naming.h"

#include <cstdio>

namespace bruma::core {

std::wstring SnipFileName(int year, int month, int day, int hour, int minute, int second) {
    wchar_t text[64];
    swprintf_s(text, L"Screenshot %04d-%02d-%02d %02d%02d%02d.png", year, month, day, hour, minute, second);
    return text;
}

std::wstring UniqueSnipName(const std::wstring& name, const std::function<bool(const std::wstring&)>& exists) {
    if (!exists(name)) return name;
    const size_t dot = name.rfind(L'.');
    const std::wstring stem = dot == std::wstring::npos ? name : name.substr(0, dot);
    const std::wstring ext = dot == std::wstring::npos ? L"" : name.substr(dot);
    for (int n = 2; n < 1000; ++n) {
        const std::wstring candidate = stem + L" (" + std::to_wstring(n) + L")" + ext;
        if (!exists(candidate)) return candidate;
    }
    return name;
}

} // namespace bruma::core
