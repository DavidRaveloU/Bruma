#pragma once
#include <cstdint>
#include <string>

#include "core/snip_geometry.h"

namespace bruma::core {

// The pure side of the colour picker: how a colour is written, and where its magnifier sits.
// No window and no device, so it is tested; shell/color_picker only feeds it.

struct Rgb {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
    bool operator==(const Rgb&) const = default;
};

// "#1E90FF", upper case, which is what design tools paste.
std::wstring FormatHex(Rgb colour);

// "rgb(30, 144, 255)" and "hsl(210, 100%, 56%)" (hue in degrees, rounded; grey has hue 0).
std::wstring FormatRgb(Rgb colour);
std::wstring FormatHsl(Rgb colour);

// Whether dark text reads better than light text on `colour` (WCAG relative luminance).
bool PrefersDarkText(Rgb colour);

// The magnifier shows `kLoupeCells` x `kLoupeCells` screen pixels around the pointer, each
// drawn `cell` pixels wide. The odd count keeps the pixel under the pointer in the middle.
inline constexpr int kLoupeCells = 11;

// The screen pixels the magnifier shows for a pointer at `p`: always kLoupeCells square, which
// may reach past the screen edge (those cells are drawn empty).
SnipRect LoupeSource(SnipPoint p);

// The magnifier's grid (kLoupeCells x kLoupeCells cells of `cell` pixels), placed so that its
// middle cell sits exactly on the pointer's pixel: the picked pixel is the one drawn under the
// pointer, with nothing between them. It may hang over a screen edge; those cells are empty.
SnipRect LoupeGrid(SnipPoint p, int cell);

// Top of the stack of labels (value and hints, `height` tall) that goes with the grid: just below
// it, or just above when there is no room below in `monitor`. `gap` is the space left to the grid.
int LabelStackTop(SnipRect grid, int height, int gap, SnipRect monitor);

} // namespace bruma::core
