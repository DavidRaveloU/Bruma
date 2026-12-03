#pragma once
#include <atomic>
#include <string>
#include <vector>

#include "core/fs_list.h"

namespace bruma::platform {

struct DirListing {
    bool ok = false;           // false when the folder could not be read or the read was cancelled
    unsigned long error = 0;   // the Win32 error when it could not be read
    std::vector<core::FsEntry> entries;
};

// Reads every entry of the folder `path` ("." and ".." left out) as fast as Windows allows
// (FindExInfoBasic and a large fetch). Blocking: call it from a worker thread. When `cancel` turns
// true the read stops early and the result is not ok. Never throws.
DirListing ListDirectory(const std::wstring& path, const std::atomic<bool>* cancel = nullptr);

} // namespace bruma::platform
