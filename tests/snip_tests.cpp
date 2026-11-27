#include "check.h"

#include <set>

#include "core/snip_geometry.h"
#include "core/snip_naming.h"

using namespace bruma::core;

namespace {

bool Inside(const SnipRect& inner, const SnipRect& outer) {
    return inner.left >= outer.left && inner.top >= outer.top && inner.right <= outer.right &&
           inner.bottom <= outer.bottom;
}

bool Disjoint(const SnipRect& a, const SnipRect& b) {
    return a.right <= b.left || b.right <= a.left || a.bottom <= b.top || b.bottom <= a.top;
}

} // namespace

void RunSnipTests() {
    // A drag in any direction gives the same rectangle.
    CHECK(NormalizeRect({10, 20}, {50, 80}) == (SnipRect{10, 20, 50, 80}));
    CHECK(NormalizeRect({50, 80}, {10, 20}) == (SnipRect{10, 20, 50, 80}));
    CHECK(NormalizeRect({50, 20}, {10, 80}) == (SnipRect{10, 20, 50, 80}));
    // From the centre: the first point stays in the middle, negative coordinates included.
    CHECK(RectFromCentre({100, 100}, {130, 90}) == (SnipRect{70, 90, 130, 110}));
    CHECK(RectFromCentre({-50, 10}, {-60, 20}) == (SnipRect{-60, 0, -40, 20}));

    // Clamping keeps what is inside, trims what hangs out, and empties what does not touch.
    const SnipRect screen{0, 0, 1920, 1080};
    CHECK(ClampRect({-20, 10, 100, 2000}, screen) == (SnipRect{0, 10, 100, 1080}));
    CHECK(ClampRect({10, 10, 20, 20}, screen) == (SnipRect{10, 10, 20, 20}));
    CHECK(ClampRect({2000, 0, 2100, 50}, screen) == SnipRect{});
    CHECK(ClampRect({-100, -100, 0, 0}, screen) == SnipRect{});

    // Under four pixels a side is a click, not a selection.
    CHECK(!UsableSelection({0, 0, 3, 100}));
    CHECK(!UsableSelection({0, 0, 100, 3}));
    CHECK(UsableSelection({0, 0, 4, 4}));
    CHECK(!UsableSelection({}));

    // The window on top wins, the edges follow the half-open convention, and nothing is -1.
    const std::vector<SnipRect> windows{{100, 100, 300, 300}, {0, 0, 500, 500}};
    CHECK(RectAt(windows, {150, 150}) == 0);
    CHECK(RectAt(windows, {400, 400}) == 1);
    CHECK(RectAt(windows, {300, 300}) == 1);
    CHECK(RectAt(windows, {500, 500}) == -1);
    CHECK(RectAt({}, {0, 0}) == -1);

    // Monitors, one to the left of the origin: a point in a gap or off the desktop still gets
    // the nearest.
    const std::vector<SnipRect> monitors{{0, 0, 1920, 1080}, {-1280, 0, 0, 1024}};
    CHECK(MonitorAt(monitors, {10, 10}) == 0);
    CHECK(MonitorAt(monitors, {-5, 10}) == 1);
    CHECK(MonitorAt(monitors, {-2000, 500}) == 1);
    CHECK(MonitorAt(monitors, {3000, 500}) == 0);
    CHECK(MonitorAt(monitors, {-5, 1050}) == 0); // 5 px from screen 0, 27 from screen 1
    CHECK(MonitorAt({}, {0, 0}) == -1);

    CHECK(SizeLabel({0, 0, 1280, 720}) == L"1280 × 720");

    // The bar: inside the monitor, buttons inside the bar and apart, centred, at any scale and
    // on any monitor including a tiny one and one that starts at a negative coordinate.
    for (const SnipRect monitor : {SnipRect{0, 0, 1920, 1080}, SnipRect{-1280, 100, 0, 1124},
                                   SnipRect{0, 0, 3840, 2160}, SnipRect{0, 0, 300, 200}}) {
        for (float scale : {1.0f, 1.25f, 1.5f, 2.0f, 3.0f}) {
            const SnipBarLayout bar = ComputeSnipBar(monitor, scale);
            if (monitor.Width() >= 800) {
                CHECK(Inside(bar.bar, monitor));
                const int slack = (monitor.Width() - bar.bar.Width()) - 2 * (bar.bar.left - monitor.left);
                CHECK(slack >= -1 && slack <= 1);
            }
            for (int i = 0; i < kSnipButtonCount; ++i) {
                CHECK(Inside(bar.button[i], bar.bar));
                CHECK(bar.button[i].Width() > 0 && bar.button[i].Height() > 0);
                for (int j = i + 1; j < kSnipButtonCount; ++j) CHECK(Disjoint(bar.button[i], bar.button[j]));
                const SnipPoint centre{(bar.button[i].left + bar.button[i].right) / 2,
                                       (bar.button[i].top + bar.button[i].bottom) / 2};
                CHECK(bar.ButtonAt(centre) == i);
            }
            CHECK(bar.ButtonAt({monitor.left - 1000, monitor.top}) == -1);
        }
    }
    // A bigger scale makes a bigger bar.
    CHECK(ComputeSnipBar({0, 0, 1920, 1080}, 2.0f).bar.Width() > ComputeSnipBar({0, 0, 1920, 1080}, 1.0f).bar.Width());

    // File names sort by time and carry no characters Windows refuses.
    const std::wstring name = SnipFileName(2026, 11, 27, 14, 3, 5);
    CHECK(name == L"Screenshot 2026-11-27 140305.png");
    CHECK(name.find_first_of(L"\\/:*?\"<>|") == std::wstring::npos);
    CHECK(SnipFileName(2026, 11, 27, 14, 3, 5) < SnipFileName(2026, 11, 27, 14, 3, 6));

    // A name that is taken gets (2), (3), ... and a free one is left alone.
    std::set<std::wstring> taken{name};
    const auto exists = [&](const std::wstring& n) { return taken.count(n) > 0; };
    CHECK(UniqueSnipName(L"free.png", exists) == L"free.png");
    CHECK(UniqueSnipName(name, exists) == L"Screenshot 2026-11-27 140305 (2).png");
    taken.insert(L"Screenshot 2026-11-27 140305 (2).png");
    CHECK(UniqueSnipName(name, exists) == L"Screenshot 2026-11-27 140305 (3).png");
    CHECK(UniqueSnipName(L"noext", [](const std::wstring& n) { return n == L"noext"; }) == L"noext (2)");
}
