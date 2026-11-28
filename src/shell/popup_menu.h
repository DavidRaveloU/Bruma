#pragma once
#include <windows.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace bruma::gfx {
struct Device;
}

namespace bruma::shell {

struct MenuItem {
    int id = 0;
    std::wstring label;
    bool separator = false;
    bool enabled = true;
    bool danger = false; // drawn in red: an action that closes or removes something
    std::wstring glyph;  // a Segoe Fluent Icons character drawn before the label; empty for none
    std::wstring hint;   // the hotkey, right-aligned and dim
    bool checked = false; // the current choice of a group: its glyph takes the accent and a tick follows
};

// A context menu in Bruma's own style (the Dock's glass), which replaces the system's popup menu:
// that one cannot be styled, and it opened behind the Dock. It takes the foreground, so a click
// anywhere else, or Esc, closes it; Up / Down / Enter work too.
//
// UI thread only. `onChoose` runs once, after the menu has closed, with the id of the row.
class PopupMenu {
public:
    PopupMenu();
    ~PopupMenu();
    PopupMenu(const PopupMenu&) = delete;
    PopupMenu& operator=(const PopupMenu&) = delete;

    // `compact` is the tight density (smaller type, rows and padding) the explorer uses.
    bool Create(HINSTANCE instance, gfx::Device& device, bool compact = false);
    void Destroy();

    // Opens the menu above a point: its bottom edge is at `bottomY` and it is centred on
    // `anchorX` (screen pixels), kept inside `monitor`.
    void ShowAbove(std::vector<MenuItem> items, int anchorX, int bottomY, const RECT& monitor,
                   std::function<void(int)> onChoose);
    // Opens the menu next to a control: below `anchor` (screen pixels) with the left edges lined up,
    // or above it when the bottom of `monitor` would cut it off. A point is an anchor of no size.
    // `preferAbove` puts it over the control when it fits, for controls on a bottom bar.
    // `alignRight` lines the right edges up instead, for controls at the right end of a window.
    void ShowAt(std::vector<MenuItem> items, const RECT& anchor, const RECT& monitor, std::function<void(int)> onChoose,
                bool preferAbove = false, bool alignRight = false, int maxRows = 0);
    void Hide();
    bool Visible() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::shell
