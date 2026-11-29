#include "shell/media_page.h"

#include "core/spotify.h"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "ui/media_panel_layout.h"
#include "ui/primitives.h"
#include "ui/transport_icons.h"

namespace bruma::shell {

using Microsoft::WRL::ComPtr;
namespace th = ui::theme;

namespace {

constexpr float kCoverRadius = 14.0f;
constexpr float kTrackRadius = 2.0f;
constexpr float kSourceIconPx = 20.0f;
constexpr float kPlayingDotRadius = 3.0f;
// With nothing playing the page is only a message.
constexpr float kIdleHeightDip = 132.0f;

// The widths of the strokes that round the transport icons, and how far a new title
// travels while it slides in.
constexpr float kIconStroke = 2.0f;
constexpr float kPlayIconW = 18.0f;
constexpr float kPlayIconH = 20.0f;
constexpr float kSkipIconW = 16.0f;
constexpr float kSkipIconH = 13.0f;
constexpr float kTextTravel = 16.0f;
constexpr float kCoverSettleScale = 0.9f;
constexpr float kPressScale = 0.9f;
constexpr float kKickTravel = 6.0f;
constexpr float kBarGrow = 1.0f;       // how much taller the track gets under the pointer
constexpr float kKnobRadius = 6.0f;

long long NowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

D2D1_MATRIX_3X2_F ScaleAbout(const D2D1_POINT_2F& centre, float scale) {
    return D2D1::Matrix3x2F::Scale(scale, scale, centre);
}

// Fills an icon, a pair of convex shapes in the unit square mapped onto `box`, and
// rounds its corners with a stroke of the same colour. The stroke also closes the
// hairline where two halves of the play triangle meet.
void DrawIconShapes(ID2D1DeviceContext* context, const ui::IconShape (&shapes)[2],
                    const D2D1_RECT_F& box, ID2D1Brush* brush) {
    ComPtr<ID2D1Factory> factory;
    context->GetFactory(factory.GetAddressOf());
    if (!factory) return;
    ComPtr<ID2D1StrokeStyle> style;
    factory->CreateStrokeStyle(
        D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                    D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
        nullptr, 0, style.GetAddressOf());

    const float inset = kIconStroke * 0.5f;
    const float width = box.right - box.left - kIconStroke;
    const float height = box.bottom - box.top - kIconStroke;
    const auto map = [&](const ui::IconPoint& p) {
        return D2D1::Point2F(box.left + inset + p.x * width, box.top + inset + p.y * height);
    };
    for (const ui::IconShape& shape : shapes) {
        ComPtr<ID2D1PathGeometry> geometry;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(factory->CreatePathGeometry(geometry.GetAddressOf())) ||
            FAILED(geometry->Open(sink.GetAddressOf()))) {
            continue;
        }
        sink->BeginFigure(map(shape.corner[0]), D2D1_FIGURE_BEGIN_FILLED);
        for (int i = 1; i < 4; ++i) sink->AddLine(map(shape.corner[i]));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        context->FillGeometry(geometry.Get(), brush);
        context->DrawGeometry(geometry.Get(), brush, kIconStroke, style.Get());
    }
}

D2D1_RECT_F CentredBox(const D2D1_RECT_F& rect, float width, float height, float dx = 0.0f) {
    const float cx = (rect.left + rect.right) * 0.5f + dx;
    const float cy = (rect.top + rect.bottom) * 0.5f;
    return D2D1::RectF(cx - width * 0.5f, cy - height * 0.5f, cx + width * 0.5f,
                       cy + height * 0.5f);
}

bool Inside(const D2D1_RECT_F& rect, float x, float y) {
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

D2D1_POINT_2F Centre(const D2D1_RECT_F& rect) {
    return D2D1::Point2F((rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f);
}

} // namespace

bool MediaPage::Create(IDWriteFactory* factory, platform::Media& media,
                       platform::LyricsService& lyrics, platform::AudioSpectrum& spectrum,
                       platform::SpotifyLibrary& spotify) {
    media_ = &media;
    spotify_ = &spotify;
    lyrics_ = &lyrics;
    spectrum_ = &spectrum;
    return lyricsView_.Create(factory) &&
           MakeIslandFormat(factory, th::UiFont, 16.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                            DWRITE_TEXT_ALIGNMENT_LEADING, title_) &&
           MakeIslandFormat(factory, th::UiFont, th::TextSize, DWRITE_FONT_WEIGHT_NORMAL,
                            DWRITE_TEXT_ALIGNMENT_LEADING, artist_) &&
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
    return ui::ComputeMediaPanelLayout(state.sources, lyricsOn_).heightDip;
}

bool MediaPage::HeartShown(const core::MediaState& state) const {
    if (!spotify_->Configured() || !state.active) return false;
    const std::vector<core::MediaSource> sources = media_->Sources();
    return state.selected >= 0 && state.selected < static_cast<int>(sources.size()) &&
           core::IsSpotifySource(sources[static_cast<size_t>(state.selected)].id);
}

bool MediaPage::Dirty() const {
    return !(media_->State() == painted_) || spotify_->Revision() != paintedSpotify_ ||
           media_->Timeline().positionMs / 1000 != paintedSecond_ ||
           media_->ArtVersion() != paintedCover_ ||
           (lyricsOn_ && lyrics_->Revision() != paintedLyrics_);
}

void MediaPage::Opened() {
    spotifyKey_.clear();
    cover_.Reset();
    sourceIcons_.clear();
    coverPrev_.Reset();
    coverVersion_ = 0;
    // What is showing now is the starting point: nothing animates into the page opening.
    settled_ = false;
    pressed_ = -1;
    seeking_ = false;
}

ID2D1Bitmap* MediaPage::SourceIcon(ID2D1DeviceContext* context, const std::wstring& id) {
    const auto found = sourceIcons_.find(id);
    if (found != sourceIcons_.end()) return found->second.Get();
    ComPtr<ID2D1Bitmap> bitmap;
    const auto pixels = platform::AppIconFor(id);
    if (pixels && pixels->size > 0) {
        context->CreateBitmap(
            D2D1::SizeU(static_cast<UINT32>(pixels->size), static_cast<UINT32>(pixels->size)),
            pixels->bgra.data(), static_cast<UINT32>(pixels->size) * 4,
            D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)),
            bitmap.GetAddressOf());
    }
    sourceIcons_[id] = bitmap;
    return bitmap.Get();
}

