#pragma once
#include <windows.h>

#include <functional>
#include <memory>
#include <string>

namespace bruma::gfx {
struct Device;
}
namespace bruma::platform {
class Media;
class SettingsStore;
class WindowsTaskbar;
} // namespace bruma::platform

namespace bruma::shell {

// The Dock: a pill at the bottom of the primary monitor with the apps the user pinned and the
// apps that are open, a dot under each one that runs. A click starts, brings forward, or puts
// away an app; a right click pins it, unpins it or closes it. It takes the bottom of the work
// area for itself so maximised windows stop above it (ADR 0019, ADR 0020).
//
// It lives in Bruma's process and on its UI thread (ADR 0017). Pinned apps are the setting
// `dock.pinned`; `dock.enabled=0` keeps it from starting.
class Dock {
public:
    Dock();
    ~Dock();
    Dock(const Dock&) = delete;
    Dock& operator=(const Dock&) = delete;

    // `taskbar` is told that the Dock owns the bottom edge; `media` gives the preview card the
    // controls of an app that plays something. Both may be null.
    bool Start(HINSTANCE instance, gfx::Device& device, platform::SettingsStore& settings,
               platform::WindowsTaskbar* taskbar, platform::Media* media);
    // Gives the bottom of the screen back and closes the window.
    void Stop();
    void Repaint();
    // Reads the dock settings again (size, magnification, which apps) and lays out.
    void Reload(); // after a theme change
    // What a click on the Recycle Bin does: opens `path` (the explorer's name for the bin). Without it the
    // Windows explorer is used.
    void SetOpenFolder(std::function<void(const std::wstring&)> open);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::shell
