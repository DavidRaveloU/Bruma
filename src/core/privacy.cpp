#include "core/privacy.h"

#include "core/i18n.h"

namespace bruma::core {

using i18n::Format;
using i18n::Tr;

bool CapabilityInUse(unsigned long long start, unsigned long long stop,
                     unsigned long long since) {
    return start != 0 && stop == 0 && start >= since;
}

std::wstring ConsentKeyToPath(const std::wstring& key) {
    std::wstring path = key;
    for (wchar_t& c : path) {
        if (c == L'#') c = L'\\';
    }
    return path;
}

std::wstring ConsentAppName(const std::wstring& key) {
    std::wstring name = key;
    const size_t slash = name.find_last_of(L"#\\");
    if (slash != std::wstring::npos) {
        // A desktop app: the file name, without its extension.
        name = name.substr(slash + 1);
        const size_t dot = name.find_last_of(L'.');
        if (dot != std::wstring::npos && dot > 0) name.resize(dot);
        return name;
    }
    // A packaged one: "Publisher.Name_hash", the part before the hash.
    const size_t underscore = name.find(L'_');
    if (underscore != std::wstring::npos && underscore > 0) name.resize(underscore);
    return name;
}

std::wstring ConsentPackageTitle(const std::wstring& key) {
    std::wstring name = ConsentAppName(key);
    const size_t dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos && dot + 1 < name.size()) name = name.substr(dot + 1);
    std::wstring title;
    for (size_t i = 0; i < name.size(); ++i) {
        const wchar_t c = name[i];
        const bool upper = c >= L'A' && c <= L'Z';
        const bool afterLower = i > 0 && name[i - 1] >= L'a' && name[i - 1] <= L'z';
        if (upper && afterLower) title += L' ';
        title += c;
    }
    return title;
}

std::wstring MicUsageText(const std::wstring& app) {
    if (app.empty()) return i18n::Tr(L"Microphone in use");
    return i18n::Format(i18n::Tr(L"{0} is using the microphone"), {app});
}

} // namespace bruma::core
