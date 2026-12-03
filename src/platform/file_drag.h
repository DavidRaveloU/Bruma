#pragma once
#include <functional>
#include <string>
#include <vector>

struct HWND__;

namespace bruma::platform {

// Drag and drop of files between the explorer and any other program (OLE: IDropTarget on the
// window, SHDoDragDrop for dragging out). Only real files travel: a drag that carries something
// else (text, a virtual file) is refused.

// The OLE drop effects and key states, so callers need no OLE headers.
inline constexpr unsigned long kDropCopy = 1, kDropMove = 2, kDropLink = 4;
inline constexpr unsigned long kKeyShift = 4, kKeyCtrl = 8, kKeyAlt = 32; // MK_SHIFT, MK_CONTROL, MK_ALT

struct DropPoint {
    long x = 0, y = 0; // screen pixels
};

struct DropCallbacks {
    // Called while files are over the window (many times a second, even without movement). `allowed`
    // is what the source permits; return the one effect to offer, or 0 for "not here".
    std::function<unsigned long(const std::vector<std::wstring>& paths, DropPoint at, unsigned long keys, unsigned long allowed)> over;
    // Called on release with the effect `over` offered. The target does the work itself, later if it
    // likes (the data object is gone once this returns).
    std::function<void(const std::vector<std::wstring>& paths, DropPoint at, unsigned long keys, unsigned long effect)> drop;
    // The files left the window or were dropped.
    std::function<void()> leave;
};

bool RegisterFileDrop(HWND__* window, DropCallbacks callbacks);
void RevokeFileDrop(HWND__* window);

// Starts dragging `paths` (modal: returns when the drop ends). The result is the effect the target
// reported, 0 when nothing happened. A target that moved the files itself reports 0 as well.
unsigned long StartFileDrag(HWND__* window, const std::vector<std::wstring>& paths);

} // namespace bruma::platform
