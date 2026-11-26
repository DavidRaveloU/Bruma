#pragma once
#include <cstdint>
#include <vector>

namespace bruma::core {

struct Rgb {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
};

// Turns a tray icon into a one-ink silhouette in `ink`, so a row of apps' icons
// reads as one set instead of a patch of brand colours. `bgra` is premultiplied
// B8G8R8A8, edited in place.
//
// What the icon drew with transparency stays as its shape. An icon with detail
// inside (a logo on a filled square) keeps that detail as lighter and fainter ink,
// darkest original parts faintest; a plain silhouette stays solid. Meant for a dark
// bar: the ink is light, so the dark parts of an icon are the ones that recede.
void ToInk(std::vector<std::uint8_t>& bgra, Rgb ink);

} // namespace bruma::core
