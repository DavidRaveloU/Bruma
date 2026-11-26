#pragma once
#include <windows.h>

#include "gfx/surface.h"

namespace bruma::shell {

// The opening and closing every floating panel shares: a fade and a small scale from the
// place the panel hangs from, run by the compositor (ADR 0003), with the theme's panel
// tokens. A panel owns one of these and calls it at four points:
//
//   Show:  Cancel, size the window (hidden), Paint, Prepare, show the window, Open.
//   Hide:  visible_ = false, then `if (!Close(...)) ShowWindow(hwnd_, SW_HIDE)`.
//   Proc:  WM_TIMER goes to OnTimer first.
//
// With animations off (Windows' own switch) Prepare and Open do nothing and Close says
// to hide at once, so a panel behaves as it did without any motion.
class PanelMotion {
public:
    // Before the window is shown, with the finished picture already in the surface:
    // moves it to the start of the motion so the first frame is never the finished panel.
    // `pivotX` is where along the panel's width the scaling is anchored, 0 to 1.
    void Prepare(gfx::Device& device, gfx::Surface& surface, float pivotX);
    // Right after the window is shown: starts opening.
    void Open(HWND hwnd, gfx::Device& device, gfx::Surface& surface);
    // Starts closing. False when nothing animates (animations off, or the window is not
    // up), and then the caller hides the window now. True: the window hides itself when
    // the motion ends.
    bool Close(HWND hwnd, gfx::Device& device, gfx::Surface& surface);
    // Forgets any motion in flight, without touching the window.
    void Cancel(HWND hwnd);
    // WM_TIMER: true when it was this motion's end marker. Hides the window if it was a
    // close.
    bool OnTimer(HWND hwnd, WPARAM timerId);

    // The anchor for a panel that hangs under an icon: where the icon's centre falls
    // along the panel's width, kept inside it.
    static float PivotFor(const RECT& iconPx, int panelLeftPx, int panelWidthPx);

private:
    enum class Phase { Idle, Opening, Closing };

    void Begin(HWND hwnd, gfx::Device& device, gfx::Surface& surface, Phase phase);

    Phase phase_ = Phase::Idle;
    bool animate_ = false;
    float pivotX_ = 1.0f;
};

} // namespace bruma::shell
