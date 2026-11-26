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
}
