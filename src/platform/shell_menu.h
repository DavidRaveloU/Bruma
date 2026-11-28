#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct HWND__;

namespace bruma::platform {

// The shell's own context menu for files that live in one folder (Open with, Send to, Properties,
// and whatever programs add, such as an archiver). Blocks until the menu closes.
//
// A chosen command is run here, except those whose lowercase verb is in `handled`: the shell would
// do them its own way (a delete with no undo and no protection, a rename it cannot show in our
// window, opening a folder in Windows Explorer), so they come back as the verb for the caller to do.
// `extended` is Shift held: the longer menu. Returns the verb the caller must act on, or an empty
// string when nothing was chosen or the shell ran the command itself. (x, y) are screen pixels.
std::wstring ShowShellMenu(HWND__* owner, const std::vector<std::wstring>& paths, long x, long y, bool extended,
                           const std::vector<std::wstring>& handled);

// Items drawn by the shell (Send to, Open with) and the access keys of its submenus need these
// messages from the owner window while the menu is open. True when it consumed the message, with
// the answer in `result`.
bool ForwardShellMenuMessage(unsigned message, std::uintptr_t wParam, std::intptr_t lParam, std::intptr_t* result);

} // namespace bruma::platform
