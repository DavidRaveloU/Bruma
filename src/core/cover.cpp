#include "core/cover.h"

#include <algorithm>
#include <cmath>

namespace bruma::core {

CoverCrop ComputeCoverCrop(unsigned sourceWidth, unsigned sourceHeight, int px) {
    const double width = (std::max)(1u, sourceWidth);
    const double height = (std::max)(1u, sourceHeight);
    const double fill = px / (std::min)(width, height);
    CoverCrop crop;
    crop.scaledWidth = (std::max)(px, static_cast<int>(std::lround(width * fill)));
    crop.scaledHeight = (std::max)(px, static_cast<int>(std::lround(height * fill)));
    crop.x = (crop.scaledWidth - px) / 2;
    crop.y = (crop.scaledHeight - px) / 2;
    return crop;
}

} // namespace bruma::core
