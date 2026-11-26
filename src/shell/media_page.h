#pragma once
#include <cstdint>

#include "core/media.h"
#include "platform/media.h"
#include "shell/island_page.h"

namespace bruma::shell {

// The island's music widget: the cover, the title and artist, the progress of the
// track, the previous / play-pause / next controls and, with two or more players, a
// footer of chips to choose which one it follows. Every rect comes from
// ui::ComputeMediaPanelLayout.
class MediaPage : public IslandPage {
public:
    bool Create(IDWriteFactory* factory, platform::Media& media);

    const wchar_t* Glyph() const override { return ui::theme::glyph::Music; }
    bool Present() const override { return media_->State().active; }
    bool Live() const override { return media_->State().playing; }
    float HeightDip() const override;
    bool Dirty() const override;
    void Opened() override;
    void Paint(ID2D1DeviceContext* context, const IslandPalette& palette, int hover) override;
    int HitAt(float x, float y) const override;
    PageReaction Click(int control) override;

private:
    // Control ids: 0 previous, 1 play/pause, 2 next, kChipBase + i for a source chip.
    static constexpr int kChipBase = 10;

    ID2D1Bitmap* CoverBitmap(ID2D1DeviceContext* context);

    platform::Media* media_ = nullptr;

    Microsoft::WRL::ComPtr<IDWriteTextFormat> title_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> artist_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> elapsed_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> total_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> icons_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> chip_;

    Microsoft::WRL::ComPtr<ID2D1Bitmap> cover_;
    const void* coverFrom_ = nullptr; // the pixels the cover bitmap was built from

    // What the last paint showed.
    core::MediaState painted_;
    long long paintedSecond_ = -1;
    const void* paintedCover_ = nullptr;
};

} // namespace bruma::shell
