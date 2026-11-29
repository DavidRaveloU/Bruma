#pragma once
#include <windows.h>

#include <memory>

#include "core/hotkey.h"

namespace bruma::platform {

// Global shortcuts, including the ones Windows keeps for itself (Win+Shift+S), which
// RegisterHotKey cannot take. A low-level keyboard hook on a thread of its own, at high
// priority: Windows holds every key press of the whole machine until the hook answers, so
// the hook does a table lookup and a PostMessage and nothing else (see ADR 0017).
//
// A shortcut that fires is posted to `notify` as `message`, with the chord's id in wParam.
// The table is fixed before Start().
class Hotkeys {
public:
    Hotkeys();
    ~Hotkeys();
    Hotkeys(const Hotkeys&) = delete;
    Hotkeys& operator=(const Hotkeys&) = delete;

    void Add(const core::Chord& chord);
    void AddWinTap(int id);
    void Clear(); // empties the table; only while stopped
    bool Start(HWND notify, UINT message);
    void Stop();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::platform
