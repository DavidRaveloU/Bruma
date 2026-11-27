#include "core/marquee.h"

namespace bruma::core {

float MarqueePeriodDip(float textWidth) { return textWidth + kMarqueeGapDip; }

float MarqueeOffset(long long elapsedMs, float textWidth, float boxWidth) {
    if (textWidth <= boxWidth || elapsedMs < 0) return 0.0f;
    const float travel = MarqueePeriodDip(textWidth);
    const long long scrollMs =
        static_cast<long long>(travel / kMarqueeSpeedDipPerSec * 1000.0f);
    const long long t = elapsedMs % (kMarqueeWaitMs + scrollMs);
    if (t < kMarqueeWaitMs) return 0.0f;
    return static_cast<float>(t - kMarqueeWaitMs) * kMarqueeSpeedDipPerSec / 1000.0f;
}

} // namespace bruma::core
