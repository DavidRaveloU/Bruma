#include <cstdlib>

#include "check.h"
#include "core/tray_glyph.h"

using bruma::core::Rgb;
using bruma::core::ToInk;

namespace {

// One pixel as the premultiplied B, G, R, A the icon code produces.
void Push(std::vector<std::uint8_t>& px, int r, int g, int b, int a) {
    px.push_back(static_cast<std::uint8_t>(b * a / 255));
    px.push_back(static_cast<std::uint8_t>(g * a / 255));
    px.push_back(static_cast<std::uint8_t>(r * a / 255));
    px.push_back(static_cast<std::uint8_t>(a));
}

} // namespace

void RunTrayGlyphTests() {
    const Rgb ink{200, 210, 220};
    {
        // Nothing drawn stays nothing: the icon's shape is what its transparency says.
        std::vector<std::uint8_t> px{0, 0, 0, 0, 3, 3, 3, 1};
        ToInk(px, ink);
        for (const auto byte : px) CHECK(byte == 0);
        std::vector<std::uint8_t> none;
        ToInk(none, ink); // an empty icon is not an error
        CHECK(none.empty());
    }
    {
        // A plain silhouette stays solid, in the ink and never in its own colour.
        std::vector<std::uint8_t> px;
        Push(px, 255, 0, 0, 255); // pure red
        Push(px, 255, 0, 0, 255);
        ToInk(px, ink);
        for (size_t k = 0; k < px.size(); k += 4) {
            CHECK(std::abs(px[k + 3] - 245) <= 1);                // ~0.96 of full
            CHECK(std::abs(px[k + 2] * 255 / px[k + 3] - 200) <= 3); // red channel = ink red
            CHECK(std::abs(px[k + 1] * 255 / px[k + 3] - 210) <= 3);
            CHECK(std::abs(px[k] * 255 / px[k + 3] - 220) <= 3);
        }
    }
    {
        // Half-transparent edges keep their transparency (anti-aliasing survives).
        std::vector<std::uint8_t> px;
        Push(px, 255, 255, 255, 255);
        Push(px, 255, 255, 255, 128);
        ToInk(px, ink);
        CHECK(px[3] > px[7]);
        CHECK(std::abs(px[7] - 123) <= 2); // 0.5 * 0.96 of full
    }
    {
        // An icon with detail (a light logo on a dark square) keeps it: the lighter
        // part ends up stronger than the darker one, both still ink-coloured.
        std::vector<std::uint8_t> px;
        Push(px, 255, 255, 255, 255); // the logo
        Push(px, 20, 20, 20, 255);    // the square behind it
        ToInk(px, ink);
        CHECK(px[3] > px[7]);
        CHECK(std::abs(px[3] - 245) <= 1);
        CHECK(std::abs(px[7] - 73) <= 2); // the darkest is drawn at 0.30 * 0.96
    }
    {
        // Detail is judged on the drawing, not on the faint edge pixels around it.
        std::vector<std::uint8_t> px;
        Push(px, 255, 255, 255, 255);
        Push(px, 255, 255, 255, 255);
        Push(px, 0, 0, 0, 30); // a faint dark fringe
        ToInk(px, ink);
        CHECK(std::abs(px[3] - 245) <= 1);
        CHECK(std::abs(px[7] - 245) <= 1);
    }
}
