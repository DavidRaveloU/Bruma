#pragma once
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include "gfx/surface.h"
#include "shell/panel_motion.h"
#include "platform/user_account.h"
#include "shell/panel.h"
#include "ui/account_panel_layout.h"
#include "ui/banner_sky.h"

namespace bruma::shell {

// The profile panel opened by the bar's avatar: a banner, the account picture
// large, the name, the sign-in name, what kind of account it is and which computer,
// and a button that opens Windows' own account settings. Everything shown is read
// from platform::UserAccount; every rect comes from ui::ComputeAccountPanelLayout.
class AccountPanel : public Panel {
public:
    bool Create(gfx::Device& device, HINSTANCE instance, const platform::UserAccount& account);

    // The panel hangs from the avatar's left edge, just below the bar.
    bool Show(float dpi, const RECT& iconPx, const RECT& barPx) override;
    void Hide() override;
    bool Visible() const override { return visible_; }
    HWND Handle() const override { return hwnd_; }
    void Tick() override {}

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);

    void Paint();
    float Dpi() const;
    ID2D1Bitmap* PictureBitmap(ID2D1DeviceContext* context);

    gfx::Device* device_ = nullptr;
    const platform::UserAccount* account_ = nullptr;
    gfx::Surface surface_;
    PanelMotion motion_;
    HWND hwnd_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> title_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> body_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> chip_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> initials_;

    Microsoft::WRL::ComPtr<ID2D1Bitmap> picture_;
    ui::AccountPanelLayout layout_;
    ui::BannerSky sky_;
    bool hoverButton_ = false;
    bool trackingLeave_ = false;
    bool visible_ = false;
};

} // namespace bruma::shell
