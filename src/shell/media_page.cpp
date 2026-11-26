#include "shell/media_page.h"

#include "ui/media_panel_layout.h"
#include "ui/primitives.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

namespace {

constexpr float kCoverRadius = 14.0f;
constexpr float kTrackRadius = 2.0f;
constexpr float kChipRadius = 14.0f;
constexpr float kChipTextInset = 12.0f;
constexpr float kPlayingDotRadius = 3.0f;
// With nothing playing the page is only a message.
constexpr float kIdleHeightDip = 132.0f;

bool Inside(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

D2D1_POINT_2F Centre(const D2D1_RECT_F& rect) {
    return D2D1::Point2F((rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f);
}

} // namespace

bool MediaPage::Create(IDWriteFactory* factory, platform::Media& media) {
    media_ = &media;
    return MakeIslandFormat(factory, th::UiFont, 16.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                            DWRITE_TEXT_ALIGNMENT_CENTER, title_) &&
           MakeIslandFormat(factory, th::UiFont, th::TextSize, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_CENTER, artist_) &&
           MakeIslandFormat(factory, th::UiFont, 11.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_LEADING, elapsed_) &&
           MakeIslandFormat(factory, th::UiFont, 11.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_TRAILING, total_) &&
           MakeIslandFormat(factory, th::IconFont, 16.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_CENTER, icons_) &&
           MakeIslandFormat(factory, th::UiFont, 11.0f, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_CENTER, chip_);
}

float MediaPage::HeightDip() const {
    const core::MediaState state = media_->State();
    if (!state.active) return kIdleHeightDip;
    return ui::ComputeMediaPanelLayout(state.sources).heightDip;
}

bool MediaPage::Dirty() const {
    return !(media_->State() == painted_) ||
           media_->Timeline().positionMs / 1000 != paintedSecond_ ||
           media_->Art().data() != paintedCover_;
}

void MediaPage::Opened() {
    cover_.Reset();
    coverFrom_ = nullptr;
}

ID2D1Bitmap* MediaPage::CoverBitmap(ID2D1DeviceContext* context) {
    const std::vector<std::uint8_t>& pixels = media_->Art();
    const int px = media_->ArtPx();
    if (pixels.empty() || px <= 0) {
        cover_.Reset();
        coverFrom_ = nullptr;
        return nullptr;
    }
    // New pixels mean a new track.
    if (!cover_ || coverFrom_ != pixels.data()) {
        cover_.Reset();
        context->CreateBitmap(
            D2D1::SizeU(px, px), pixels.data(), px * 4,
            D2D1::BitmapProperties(
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
            cover_.GetAddressOf());
        coverFrom_ = pixels.data();
    }
    return cover_.Get();
}

int MediaPage::HitAt(float x, float y) const {
    const core::MediaState state = media_->State();
    if (!state.active) return -1;
    const ui::MediaPanelLayout layout = ui::ComputeMediaPanelLayout(state.sources);
    if (Inside(layout.playPause, x, y)) return 1;
    if (Inside(layout.previous, x, y)) return 0;
    if (Inside(layout.next, x, y)) return 2;
    for (int i = 0; i < layout.chipCount; ++i) {
        if (Inside(layout.chip[i], x, y)) return kChipBase + i;
    }
    return -1;
}

PageReaction MediaPage::Click(int control) {
    // The page stays open: the controls change what is playing, and the repaint
    // comes with the next poll of the session.
    if (control == 0) media_->Previous();
    else if (control == 1) media_->PlayPause();
    else if (control == 2) media_->Next();
    else if (control >= kChipBase) media_->Select(control - kChipBase);
    return PageReaction::None;
}

void MediaPage::Paint(ID2D1DeviceContext* context, const IslandPalette& palette, int hover) {
    const core::MediaState state = media_->State();
    const core::MediaTimeline timeline = media_->Timeline();
    const std::vector<core::MediaSource> sources = media_->Sources();
    const ui::MediaPanelLayout layout = ui::ComputeMediaPanelLayout(state.active ? state.sources : 0);

    const auto drawText = [&](const std::wstring& value, IDWriteTextFormat* format,
                              const D2D1_RECT_F& rect, ID2D1Brush* brush) {
        context->DrawText(value.c_str(), static_cast<UINT32>(value.size()), format, rect, brush,
                          D2D1_DRAW_TEXT_OPTIONS_CLIP);
    };

    if (!state.active) {
        drawText(L"Nothing playing", title_.Get(),
                 D2D1::RectF(0.0f, 0.0f, layout.widthDip, kIdleHeightDip), palette.dim.Get());
    } else {
        // The cover: the track's picture, or a plain soft tile without one.
        const D2D1_ROUNDED_RECT coverShape = ui::RoundedRect(layout.cover, kCoverRadius);
        ID2D1Bitmap* cover = CoverBitmap(context);
        ComPtr<ID2D1BitmapBrush> coverBrush;
        if (cover && SUCCEEDED(context->CreateBitmapBrush(cover, coverBrush.GetAddressOf()))) {
            const float scale =
                (layout.cover.right - layout.cover.left) / static_cast<float>(media_->ArtPx());
            coverBrush->SetInterpolationMode(D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            coverBrush->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) *
                                     D2D1::Matrix3x2F::Translation(layout.cover.left, layout.cover.top));
            context->FillRoundedRectangle(coverShape, coverBrush.Get());
        } else {
            context->FillRoundedRectangle(coverShape, palette.accentSoft.Get());
        }

        drawText(state.title, title_.Get(), layout.title, palette.text.Get());
        drawText(state.artist, artist_.Get(), layout.artist, palette.dim.Get());

        // Progress: the track, what has played, and the times at its ends. A stream
        // with no length shows an empty track and no times.
        ui::FillPill(context, palette.track.Get(), ui::RoundedRect(layout.track, kTrackRadius));
        const float progress = core::MediaProgress(timeline);
        if (progress > 0.0f) {
            D2D1_RECT_F played = layout.track;
            played.right = played.left + (played.right - played.left) * progress;
            ui::FillPill(context, palette.accent.Get(), ui::RoundedRect(played, kTrackRadius));
        }
        if (timeline.durationMs > 0) {
            drawText(core::FormatClock(timeline.positionMs), elapsed_.Get(), layout.elapsed,
                     palette.dim.Get());
            drawText(core::FormatClock(timeline.durationMs), total_.Get(), layout.total,
                     palette.dim.Get());
        }

        // Transport. The side buttons are plain glyphs that light up under the
        // pointer; play/pause is the accent disc.
        const auto sideButton = [&](const D2D1_RECT_F& rect, const wchar_t* glyph, bool hot) {
            if (hot) {
                ui::DrawDot(context, palette.hoverBg.Get(), Centre(rect), (rect.right - rect.left) * 0.5f);
            }
            ui::DrawGlyph(context, glyph, icons_.Get(), hot ? palette.text.Get() : palette.dim.Get(),
                          rect);
        };
        sideButton(layout.previous, th::glyph::Previous, hover == 0);
        sideButton(layout.next, th::glyph::Next, hover == 2);

        const float mainRadius = (layout.playPause.right - layout.playPause.left) * 0.5f;
        ui::DrawDot(context, palette.accent.Get(), Centre(layout.playPause), mainRadius);
        if (hover == 1) ui::DrawDot(context, palette.shine.Get(), Centre(layout.playPause), mainRadius);
        ui::DrawGlyph(context, state.playing ? th::glyph::Pause : th::glyph::Play, icons_.Get(),
                      palette.background.Get(), layout.playPause);

        // The source picker: one chip per app, the followed one lit, a dot on those
        // that are playing.
        for (int i = 0; i < layout.chipCount && i < static_cast<int>(sources.size()); ++i) {
            const D2D1_RECT_F rect = layout.chip[i];
            const core::MediaSource& source = sources[static_cast<size_t>(i)];
            const bool selected = i == state.selected;
            ID2D1Brush* fill = selected ? palette.accentSoft.Get()
                                        : (hover == kChipBase + i ? palette.hoverBg.Get()
                                                                  : palette.track.Get());
            ui::FillPill(context, fill, ui::RoundedRect(rect, kChipRadius));
            D2D1_RECT_F label = rect;
            label.left += kChipTextInset;
            label.right -= kChipTextInset;
            if (source.playing) {
                ui::DrawDot(context, palette.accent.Get(),
                            D2D1::Point2F(rect.left + kChipTextInset, (rect.top + rect.bottom) * 0.5f),
                            kPlayingDotRadius);
                label.left += kPlayingDotRadius * 2.0f + 4.0f;
            }
            drawText(source.name, chip_.Get(), label,
                     selected ? palette.text.Get() : palette.dim.Get());
        }
    }

    painted_ = state;
    paintedSecond_ = timeline.positionMs / 1000;
    paintedCover_ = media_->Art().data();
}

} // namespace bruma::shell
