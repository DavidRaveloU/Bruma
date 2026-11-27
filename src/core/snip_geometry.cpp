#include "core/snip_geometry.h"

#include <algorithm>
#include <cstdlib>

namespace bruma::core {

namespace {

constexpr int kButtonWidth = 92;
constexpr int kButtonHeight = 34;
constexpr int kCloseWidth = 40;
constexpr int kBarPad = 8;
constexpr int kBarGap = 4;
constexpr int kBarBottomMargin = 56;

int Scaled(int value, float scale) { return std::max(1, static_cast<int>(value * scale + 0.5f)); }

} // namespace

SnipRect NormalizeRect(SnipPoint a, SnipPoint b) {
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
}

SnipRect RectFromCentre(SnipPoint centre, SnipPoint corner) {
    const int dx = std::abs(corner.x - centre.x);
    const int dy = std::abs(corner.y - centre.y);
    return {centre.x - dx, centre.y - dy, centre.x + dx, centre.y + dy};
}

SnipRect ClampRect(SnipRect rect, SnipRect bounds) {
    SnipRect out{std::max(rect.left, bounds.left), std::max(rect.top, bounds.top),
                 std::min(rect.right, bounds.right), std::min(rect.bottom, bounds.bottom)};
    if (out.right <= out.left || out.bottom <= out.top) return {};
    return out;
}

bool UsableSelection(SnipRect rect) { return rect.Width() >= kSnipMinSide && rect.Height() >= kSnipMinSide; }

int RectAt(const std::vector<SnipRect>& rects, SnipPoint p) {
    for (size_t i = 0; i < rects.size(); ++i) {
        if (rects[i].Contains(p)) return static_cast<int>(i);
    }
    return -1;
}

int MonitorAt(const std::vector<SnipRect>& monitors, SnipPoint p) {
    if (monitors.empty()) return -1;
    if (const int hit = RectAt(monitors, p); hit >= 0) return hit;
    int best = 0;
    long long bestDistance = -1;
    for (size_t i = 0; i < monitors.size(); ++i) {
        const SnipRect& m = monitors[i];
        const long long dx = p.x < m.left ? m.left - p.x : (p.x >= m.right ? p.x - m.right + 1 : 0);
        const long long dy = p.y < m.top ? m.top - p.y : (p.y >= m.bottom ? p.y - m.bottom + 1 : 0);
        const long long distance = dx * dx + dy * dy;
        if (bestDistance < 0 || distance < bestDistance) {
            bestDistance = distance;
            best = static_cast<int>(i);
        }
    }
    return best;
}

std::wstring SizeLabel(SnipRect rect) {
    return std::to_wstring(rect.Width()) + L" × " + std::to_wstring(rect.Height());
}

int SnipBarLayout::ButtonAt(SnipPoint p) const {
    for (int i = 0; i < kSnipButtonCount; ++i) {
        if (button[i].Contains(p)) return i;
    }
    return -1;
}

SnipBarLayout ComputeSnipBar(SnipRect monitor, float scale) {
    SnipBarLayout layout;
    const int buttonW = Scaled(kButtonWidth, scale);
    const int closeW = Scaled(kCloseWidth, scale);
    const int h = Scaled(kButtonHeight, scale);
    const int pad = Scaled(kBarPad, scale);
    const int gap = Scaled(kBarGap, scale);

    const int width = pad * 2 + buttonW * 3 + closeW + gap * 3;
    const int height = pad * 2 + h;
    // Centred, above the bottom edge; pulled inside a monitor too small to hold it.
    int left = monitor.left + (monitor.Width() - width) / 2;
    int top = monitor.bottom - Scaled(kBarBottomMargin, scale) - height;
    left = std::clamp(left, monitor.left, std::max(monitor.left, monitor.right - width));
    top = std::clamp(top, monitor.top, std::max(monitor.top, monitor.bottom - height));
    layout.bar = {left, top, left + width, top + height};

    int x = left + pad;
    const int widths[kSnipButtonCount] = {buttonW, buttonW, buttonW, closeW};
    for (int i = 0; i < kSnipButtonCount; ++i) {
        layout.button[i] = {x, top + pad, x + widths[i], top + pad + h};
        x += widths[i] + gap;
    }
    return layout;
}

} // namespace bruma::core
