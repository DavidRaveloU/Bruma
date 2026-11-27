#include "check.h"
#include "core/media.h"

using bruma::core::MediaCaption;
using bruma::core::MediaState;

namespace {

void CheckMediaClock() {
    using bruma::core::MediaClock;
    const std::wstring track = L"a";

    // Between reports it runs on its own, and a report of the past is brought up to now.
    MediaClock clock;
    clock.Update(5000, 300, 200000, true, track, 1000);
    CHECK(clock.Position(1000) == 5300);
    CHECK(clock.Position(2000) == 6300);

    // The case that showed: a report that repeats an old position (an app that refreshes
    // its timestamp without moving the position) must not pull the clock back, nor hold
    // it still. It runs steadily through every poll.
    long long previous = clock.Position(2000);
    for (long long now = 2500; now <= 9000; now += 500) {
        clock.Update(5000, 100, 200000, true, track, now);
        const long long position = clock.Position(now);
        CHECK(position >= previous);
        previous = position;
    }
    CHECK(clock.Position(9000) == 13300);

    // A small disagreement either way is noise and changes nothing.
    MediaClock steady;
    steady.Update(10000, 0, 200000, true, track, 0);
    steady.Update(10900, 0, 200000, true, track, 1000); // 0.1 s behind the clock
    CHECK(steady.Position(1000) == 11000);
    steady.Update(13000, 0, 200000, true, track, 2000); // 1.0 s ahead of the clock
    CHECK(steady.Position(2000) == 12000);

    // A forward jump past the tolerance is a seek, taken at once.
    steady.Update(90000, 0, 200000, true, track, 3000);
    CHECK(steady.Position(3000) == 90000);

    // A backward jump is held until a second report agrees with it.
    steady.Update(20000, 0, 200000, true, track, 4000);
    CHECK(steady.Position(4000) == 91000); // not believed yet
    steady.Update(20500, 0, 200000, true, track, 4500);
    CHECK(steady.Position(4500) == 20500); // confirmed: a real seek
    // ...and a lone backward blip is forgotten when the clock's own course resumes.
    steady.Update(100, 0, 200000, true, track, 5000);
    CHECK(steady.Position(5000) == 21000);
    steady.Update(21500, 0, 200000, true, track, 5500);
    steady.Update(22000, 0, 200000, true, track, 6000);
    CHECK(steady.Position(6000) == 22000);

    // A new track, a pause or a change of length re-anchors at once.
    MediaClock changes;
    changes.Update(50000, 0, 200000, true, track, 0);
    changes.Update(1000, 0, 180000, true, L"b", 1000);
    CHECK(changes.Position(1000) == 1000);
    changes.Update(1000, 0, 180000, false, L"b", 2000);
    CHECK(changes.Position(2000) == 1000);
    CHECK(changes.Position(9000) == 1000); // paused: it stands still
    changes.Update(1000, 0, 180000, true, L"b", 10000);
    CHECK(changes.Position(11000) == 2000);

    // It never runs past the end, and an absurdly old report is not added on.
    CHECK(changes.Position(1000000) == 180000);
    MediaClock stale;
    stale.Update(3000, 60000, 200000, true, track, 0);
    CHECK(stale.Position(0) == 3000);

    // Seeking by the user moves it at once and cancels a pending jump.
    MediaClock seek;
    seek.Update(10000, 0, 200000, true, track, 0);
    seek.SeekTo(40000, 500);
    CHECK(seek.Position(1500) == 41000);
    seek.Reset();
    CHECK(seek.Position(5000) == 0);
}

} // namespace

