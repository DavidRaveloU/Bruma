#include "platform/ui_language.h"

#include <windows.h>

#include "core/i18n.h"

namespace bruma::platform {

std::vector<std::wstring> PreferredLanguages() {
    std::vector<std::wstring> tags;
    ULONG count = 0, size = 0;
    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size) || size == 0) return tags;
    std::wstring buffer(size, L'\0');
    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, buffer.data(), &size)) return tags;
    for (const wchar_t* p = buffer.c_str(); *p; p += wcslen(p) + 1) tags.emplace_back(p); // double-null list
    return tags;
}

void ApplyLanguage(const std::string& setting) {
    core::i18n::SetLanguage(core::i18n::Resolve(setting, PreferredLanguages()));
}

} // namespace bruma::platform
