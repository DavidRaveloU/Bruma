#include "platform/fs_enumerate.h"

#include <windows.h>

namespace bruma::platform {

DirListing ListDirectory(const std::wstring& path, const std::atomic<bool>* cancel) {
    DirListing out;
    std::wstring pattern = path;
    if (!pattern.empty() && pattern.back() != L'\\') pattern += L'\\';
    pattern += L'*';

    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &data, FindExSearchNameMatch, nullptr,
                                   FIND_FIRST_EX_LARGE_FETCH);
    if (find == INVALID_HANDLE_VALUE) {
        out.error = GetLastError();
        return out;
    }

    do {
        if (cancel && cancel->load(std::memory_order_relaxed)) {
            FindClose(find);
            return out;
        }
        const wchar_t* name = data.cFileName;
        if (name[0] == L'.' && (name[1] == L'\0' || (name[1] == L'.' && name[2] == L'\0'))) continue;

        core::FsEntry e;
        e.name = name;
        e.dir = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        e.hidden = (data.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0;
        e.system = (data.dwFileAttributes & FILE_ATTRIBUTE_SYSTEM) != 0;
        e.size = e.dir ? 0 : (static_cast<unsigned long long>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
        e.modified = static_cast<long long>((static_cast<unsigned long long>(data.ftLastWriteTime.dwHighDateTime) << 32) |
                                            data.ftLastWriteTime.dwLowDateTime);
        out.entries.push_back(std::move(e));
    } while (FindNextFileW(find, &data));

    const DWORD last = GetLastError();
    FindClose(find);
    if (last != ERROR_NO_MORE_FILES) {
        out.error = last;
        out.entries.clear();
        return out;
    }
    out.ok = true;
    return out;
}

} // namespace bruma::platform
