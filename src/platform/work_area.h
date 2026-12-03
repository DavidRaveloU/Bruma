#pragma once
#include <windows.h>

namespace bruma::platform {

// Takes `px` from the bottom of the primary monitor's work area, so that maximised windows stop
// above the Dock. Set directly with SPI_SETWORKAREA and not as an appbar: Explorer's hidden
// taskbar is still registered at the bottom edge and would push an appbar up (ADR 0019). Does
// nothing when the work area already ends there. Returns whether anything changed.
bool ReserveBottomOfPrimary(int px);

// Gives the bottom of the primary monitor back (the work area ends at the monitor's edge).
void ReleaseBottomOfPrimary();

// Keeps `px` free at the left and the right of the primary monitor's work area (0 gives it back),
// so maximised windows stop short of the screen edges, as the bar does. The windows stay truly
// maximised: the system just maximises them into a narrower work area. Survives later changes of
// the bottom edge; call ReapplySideMargins when something else recomputed the work area.
void SetPrimarySideMargins(int px);
void ReapplySideMargins();

// Tells every maximised window of another process to refit the work area, which is what the
// broadcast would do; the broadcast itself makes Explorer recompute and undo the change.
// Sets the strip kept free at the top of the primary work area (0 gives it back). The appbar alone is not
// enough after the bar is turned off and on: Explorer sees the same position and leaves the work area as it is.
void SetTopOfPrimary(int px);

void RefitMaximisedWindows();

} // namespace bruma::platform
