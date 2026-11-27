#include "core/privacy.h"

namespace bruma::core {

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

} // namespace bruma::core
