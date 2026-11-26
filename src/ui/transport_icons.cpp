#include "ui/transport_icons.h"

namespace bruma::ui {

namespace {

// Corners go clockwise from the top-left.
// The triangle is drawn 0.93 wide so that the optical shift below keeps it in the box.
constexpr IconShape kPlayLeft{{{0.0f, 0.0f}, {0.465f, 0.25f}, {0.465f, 0.75f}, {0.0f, 1.0f}}};
constexpr IconShape kPlayRight{{{0.465f, 0.25f}, {0.93f, 0.5f}, {0.93f, 0.5f}, {0.465f, 0.75f}}};
constexpr IconShape kPauseLeft{{{0.12f, 0.0f}, {0.40f, 0.0f}, {0.40f, 1.0f}, {0.12f, 1.0f}}};
constexpr IconShape kPauseRight{{{0.60f, 0.0f}, {0.88f, 0.0f}, {0.88f, 1.0f}, {0.60f, 1.0f}}};

// A triangle's weight sits toward its flat side, so a play triangle centred in its box
// looks pushed to the left; this shifts it back, and fades out as it becomes pause.
constexpr float kPlayOptical = 0.07f;

IconShape Mix(const IconShape& a, const IconShape& b, float t, float shift) {
    IconShape out;
    for (int i = 0; i < 4; ++i) {
        out.corner[i].x = a.corner[i].x + (b.corner[i].x - a.corner[i].x) * t + shift;
        out.corner[i].y = a.corner[i].y + (b.corner[i].y - a.corner[i].y) * t;
    }
    return out;
}

} // namespace

void PlayPauseShapes(float t, IconShape out[2]) {
    const float u = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    const float shift = kPlayOptical * (1.0f - u);
    out[0] = Mix(kPlayLeft, kPauseLeft, u, shift);
    out[1] = Mix(kPlayRight, kPauseRight, u, shift);
}

void SkipShapes(bool next, IconShape out[2]) {
    const IconShape triangle{{{0.0f, 0.0f}, {0.74f, 0.5f}, {0.74f, 0.5f}, {0.0f, 1.0f}}};
    const IconShape bar{{{0.84f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.84f, 1.0f}}};
    out[0] = triangle;
    out[1] = bar;
    if (next) return;
    for (int i = 0; i < 2; ++i) {
        for (IconPoint& point : out[i].corner) point.x = 1.0f - point.x;
    }
}

} // namespace bruma::ui
