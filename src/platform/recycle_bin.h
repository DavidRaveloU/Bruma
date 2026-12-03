#pragma once
#include <string>
#include <vector>

#include "core/fs_list.h"
#include "platform/file_ops.h"

namespace bruma::platform {

// The explorer shows the Recycle Bin as a place with this path (it is not a real file system path).
inline constexpr wchar_t kRecycleBinView[] = L"::RecycleBin";

// What is in the bin: each item's original name, size and delete time, with `origin` set to the
// folder it was deleted from. Empty when the bin cannot be read or has nothing.
std::vector<core::FsEntry> ListRecycleBin();

// Empties the whole bin. Windows asks first and shows its own progress; `ok` is false when the
// user said no or it failed.
OpResult EmptyRecycleBin(HWND__* owner);

// Brings back from the Recycle Bin the most recently deleted item that used to be at `originalPath`,
// to where it was (Windows asks what to do if that name is taken meanwhile). This is what undoing a
// delete does. Fails with a sentence when the bin holds nothing deleted from that path, for instance
// after it was emptied. `owner` is the window the shell's questions belong to.
OpResult RestoreFromRecycleBin(const std::wstring& originalPath, HWND__* owner);

} // namespace bruma::platform
