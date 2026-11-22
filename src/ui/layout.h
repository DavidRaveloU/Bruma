#pragma once
#include <d2d1.h>

namespace bruma::ui {

// A horizontally repeated row of icon slots. Placing icons through this row keeps
// the spacing formula in one place (layout.cpp) instead of duplicated in paint code.
struct IconRow {
    float x = 0.0f;
    float y = 0.0f;
    float size = 0.0f;
    float gap = 0.0f;
    int count = 0;

    D2D1_RECT_F At(int index) const {
        const float left = x + static_cast<float>(index) * (size + gap);
        return D2D1::RectF(left, y, left + size, y + size);
    }
};

// What the bar can afford to show at a given width. Elements are dropped by
// priority as space shrinks, never squeezed or overlapped.
struct BarContent {
    bool media = true;
    bool workspaceDots = true;
    bool clipboard = true;
    bool clockDate = true;
    int systemIcons = 4;
};

// Every rect the bar paints, in DIPs. Pure math: no device, no window.
// Hidden elements are left at {0,0,0,0}: check `content` before painting.
struct BarLayout {
    BarContent content{};

    D2D1_RECT_F bar{};
    D2D1_RECT_F leftPill{};
    D2D1_RECT_F systemPill{};
    D2D1_RECT_F clock{};
    D2D1_RECT_F power{};

    D2D1_RECT_F albumArt{};
    D2D1_RECT_F pauseButton{};
    D2D1_RECT_F play{};

    D2D1_POINT_2F accentDot{};
    D2D1_POINT_2F workspaceDot[2]{};
    D2D1_RECT_F clipboard{};

    IconRow systemIcons{};

    float dotsX0 = 0.0f;
    float dotsY = 0.0f;
    float dotsStep = 0.0f;
    float dotsRadius = 0.0f;
    float dotsRadiusAccent = 0.0f;
    int dotsCount = 0;
    int dotsAccentIndex = 0;

    float midY = 0.0f;
    float pillTop = 0.0f;
    float pillBottom = 0.0f;
};

// Breakpoints are in DIPs, so they behave the same at 100% and 300% scaling.
BarContent ContentForWidth(float widthDip);

// `widthDip` / `heightDip` are the surface size in DIPs.
BarLayout ComputeBarLayout(float widthDip, float heightDip);

} // namespace bruma::ui
