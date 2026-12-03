#pragma once
#include <string>
#include <vector>

namespace bruma::core {

// What the Dock shows, decided without any window or GPU: the apps the user pinned, then the
// apps that are open and not pinned. An app is named by an "entry": the path of its exe for a
// classic program, or "shell:AppsFolder\<AppUserModelID>" for a packaged one. The same string
// launches it, finds its icon and is what is saved when it is pinned.

// A top-level window of an open app, as the platform layer reads it.
struct DockWindow {
    unsigned long long handle = 0;
    std::wstring exePath;  // the process that owns the window (the real app for a hosted one)
    std::wstring packaged; // the AppUserModelID of a packaged app; empty for a classic program
    bool minimized = false;
    bool active = false; // the foreground window
};

// One icon in the Dock.
struct DockItem {
    std::wstring entry;
    std::wstring label;
    bool pinned = false;
    bool running() const { return !windows.empty(); }
    bool active = false;                       // one of its windows is in front
    std::vector<unsigned long long> windows;   // topmost first
    bool trash = false;                        // the Recycle Bin, which is not an app: no pin, no windows
    bool trashFull = false;                    // ...and it holds something (its icon changes)
};

// The Recycle Bin's place in the shell, which is also what names its icon.
inline constexpr wchar_t kDockTrashEntry[] = L"::{645FF040-5081-101B-9F08-00AA002F954E}";

inline constexpr size_t kMaxDockPins = 24;

// The entry that names the app behind a window.
std::wstring EntryOf(const DockWindow& window);

// What an entry shows as its name: a file name without ".exe", or the app part of an AUMID.
std::wstring LabelOf(const std::wstring& entry);

// Whether two entries name the same app (paths and ids are not case sensitive).
bool SameEntry(const std::wstring& a, const std::wstring& b);

// Pinned apps, in order, then the open apps that are not pinned. `windows` is topmost first.
// `openOrder` remembers the order the unpinned apps were first seen in, so that icons do not
// shuffle as the user switches windows; it is read and updated here (an app that closed is
// dropped, a new one is added at the end).
std::vector<DockItem> BuildDockItems(const std::vector<std::wstring>& pins,
                                     const std::vector<DockWindow>& windows,
                                     std::vector<std::wstring>& openOrder);

// The pinned entries saved as one setting value, and back. Entries are separated by '|', which no
// path or AppUserModelID holds. Duplicates and blanks are dropped; at most kMaxDockPins are kept.
std::string FormatDockPins(const std::vector<std::wstring>& pins);
std::vector<std::wstring> ParseDockPins(const std::string& utf8);

// Pins `entry` (at the end) when it is not pinned, unpins it when it is.
std::vector<std::wstring> TogglePin(std::vector<std::wstring> pins, const std::wstring& entry);

// Moves the pin at `from` so that it ends up at `to` (the others keep their order). Out-of-range
// or equal positions change nothing.
std::vector<std::wstring> MovePin(std::vector<std::wstring> pins, int from, int to);

// What a click on an item does.
enum class DockClick {
    Launch,   // not running: start it
    Activate, // running, not in front: bring it forward (a minimised window is restored first)
    Minimise, // running, in front, one window: put it away
    Cycle,    // running, in front, several windows: bring the next one forward
};
DockClick ClickAction(const DockItem& item);

} // namespace bruma::core
