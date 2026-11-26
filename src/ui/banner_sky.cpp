#include "ui/banner_sky.h"

namespace bruma::ui {

namespace {

constexpr int kStarCount = 28;
constexpr int kMistCount = 3;
constexpr float kEdgeInset = 10.0f;
constexpr float kStarZone = 0.7f; // stars live in the upper 70% of the banner

// xorshift32: tiny, and the same sequence on every machine.
class Random {
public:
    explicit Random(std::uint32_t seed) : state_(seed ? seed : 0x9E3779B9u) {}

    std::uint32_t Next() {
        state_ ^= state_ << 13;
        state_ ^= state_ >> 17;
        state_ ^= state_ << 5;
        return state_;
    }
    // In [low, high].
    float Between(float low, float high) {
        return low + (high - low) * static_cast<float>(Next() >> 8) / 16777215.0f;
    }

private:
    std::uint32_t state_;
};

} // namespace

std::uint32_t SkySeed(const std::wstring& name) {
    // FNV-1a over the UTF-16 units.
    std::uint32_t hash = 2166136261u;
    for (const wchar_t c : name) {
        hash ^= static_cast<std::uint32_t>(c);
        hash *= 16777619u;
    }
    return hash;
}

BannerSky ComputeBannerSky(std::uint32_t seed, float width, float height) {
    Random random(seed);
    BannerSky sky;

    for (int i = 0; i < kStarCount; ++i) {
        SkyStar star;
        star.x = random.Between(kEdgeInset, width - kEdgeInset);
        star.y = random.Between(kEdgeInset * 0.6f, height * kStarZone);
        // Mostly faint and small, a few bright: that is what makes it read as a sky.
        const float brightness = random.Between(0.0f, 1.0f);
        star.radius = brightness > 0.88f ? random.Between(1.2f, 1.6f) : random.Between(0.5f, 0.95f);
        star.alpha = 0.25f + 0.7f * brightness;
        sky.stars.push_back(star);
    }

    // Mist banks sit on the bottom edge, spread across the width and overlapping.
    for (int i = 0; i < kMistCount; ++i) {
        SkyMist mist;
        const float slot = (static_cast<float>(i) + 0.5f) / static_cast<float>(kMistCount);
        mist.x = width * slot + random.Between(-width * 0.12f, width * 0.12f);
        mist.y = height + random.Between(-4.0f, 6.0f);
        mist.radiusX = random.Between(width * 0.28f, width * 0.45f);
        mist.radiusY = random.Between(height * 0.32f, height * 0.5f);
        mist.alpha = random.Between(0.12f, 0.22f);
        sky.mist.push_back(mist);
    }
    return sky;
}

} // namespace bruma::ui
