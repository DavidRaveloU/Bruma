#include "check.h"
#include "core/media.h"

using bruma::core::MediaCaption;
using bruma::core::MediaState;

void RunMediaTests() {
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
