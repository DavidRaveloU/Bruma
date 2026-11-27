#include "check.h"

#include "core/cover.h"

using namespace bruma::core;

void RunCoverTests() {
    // A square cover is only scaled.
    CoverCrop square = ComputeCoverCrop(640, 640, 128);
    CHECK(square.scaledWidth == 128 && square.scaledHeight == 128);
    CHECK(square.x == 0 && square.y == 0);

    // A wide one (a video thumbnail) is cropped from the middle of its width.
    CoverCrop wide = ComputeCoverCrop(1280, 720, 128);
    CHECK(wide.scaledHeight == 128);
    CHECK(wide.scaledWidth == 228);
    CHECK(wide.x == (228 - 128) / 2 && wide.y == 0);

    // A tall one, from the middle of its height.
    CoverCrop tall = ComputeCoverCrop(500, 1000, 128);
    CHECK(tall.scaledWidth == 128 && tall.scaledHeight == 256);
    CHECK(tall.x == 0 && tall.y == 64);

    // A small cover is scaled up to fill, and a missing size cannot divide by zero.
    CoverCrop small = ComputeCoverCrop(64, 64, 128);
    CHECK(small.scaledWidth == 128 && small.scaledHeight == 128);
    CoverCrop none = ComputeCoverCrop(0, 0, 128);
    CHECK(none.scaledWidth >= 128 && none.scaledHeight >= 128);
    CHECK(none.x >= 0 && none.y >= 0);

    // The crop always fits inside the scaled image.
    for (unsigned w = 16; w <= 4000; w += 137) {
        for (unsigned h = 16; h <= 4000; h += 211) {
            const CoverCrop c = ComputeCoverCrop(w, h, 128);
            CHECK(c.x >= 0 && c.y >= 0);
            CHECK(c.x + 128 <= c.scaledWidth && c.y + 128 <= c.scaledHeight);
        }
    }
}
