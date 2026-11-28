#pragma once
#include <string>

#include "platform/file_ops.h"

namespace bruma::platform {

// Brings back from the Recycle Bin the most recently deleted item that used to be at `originalPath`,
// to where it was (Windows asks what to do if that name is taken meanwhile). This is what undoing a
// delete does. Fails with a sentence when the bin holds nothing deleted from that path, for instance
// after it was emptied. `owner` is the window the shell's questions belong to.
OpResult RestoreFromRecycleBin(const std::wstring& originalPath, HWND__* owner);

} // namespace bruma::platform
