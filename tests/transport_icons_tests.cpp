#include "check.h"

#include "core/motion.h"
#include "ui/transport_icons.h"

using bruma::ui::IconShape;
using bruma::ui::PlayPauseShapes;
using bruma::ui::SkipShapes;

namespace {

bool InUnitSquare(const IconShape& shape) {
    for (const auto& p : shape.corner) {
        if (p.x < 0.0f || p.x > 1.0f || p.y < 0.0f || p.y > 1.0f) return false;
    }
    return true;
}

void CheckPlayPause() {
    IconShape play[2];
    IconShape pause[2];
    PlayPauseShapes(0.0f, play);
    PlayPauseShapes(1.0f, pause);

    // Play is a triangle: its right half closes to a point, and both halves lean on the
    // vertical middle line, shifted a little to the right for the eye.
    CHECK(play[1].corner[1].x > play[0].corner[1].x);
    CHECK(play[1].corner[1].y == play[1].corner[2].y);
    // Pause is two bars of the full height, with a gap between them.
    CHECK(pause[0].corner[0].y == 0.0f && pause[0].corner[3].y == 1.0f);
    CHECK(pause[1].corner[0].y == 0.0f && pause[1].corner[3].y == 1.0f);
    CHECK(pause[0].corner[1].x < pause[1].corner[0].x);

    // Every moment of the morph stays inside the icon's box, and each corner moves
    // steadily from its play position to its pause one.
    float previousX = play[0].corner[1].x;
    for (int step = 0; step <= 20; ++step) {
        const float t = static_cast<float>(step) / 20.0f;
        IconShape shapes[2];
        PlayPauseShapes(t, shapes);
        CHECK(InUnitSquare(shapes[0]) && InUnitSquare(shapes[1]));
        if (step > 0) CHECK(shapes[0].corner[1].x <= previousX);
        previousX = shapes[0].corner[1].x;
    }
    // Out-of-range input clamps instead of overshooting.
    IconShape low[2];
    IconShape high[2];
    PlayPauseShapes(-3.0f, low);
    PlayPauseShapes(7.0f, high);
    CHECK(low[0].corner[0].x == play[0].corner[0].x);
    CHECK(high[0].corner[0].x == pause[0].corner[0].x);
}

void CheckSkip() {
    IconShape next[2];
    IconShape previous[2];
    SkipShapes(true, next);
    SkipShapes(false, previous);
    for (int i = 0; i < 2; ++i) {
        CHECK(InUnitSquare(next[i]) && InUnitSquare(previous[i]));
        for (int c = 0; c < 4; ++c) {
            CHECK(previous[i].corner[c].x == 1.0f - next[i].corner[c].x);
            CHECK(previous[i].corner[c].y == next[i].corner[c].y);
        }
    }
    // Next points right: the tip of the triangle is to the right of its base, and the
    // bar lies beyond the tip.
    CHECK(next[0].corner[1].x > next[0].corner[0].x);
    CHECK(next[1].corner[0].x > next[0].corner[1].x);
}

void CheckMotionHelpers() {
    using namespace bruma::core;
    CHECK(EaseOutCubic(0.0f) == 0.0f);
    CHECK(EaseOutCubic(1.0f) == 1.0f);
    CHECK(EaseOutCubic(0.5f) > 0.5f); // fast at the start
    CHECK(EaseOutCubic(2.0f) == 1.0f);
    CHECK(EaseOutCubic(-1.0f) == 0.0f);

    Transition idle;
    CHECK(idle.Progress(123) == 1.0f && !idle.Running(123));
    Transition t;
    t.Start(1000, 200);
    CHECK(t.Progress(1000) == 0.0f && t.Running(1000));
    CHECK(t.Running(1199) && !t.Running(1200));
    CHECK(t.Progress(1200) == 1.0f);

    CHECK(Approach(0.0f, 1.0f, 50, 200) == 0.25f);
    CHECK(Approach(0.9f, 1.0f, 500, 200) == 1.0f);
    CHECK(Approach(1.0f, 0.0f, 100, 200) == 0.5f);
    CHECK(Approach(0.2f, 0.0f, 500, 200) == 0.0f);
    CHECK(Approach(0.3f, 0.8f, 10, 0) == 0.8f);
}

} // namespace

void RunTransportIconTests() {
    CheckPlayPause();
    CheckSkip();
    CheckMotionHelpers();
}