ID2D1Bitmap* MediaPage::CoverBitmap(ID2D1DeviceContext* context) {
    const std::vector<std::uint8_t>& pixels = media_->Art();
    const int px = media_->ArtPx();
    const bool hasArt = !pixels.empty() && px > 0;
    const unsigned version = media_->ArtVersion();
    if (version != coverVersion_) {
        // A new cover (or none): the old one stays under it while the new one fades in.
        // A page that has not painted since it opened has nothing to fade from.
        if (settled_ && (cover_ || hasArt)) {
            coverPrev_ = cover_;
            coverMotion_.Start(NowMs(), th::motion::TrackChangeMs);
        }
        cover_.Reset();
        coverVersion_ = version;
        if (hasArt) {
            context->CreateBitmap(
                D2D1::SizeU(px, px), pixels.data(), px * 4,
                D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,
                                                         D2D1_ALPHA_MODE_PREMULTIPLIED)),
                cover_.GetAddressOf());
        }
    }
    return cover_.Get();
}

int MediaPage::HitAt(float x, float y) const {
    const core::MediaState state = media_->State();
    if (!state.active) return -1;
    const ui::MediaPanelLayout layout = ui::ComputeMediaPanelLayout(state.sources, lyricsOn_);
    if (state.sources >= 0 && media_->Timeline().durationMs > 0 && Inside(layout.trackHit, x, y)) {
        return kSeekBar;
    }
    if (lyricsButton_ && Inside(layout.lyricsToggle, x, y)) return kLyricsToggle;
    if (Inside(layout.heart, x, y) && HeartShown(state)) return kHeart;
    if (state.shuffleAvailable && Inside(layout.shuffle, x, y)) return kShuffle;
    if (state.repeatMode != core::kRepeatUnavailable && Inside(layout.repeat, x, y)) return kRepeat;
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
    if (control == 0) {
        slideDir_ = -1;
        kick_[0].Start(NowMs(), th::motion::ControlKickMs);
        media_->Previous();
    } else if (control == 1) {
        media_->PlayPause();
    } else if (control == 2) {
        slideDir_ = 1;
        kick_[1].Start(NowMs(), th::motion::ControlKickMs);
        media_->Next();
    } else if (control == kHeart) {
        const core::MediaState state = media_->State();
        spotify_->Toggle(state.title, state.artist);
    } else if (control == kShuffle) {
        media_->SetShuffle(!media_->State().shuffleOn);
    } else if (control == kRepeat) {
        media_->SetRepeat(core::NextRepeatMode(media_->State().repeatMode));
    } else if (control == kLyricsToggle) {
        lyricsOn_ = !lyricsOn_;
    } else if (control >= kChipBase) {
        media_->Select(control - kChipBase);
    }
    return PageReaction::Repaint;
}

