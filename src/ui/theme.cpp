#include "ui/theme.h"

namespace bruma::ui::theme {
namespace {

bool gLight = false;

} // namespace

bool IsLight() { return gLight; }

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
}

} // namespace bruma::ui::theme
