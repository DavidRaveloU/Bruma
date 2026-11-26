#include "check.h"

#include <initializer_list>

#include "ui/banner_sky.h"

using bruma::ui::BannerSky;
using bruma::ui::ComputeBannerSky;
using bruma::ui::SkySeed;

namespace {

bool Same(const BannerSky& a, const BannerSky& b) {
    if (a.stars.size() != b.stars.size() || a.mist.size() != b.mist.size()) return false;
    for (size_t i = 0; i < a.stars.size(); ++i) {
        if (a.stars[i].x != b.stars[i].x || a.stars[i].y != b.stars[i].y) return false;
    }
    return true;
}

} // namespace

void RunBannerSkyTests() {
    const float w = 280.0f, h = 64.0f;

    // The same account always gets the same sky; another account gets another.
    CHECK(Same(ComputeBannerSky(SkySeed(L"David"), w, h), ComputeBannerSky(SkySeed(L"David"), w, h)));
    CHECK(!Same(ComputeBannerSky(SkySeed(L"David"), w, h), ComputeBannerSky(SkySeed(L"Ada"), w, h)));
    CHECK(SkySeed(L"David") != SkySeed(L"Ada"));
    CHECK(SkySeed(L"") != 0u);

    // Over many seeds and sizes, stars stay inside the banner, clear of its edges
    // (the top corners are rounded) and of the bottom (where the mist is).
    for (std::uint32_t seed = 1; seed <= 200; ++seed) {
        for (const float width : {200.0f, 280.0f, 420.0f}) {
            const BannerSky sky = ComputeBannerSky(seed, width, h);
            CHECK(!sky.stars.empty());
            CHECK(sky.mist.size() == 3);
            for (const auto& star : sky.stars) {
                CHECK(star.x >= 8.0f && star.x <= width - 8.0f);
                CHECK(star.y >= 0.0f && star.y <= h * 0.75f);
                CHECK(star.radius > 0.0f && star.radius < 2.0f);
                CHECK(star.alpha > 0.0f && star.alpha <= 1.0f);
            }
            for (const auto& mist : sky.mist) {
                CHECK(mist.radiusX > 0.0f && mist.radiusY > 0.0f);
                CHECK(mist.alpha > 0.0f && mist.alpha < 0.5f);
            }
        }
    }
}
