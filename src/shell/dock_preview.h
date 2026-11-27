#pragma once
#include <windows.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace bruma::gfx {
struct Device;
}
namespace bruma::platform {
class Media;
}

namespace bruma::shell {

// What the card above a Dock icon is about, in screen pixels.
struct PreviewRequest {
    std::wstring entry;                       // the Dock entry; finds the app's media session
    std::vector<unsigned long long> windows;  // the app's windows, topmost first
    int anchorX = 0;                          // the middle of the icon
    int bottomY = 0;                          // where the card's bottom edge goes
    int dockTopY = 0;                         // the top of the Dock's pill, so the pointer can cross the gap
    RECT monitor{};                           // the screen it must stay inside
};

// The card that opens when the pointer rests on an app's icon: a live thumbnail of each of its
// windows to pick from, and, for an app with a media session (Spotify), previous / play / next.
// Windows have no way to read the buttons an app puts on its own taskbar thumbnail, so media
// controls come from the system's media session instead (ADR 0020).
//
// UI thread only, like the Dock that owns it.
class DockPreview {
public:
    DockPreview();
    ~DockPreview();
    DockPreview(const DockPreview&) = delete;
    DockPreview& operator=(const DockPreview&) = delete;

    // `pointerOnDock` says whether the pointer is on the Dock itself; the card stays open while it
    // is, or while it is on the card, and goes away a moment after both stop being true.
    bool Create(HINSTANCE instance, gfx::Device& device, platform::Media* media, std::function<bool()> pointerOnDock);
    void Destroy();

    // Opens the card, or moves and refreshes it when it is open already.
    void Show(const PreviewRequest& request);
    void Hide();
    bool Visible() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::shell
