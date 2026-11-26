#include "core/paths.h"

#include <windows.h>
#include <shlobj.h>

namespace bruma::core {

std::wstring LocalAppData() {
    PWSTR raw = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &raw))) {
        return {};
    }
    std::wstring path(raw ? raw : L"");
    CoTaskMemFree(raw);
    return path;
}

std::wstring RoamingAppData() {
    PWSTR raw = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_DEFAULT, nullptr, &raw))) {
        return {};
    }
    std::wstring path(raw ? raw : L"");
    CoTaskMemFree(raw);
    return path;
}

std::wstring Join(const std::wstring& base, const wchar_t* leaf) {
    if (base.empty()) return leaf ? leaf : L"";
    if (!leaf || !*leaf) return base;

    std::wstring out = base;
    if (out.back() != L'\\' && out.back() != L'/') out.push_back(L'\\');
    out += leaf;
    return out;
}

bool EnsureDirectory(const std::wstring& path) {
    if (path.empty()) return false;
    const int rc = SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
    return rc == ERROR_SUCCESS || rc == ERROR_ALREADY_EXISTS || rc == ERROR_FILE_EXISTS;
}

} // namespace bruma::core
