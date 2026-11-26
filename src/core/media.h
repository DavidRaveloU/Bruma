#pragma once
#include <string>
#include <vector>

namespace bruma::core {

// What is playing, as the island shows it. `active` is false when no app has a
// media session, and then nothing else means anything.
struct MediaState {
    bool active = false;
    bool playing = false;
    std::wstring title;
    std::wstring artist;
    // How many apps have a media session, and which of them the rest of this state
    // describes (an index into Media::Sources()).
    int sources = 0;
    int selected = 0;

    bool operator==(const MediaState& other) const {
        return active == other.active && playing == other.playing && title == other.title &&
               artist == other.artist && sources == other.sources && selected == other.selected;
    }
};

// One app with a media session.
struct MediaSource {
    std::wstring id;   // the app's identity, as Windows reports it
    std::wstring name; // what to call it
    bool playing = false;
    // Order in which sources started playing: higher is later, 0 is never (since
    // Bruma started).
    unsigned long long startedAt = 0;
};

// A readable name from an app identity: "Spotify.exe" is "Spotify", and
// "TelegramMessenger.TelegramDesktop_8wekyb3d8bbwe!App" is "TelegramDesktop".
std::wstring SourceName(const std::wstring& appId);

// Which source the island follows, as an index into `sources`, or -1 with none.
// The one the user picked (`pinnedId`) while it still exists; otherwise the last
// one to start playing; and when none ever did, `systemChoice` (the session Windows
// itself considers current, or -1).
int ChooseSource(const std::vector<MediaSource>& sources, const std::wstring& pinnedId,
                 int systemChoice);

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
