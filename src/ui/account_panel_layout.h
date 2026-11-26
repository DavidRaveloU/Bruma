#pragma once
#include <d2d1.h>

namespace bruma::ui {

inline constexpr float kAccountPanelWidthDip = 280.0f;
inline constexpr float kAccountAvatarDip = 72.0f;
// The ring of panel colour around the avatar where it overlaps the banner.
inline constexpr float kAccountAvatarRingDip = 3.0f;

// Everything the account panel paints, in DIPs. Pure math, no window or device: a
// banner across the top, the avatar overlapping its lower edge, then the name, the
// sign-in name, two chips (kind of account, this computer) and the settings button.
struct AccountPanelLayout {
    float widthDip = 0.0f;
    float heightDip = 0.0f;

    D2D1_RECT_F banner{};
    D2D1_RECT_F avatar{};
    D2D1_RECT_F name{};
    D2D1_RECT_F handle{};
    D2D1_RECT_F accountChip{};
    D2D1_RECT_F deviceChip{};
    D2D1_RECT_F button{};
};

AccountPanelLayout ComputeAccountPanelLayout();

} // namespace bruma::ui
