#include "platform/known_folders.h"

#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>

#include "core/i18n.h"

namespace bruma::platform {
using core::i18n::TrMark;

std::vector<Place> KnownFolders() {
    struct Entry {
        const KNOWNFOLDERID* id;
        const wchar_t* label;
    };
    static const Entry kEntries[] = {
        {&FOLDERID_Desktop, TrMark(L"Desktop")},     {&FOLDERID_Documents, TrMark(L"Documents")}, {&FOLDERID_Downloads, TrMark(L"Downloads")},
        {&FOLDERID_Music, TrMark(L"Music")},         {&FOLDERID_Pictures, TrMark(L"Pictures")},   {&FOLDERID_Videos, TrMark(L"Videos")},
    };
    std::vector<Place> places;
    for (const Entry& e : kEntries) {
        PWSTR path = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(*e.id, KF_FLAG_DEFAULT, nullptr, &path)) && path) {
            if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) places.push_back({e.label, path});
        }
        CoTaskMemFree(path);
    }
    return places;
}

std::vector<Drive> Drives() {
    std::vector<Drive> drives;
    const UINT oldMode = SetErrorMode(SEM_FAILCRITICALERRORS); // no "insert a disk" dialog
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(mask & (1u << i))) continue;
        Drive d;
        d.root = {static_cast<wchar_t>(L'A' + i), L':', L'\\'};
        d.type = GetDriveTypeW(d.root.c_str());
        wchar_t label[MAX_PATH + 1] = {};
        if (GetVolumeInformationW(d.root.c_str(), label, MAX_PATH, nullptr, nullptr, nullptr, nullptr, 0)) d.label = label;
        ULARGE_INTEGER free{}, total{}, avail{};
        if (GetDiskFreeSpaceExW(d.root.c_str(), &avail, &total, &free)) {
            d.total = total.QuadPart;
            d.free = avail.QuadPart;
        }
        drives.push_back(std::move(d));
    }
    SetErrorMode(oldMode);
    return drives;
}

std::wstring HomeFolder() {
    PWSTR path = nullptr;
    std::wstring home;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Profile, KF_FLAG_DEFAULT, nullptr, &path)) && path) home = path;
    CoTaskMemFree(path);
    return home;
}

std::wstring Environment(const std::wstring& name) {
    wchar_t buffer[2048];
    const DWORD n = GetEnvironmentVariableW(name.c_str(), buffer, 2048);
    return n > 0 && n < 2048 ? std::wstring(buffer, n) : std::wstring();
}

} // namespace bruma::platform
