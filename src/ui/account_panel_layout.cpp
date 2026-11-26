#include "ui/account_panel_layout.h"

namespace bruma::ui {

namespace {
constexpr float kInset = 16.0f;
constexpr float kBannerHeight = 64.0f;
constexpr float kNameHeight = 24.0f;
constexpr float kHandleHeight = 18.0f;
constexpr float kChipHeight = 26.0f;
constexpr float kChipGap = 8.0f;
// "Online account" is short; a computer name is not, so it gets the wider chip.
constexpr float kAccountChipWidth = 112.0f;
constexpr float kButtonHeight = 32.0f;
constexpr float kSectionGap = 10.0f;
} // namespace

AccountPanelLayout ComputeAccountPanelLayout() {
    AccountPanelLayout layout;
    layout.widthDip = kAccountPanelWidthDip;

    layout.banner = D2D1::RectF(0.0f, 0.0f, layout.widthDip, kBannerHeight);

    // Under the banner's lower edge by a third of its height, like a profile header.
    const float avatarTop = kBannerHeight - kAccountAvatarDip * 0.4f;
    layout.avatar = D2D1::RectF(kInset, avatarTop, kInset + kAccountAvatarDip,
                                avatarTop + kAccountAvatarDip);

    float top = layout.avatar.bottom + kSectionGap;
    layout.name = D2D1::RectF(kInset, top, layout.widthDip - kInset, top + kNameHeight);
    top = layout.name.bottom;
    layout.handle = D2D1::RectF(kInset, top, layout.widthDip - kInset, top + kHandleHeight);

    top = layout.handle.bottom + kSectionGap;
    layout.accountChip =
        D2D1::RectF(kInset, top, kInset + kAccountChipWidth, top + kChipHeight);
    layout.deviceChip = D2D1::RectF(layout.accountChip.right + kChipGap, top,
                                    layout.widthDip - kInset, top + kChipHeight);

    top = layout.accountChip.bottom + kSectionGap + 2.0f;
    layout.button = D2D1::RectF(kInset, top, layout.widthDip - kInset, top + kButtonHeight);
    layout.heightDip = layout.button.bottom + kInset;
    return layout;
}

} // namespace bruma::ui
