#include "ui/theme.h"

namespace bruma::ui::theme {
namespace {

bool gLight = false;
int gAccent = -1;
float gCorners = 1.0f;
float gOpacity = 1.0f;

D2D1_COLOR_F Mix(D2D1_COLOR_F a, D2D1_COLOR_F b, float toB) {
    return D2D1::ColorF(a.r + (b.r - a.r) * toB, a.g + (b.g - a.g) * toB, a.b + (b.b - a.b) * toB, 1.0f);
}

} // namespace

bool IsLight() { return gLight; }
void SetAccent(int rgb) { gAccent = rgb; }
void SetCornerScale(float scale) { gCorners = scale; }
float CornerScale() { return gCorners; }
void SetOpacity(float opacity) { gOpacity = opacity; }
D2D1_COLOR_F Surface() { return D2D1::ColorF(BarBg.r, BarBg.g, BarBg.b, gOpacity); }
D2D1_COLOR_F GroupSurface() { return D2D1::ColorF(GroupBg.r, GroupBg.g, GroupBg.b, 0.5f + 0.5f * gOpacity); }

void Apply(bool light) {
    gLight = light;
    if (light) {
        BarBg = D2D1::ColorF(0xE9F0F3, 1.0f);
        BarBorder = D2D1::ColorF(0x9FB6C1, 1.0f);
        GroupBg = D2D1::ColorF(0xF7FAFB, 1.0f);
        Accent = D2D1::ColorF(0x2A7B8D, 1.0f);
        AccentSoft = D2D1::ColorF(0xC8E2E9, 1.0f);
        Text = D2D1::ColorF(0x1B2A32, 1.0f);
        TextDim = D2D1::ColorF(0x5B6E78, 1.0f);
        HoverBg = D2D1::ColorF(0xD9E7ED, 1.0f);
        Danger = D2D1::ColorF(0xC53A3A, 1.0f);
        MicDot = D2D1::ColorF(0xE0A000, 1.0f);
        Ink = D2D1::ColorF(0x0F2029, 1.0f);
        GlassTop = D2D1::ColorF(0xFFFFFF, 0.84f);
        GlassBottom = D2D1::ColorF(0xDCE8EE, 0.92f);
        GlassRimTop = D2D1::ColorF(0xFFFFFF, 0.95f);
        GlassRimBottom = D2D1::ColorF(0x7F99A6, 0.30f);
        GlassHighlight = D2D1::ColorF(0xFFFFFF, 0.70f);
    } else {
        BarBg = D2D1::ColorF(0x0E1A22, 1.0f);
        BarBorder = D2D1::ColorF(0x4A6673, 1.0f);
        GroupBg = D2D1::ColorF(0x162731, 1.0f);
        Accent = D2D1::ColorF(0x5C9FAD, 1.0f);
        AccentSoft = D2D1::ColorF(0x2E5560, 1.0f);
        Text = D2D1::ColorF(0xC3D1D8, 1.0f);
        TextDim = D2D1::ColorF(0x7C8E97, 1.0f);
        HoverBg = D2D1::ColorF(0x1E3440, 1.0f);
        Danger = D2D1::ColorF(0xE05A5A, 1.0f);
        MicDot = D2D1::ColorF(0xFFC83D, 1.0f);
        Ink = D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f);
        GlassTop = D2D1::ColorF(0x23394A, 0.76f);
        GlassBottom = D2D1::ColorF(0x0A141B, 0.90f);
        GlassRimTop = D2D1::ColorF(0xFFFFFF, 0.40f);
        GlassRimBottom = D2D1::ColorF(0xFFFFFF, 0.07f);
        GlassHighlight = D2D1::ColorF(0xFFFFFF, 0.14f);
    }
    // The glass of the dock and the menus thins out with the rest; a solid choice leaves it as designed.
    GlassTop.a *= gOpacity;
    GlassBottom.a *= gOpacity;
    if (gAccent >= 0) {
        const D2D1_COLOR_F chosen = D2D1::ColorF(static_cast<UINT32>(gAccent), 1.0f);
        // On the light palette the same hue is darkened so it keeps its contrast on white.
        Accent = light ? Mix(chosen, D2D1::ColorF(0x000000, 1.0f), 0.22f) : chosen;
        AccentSoft = light ? Mix(Accent, D2D1::ColorF(0xFFFFFF, 1.0f), 0.78f) : Mix(chosen, GroupBg, 0.58f);
    }
}

} // namespace bruma::ui::theme
