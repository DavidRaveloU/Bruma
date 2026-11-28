#include "shell/wallpaper_page.h"

#include <algorithm>
#include <filesystem>
#include <tuple>

#include "core/i18n.h"
#include "core/wallpaper.h"
#include "ui/primitives.h"
#include "ui/wallpaper_layout.h"

namespace bruma::shell {

namespace th = ui::theme;

using core::i18n::Format;
using core::i18n::Tr;

namespace {

constexpr float kCellRadius = 8.0f;
constexpr float kButtonRadius = 8.0f;

bool Inside(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

// The name as shown: no extension.
std::wstring Stem(const std::wstring& name) {
    const size_t dot = name.find_last_of(L'.');
    return dot == std::wstring::npos || dot == 0 ? name : name.substr(0, dot);
}

} // namespace

bool WallpaperPage::Create(IDWriteFactory* factory, platform::Wallpapers& wallpapers) {
    wallpapers_ = &wallpapers;
    return MakeIslandFormat(factory, th::UiFont, 14.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                            DWRITE_TEXT_ALIGNMENT_LEADING, title_) &&
           MakeIslandFormat(factory, th::UiFont, 12.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_CENTER, text_) &&
           MakeIslandFormat(factory, th::UiFont, 11.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_TRAILING, counter_) &&
           MakeIslandFormat(factory, th::IconFont, 11.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_CENTER, icons_);
}

int WallpaperPage::Pages() const {
    return core::WallpaperPageCount(static_cast<int>(wallpapers_->Items().size()), ui::kWallpaperPerPage);
}

int WallpaperPage::FirstOnPage() const { return page_ * ui::kWallpaperPerPage; }

int WallpaperPage::ImagesOnPage() const {
    const int total = static_cast<int>(wallpapers_->Items().size());
    return std::clamp(total - FirstOnPage(), 0, ui::kWallpaperPerPage);
}

float WallpaperPage::HeightDip() const { return ui::ComputeWallpaperLayout(ImagesOnPage()).heightDip; }

bool WallpaperPage::Dirty() const { return dirty_ || wallpapers_->Revision() != paintedRevision_; }

void WallpaperPage::Opened() {
    // The folder may have changed, and so may the wallpaper: show the page it is on.
    wallpapers_->Refresh();
    bitmaps_.clear();
    const int current = wallpapers_->CurrentIndex();
    page_ = core::ClampWallpaperPage(core::WallpaperPageOf(current, ui::kWallpaperPerPage),
                                     static_cast<int>(wallpapers_->Items().size()), ui::kWallpaperPerPage);
    dirty_ = true;
}

int WallpaperPage::HitAt(float x, float y) const {
    const ui::WallpaperLayout layout = ui::ComputeWallpaperLayout(ImagesOnPage());
    if (Pages() > 1) {
        if (Inside(layout.prev, x, y)) return kPrev;
        if (Inside(layout.next, x, y)) return kNext;
    }
    for (int i = 0; i < layout.cellCount; ++i) {
        if (Inside(layout.cell[i], x, y)) return kCellBase + i;
    }
    return -1;
}

PageReaction WallpaperPage::Click(int control) {
    const int pages = Pages();
    if (control == kPrev || control == kNext) {
        page_ = (page_ + (control == kNext ? 1 : pages - 1)) % pages;
        dirty_ = true;
        return PageReaction::Repaint;
    }
    if (control >= kCellBase) {
        const size_t index = static_cast<size_t>(FirstOnPage() + control - kCellBase);
        if (index < wallpapers_->Items().size() && wallpapers_->Apply(wallpapers_->Items()[index].path)) {
            dirty_ = true;
            return PageReaction::Repaint;
        }
    }
    return PageReaction::None;
}

ID2D1Bitmap* WallpaperPage::BitmapFor(ID2D1DeviceContext* context, const std::wstring& path) {
    const auto found = bitmaps_.find(path);
    if (found != bitmaps_.end()) return found->second.Get();
    const auto thumb = wallpapers_->Thumb(path);
    if (!thumb || thumb->bgra.empty()) return nullptr;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> bitmap;
    if (FAILED(context->CreateBitmap(
            D2D1::SizeU(static_cast<UINT32>(thumb->width), static_cast<UINT32>(thumb->height)),
            thumb->bgra.data(), static_cast<UINT32>(thumb->width) * 4,
            D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
            bitmap.GetAddressOf()))) {
        return nullptr;
    }
    bitmaps_[path] = bitmap;
    return bitmap.Get();
}

void WallpaperPage::Paint(ID2D1DeviceContext* context, const IslandPalette& palette, int hover) {
    const auto& items = wallpapers_->Items();
    page_ = core::ClampWallpaperPage(page_, static_cast<int>(items.size()), ui::kWallpaperPerPage);
    const int count = ImagesOnPage();
    const ui::WallpaperLayout layout = ui::ComputeWallpaperLayout(count);
    const int pages = Pages();

    const auto drawText = [&](const std::wstring& value, IDWriteTextFormat* format, const D2D1_RECT_F& rect,
                              ID2D1Brush* brush) {
        context->DrawText(value.c_str(), static_cast<UINT32>(value.size()), format, rect, brush,
                          D2D1_DRAW_TEXT_OPTIONS_CLIP);
    };

    drawText(Tr(L"Wallpapers"), title_.Get(), layout.title, palette.text.Get());

    if (pages > 1) {
        drawText(std::to_wstring(page_ + 1) + L"/" + std::to_wstring(pages), counter_.Get(), layout.counter,
                 palette.dim.Get());
        for (const auto& [id, rect, glyph] :
             {std::tuple<int, D2D1_RECT_F, const wchar_t*>{kPrev, layout.prev, th::glyph::ChevronLeft},
              std::tuple<int, D2D1_RECT_F, const wchar_t*>{kNext, layout.next, th::glyph::ChevronRight}}) {
            if (hover == id) ui::FillPill(context, palette.hoverBg.Get(), ui::RoundedRect(rect, kButtonRadius));
            ui::DrawGlyph(context, glyph, icons_.Get(), hover == id ? palette.text.Get() : palette.dim.Get(), rect);
        }
    }

    if (count == 0) {
        const std::wstring folder = std::filesystem::path(wallpapers_->Folder()).filename().wstring();
        drawText(!folder.empty() ? Format(Tr(L"No images in {0}"), {folder}) : std::wstring(Tr(L"No images found")), text_.Get(), layout.empty,
                 palette.dim.Get());
    } else {
        const int current = wallpapers_->CurrentIndex();
        for (int i = 0; i < count; ++i) {
            const int index = FirstOnPage() + i;
            const std::wstring& path = items[static_cast<size_t>(index)].path;
            wallpapers_->Request(path);
            const D2D1_ROUNDED_RECT shape = ui::RoundedRect(layout.cell[i], kCellRadius);

            Microsoft::WRL::ComPtr<ID2D1BitmapBrush> brush;
            ID2D1Bitmap* bitmap = BitmapFor(context, path);
            if (bitmap && SUCCEEDED(context->CreateBitmapBrush(bitmap, brush.GetAddressOf()))) {
                const D2D1_SIZE_F size = bitmap->GetSize();
                const float scaleX = (layout.cell[i].right - layout.cell[i].left) / size.width;
                const float scaleY = (layout.cell[i].bottom - layout.cell[i].top) / size.height;
                brush->SetInterpolationMode(D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                brush->SetTransform(D2D1::Matrix3x2F::Scale(scaleX, scaleY) *
                                    D2D1::Matrix3x2F::Translation(layout.cell[i].left, layout.cell[i].top));
                context->FillRoundedRectangle(shape, brush.Get());
            } else {
                // Still being decoded (or not an image after all): a plain tile.
                context->FillRoundedRectangle(shape, palette.track.Get());
            }

            const bool chosen = index == current;
            const bool hot = hover == kCellBase + i;
            if (chosen || hot) {
                const D2D1_RECT_F inner = D2D1::RectF(layout.cell[i].left + 1.0f, layout.cell[i].top + 1.0f,
                                                      layout.cell[i].right - 1.0f, layout.cell[i].bottom - 1.0f);
                context->DrawRoundedRectangle(ui::RoundedRect(inner, kCellRadius - 1.0f),
                                              chosen ? palette.accent.Get() : palette.text.Get(),
                                              chosen ? 2.0f : 1.5f);
            }
        }

        // Under the grid: the name of the one under the pointer, else of the current one.
        int named = current;
        if (hover >= kCellBase) named = FirstOnPage() + hover - kCellBase;
        if (named >= 0 && named < static_cast<int>(items.size())) {
            drawText(Stem(items[static_cast<size_t>(named)].name), text_.Get(), layout.caption,
                     hover >= kCellBase ? palette.text.Get() : palette.dim.Get());
        }
    }

    paintedRevision_ = wallpapers_->Revision();
    dirty_ = false;
}

} // namespace bruma::shell
