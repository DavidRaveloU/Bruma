#pragma once
#include <d2d1.h>

// Design tokens. Approximate until the reference PNG is measured.
// Naming: dark navy base, single teal accent, monochrome icons.
//
// The colours are not constants: Apply() swaps the whole palette between the dark and the light one, and
// everything that draws reads them again on its next paint (see shell/theme_sync for who repaints).
namespace bruma::ui::theme {

// Switches every colour below to the light (true) or the dark palette.
void Apply(bool light);
bool IsLight();

// The user's accent colour as 0xRRGGBB, or -1 for the palette's own. Takes effect with the next Apply().
void SetAccent(int rgb);
// How round every corner is, as a factor of the designed radius (1 = as designed). Read by ui::RoundedRect.
void SetCornerScale(float scale);
float CornerScale();
// How opaque the bar, the panels and the dock are, from 0.3 to 1. Takes effect with the next Apply().
void SetOpacity(float opacity);

// The fill of the bar and of every floating panel: BarBg at the chosen opacity (BarBg itself stays opaque
// for the windows that paint a whole surface). GroupSurface is the pills on the bar, which stay a little firmer.
D2D1_COLOR_F Surface();
D2D1_COLOR_F GroupSurface();

inline D2D1_COLOR_F BarBg = D2D1::ColorF(0x0E1A22, 1.0f);
inline D2D1_COLOR_F BarBorder = D2D1::ColorF(0x4A6673, 1.0f);
inline D2D1_COLOR_F GroupBg = D2D1::ColorF(0x162731, 1.0f);
inline D2D1_COLOR_F Accent = D2D1::ColorF(0x5C9FAD, 1.0f);
inline D2D1_COLOR_F AccentSoft = D2D1::ColorF(0x2E5560, 1.0f);
inline D2D1_COLOR_F Text = D2D1::ColorF(0xC3D1D8, 1.0f);
inline D2D1_COLOR_F TextDim = D2D1::ColorF(0x7C8E97, 1.0f);
inline D2D1_COLOR_F HoverBg = D2D1::ColorF(0x1E3440, 1.0f);
inline D2D1_COLOR_F Danger = D2D1::ColorF(0xE05A5A, 1.0f);
// The dot that says the microphone is in use.
inline D2D1_COLOR_F MicDot = D2D1::ColorF(0xFFC83D, 1.0f);

// What lies over a surface to wash it (hover, dividers, dim text): white on the dark palette, ink on the light one.
inline D2D1_COLOR_F Ink = D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f);
inline D2D1_COLOR_F Overlay(float alpha) { return D2D1::ColorF(Ink.r, Ink.g, Ink.b, alpha); }
// The glass every floating panel is drawn on: body gradient, rim gradient and the top highlight line.
inline D2D1_COLOR_F GlassTop = D2D1::ColorF(0x23394A, 0.76f);
inline D2D1_COLOR_F GlassBottom = D2D1::ColorF(0x0A141B, 0.90f);
inline D2D1_COLOR_F GlassRimTop = D2D1::ColorF(0xFFFFFF, 0.40f);
inline D2D1_COLOR_F GlassRimBottom = D2D1::ColorF(0xFFFFFF, 0.07f);
inline D2D1_COLOR_F GlassHighlight = D2D1::ColorF(0xFFFFFF, 0.14f);

// Geometry in DIPs, on a 4/8 rhythm.
inline constexpr float BarHeight = 38.0f;
inline constexpr float BarRadius = 11.0f;
inline constexpr float BarMarginX = 8.0f;
inline constexpr float BarMarginY = 6.0f;
inline constexpr float GroupHeight = 26.0f;
inline constexpr float GroupRadius = 13.0f;
inline constexpr float PadX = 10.0f;
inline constexpr float Gap = 8.0f;
inline constexpr float IconSize = 14.0f;
inline constexpr float TextSize = 12.0f;
inline constexpr float ClusterInset = 8.0f;
inline constexpr float PowerWidth = 16.0f;
inline constexpr float ClockWidth = 150.0f;

