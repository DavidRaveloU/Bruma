#include "core/wallpaper.h"

#include <algorithm>
#include <cwctype>

namespace bruma::core {

namespace {

std::wstring Lower(std::wstring text) {
    for (wchar_t& c : text) c = static_cast<wchar_t>(std::towlower(c));
    return text;
}

} // namespace

bool IsWallpaperFile(const std::wstring& name) {
    if (name.empty() || name.front() == L'.') return false;
    const size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos || dot + 1 >= name.size()) return false;
    const std::wstring extension = Lower(name.substr(dot + 1));
    for (const wchar_t* known : {L"jpg", L"jpeg", L"jfif", L"png", L"bmp", L"tif", L"tiff"}) {
        if (extension == known) return true;
    }
    return false;
}

void SortWallpaperNames(std::vector<std::wstring>& names) {
    std::sort(names.begin(), names.end(), [](const std::wstring& a, const std::wstring& b) {
        const std::wstring la = Lower(a);
        const std::wstring lb = Lower(b);
        return la != lb ? la < lb : a < b;
    });
}

int WallpaperPageCount(int items, int perPage) {
    if (items <= 0 || perPage <= 0) return 1;
    return (items + perPage - 1) / perPage;
}

int ClampWallpaperPage(int page, int items, int perPage) {
    return std::clamp(page, 0, WallpaperPageCount(items, perPage) - 1);
}

int WallpaperPageOf(int index, int perPage) {
    if (index < 0 || perPage <= 0) return 0;
    return index / perPage;
}

} // namespace bruma::core