PageReaction MediaPage::Press(int control, float x, float) {
    if (control == kSeekBar) {
        seeking_ = true;
        pressed_ = -1;
        seekFraction_ = ui::TrackFraction(D2D1::RectF(barLeft_, 0.0f, barRight_, 1.0f), x);
        return PageReaction::Repaint;
    }
    pressed_ = control;
    return Click(control);
}

PageReaction MediaPage::Drag(float x, float) {
    if (!seeking_) return PageReaction::None;
    seekFraction_ = ui::TrackFraction(D2D1::RectF(barLeft_, 0.0f, barRight_, 1.0f), x);
    return PageReaction::Repaint;
}

PageReaction MediaPage::Release() {
    pressed_ = -1;
    if (seeking_) {
        seeking_ = false;
        const long long duration = media_->Timeline().durationMs;
        media_->Seek(static_cast<long long>(seekFraction_ * static_cast<float>(duration)));
    }
    return PageReaction::Repaint;
}

void MediaPage::Paint(ID2D1DeviceContext* context, const IslandPalette& palette, int hover) {
    const core::MediaState state = media_->State();
    const core::MediaTimeline timeline = media_->Timeline();
    const std::vector<core::MediaSource> sources = media_->Sources();
    const ui::MediaPanelLayout layout = ui::ComputeMediaPanelLayout(state.active ? state.sources : 0, lyricsOn_);

    const long long now = NowMs();
    const long long elapsed = settled_ ? (std::min)(now - lastPaintMs_, 100LL) : 0;
    lastPaintMs_ = now;
    bool lyricsMoving = false;

    // What changed since the last paint becomes motion, except on the first paint after
    // the page opens, which only adopts what is there.
    if (state.title != titleShown_ || state.artist != artistShown_) {
        if (settled_) {
            titlePrev_ = titleShown_;
            artistPrev_ = artistShown_;
            textMotion_.Start(now, th::motion::TrackChangeMs);
        }
        titleShown_ = state.title;
        artistShown_ = state.artist;
    }
    const float morphTarget = state.playing ? 1.0f : 0.0f;
    morph_ = settled_ ? core::Approach(morph_, morphTarget, elapsed, th::motion::PlayMorphMs)
                      : morphTarget;
    const int fadeMs = th::motion::ControlFadeMs;
    const float barTarget = (hover == kSeekBar || seeking_) ? 1.0f : 0.0f;
    for (int i = 0; i < 3; ++i) {
        hover_[i] = core::Approach(hover_[i], hover == i ? 1.0f : 0.0f, elapsed, fadeMs);
        press_[i] = core::Approach(press_[i], pressed_ == i ? 1.0f : 0.0f, elapsed, fadeMs);
    }
    for (int i = 0; i < ui::kMaxMediaChips; ++i) {
        chipHover_[i] =
            core::Approach(chipHover_[i], hover == kChipBase + i ? 1.0f : 0.0f, elapsed, fadeMs);
    }
    barHover_ = core::Approach(barHover_, barTarget, elapsed, fadeMs);
    toggleHover_ = core::Approach(toggleHover_, hover == kLyricsToggle ? 1.0f : 0.0f, elapsed, fadeMs);
    heartHover_ = core::Approach(heartHover_, hover == kHeart ? 1.0f : 0.0f, elapsed, fadeMs);
    shuffleHover_ = core::Approach(shuffleHover_, hover == kShuffle ? 1.0f : 0.0f, elapsed, fadeMs);
    repeatHover_ = core::Approach(repeatHover_, hover == kRepeat ? 1.0f : 0.0f, elapsed, fadeMs);
    const float mixTarget = lyricsOn_ ? 1.0f : 0.0f;
    lyricsMix_ = settled_ ? core::Approach(lyricsMix_, mixTarget, elapsed, th::motion::PageSlideMs)
                          : mixTarget;
    if (lyricsOn_) lyrics_->Follow(state.active, state.title, state.artist, timeline.durationMs);
    barLeft_ = layout.track.left;
    barRight_ = layout.track.right;

    const auto drawText = [&](const std::wstring& value, IDWriteTextFormat* format,
                              const D2D1_RECT_F& rect, ID2D1Brush* brush) {
        context->DrawText(value.c_str(), static_cast<UINT32>(value.size()), format, rect, brush,
                          D2D1_DRAW_TEXT_OPTIONS_CLIP);
    };
    // A line of text that, while the track changes, slides out one way as it fades and
    // the new one slides in from the other.
    const auto drawSliding = [&](const std::wstring& current, const std::wstring& previous,
                                 IDWriteTextFormat* format, const D2D1_RECT_F& rect,
                                 ID2D1SolidColorBrush* brush) {
        if (!textMotion_.Running(now)) {
            drawText(current, format, rect, brush);
            return;
        }
        const float p = textMotion_.Progress(now);
        const float dir = static_cast<float>(slideDir_);
        const auto shifted = [&](float dx) {
            return D2D1::RectF(rect.left + dx, rect.top, rect.right + dx, rect.bottom);
        };
        brush->SetOpacity(1.0f - p);
        drawText(previous, format, shifted(-dir * kTextTravel * p), brush);
        brush->SetOpacity(p);
        drawText(current, format, shifted(dir * kTextTravel * (1.0f - p)), brush);
        brush->SetOpacity(1.0f);
    };

    if (!state.active) {
        drawText(L"Nothing playing", title_.Get(),
                 D2D1::RectF(0.0f, 0.0f, layout.widthDip, kIdleHeightDip), palette.dim.Get());
    } else {
        D2D1_MATRIX_3X2_F base;
        context->GetTransform(&base);
        // The cover, title and artist, which the lyrics fade over when they are on.
        const bool fading = lyricsMix_ > 0.0f && lyricsMix_ < 1.0f;
        if (fading) {
            context->PushLayer(D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr,
                                                      D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                                      D2D1::IdentityMatrix(), 1.0f - lyricsMix_,
                                                      nullptr, D2D1_LAYER_OPTIONS1_NONE),
                               nullptr);
        }
        if (lyricsMix_ < 1.0f) {
        // The cover: the picture of the track, or a plain soft tile without one. When it
        // changes the old one stays put and the new one settles in over it.
        ID2D1Bitmap* cover = CoverBitmap(context);
        const auto drawCover = [&](ID2D1Bitmap* bitmap, float opacity, float scale) {
            const D2D1_ROUNDED_RECT shape = ui::RoundedRect(layout.cover, kCoverRadius);
            context->SetTransform(ScaleAbout(Centre(layout.cover), scale) * base);
            ComPtr<ID2D1BitmapBrush> brush;
            if (bitmap && SUCCEEDED(context->CreateBitmapBrush(bitmap, brush.GetAddressOf()))) {
                const float fit =
                    (layout.cover.right - layout.cover.left) / static_cast<float>(media_->ArtPx());
                brush->SetInterpolationMode(D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
                brush->SetTransform(D2D1::Matrix3x2F::Scale(fit, fit) *
                                    D2D1::Matrix3x2F::Translation(layout.cover.left, layout.cover.top));
                brush->SetOpacity(opacity);
                context->FillRoundedRectangle(shape, brush.Get());
            } else {
                palette.accentSoft->SetOpacity(opacity);
                context->FillRoundedRectangle(shape, palette.accentSoft.Get());
                palette.accentSoft->SetOpacity(1.0f);
            }
            context->SetTransform(base);
        };
        if (coverMotion_.Running(now)) {
            const float p = coverMotion_.Progress(now);
            drawCover(coverPrev_.Get(), 1.0f, 1.0f);
            drawCover(cover, p, kCoverSettleScale + (1.0f - kCoverSettleScale) * p);
        } else {
            coverPrev_.Reset();
            drawCover(cover, 1.0f, 1.0f);
        }

        drawSliding(state.title, titlePrev_, title_.Get(), layout.title, palette.text.Get());
        drawSliding(state.artist, artistPrev_, artist_.Get(), layout.artist, palette.dim.Get());

        // The spectrum of what the system is playing: bars while the song plays, a row of
        // dots when it is paused.
        {
            float heard[core::kSpectrumBands]{};
            if (state.playing) spectrum_->Bands(heard);
            const float width = layout.spectrum.right - layout.spectrum.left;
            const float height = layout.spectrum.bottom - layout.spectrum.top;
            const float bar = 3.0f;
            const float gap = (width - bar * core::kSpectrumBands) / (core::kSpectrumBands - 1);
            const float mid = (layout.spectrum.top + layout.spectrum.bottom) * 0.5f;
            for (int i = 0; i < core::kSpectrumBands; ++i) {
                if (heard[i] > bars_[i]) {
                    bars_[i] += (heard[i] - bars_[i]) * (std::min)(1.0f, static_cast<float>(elapsed) / 45.0f);
                } else {
                    bars_[i] = (std::max)(heard[i], bars_[i] - static_cast<float>(elapsed) * 0.0022f);
                }
                const float x = layout.spectrum.left + static_cast<float>(i) * (bar + gap);
                if (!state.playing && bars_[i] < 0.02f) {
                    ui::DrawDot(context, palette.dim.Get(), D2D1::Point2F(x + bar * 0.5f, mid), 1.4f);
                    continue;
                }
                const float h = (std::max)(bar, bars_[i] * height);
                ui::FillPill(context, palette.accent.Get(),
                             ui::RoundedRect(D2D1::RectF(x, mid - h * 0.5f, x + bar, mid + h * 0.5f), bar * 0.5f));
            }
        }
        }
        if (fading) context->PopLayer();

        if (lyricsMix_ > 0.0f) {
            lyricsMoving = lyricsView_.Paint(context, palette, layout.lyricsArea, lyrics_->Current(),
                                             timeline.positionMs + lyricsOffsetMs_, state.playing,
                                             lyricsMix_);
        }
        paintedLyrics_ = lyrics_->Revision();

        // Progress: the track, what has played, a handle that appears under the pointer,
        // and the times at its ends. A stream with no length shows an empty track and no
        // times. While dragging, the bar shows where the drag would land.
        const float progress = seeking_ ? seekFraction_ : core::MediaProgress(timeline);
        D2D1_RECT_F track = layout.track;
        track.top -= kBarGrow * barHover_;
        track.bottom += kBarGrow * barHover_;
        const float trackRadius = (track.bottom - track.top) * 0.5f;
        ui::FillPill(context, palette.track.Get(), ui::RoundedRect(track, trackRadius));
        if (progress > 0.0f) {
            D2D1_RECT_F played = track;
            played.right = played.left + (played.right - played.left) * progress;
            ui::FillPill(context, palette.accent.Get(), ui::RoundedRect(played, trackRadius));
        }
        if (barHover_ > 0.0f && timeline.durationMs > 0) {
            const float x = track.left + (track.right - track.left) * progress;
            palette.text->SetOpacity(barHover_);
            ui::DrawDot(context, palette.text.Get(),
                        D2D1::Point2F(x, (track.top + track.bottom) * 0.5f), kKnobRadius * barHover_);
            palette.text->SetOpacity(1.0f);
        }
        if (timeline.durationMs > 0) {
            const long long shown =
                seeking_ ? static_cast<long long>(seekFraction_ * static_cast<float>(timeline.durationMs))
                         : timeline.positionMs;
            drawText(core::FormatClock(shown), elapsed_.Get(), layout.elapsed,
                     seeking_ ? palette.text.Get() : palette.dim.Get());
            // The time left, as a player shows it: what is not yet played, with a minus.
            drawText(L"-" + core::FormatClock((std::max)(0LL, timeline.durationMs - shown)), total_.Get(),
                     layout.total, palette.dim.Get());
        }

        // Transport. The side buttons are vector icons that brighten and show a soft
        // disc under the pointer, dip when pressed and nudge the way they point when
        // clicked; play/pause is the accent disc, its icon morphing between the two.
        const auto sideButton = [&](int index, const D2D1_RECT_F& rect, bool next) {
            const float amount = hover_[index];
            const D2D1_POINT_2F centre = Centre(rect);
            context->SetTransform(ScaleAbout(centre, 1.0f - (1.0f - kPressScale) * press_[index]) * base);
            palette.hoverBg->SetOpacity(0.45f + 0.55f * amount);
            ui::DrawDot(context, palette.hoverBg.Get(), centre, (rect.right - rect.left) * 0.5f);
            palette.hoverBg->SetOpacity(1.0f);

            const core::Transition& kick = kick_[next ? 1 : 0];
            float nudge = 0.0f;
            if (kick.Running(now)) {
                nudge = (next ? 1.0f : -1.0f) * kKickTravel *
                        std::sin(3.14159265f * kick.Progress(now));
            }
            ui::IconShape shapes[2];
            ui::SkipShapes(next, shapes);
            const D2D1_RECT_F box = CentredBox(rect, kSkipIconW, kSkipIconH, nudge);
            palette.dim->SetOpacity(1.0f - amount);
            DrawIconShapes(context, shapes, box, palette.dim.Get());
            palette.dim->SetOpacity(1.0f);
            palette.text->SetOpacity(amount);
            DrawIconShapes(context, shapes, box, palette.text.Get());
            palette.text->SetOpacity(1.0f);
            context->SetTransform(base);
        };
        sideButton(0, layout.previous, false);
        sideButton(2, layout.next, true);

        const float mainRadius = (layout.playPause.right - layout.playPause.left) * 0.5f;
        const D2D1_POINT_2F mainCentre = Centre(layout.playPause);
        context->SetTransform(ScaleAbout(mainCentre, 1.0f - (1.0f - kPressScale) * press_[1]) * base);
        // A soft disc under the icon, a little brighter under the pointer.
        palette.hoverBg->SetOpacity(0.75f + 0.25f * hover_[1]);
        ui::DrawDot(context, palette.hoverBg.Get(), mainCentre, mainRadius);
        palette.hoverBg->SetOpacity(1.0f);
        ui::IconShape playPause[2];
        ui::PlayPauseShapes(core::EaseOutCubic(morph_), playPause);
        DrawIconShapes(context, playPause, CentredBox(layout.playPause, kPlayIconW, kPlayIconH),
                       palette.text.Get());
        context->SetTransform(base);

        // Shuffle and repeat: shown only when the app offers them, lit while on.
        const auto modeButton = [&](const D2D1_RECT_F& rect, const wchar_t* glyph, bool on, float amount) {
            const D2D1_POINT_2F centre = Centre(rect);
            if (on) ui::DrawDot(context, palette.accentSoft.Get(), centre, (rect.right - rect.left) * 0.5f);
            palette.hoverBg->SetOpacity(amount);
            ui::DrawDot(context, palette.hoverBg.Get(), centre, (rect.right - rect.left) * 0.5f);
            palette.hoverBg->SetOpacity(1.0f);
            ui::DrawGlyph(context, glyph, icons_.Get(),
                          on ? palette.accent.Get() : (amount > 0.5f ? palette.text.Get() : palette.dim.Get()), rect);
        };
        if (state.shuffleAvailable) {
            modeButton(layout.shuffle, th::glyph::Shuffle, state.shuffleOn, shuffleHover_);
        }
        if (state.repeatMode != core::kRepeatUnavailable) {
            modeButton(layout.repeat,
                       state.repeatMode == core::kRepeatTrack ? th::glyph::RepeatOne : th::glyph::RepeatAll,
                       state.repeatMode != core::kRepeatNone, repeatHover_);
        }

        // The heart: whether the song is in the Spotify library. Saved is a filled accent heart;
        // while something is on its way it is dimmed. A click saves, or removes, or signs in.
        if (HeartShown(state)) {
            const std::wstring key = state.title + L"\n" + state.artist;
            if (key != spotifyKey_) {
                spotifyKey_ = key;
                spotify_->Check(state.title, state.artist);
            }
            const platform::SavedState saved = spotify_->State();
            const D2D1_POINT_2F centre = Centre(layout.heart);
            palette.hoverBg->SetOpacity(heartHover_);
            ui::DrawDot(context, palette.hoverBg.Get(), centre, (layout.heart.right - layout.heart.left) * 0.5f);
            palette.hoverBg->SetOpacity(1.0f);
            const bool isSaved = saved == platform::SavedState::Saved;
            ID2D1SolidColorBrush* brush =
                isSaved ? palette.accent.Get() : (heartHover_ > 0.5f ? palette.text.Get() : palette.dim.Get());
            if (saved == platform::SavedState::Working) brush->SetOpacity(0.5f);
            ui::DrawGlyph(context, isSaved ? th::glyph::HeartFill : th::glyph::Heart, icons_.Get(), brush,
                          layout.heart);
            brush->SetOpacity(1.0f);
        }
        paintedSpotify_ = spotify_->Revision();

        // The lyrics button, lit while they are on.
        if (lyricsButton_) {
            const D2D1_POINT_2F centre = Centre(layout.lyricsToggle);
            palette.hoverBg->SetOpacity(toggleHover_);
            ui::DrawDot(context, palette.hoverBg.Get(), centre,
                        (layout.lyricsToggle.right - layout.lyricsToggle.left) * 0.5f);
            palette.hoverBg->SetOpacity(1.0f);
            ui::DrawGlyph(context, th::glyph::Microphone, icons_.Get(),
                          lyricsOn_ ? palette.accent.Get()
                                    : (toggleHover_ > 0.5f ? palette.text.Get() : palette.dim.Get()),
                          layout.lyricsToggle);
        }

        // The source picker: one round button per app with its icon, the followed one lit,
        // a dot on those that are playing.
        for (int i = 0; i < layout.chipCount && i < static_cast<int>(sources.size()); ++i) {
            const D2D1_RECT_F rect = layout.chip[i];
            const core::MediaSource& source = sources[static_cast<size_t>(i)];
            const bool selected = i == state.selected;
            const D2D1_POINT_2F centre = Centre(rect);
            const float radius = (rect.right - rect.left) * 0.5f;
            ui::DrawDot(context, selected ? palette.accentSoft.Get() : palette.track.Get(), centre, radius);
            if (chipHover_[i] > 0.0f) {
                palette.hoverBg->SetOpacity(chipHover_[i]);
                ui::DrawDot(context, palette.hoverBg.Get(), centre, radius);
                palette.hoverBg->SetOpacity(1.0f);
            }
            if (selected) {
                context->DrawEllipse(D2D1::Ellipse(centre, radius - 0.75f, radius - 0.75f), palette.accent.Get(), 1.5f);
            }

            ID2D1Bitmap* icon = SourceIcon(context, source.id);
            if (icon) {
                const D2D1_RECT_F box = CentredBox(rect, kSourceIconPx, kSourceIconPx, 0.0f);
                context->DrawBitmap(icon, box, selected ? 1.0f : 0.8f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            } else {
                const std::wstring initial = source.name.empty() ? L"?" : source.name.substr(0, 1);
                drawText(initial, chip_.Get(), rect, selected ? palette.text.Get() : palette.dim.Get());
            }
            if (source.playing) {
                const D2D1_POINT_2F dot = D2D1::Point2F(rect.right - 4.0f, rect.bottom - 4.0f);
                ui::DrawDot(context, palette.background.Get(), dot, kPlayingDotRadius + 1.5f);
                ui::DrawDot(context, palette.accent.Get(), dot, kPlayingDotRadius);
            }
        }
    }

    // Whether anything is still moving, so the panel keeps repainting.
    bool moving = textMotion_.Running(now) || coverMotion_.Running(now) ||
                  kick_[0].Running(now) || kick_[1].Running(now) || morph_ != morphTarget ||
                  barHover_ != barTarget || toggleHover_ != (hover == kLyricsToggle ? 1.0f : 0.0f) ||
                  shuffleHover_ != (hover == kShuffle ? 1.0f : 0.0f) ||
                  heartHover_ != (hover == kHeart ? 1.0f : 0.0f) ||
                  repeatHover_ != (hover == kRepeat ? 1.0f : 0.0f) ||
                  lyricsMix_ != mixTarget || lyricsMoving || (state.active && state.playing);
    for (int i = 0; i < core::kSpectrumBands && !moving; ++i) moving = bars_[i] > 0.02f;
    for (int i = 0; i < 3 && !moving; ++i) {
        moving = hover_[i] != (hover == i ? 1.0f : 0.0f) ||
                 press_[i] != (pressed_ == i ? 1.0f : 0.0f);
    }
    for (int i = 0; i < ui::kMaxMediaChips && !moving; ++i) {
        moving = chipHover_[i] != (hover == kChipBase + i ? 1.0f : 0.0f);
    }
    animating_ = state.active && moving;
    settled_ = true;

    painted_ = state;
    paintedSecond_ = timeline.positionMs / 1000;
    paintedCover_ = media_->ArtVersion();
}

} // namespace bruma::shell
