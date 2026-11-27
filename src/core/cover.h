#pragma once

namespace bruma::core {

// How a cover of any proportions fills a square of `px` pixels without being squashed:
// scaled until its shorter side is `px`, then the middle of the longer side cropped.
struct CoverCrop {
    int scaledWidth = 0;
    int scaledHeight = 0;
    int x = 0; // the crop's origin, in the scaled image
    int y = 0;
};

CoverCrop ComputeCoverCrop(unsigned sourceWidth, unsigned sourceHeight, int px);

// The same for a rectangle of any proportions: a wallpaper thumbnail is 16:9.
CoverCrop ComputeFillCrop(unsigned sourceWidth, unsigned sourceHeight, int width, int height);

} // namespace bruma::core
