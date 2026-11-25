#include "core/brightness.h"

#include <algorithm>
#include <cmath>

namespace bruma::core {

float ClampBrightness(float level) { return std::clamp(level, kMinBrightness, 1.0f); }

float BrightnessFromRaw(unsigned raw, unsigned lo, unsigned hi) {
    if (hi <= lo) return 0.0f;
    const unsigned clamped = std::clamp(raw, lo, hi);
    return static_cast<float>(clamped - lo) / static_cast<float>(hi - lo);
}

unsigned BrightnessToRaw(float level, unsigned lo, unsigned hi) {
    if (hi <= lo) return lo;
    const float clamped = std::clamp(level, 0.0f, 1.0f);
    return lo + static_cast<unsigned>(std::lround(clamped * static_cast<float>(hi - lo)));
}

} // namespace bruma::core
