#include "core/cover.h"

#include <algorithm>
#include <cmath>

namespace bruma::core {

CoverCrop ComputeFillCrop(unsigned sourceWidth, unsigned sourceHeight, int width, int height) {
    const double sw = (std::max)(1u, sourceWidth);
    const double sh = (std::max)(1u, sourceHeight);
    // Scaled until both sides cover the target, whichever side that takes.
    const double fill = (std::max)(width / sw, height / sh);
    CoverCrop crop;
    crop.scaledWidth = (std::max)(width, static_cast<int>(std::lround(sw * fill)));
    crop.scaledHeight = (std::max)(height, static_cast<int>(std::lround(sh * fill)));
    crop.x = (crop.scaledWidth - width) / 2;
    crop.y = (crop.scaledHeight - height) / 2;
    return crop;
}

CoverCrop ComputeCoverCrop(unsigned sourceWidth, unsigned sourceHeight, int px) {
    return ComputeFillCrop(sourceWidth, sourceHeight, px, px);
}

} // namespace bruma::core
