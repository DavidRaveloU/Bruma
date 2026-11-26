#pragma once
#include <string>

#include "platform/lyrics.h"
#include "platform/media.h"
#include "shell/island_page.h"

namespace bruma::shell {

// The island's karaoke: the lyrics of the song that is playing, a few lines at a time
// with the one being sung in the middle, a sweep of colour running across it as it is
// sung, and the lines gliding up as the song moves on. Songs whose lyrics have no timing
// show as plain text. It only shows; nothing on it is clicked.
//
// The lookup starts when the page opens, not before, so the name of a song only leaves
// the machine for someone who asked for its lyrics.
class LyricsPage : public IslandPage {
public:
    bool Create(IDWriteFactory* factory, platform::Media& media, platform::LyricsService& lyrics);

    // Moves the lyrics earlier (positive) or later (negative), for a song whose timing
    // runs off or an output with latency.
    void SetOffsetMs(int ms) { offsetMs_ = ms; }

    const wchar_t* Glyph() const override;
    bool Present() const override { return media_->State().active; }
    bool Live() const override { return false; }
    float HeightDip() const override;
    bool Dirty() const override;
    void Opened() override { Follow(); }
    void Paint(ID2D1DeviceContext* context, const IslandPalette& palette, int hover) override;
    int HitAt(float, float) const override { return -1; }
    PageReaction Click(int) override { return PageReaction::None; }
    bool Animating() const override { return animating_; }

private:
    void Follow() const;
    long long PositionMs() const;

    IDWriteFactory* factory_ = nullptr;
    platform::Media* media_ = nullptr;
    platform::LyricsService* lyrics_ = nullptr;
    int offsetMs_ = 0;

    Microsoft::WRL::ComPtr<IDWriteTextFormat> current_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> other_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> message_;

    unsigned paintedRevision_ = 0;
    bool animating_ = false;
};

} // namespace bruma::shell
