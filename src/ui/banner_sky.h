#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace bruma::ui {

struct SkyStar {
    float x = 0.0f;
    float y = 0.0f;
    float radius = 0.0f;
    float alpha = 0.0f;
};

// A soft bank of mist: an ellipse that fades out towards its edge.
struct SkyMist {
    float x = 0.0f;
    float y = 0.0f;
    float radiusX = 0.0f;
    float radiusY = 0.0f;
    float alpha = 0.0f;
};

// The profile banner's picture: stars over the upper part, mist along the bottom.
// Pure geometry in the banner's own DIPs; drawing it is the panel's business.
struct BannerSky {
    std::vector<SkyStar> stars;
    std::vector<SkyMist> mist;
};

// A number from a name, so every account gets its own sky and always the same one.
std::uint32_t SkySeed(const std::wstring& name);

// The sky for a banner `width` x `height` DIPs. Stars keep clear of the edges (the
// banner's top corners are rounded) and of the bottom, where the mist is. The same
// seed and size always give the same sky.
BannerSky ComputeBannerSky(std::uint32_t seed, float width, float height);

} // namespace bruma::ui