void RunMediaTests() {
    // Repeat cycles off, list, track, off; an unavailable mode never turns into one.
    CHECK(bruma::core::NextRepeatMode(bruma::core::kRepeatNone) == bruma::core::kRepeatList);
    CHECK(bruma::core::NextRepeatMode(bruma::core::kRepeatList) == bruma::core::kRepeatTrack);
    CHECK(bruma::core::NextRepeatMode(bruma::core::kRepeatTrack) == bruma::core::kRepeatNone);
    CHECK(bruma::core::NextRepeatMode(bruma::core::kRepeatUnavailable) == bruma::core::kRepeatUnavailable);
    CHECK(bruma::core::NextRepeatMode(9) == 9);
    CheckMediaClock();
    MediaState state;
    state.active = true;
    state.title = L"Blue in Green";
    state.artist = L"Miles Davis";
    CHECK(MediaCaption(state) == L"Blue in Green – Miles Davis");

    // An app that gives no artist (a browser tab, say) shows the title alone.
    state.artist.clear();
    CHECK(MediaCaption(state) == L"Blue in Green");

    // Nothing but an artist still says something; nothing at all says nothing.
    state.title.clear();
    state.artist = L"Miles Davis";
    CHECK(MediaCaption(state) == L"Miles Davis");
    state.artist.clear();
    CHECK(MediaCaption(state).empty());

    // Track time reads m:ss, grows an hours field, and never goes negative.
    CHECK(bruma::core::FormatClock(0) == L"0:00");
    CHECK(bruma::core::FormatClock(999) == L"0:00");
    CHECK(bruma::core::FormatClock(65000) == L"1:05");
    CHECK(bruma::core::FormatClock(3599000) == L"59:59");
    CHECK(bruma::core::FormatClock(3600000) == L"1:00:00");
    CHECK(bruma::core::FormatClock(-5) == L"0:00");

    // Progress is a fraction, clamped, and zero for a stream with no length.
    using bruma::core::MediaProgress;
    using bruma::core::MediaTimeline;
    CHECK(MediaProgress(MediaTimeline{30000, 120000}) == 0.25f);
    CHECK(MediaProgress(MediaTimeline{500, 0}) == 0.0f);
    CHECK(MediaProgress(MediaTimeline{200000, 120000}) == 1.0f);
    CHECK(MediaProgress(MediaTimeline{-10, 120000}) == 0.0f);

    // Readable names from the identities Windows reports.
    using bruma::core::SourceName;
    CHECK(SourceName(L"Spotify.exe") == L"Spotify");
    CHECK(SourceName(L"chrome.exe") == L"Chrome");
    CHECK(SourceName(L"TelegramMessenger.TelegramDesktop_8wekyb3d8bbwe!App") == L"TelegramDesktop");
    CHECK(SourceName(L"SpotifyAB.SpotifyMusic_zpdnekdrzrea0!Spotify") == L"SpotifyMusic");
    CHECK(SourceName(L"Helium.SS726HZ4YZ7OP5WFYCTIVQFP5Y") == L"Helium");
    CHECK(SourceName(L"").empty());

    // Which source the island follows.
    using bruma::core::ChooseSource;
    using bruma::core::MediaSource;
    const auto source = [](const wchar_t* id, unsigned long long startedAt) {
        MediaSource s;
        s.id = id;
        s.startedAt = startedAt;
        return s;
    };
    CHECK(ChooseSource({}, L"", -1) == -1);
    // The last to start playing wins...
    CHECK(ChooseSource({source(L"a", 1), source(L"b", 3), source(L"c", 2)}, L"", -1) == 1);
    // ...unless the user picked one that still exists...
    CHECK(ChooseSource({source(L"a", 1), source(L"b", 3)}, L"a", -1) == 0);
    // ...and a pick that has gone is forgotten.
    CHECK(ChooseSource({source(L"a", 1), source(L"b", 3)}, L"zz", -1) == 1);
    // Nothing ever played: what Windows considers current, else the first.
    CHECK(ChooseSource({source(L"a", 0), source(L"b", 0)}, L"", 1) == 1);
    CHECK(ChooseSource({source(L"a", 0), source(L"b", 0)}, L"", -1) == 0);
    CHECK(ChooseSource({source(L"a", 0)}, L"", 7) == 0);

    // Equality drives repaint decisions: any visible change must differ.
    MediaState a, b;
    a.active = b.active = true;
    a.title = b.title = L"x";
    CHECK(a == b);
    b.playing = true;
    CHECK(!(a == b));
    b.playing = false;
    b.artist = L"y";
    CHECK(!(a == b));
    b.artist.clear();
    b.sources = 2;
    CHECK(!(a == b));
}

void RunSourceForEntryTests() {
    using bruma::core::MediaSource;
    using bruma::core::SourceForEntry;
    std::vector<MediaSource> sources(3);
    sources[0].id = L"Spotify.exe";
    sources[1].id = L"Microsoft.ZuneMusic_8wekyb3d8bbwe!Microsoft.ZuneMusic";
    sources[2].id = L"chrome.exe";

    // A classic app is matched by the name of its exe, in any case and with or without ".exe".
    CHECK(SourceForEntry(L"C:\\Users\\x\\AppData\\Roaming\\Spotify\\Spotify.exe", sources) == 0);
    CHECK(SourceForEntry(L"c:\\apps\\CHROME.EXE", sources) == 2);
    sources[2].id = L"Chrome";
    CHECK(SourceForEntry(L"C:\\Program Files\\Google\\Chrome\\chrome.exe", sources) == 2);

    // A packaged app by its AppUserModelID.
    CHECK(SourceForEntry(L"shell:AppsFolder\\Microsoft.ZuneMusic_8wekyb3d8bbwe!Microsoft.ZuneMusic", sources) == 1);
    CHECK(SourceForEntry(L"SHELL:APPSFOLDER\\microsoft.zunemusic_8wekyb3d8bbwe!microsoft.zunemusic", sources) == 1);

    // No session, no match: another app, a prefix of a name, an empty entry or an empty list.
    CHECK(SourceForEntry(L"C:\\Windows\\notepad.exe", sources) == -1);
    CHECK(SourceForEntry(L"C:\\x\\Spot.exe", sources) == -1);
    CHECK(SourceForEntry(L"shell:AppsFolder\\Other.App!App", sources) == -1);
    CHECK(SourceForEntry(L"", sources) == -1);
    CHECK(SourceForEntry(L"C:\\x\\Spotify.exe", {}) == -1);
}
