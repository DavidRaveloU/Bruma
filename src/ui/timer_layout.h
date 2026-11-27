#pragma once
#include <d2d1.h>

namespace bruma::ui {

// Rows beyond this get no geometry; it matches core::TimerSet::kMaxTimers.
inline constexpr int kTimerRows = 8;
// The quick-start chips of the composer: 1, 3, 5, 10, 15 and 30 minutes.
inline constexpr int kTimerPresets = 6;
inline constexpr int kTimerPresetMinutes[kTimerPresets] = {1, 3, 5, 10, 15, 30};

// One running, paused or ringing timer. For a ringing one, `snooze` covers the room of
// `minus` and `plus` together.
struct TimerRowRects {
    D2D1_RECT_F row{};
    D2D1_RECT_F ring{};  // the ring and, inside it, the pause / resume button
    D2D1_RECT_F time{};  // the remaining time, large
    D2D1_RECT_F label{}; // the label, small, under the time
    D2D1_RECT_F minus{}; // -1 min
    D2D1_RECT_F plus{};  // +1 min
    D2D1_RECT_F snooze{};
    D2D1_RECT_F remove{};
};

// Where a new timer is made: the time typed in, a line of help, the quick chips, an optional label and
// the Start button.
struct TimerComposerRects {
    D2D1_RECT_F display{};
    D2D1_RECT_F segment[3]{}; // hours, minutes and seconds inside the display
    D2D1_RECT_F hint{}; // one line under the display that says how to type a time
    D2D1_RECT_F preset[kTimerPresets]{};
    D2D1_RECT_F labelField{};
    D2D1_RECT_F start{};
};

// The timer page's geometry, relative to the page's own top-left corner and as wide
// as the island panel.
struct TimerLayout {
    float widthDip = 0.0f;
    float heightDip = 0.0f;
    TimerRowRects row[kTimerRows]{};
    int rowCount = 0;
    bool hasComposer = false;
    TimerComposerRects composer{};
};

// Pure geometry, no GPU. `timers` rows (at most kTimerRows) from the top, then, when
// `composer` is set, the place to make a new one. The composer is left out when the
// set is full, so the page does not offer what it would refuse.
TimerLayout ComputeTimerLayout(int timers, bool composer);

} // namespace bruma::ui
