#pragma once
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include <functional>

#include "core/notification.h"
#include "gfx/surface.h"
#include "platform/notifications.h"

namespace bruma::shell {

// The banner that announces a notification the moment it arrives, under the bar's
// right edge. It is a window of its own that never takes the foreground, so a toast
// cannot steal what the user is typing into. It fades in, lingers, and fades out;
// a click dismisses it early, and the pointer over it holds it open.
//
// Shows the newest arrival only. Several arriving between two ticks are all in the
// Control Center's history; the banner is an announcement, not a queue.
class ToastBanner {
public:
    bool Create(gfx::Device& device, HINSTANCE instance);

    // Driven by the bar's timer. `dpi` and `barPx` place the banner; `allowShow`
    // is false while something else already presents notifications (the Control
    // Center) or the bar is hidden. A notification that arrives then is consumed
    // without a banner, so it does not pop up later.
    void Tick(platform::Notifications& notifications, float dpi, const RECT& barPx,
              bool allowShow);

    bool Visible() const { return visible_; }

    // Do Not Disturb: arrivals are still recorded in the history, but no banner is
    // shown, and one already on screen goes away. Not saved across restarts, since
    // Bruma has no settings store yet.
    bool Quiet() const { return quiet_; }
    void SetQuiet(bool quiet) {
        quiet_ = quiet;
        if (onQuiet_) onQuiet_(quiet);
    }

    // Told whenever Do Not Disturb changes, so the app can silence what the banner
    // cannot: Windows' own sound.
    void SetQuietHandler(std::function<void(bool)> handler) { onQuiet_ = std::move(handler); }

    // Called with the notification when the banner is clicked. The app decides
    // what a click means; the banner only dismisses itself.
    void SetClickHandler(std::function<void(const core::NotificationEntry&)> handler) {
        onClick_ = std::move(handler);
    }

    // Shows a banner of the app's own (not one Windows sent) the next time one can be shown; a click on
    // it runs `onClick` instead of the notification click handler. A newer announcement replaces one still waiting.
    void Announce(const core::NotificationEntry& entry, std::function<void()> onClick) {
        pending_ = entry;
        pendingClick_ = std::move(onClick);
        hasPending_ = true;
    }

private:
    enum class Phase { Idle, Opening, Closing };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);

    void Present(const core::NotificationEntry& entry, float dpi, const RECT& barPx);
    void Dismiss();
    void Paint();
    void BeginMotion(Phase phase);
    void EndMotion();
    float Dpi() const;

    gfx::Device* device_ = nullptr;
    gfx::Surface surface_;
    HWND hwnd_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> app_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> title_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> body_;

    core::ArrivalTracker arrivals_;
    core::NotificationEntry entry_;
    std::function<void(const core::NotificationEntry&)> onClick_;
    std::function<void(bool)> onQuiet_;
    core::NotificationEntry pending_;
    std::function<void()> pendingClick_;
    std::function<void()> ownClick_; // set while the banner on screen is an announcement
    bool hasPending_ = false;
    unsigned revision_ = 0;
    ULONGLONG deadline_ = 0;
    Phase phase_ = Phase::Idle;
    bool visible_ = false;
    bool quiet_ = false;
};

} // namespace bruma::shell
