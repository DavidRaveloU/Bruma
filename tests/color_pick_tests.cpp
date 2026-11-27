#include "check.h"

#include <cstdlib>

#include "core/color_pick.h"

using namespace bruma::core;

void RunColorPickTests() {
    // Hex is upper case, zero padded, six digits.
    CHECK(FormatHex({30, 144, 255}) == L"#1E90FF");
    CHECK(FormatHex({0, 0, 0}) == L"#000000");
    CHECK(FormatHex({255, 255, 255}) == L"#FFFFFF");
    CHECK(FormatHex({1, 2, 3}) == L"#010203");
    CHECK(FormatRgb({30, 144, 255}) == L"rgb(30, 144, 255)");

    // HSL: primaries, greys, and a hue past the wrap (pink, on the magenta side of red).
    CHECK(FormatHsl({255, 0, 0}) == L"hsl(0, 100%, 50%)");
    CHECK(FormatHsl({0, 255, 0}) == L"hsl(120, 100%, 50%)");
    CHECK(FormatHsl({0, 0, 255}) == L"hsl(240, 100%, 50%)");
    CHECK(FormatHsl({30, 144, 255}) == L"hsl(210, 100%, 56%)");
    CHECK(FormatHsl({128, 128, 128}) == L"hsl(0, 0%, 50%)");
    CHECK(FormatHsl({0, 0, 0}) == L"hsl(0, 0%, 0%)");
    CHECK(FormatHsl({255, 255, 255}) == L"hsl(0, 0%, 100%)");
    CHECK(FormatHsl({255, 0, 128}) == L"hsl(330, 100%, 50%)");

    // Text contrast: dark text on light colours, light text on dark ones.
    CHECK(PrefersDarkText({255, 255, 255}));
    CHECK(PrefersDarkText({255, 255, 0}));
    CHECK(!PrefersDarkText({0, 0, 0}));
    CHECK(!PrefersDarkText({30, 40, 120}));

    // The loupe shows an odd square centred on the pointer.
    const SnipRect source = LoupeSource({100, 50});
    CHECK(source.Width() == kLoupeCells && source.Height() == kLoupeCells);
    CHECK(source.Contains({100, 50}));
    CHECK(100 - source.left == source.right - 1 - 100);
    CHECK(50 - source.top == source.bottom - 1 - 50);

    // The grid is centred on the pointer: its middle cell's centre is the pointer pixel's centre,
    // for odd and even cell sizes and at negative coordinates.
    for (const int cell : {12, 13, 16, 19}) {
        for (const SnipPoint p : {SnipPoint{100, 50}, SnipPoint{0, 0}, SnipPoint{-7, 300}}) {
            const SnipRect grid = LoupeGrid(p, cell);
            CHECK(grid.Width() == kLoupeCells * cell && grid.Height() == kLoupeCells * cell);
            const int mid = kLoupeCells / 2;
            const int cellLeft = grid.left + mid * cell;
            const int cellTop = grid.top + mid * cell;
            // The pointer pixel lies inside the middle cell, within half a pixel of its centre.
            CHECK(p.x >= cellLeft && p.x < cellLeft + cell);
            CHECK(p.y >= cellTop && p.y < cellTop + cell);
            CHECK(std::abs(2 * cellLeft + cell - (2 * p.x + 1)) <= 1);
            CHECK(std::abs(2 * cellTop + cell - (2 * p.y + 1)) <= 1);
        }
    }

    // The labels go under the grid, or above it when the monitor has no room below.
    const SnipRect screen{0, 0, 1920, 1080};
    const SnipRect grid = LoupeGrid({500, 500}, 13);
    CHECK(LabelStackTop(grid, 70, 6, screen) == grid.bottom + 6);
    const SnipRect low = LoupeGrid({500, 1060}, 13);
    CHECK(LabelStackTop(low, 70, 6, screen) == low.top - 6 - 70);
    // Exactly enough room below still goes below.
    const SnipRect fit{0, 0, 1920, grid.bottom + 6 + 70};
    CHECK(LabelStackTop(grid, 70, 6, fit) == grid.bottom + 6);
}
