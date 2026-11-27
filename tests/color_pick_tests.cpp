#include "check.h"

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

    // The loupe sits below and right of the pointer, flips at the edges, and always fits.
    const SnipRect screen{0, 0, 1920, 1080};
    CHECK(LoupePlacement({100, 100}, 150, 20, screen) == (SnipRect{120, 120, 270, 270}));
    CHECK(LoupePlacement({1900, 100}, 150, 20, screen) == (SnipRect{1730, 120, 1880, 270}));
    CHECK(LoupePlacement({100, 1070}, 150, 20, screen) == (SnipRect{120, 900, 270, 1050}));
    CHECK(LoupePlacement({1919, 1079}, 150, 20, screen) == (SnipRect{1749, 909, 1899, 1059}));
    // A monitor that starts at a negative coordinate, and one too small for the box.
    const SnipRect left{-1280, 0, 0, 1024};
    const SnipRect box = LoupePlacement({-5, 10}, 150, 20, left);
    CHECK(box.left >= left.left && box.right <= left.right);
    const SnipRect tiny{0, 0, 100, 100};
    const SnipRect squeezed = LoupePlacement({50, 50}, 150, 20, tiny);
    CHECK(squeezed.left == 0 && squeezed.top == 0);
}
