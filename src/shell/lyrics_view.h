#pragma once
#include <vector>

#include "platform/lyrics.h"
#include "shell/island_page.h"

namespace bruma::shell {

// The karaoke itself: the lyrics of a song as a few lines with the one being sung in the
// middle, a sweep of the accent colour running across it as it is sung, and the lines
// gliding up as the song moves on. A line wider than the area wraps onto a second row,
// centred, and the sweep runs along one row and then the next.
// Lyrics with no timing show as still text, and a song with none, or none yet, says so.
// It draws into an area of whatever page hosts it and owns nothing but its text formats.
class LyricsView {
public:
    bool Create(IDWriteFactory* factory);

    // Paints `state` in `area` as of `positionMs` into the song, at `opacity` (for the
    // host to fade it in and out). Returns whether it is still moving, so the host keeps
    // repainting it every frame.
    bool Paint(ID2D1DeviceContext* context, const IslandPalette& palette,
               const D2D1_RECT_F& area, const platform::LyricsState& state, long long positionMs,
               bool playing, float opacity);

private:
    IDWriteFactory* factory_ = nullptr;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> current_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> other_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> message_;

    // Laid-out lines of the song being shown, by index, for the size of the line being
    // sung and for the others; rebuilt when the song or the page width changes.
    const void* cachedLines_ = nullptr;
    float cachedWidth_ = 0.0f;
    std::vector<Microsoft::WRL::ComPtr<IDWriteTextLayout>> currentCache_;
    std::vector<Microsoft::WRL::ComPtr<IDWriteTextLayout>> otherCache_;
};

} // namespace bruma::shell
