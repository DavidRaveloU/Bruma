#include "check.h"

#include <cmath>

#include "core/marquee.h"

using namespace bruma::core;

void RunMarqueeTests() {
    // A line that fits never moves.
    CHECK(MarqueeOffset(0, 100.0f, 150.0f) == 0.0f);
    CHECK(MarqueeOffset(99999, 150.0f, 150.0f) == 0.0f);
    CHECK(MarqueeOffset(-5, 300.0f, 150.0f) == 0.0f);

    // One that does not waits, then moves at the speed.
    CHECK(MarqueeOffset(0, 300.0f, 150.0f) == 0.0f);
    CHECK(MarqueeOffset(kMarqueeWaitMs - 1, 300.0f, 150.0f) == 0.0f);
    const float after1s = MarqueeOffset(kMarqueeWaitMs + 1000, 300.0f, 150.0f);
    CHECK(std::fabs(after1s - kMarqueeSpeedDipPerSec) < 0.01f);

    // It reaches the repeat and starts over from the wait, with no value past the period.
    const float travel = MarqueePeriodDip(300.0f);
    CHECK(travel == 300.0f + kMarqueeGapDip);
    const long long scrollMs = static_cast<long long>(travel / kMarqueeSpeedDipPerSec * 1000.0f);
    const long long period = kMarqueeWaitMs + scrollMs;
    CHECK(MarqueeOffset(period, 300.0f, 150.0f) == 0.0f);
    CHECK(MarqueeOffset(period + kMarqueeWaitMs - 1, 300.0f, 150.0f) == 0.0f);
    for (long long t = 0; t < 3 * period; t += 97) {
        const float offset = MarqueeOffset(t, 300.0f, 150.0f);
        CHECK(offset >= 0.0f && offset <= travel);
    }
}
