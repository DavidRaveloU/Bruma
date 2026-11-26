#pragma once

namespace bruma::ui {

struct IconPoint {
    float x = 0.0f;
    float y = 0.0f;
};

// A convex polygon of three or four corners, in the unit square (0,0 top-left; 1,1
// bottom-right). Three-corner shapes repeat their last point so every shape has four.
struct IconShape {
    IconPoint corner[4];
};

// The play and pause icons as two shapes that morph into each other: at 0 they are the
// two halves of a play triangle, at 1 the two bars of pause, and in between each corner
// travels in a straight line, so the triangle splits and straightens like Apple's.
// Pure geometry, so the caller scales it to any size and a test can pin it.
void PlayPauseShapes(float t, IconShape out[2]);

// Skip icons: a triangle and the bar it runs into. `next` points right with the bar on
// the right; previous is the mirror image.
void SkipShapes(bool next, IconShape out[2]);

} // namespace bruma::ui
