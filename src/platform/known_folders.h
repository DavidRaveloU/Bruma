#pragma once
#include <string>
#include <vector>

namespace bruma::platform {

// Places the explorer's sidebar lists.

struct Place {
    std::wstring label; // "Downloads"
    std::wstring path;  // full path of the folder
};

// The user's own folders that exist (Desktop, Documents, Downloads, Music, Pictures, Videos),
// in that order, with the names Windows gives them.
std::vector<Place> KnownFolders();

struct Drive {
    std::wstring root;  // "C:\"
    std::wstring label; // the volume name, empty when it has none
    unsigned type = 0;  // GetDriveType: DRIVE_FIXED, DRIVE_REMOVABLE, DRIVE_REMOTE, DRIVE_CDROM
    unsigned long long total = 0; // bytes, 0 when the volume cannot be read (no disc, network down)
    unsigned long long free = 0;
};

// The drives that are present. Reading a volume can take a while on a network or optical drive, so
// call it from a worker thread; it never shows Windows' "no disk" dialog.
std::vector<Drive> Drives();

// The user's profile folder ("C:\Users\Ada").
std::wstring HomeFolder();

// The value of an environment variable, empty when it is not set. Feeds core::ExpandPath.
std::wstring Environment(const std::wstring& name);

} // namespace bruma::platform
