#pragma once
#include <windows.h>

#include <dwrite.h>
#include <wrl/client.h>

#include <cstdint>

#include "core/media.h"
#include "gfx/surface.h"
#include "platform/media.h"
#include "shell/panel.h"
#include "ui/media_panel_layout.h"

namespace bruma::shell {

// The island, expanded: a panel that grows out of the bar's centre with the cover,
// the title and artist, the progress of the track and the previous, play/pause and
// next controls. Opening and closing run on the compositor (scale and fade from the
// top centre), so the panel only repaints when something it shows changes. Every
// rect comes from ui::ComputeMediaPanelLayout.
class MediaPanel : public Panel {
public:
    bool Create(gfx::Device& device, HINSTANCE instance, platform::Media& media);

    // The panel hangs centred under the island, just below the bar.
    bool Show(float dpi, const RECT& iconPx, const RECT& barPx) override;
    void Hide() override;
    bool Visible() const override { return visible_; }
    HWND Handle() const override { return hwnd_; }
    void Tick() override;

private:
    enum class Phase { Idle, Opening, Closing };

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);

    void Paint();
    float Dpi() const;
    ID2D1Bitmap* CoverBitmap(ID2D1DeviceContext* context);
    // Which control the point is on: 0 previous, 1 play/pause, 2 next, kChipBase + i
    // for the i-th source chip, -1 none.
    static constexpr int kChipBase = 10;
    int ControlAt(float xDip, float yDip) const;
    // Re-lays the panel out for the number of sources, resizing the window if it is up.
    void Relayout(int sources);
    void BeginMotion(Phase phase);
    void EndMotion();

    gfx::Device* device_ = nullptr;
    platform::Media* media_ = nullptr;
    gfx::Surface surface_;
    HWND hwnd_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteFactory> dwrite_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> title_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> artist_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> elapsed_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> total_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> icons_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> chip_;

    Microsoft::WRL::ComPtr<ID2D1Bitmap> cover_;
    const void* coverFrom_ = nullptr; // the pixels the cover bitmap was built from
    ui::MediaPanelLayout layout_;

    // What the last paint showed, so Tick repaints only on a change.
    core::MediaState painted_;
    long long paintedSecond_ = -1;
    const void* paintedCover_ = nullptr;

    int sources_ = 0; // how many sources the layout was made for
    int hover_ = -1;
    bool trackingLeave_ = false;
    bool visible_ = false;
    Phase phase_ = Phase::Idle;
};

} // namespace bruma::shell
