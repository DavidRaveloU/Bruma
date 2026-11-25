#pragma once
#include <windows.h>

namespace bruma::shell {

// A floating panel opened from a bar slot. Every rect is in screen pixels.
class Panel {
public:
    virtual ~Panel() = default;

    // `iconPx` is the slot's pointer target and `barPx` the bar window; the panel
    // places itself under the slot and takes the foreground.
    virtual bool Show(float dpi, const RECT& iconPx, const RECT& barPx) = 0;
    virtual void Hide() = 0;

    // The panel's own bookkeeping flag, which can lag a deactivation.
    virtual bool Visible() const = 0;
    virtual HWND Handle() const = 0;

    // Driven by the bar's 250 ms timer.
    virtual void Tick() = 0;

    // Whether the window is actually on screen, which is what a toggling click
    // must trust: a panel hides itself on deactivation before the click lands.
    virtual bool OnScreen() const { return ::IsWindowVisible(Handle()) != FALSE; }
};

} // namespace bruma::shell
