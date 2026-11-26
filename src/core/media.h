#pragma once
#include <string>

namespace bruma::core {

// What is playing, as the island shows it. `active` is false when no app has a
// media session, and then nothing else means anything.
struct MediaState {
    bool active = false;
    bool playing = false;
    std::wstring title;
    std::wstring artist;

    bool operator==(const MediaState& other) const {
        return active == other.active && playing == other.playing && title == other.title &&
               artist == other.artist;
    }
};

// The one line the collapsed island shows: "Title - Artist", or just the title when
// the app gives no artist, or empty when there is neither.
std::wstring MediaCaption(const MediaState& state);

// Where the track is, in milliseconds. `durationMs` is 0 for a stream with no end
// (a live broadcast), and then there is no progress to show.
struct MediaTimeline {
    long long positionMs = 0;
    long long durationMs = 0;

    bool operator==(const MediaTimeline& other) const {
        return positionMs == other.positionMs && durationMs == other.durationMs;
    }
};

// "m:ss", or "h:mm:ss" from an hour up. Negative values read as zero.
std::wstring FormatClock(long long ms);

// How far along the track is, 0 to 1; 0 when the length is unknown.
float MediaProgress(const MediaTimeline& timeline);

} // namespace bruma::core