// Panel open/close, shared by every floating panel that animates.
namespace motion {
inline constexpr int PanelOpenMs = 180;
inline constexpr int PanelCloseMs = 150;
inline constexpr float PanelScaleFrom = 0.96f;

// The island grows out of the bar, so it travels further and takes a little longer
// than an ordinary panel.
inline constexpr int IslandOpenMs = 260;
inline constexpr int IslandCloseMs = 200;
inline constexpr float IslandScaleFrom = 0.6f;
// The island swaps one page for another by sliding them sideways.
inline constexpr int PageSlideMs = 240;
// The music page: a new track, the play/pause morph, a hovered or pressed control.
inline constexpr int TrackChangeMs = 380;
inline constexpr int PlayMorphMs = 240;
inline constexpr int ControlFadeMs = 140;
inline constexpr int ControlKickMs = 320;

// A banner that arrives on its own is allowed to be noticed: it slides in.
inline constexpr int ToastOpenMs = 320;
inline constexpr int ToastCloseMs = 220;
inline constexpr float ToastSlideDip = 48.0f;
} // namespace motion

inline constexpr wchar_t UiFont[] = L"Segoe UI Variable Text";
inline constexpr wchar_t IconFont[] = L"Segoe Fluent Icons";

namespace glyph {
inline constexpr wchar_t Clipboard[] = L"\uE8C8";
inline constexpr wchar_t Volume[] = L"\uE767";
inline constexpr wchar_t Microphone[] = L"\uE720";
inline constexpr wchar_t Shuffle[] = L"\uE8B1";
inline constexpr wchar_t Heart[] = L"\uEB51";
inline constexpr wchar_t HeartFill[] = L"\uEB52";
inline constexpr wchar_t RepeatAll[] = L"\uE8EE";
inline constexpr wchar_t RepeatOne[] = L"\uE8ED";
inline constexpr wchar_t Mute[] = L"\uE74F";
inline constexpr wchar_t Settings[] = L"\uE713";
inline constexpr wchar_t Keyboard[] = L"\uE765";
inline constexpr wchar_t Eyedropper[] = L"\uEF3C";
inline constexpr wchar_t Bluetooth[] = L"\uE702";
inline constexpr wchar_t Network[] = L"\uE774";
inline constexpr wchar_t Wifi[] = L"\uE701";
inline constexpr wchar_t Ethernet[] = L"\uE839";
inline constexpr wchar_t Power[] = L"\uE7E8";
inline constexpr wchar_t Play[] = L"\uE768";
inline constexpr wchar_t Music[] = L"\uE8D6";
inline constexpr wchar_t Previous[] = L"\uE892";
inline constexpr wchar_t Next[] = L"\uE893";
inline constexpr wchar_t Pause[] = L"\uE769";
inline constexpr wchar_t Lock[] = L"\uE72E";
inline constexpr wchar_t Moon[] = L"\uE708";
inline constexpr wchar_t ChevronRight[] = L"\uE76C";
inline constexpr wchar_t Dismiss[] = L"\uE711";
inline constexpr wchar_t Brightness[] = L"\uE706";inline constexpr wchar_t Bell[] = L"\uE7ED";
inline constexpr wchar_t BellOff[] = L"\uEA8F";
inline constexpr wchar_t More[] = L"\uE712";
inline constexpr wchar_t View[] = L"\uE7B3";
inline constexpr wchar_t Hide[] = L"\uED1A";
inline constexpr wchar_t Check[] = L"\uE73E";
inline constexpr wchar_t Timer[] = L"\uE916";
inline constexpr wchar_t Picture[] = L"\uEB9F";
inline constexpr wchar_t ChevronLeft[] = L"\uE76B";
} // namespace glyph

} // namespace bruma::ui::theme
