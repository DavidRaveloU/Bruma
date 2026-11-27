#include "core/color_pick.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace bruma::core {

namespace {

double Linear(std::uint8_t channel) {
    const double c = channel / 255.0;
    return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

} // namespace

std::wstring FormatHex(Rgb colour) {
    wchar_t text[16];
    swprintf_s(text, L"#%02X%02X%02X", colour.r, colour.g, colour.b);
    return text;
}

std::wstring FormatRgb(Rgb colour) {
    return L"rgb(" + std::to_wstring(colour.r) + L", " + std::to_wstring(colour.g) + L", " +
           std::to_wstring(colour.b) + L")";
}

std::wstring FormatHsl(Rgb colour) {
    const double r = colour.r / 255.0;
    const double g = colour.g / 255.0;
    const double b = colour.b / 255.0;
    const double high = std::max({r, g, b});
    const double low = std::min({r, g, b});
    const double lightness = (high + low) / 2.0;
    double hue = 0.0;
    double saturation = 0.0;
    if (high != low) {
        const double delta = high - low;
        saturation = lightness > 0.5 ? delta / (2.0 - high - low) : delta / (high + low);
        if (high == r) hue = (g - b) / delta + (g < b ? 6.0 : 0.0);
        else if (high == g) hue = (b - r) / delta + 2.0;
        else hue = (r - g) / delta + 4.0;
        hue *= 60.0;
    }
    const int h = static_cast<int>(std::lround(hue)) % 360;
    return L"hsl(" + std::to_wstring(h) + L", " + std::to_wstring(std::lround(saturation * 100.0)) + L"%, " +
           std::to_wstring(std::lround(lightness * 100.0)) + L"%)";
}

bool PrefersDarkText(Rgb colour) {
    const double luminance = 0.2126 * Linear(colour.r) + 0.7152 * Linear(colour.g) + 0.0722 * Linear(colour.b);
    // Dark text wins when its contrast against the colour beats white's.
    return (luminance + 0.05) / 0.05 > 1.05 / (luminance + 0.05);
}

SnipRect LoupeSource(SnipPoint p) {
    const int half = kLoupeCells / 2;
    return {p.x - half, p.y - half, p.x - half + kLoupeCells, p.y - half + kLoupeCells};
}

SnipRect LoupeGrid(SnipPoint p, int cell) {
    const int half = kLoupeCells / 2;
    // The middle cell is [half * cell, (half + 1) * cell) from the left; its centre is put on the
    // pointer pixel's centre.
    const int left = p.x - half * cell - cell / 2;
    const int top = p.y - half * cell - cell / 2;
    return {left, top, left + kLoupeCells * cell, top + kLoupeCells * cell};
}

int LabelStackTop(SnipRect grid, int height, int gap, SnipRect monitor) {
    const int below = grid.bottom + gap;
    if (below + height <= monitor.bottom) return below;
    return grid.top - gap - height;
}

} // namespace bruma::core
