#pragma once
#include <memory>

namespace bruma::platform {

// Keeps Windows from drawing its own toast banners, so Bruma's can take their
// place. The notifications themselves still reach the notification centre, which
// is what platform::Notifications reads.
//
// Two layers, because neither alone is enough:
//  - ShowBanner=0 in each app's notification settings, which is the switch
//    Windows' own Settings page flips. Clean (no window involved), but an app has
//    no key until its first toast, so that first one is not covered.
//  - A window hook that moves a banner Windows still shows off screen.
//
// Everything changed is put back on Shutdown. The list of what was changed is kept
// on disk, so a crash or a killed process is repaired by the next start of Bruma,
// or by the next sign-in through a RunOnce entry that exists only while something
// is changed.
class ToastSuppressor {
public:
    ToastSuppressor();
    ~ToastSuppressor();
    ToastSuppressor(const ToastSuppressor&) = delete;
    ToastSuppressor& operator=(const ToastSuppressor&) = delete;

    // Must run on the thread that pumps messages: the window hook is delivered
    // through its message loop.
    bool Init();
    void Shutdown();

    // Puts back whatever a past run left changed, then returns, without starting
    // anything. What `Bruma.exe --repair-banners` runs at sign-in after a killed run.
    void Repair();

    // Turns Windows' notification sounds off for every app, or back to what they
    // were. Do Not Disturb uses it: hiding a banner does not silence its sound.
    // Safe from any thread; undone on Shutdown and repaired after a crash.
    void MuteSound(bool mute);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace bruma::platform
