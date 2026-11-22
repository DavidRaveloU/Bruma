#pragma once
#include <d2d1.h>

// Approximate tokens until the reference PNG is measured.
// Naming follows the reference bar: dark navy base, single teal accent.
namespace theme {

inline const D2D1_COLOR_F BarBg      = D2D1::ColorF(0x0E1A22, 1.0f);
inline const D2D1_COLOR_F BarBorder  = D2D1::ColorF(0x22343E, 1.0f);
inline const D2D1_COLOR_F GroupBg    = D2D1::ColorF(0x162731, 1.0f);
inline const D2D1_COLOR_F Accent     = D2D1::ColorF(0x5C9FAD, 1.0f);
inline const D2D1_COLOR_F AccentSoft = D2D1::ColorF(0x2E5560, 1.0f);
inline const D2D1_COLOR_F Text       = D2D1::ColorF(0xC3D1D8, 1.0f);
inline const D2D1_COLOR_F TextDim    = D2D1::ColorF(0x7C8E97, 1.0f);
inline const D2D1_COLOR_F Danger     = D2D1::ColorF(0xE05A5A, 1.0f);

// Geometry, in DIPs. 4/8 rhythm.
inline constexpr float BarHeight   = 38.0f;
inline constexpr float BarRadius   = 11.0f;
inline constexpr float BarMarginX  = 8.0f;
inline constexpr float BarMarginY  = 6.0f;
inline constexpr float GroupHeight = 26.0f;
inline constexpr float GroupRadius = 13.0f;
inline constexpr float PadX        = 10.0f;
inline constexpr float Gap         = 8.0f;
inline constexpr float IconSize    = 14.0f;
inline constexpr float TextSize    = 12.0f;

inline constexpr wchar_t UiFont[]   = L"Segoe UI Variable Text";
inline constexpr wchar_t IconFont[] = L"Segoe Fluent Icons";

// Segoe Fluent Icons / MDL2 codepoints used so far.
namespace glyph {
inline constexpr wchar_t Clipboard[] = L"\uE8C8";
inline constexpr wchar_t Volume[]    = L"\uE767";
inline constexpr wchar_t Settings[]  = L"\uE713";
inline constexpr wchar_t Bluetooth[] = L"\uE702";
inline constexpr wchar_t Network[]   = L"\uE774";
inline constexpr wchar_t Power[]     = L"\uE7E8";
inline constexpr wchar_t Play[]      = L"\uE768";
inline constexpr wchar_t Pause[]     = L"\uE769";
} // namespace glyph

} // namespace theme
