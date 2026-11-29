#pragma once
#include <cstdint>

#include "core/media.h"
#include "core/motion.h"
#include "platform/media.h"
#include "platform/lyrics.h"
#include "shell/island_page.h"
#include <map>

#include "platform/app_icon.h"
#include "platform/audio_spectrum.h"
#include "platform/spotify.h"
#include "shell/lyrics_view.h"
#include "ui/media_panel_layout.h"

namespace bruma::shell {

// The island's music widget: the cover, the title and artist, the progress of the
// track, the previous / play-pause / next controls and, with two or more players, a
// footer of chips to choose which one it follows. Every rect comes from
// ui::ComputeMediaPanelLayout.
//
// It animates what changes: a new track slides its title and artist and crossfades the
// cover, play and pause morph into each other, the controls fade under the pointer and
// dip when pressed, previous and next nudge in their direction, and the progress bar
// grows a handle that can be dragged to seek. These run inside the page, so it reports
// Animating() and the panel repaints it every frame until it settles.
class MediaPage : public IslandPage {
public:
    bool Create(IDWriteFactory* factory, platform::Media& media, platform::LyricsService& lyrics,
                platform::AudioSpectrum& spectrum, platform::SpotifyLibrary& spotify);

    // Moves the lyrics earlier (positive) or later (negative), for a song whose timing
    // runs off or an output with latency.
    void SetLyricsOffsetMs(int ms) { lyricsOffsetMs_ = ms; }

    // Shows or takes away the lyrics button; without it the lyrics view cannot be opened.
    void SetLyricsButton(bool shown) {
        lyricsButton_ = shown;
        if (!shown) lyricsOn_ = false;
    }

    const wchar_t* Glyph() const override { return ui::theme::glyph::Music; }
    bool Present() const override { return media_->State().active; }
    bool InTabs() const override { return media_->State().active; }
    bool Live() const override { return media_->State().playing; }
    float HeightDip() const override;
    bool Dirty() const override;
    void Opened() override;
    void Paint(ID2D1DeviceContext* context, const IslandPalette& palette, int hover) override;
    int HitAt(float x, float y) const override;
    PageReaction Click(int control) override;
    PageReaction Press(int control, float x, float y) override;
    PageReaction Drag(float x, float y) override;
    PageReaction Release() override;
    bool Animating() const override { return animating_; }

private:
    // Control ids: 0 previous, 1 play/pause, 2 next, 3 the progress bar, kChipBase + i
    // for a source chip.
    static constexpr int kSeekBar = 3;
    static constexpr int kLyricsToggle = 4;
    static constexpr int kShuffle = 5;
    static constexpr int kRepeat = 6;
    static constexpr int kHeart = 7;
    static constexpr int kChipBase = 10;

    ID2D1Bitmap* CoverBitmap(ID2D1DeviceContext* context);
    // Whether the heart shows: the followed app is Spotify and the library is set up.
    bool HeartShown(const core::MediaState& state) const;
    ID2D1Bitmap* SourceIcon(ID2D1DeviceContext* context, const std::wstring& id);

    platform::Media* media_ = nullptr;
    platform::LyricsService* lyrics_ = nullptr;
    platform::AudioSpectrum* spectrum_ = nullptr;
    platform::SpotifyLibrary* spotify_ = nullptr;
    std::wstring spotifyKey_;       // the song the library was last asked about
    unsigned paintedSpotify_ = 0;
    float heartHover_ = 0.0f;
    float bars_[core::kSpectrumBands]{}; // the bars as drawn: quick to rise, slow to fall
    // The icons of the apps as bitmaps of the device that paints them, by session id.
    std::map<std::wstring, Microsoft::WRL::ComPtr<ID2D1Bitmap>> sourceIcons_;
    LyricsView lyricsView_;
    int lyricsOffsetMs_ = 0;
    bool lyricsOn_ = false;     // the lyrics take over the cover, title and artist
    bool lyricsButton_ = true;  // the settings can take the button away (and the lyrics view with it)
    float lyricsMix_ = 0.0f;    // 0 cover, 1 lyrics, moved a little on every paint
    float toggleHover_ = 0.0f;
    float shuffleHover_ = 0.0f;
    float repeatHover_ = 0.0f;
    unsigned paintedLyrics_ = 0;

    Microsoft::WRL::ComPtr<IDWriteTextFormat> title_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> artist_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> elapsed_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> total_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> icons_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> chip_;

    Microsoft::WRL::ComPtr<ID2D1Bitmap> cover_;
    unsigned coverVersion_ = 0; // the version of the cover the bitmap was built from

    // The cover before the one on show, while the new one fades in over it.
    Microsoft::WRL::ComPtr<ID2D1Bitmap> coverPrev_;
    core::Transition coverMotion_;

    // The title and artist on show, and the ones they replace while they slide out.
    std::wstring titleShown_, artistShown_, titlePrev_, artistPrev_;
    core::Transition textMotion_;
    int slideDir_ = 1; // +1 after next, -1 after previous: which way the text travels

    // Animated values, moved a little on every paint.
    float morph_ = 0.0f;                 // 0 play, 1 pause
    float hover_[3]{};                   // previous, play/pause, next
    float press_[3]{};
    float chipHover_[ui::kMaxMediaChips]{};
    float barHover_ = 0.0f;              // the progress bar under the pointer or dragged
    core::Transition kick_[2];           // previous and next, nudged when clicked
    long long lastPaintMs_ = 0;
    bool settled_ = false; // the first paint after opening adopts the state without motion
    bool animating_ = false;

    int pressed_ = -1;      // the control the pointer went down on, while it is held
    bool seeking_ = false;
    float seekFraction_ = 0.0f;
    float barLeft_ = 0.0f, barRight_ = 0.0f; // the track as of the last paint, for Drag

    // What the last paint showed.
    core::MediaState painted_;
    long long paintedSecond_ = -1;
    unsigned paintedCover_ = 0;
};

} // namespace bruma::shell
