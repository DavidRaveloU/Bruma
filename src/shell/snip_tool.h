#pragma once
#include <windows.h>

#include <memory>

namespace bruma::shell {

// The screenshot tool behind Win+Shift+S. The screen is frozen at the instant of the shortcut
// and an overlay shows that picture dimmed, with a bar to pick what to capture: a region
// (drag), a window (click it) or a whole screen (click). The result goes to the clipboard and
// to Pictures\Screenshots, and a thumbnail of it slides in at the corner.
//
// It runs on a thread of its own, with its own windows and message loop (ADR 0017), so a slow
// capture never freezes the bar and the bar never delays the overlay. Everything it holds, the
// frozen picture included, is released when the overlay closes.
class SnipTool {
public:
    SnipTool();
    ~SnipTool();
    SnipTool(const SnipTool&) = delete;
    SnipTool& operator=(const SnipTool&) = delete;

    bool Start(HINSTANCE instance);
    void Stop();

    // Opens the overlay (or closes it when it is already open). Safe from any thread.
    void Trigger();

    // `save`: write a PNG to the screenshots folder. `clipboard`: copy the picture to the clipboard.
    // `thumbnail`: show the corner thumbnail afterwards. Holding Ctrl when the capture is taken keeps
    // it off the disk and always copies it, so a capture never goes nowhere.
    void SetOptions(bool save, bool thumbnail, bool clipboard);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::shell
