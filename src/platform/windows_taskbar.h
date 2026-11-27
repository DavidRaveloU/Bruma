#pragma once
#include <memory>

namespace bruma::platform {

// Keeps Explorer's taskbar off the screen while Bruma runs, so the dock is the only one.
//
// Explorer owns the taskbar windows and cannot be asked to stop drawing them, so Bruma hides them
// and hides them again the moment Windows shows one (the Win key, a notification, Explorer
// restarting). It also turns off what would still give the taskbar a presence: autohide, whose
// reveal strip answers the mouse, and "show taskbar on all monitors", which makes a second one on
// every other screen.
//
// Everything changed is put back on Shutdown. What was changed is kept on disk, so a crash or a
// killed process is repaired by BrumaGuard, by the next start of Bruma, or at the next sign-in
// through a RunOnce entry that exists only while something is changed.
class WindowsTaskbar {
public:
    WindowsTaskbar();
    ~WindowsTaskbar();
    WindowsTaskbar(const WindowsTaskbar&) = delete;
    WindowsTaskbar& operator=(const WindowsTaskbar&) = delete;

    // Must run on the thread that pumps messages: the window hook is delivered through it.
    bool Init();
    void Shutdown();

    // Gives back the screen edge the hidden taskbar still reserves. Explorer keeps the space of a
    // hidden taskbar and may take back what was reclaimed (a display or settings change), so
    // the app calls this again on WM_SETTINGCHANGE / WM_DISPLAYCHANGE. Only an edge where the work
    // area ends exactly at the taskbar is touched, so whatever else reserves space stays.
    void ReclaimWorkArea();

    // Tells the taskbar that something else (the Dock) reserves the bottom edge, so ReclaimWorkArea
    // leaves it alone.
    void SetBottomOwned(bool owned);

    // Puts back whatever a past run left changed and shows the taskbar, without hiding
    // anything. What the guard and `Bruma.exe --repair-banners` run after a killed run.
    void Repair();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::platform
