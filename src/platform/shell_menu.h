#pragma once
#include <memory>
#include <string>
#include <vector>

struct HWND__;

namespace bruma::platform {

// One entry of the shell's context menu, read into plain data so a window can draw it its own way.
struct ShellMenuItem {
    std::wstring label;  // without the accelerator '&' and the hotkey text
    std::wstring verb;   // lowercase canonical verb such as "open" or "delete"; empty when the shell has none
    unsigned id = 0;     // what Invoke takes
    bool separator = false;
    bool disabled = false;
    std::vector<ShellMenuItem> children; // a submenu (Open with, Send to, New)
};

// The shell's own context menu (Open with, Send to, Properties, and whatever programs add, such as an
// archiver or Git), held as data. It keeps the shell objects alive until it is destroyed.
// UI thread only (the thread that opened it): shell menus belong to it.
class ShellMenu {
public:
    ~ShellMenu();
    ShellMenu(const ShellMenu&) = delete;
    ShellMenu& operator=(const ShellMenu&) = delete;

    // The menu of `paths`, which all live in `folder`; with no paths, the menu of the folder's empty
    // space. `extended` is Shift held: the longer menu. Null when the shell gave none.
    static std::shared_ptr<ShellMenu> Open(HWND__* owner, const std::wstring& folder, const std::vector<std::wstring>& paths,
                                           bool extended);

    const std::vector<ShellMenuItem>& Items() const;

    // Runs an entry. (x, y) are screen pixels, where the menu was opened.
    void Invoke(unsigned id, long x, long y);

private:
    ShellMenu();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::platform
