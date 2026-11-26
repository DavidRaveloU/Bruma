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
