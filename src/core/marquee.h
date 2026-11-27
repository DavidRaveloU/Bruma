#pragma once

namespace bruma::core {

// A line that does not fit its box scrolls like a ticker: it waits at the start, runs left
// until the whole of it has passed (a gap, then the same line again follows it, so the
// loop has no jump), and starts over. All in DIP and milliseconds.
inline constexpr long long kMarqueeWaitMs = 1800;
inline constexpr float kMarqueeSpeedDipPerSec = 40.0f;
inline constexpr float kMarqueeGapDip = 48.0f;

// How far the line has moved left `elapsedMs` after it began; 0 when it fits.
float MarqueeOffset(long long elapsedMs, float textWidth, float boxWidth);

// The distance from the start of the line to its repeat, which is where the second copy
// is drawn.
float MarqueePeriodDip(float textWidth);

} // namespace bruma::core
