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
    // Shuffle and repeat, as the app reports them. `shuffleAvailable` is false when the app
    // does not offer the control, and then the button is not shown.
    bool shuffleAvailable = false;
    bool shuffleOn = false;
    // kRepeatUnavailable when the app does not offer it, else one of the kRepeat* modes.
    int repeatMode = -1;

    bool operator==(const MediaState& other) const {
        return active == other.active && playing == other.playing && title == other.title &&
               artist == other.artist && sources == other.sources && selected == other.selected &&
               shuffleAvailable == other.shuffleAvailable && shuffleOn == other.shuffleOn &&
               repeatMode == other.repeatMode;
    }
};

// The repeat modes, with the values Windows uses (GlobalSystemMediaTransportControlsSession-
// PlaybackAutoRepeatMode), so they pass through unchanged.
inline constexpr int kRepeatUnavailable = -1;
inline constexpr int kRepeatNone = 0;
inline constexpr int kRepeatTrack = 1;
inline constexpr int kRepeatList = 2;

// What a click on the repeat button asks for next: off, then the whole list, then the one
// song, then off again, the order players use. An unavailable or unknown mode stays put.
int NextRepeatMode(int mode);

// One app with a media session.
struct MediaSource {
    std::wstring id;   // the app's identity, as Windows reports it
    std::wstring name; // what to call it
    bool playing = false;
    // What this app is playing, so a list of apps can say it without selecting each one.
    std::wstring title;
    std::wstring artist;
    // Order in which sources started playing: higher is later, 0 is never (since
    // Bruma started).
    unsigned long long startedAt = 0;
};

// The media session that belongs to a Dock entry (the exe path of a classic app, or
// "shell:AppsFolder" plus a backslash and the AppUserModelID of a packaged one), as an index into
// `sources`, or -1. A classic app matches by the name of its exe ("...\Spotify.exe" is the source
// "Spotify.exe" or "Spotify"); a packaged one by its AppUserModelID.
int SourceForEntry(const std::wstring& entry, const std::vector<MediaSource>& sources);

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

// Where the track is, kept as a clock that runs on its own between the reports of the
// app. A session reports its position as of the moment it last updated it, not as of
// now, and some apps (Spotify's desktop one) refresh that moment without moving the
// position, so a naive reading steps backwards and forwards. The clock extrapolates from
// an anchor, trusts a report only when it disagrees with the extrapolation by more than
// the tolerance, and holds a backward jump until a second report confirms it is a real
// seek. Time is the caller's clock, in milliseconds.
class MediaClock {
public:
    // How far a report may differ from the extrapolation before it counts as a seek.
    static constexpr long long kJitterMs = 1500;
    // How closely a second report must agree with a pending backward jump to confirm it.
    // Tighter than the polling interval, so a position that is simply stuck (it is
    // 500 ms behind where a real seek would be after one poll) never confirms.
    static constexpr long long kConfirmMs = 300;
    // A report older than this says nothing about where the track is now.
    static constexpr long long kMaxAgeMs = 10000;

    // A report: where the app says the track was `ageMs` ago. `trackKey` tells tracks
    // apart; a change of track, of length or of playing state re-anchors at once.
    void Update(long long reportedMs, long long ageMs, long long durationMs, bool playing,
                const std::wstring& trackKey, long long nowMs);
    // Jumps to a position the user chose.
    void SeekTo(long long positionMs, long long nowMs);
    void Reset();

    long long Position(long long nowMs) const;
    long long Duration() const { return durationMs_; }

private:
    long long anchorMs_ = 0;
    long long anchorAt_ = 0;
    long long durationMs_ = 0;
    bool playing_ = false;
    bool known_ = false;
    std::wstring key_;
    bool pending_ = false; // a backward jump waits for a second report
    long long pendingMs_ = 0;
    long long pendingAt_ = 0;
};

} // namespace bruma::core
