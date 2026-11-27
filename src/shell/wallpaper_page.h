#pragma once
#include <map>
#include <string>

#include "platform/wallpaper.h"
#include "shell/island_page.h"

namespace bruma::shell {

// The island's wallpaper widget: the images of a folder as a grid of thumbnails, six to a
// page, with the one Windows shows marked. A click on a thumbnail makes it the wallpaper;
// the arrows page through a bigger folder. Every rect comes from ui::ComputeWallpaperLayout.
class WallpaperPage : public IslandPage {
public:
    bool Create(IDWriteFactory* factory, platform::Wallpapers& wallpapers);

    const wchar_t* Glyph() const override { return ui::theme::glyph::Picture; }
    bool Present() const override { return false; }
    bool Live() const override { return false; }
    float HeightDip() const override;
    bool Dirty() const override;
    void Opened() override;
    void Paint(ID2D1DeviceContext* context, const IslandPalette& palette, int hover) override;
    int HitAt(float x, float y) const override;
    PageReaction Click(int control) override;

private:
    // Control ids: kPrev, kNext, and kCellBase + i for a thumbnail.
    static constexpr int kPrev = 1;
    static constexpr int kNext = 2;
    static constexpr int kCellBase = 100;

    int FirstOnPage() const;
    int ImagesOnPage() const;
    int Pages() const;
    ID2D1Bitmap* BitmapFor(ID2D1DeviceContext* context, const std::wstring& path);

    platform::Wallpapers* wallpapers_ = nullptr;
    int page_ = 0;

    Microsoft::WRL::ComPtr<IDWriteTextFormat> title_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> text_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> counter_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> icons_;
    // The thumbnails as bitmaps of the device that paints them; dropped when the island
    // opens, so a device that was lost does not leave stale ones behind.
    std::map<std::wstring, Microsoft::WRL::ComPtr<ID2D1Bitmap>> bitmaps_;

    unsigned paintedRevision_ = ~0u;
    bool dirty_ = true;
};

} // namespace bruma::shell
