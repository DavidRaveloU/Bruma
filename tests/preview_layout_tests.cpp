#include "check.h"

#include "ui/preview_layout.h"

using namespace bruma::ui;

namespace {
bool Overlap(const D2D1_RECT_F& a, const D2D1_RECT_F& b) {
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}
} // namespace

void RunPreviewLayoutTests() {
    // Nothing to show: no card.
    CHECK(ComputePreviewLayout({}, false, 1920.0f).widthDip == 0.0f);

    // One window: its shape is kept inside the thumbnail box, centred, with a title and a close mark under it.
    const PreviewLayout one = ComputePreviewLayout({{1920.0f, 1080.0f}}, false, 1920.0f);
    CHECK(one.cards.size() == 1 && !one.hasMedia);
    const PreviewCard& card = one.cards[0];
    CHECK_NEAR((card.thumb.right - card.thumb.left) / (card.thumb.bottom - card.thumb.top), 1920.0f / 1080.0f, 0.01f);
    CHECK((card.thumb.right - card.thumb.left) <= kPreviewThumbWDip + 0.01f);
    CHECK((card.thumb.bottom - card.thumb.top) <= kPreviewThumbHDip + 0.01f);
    CHECK(card.thumb.left >= card.card.left && card.thumb.right <= card.card.right);
    CHECK(card.title.top >= card.thumb.bottom - 0.01f && card.close.top >= card.card.top + kPreviewThumbHDip);
    CHECK(!Overlap(card.title, card.close));
    CHECK_NEAR(one.widthDip, (card.card.right - card.card.left) + 2 * kPreviewPadDip, 0.01f);
    CHECK_NEAR(one.heightDip, kPreviewThumbHDip + kPreviewTitleHDip + 2 * kPreviewPadDip, 0.01f);

    // A tall window is fitted by its height; a tiny one is not blown up past 1.5x; a bad size still gets a box.
    const PreviewLayout tall = ComputePreviewLayout({{400.0f, 1200.0f}}, false, 1920.0f);
    CHECK_NEAR(tall.cards[0].thumb.bottom - tall.cards[0].thumb.top, kPreviewThumbHDip, 0.01f);
    const PreviewLayout tiny = ComputePreviewLayout({{60.0f, 40.0f}}, false, 1920.0f);
    CHECK_NEAR(tiny.cards[0].thumb.right - tiny.cards[0].thumb.left, 90.0f, 0.01f);
    const PreviewLayout bad = ComputePreviewLayout({{0.0f, 0.0f}}, false, 1920.0f);
    CHECK(bad.cards[0].thumb.right > bad.cards[0].thumb.left && bad.cards[0].thumb.bottom > bad.cards[0].thumb.top);
    CHECK(tall.cards[0].card.right - tall.cards[0].card.left >= kPreviewMinCardWDip);

    // Several windows sit in a row, in order, without overlapping, inside the layout.
    const PreviewLayout row = ComputePreviewLayout({{1600, 900}, {1000, 1000}, {800, 600}}, false, 1920.0f);
    CHECK(row.cards.size() == 3);
    for (size_t i = 0; i < 3; ++i) {
        CHECK(row.cards[i].card.left >= 0.0f && row.cards[i].card.right <= row.widthDip);
        if (i > 0) CHECK(row.cards[i].card.left >= row.cards[i - 1].card.right + kPreviewGapDip - 0.01f);
        CHECK_NEAR(row.cards[i].card.top, kPreviewPadDip, 0.01f);
    }

    // Not enough width: the cards wrap onto more rows, and the layout stays inside the width.
    const PreviewLayout wrapped = ComputePreviewLayout(std::vector<PreviewWindowSize>(5, {1600, 900}), false, 600.0f);
    CHECK(wrapped.cards.size() == 5);
    CHECK(wrapped.cards[2].card.top > wrapped.cards[0].card.top);
    CHECK(wrapped.widthDip <= 600.0f + 0.01f);
    CHECK(wrapped.heightDip > one.heightDip);
    for (const PreviewCard& c : wrapped.cards) CHECK(c.card.left >= 0.0f && c.card.right <= wrapped.widthDip + 0.01f);

    // A media strip goes below the cards, with the three buttons in order inside it and clear of the text.
    const PreviewLayout music = ComputePreviewLayout({{1200, 800}}, true, 1920.0f);
    CHECK(music.hasMedia && music.media.top >= music.cards[0].card.bottom);
    CHECK(music.widthDip >= kPreviewMediaMinWDip + 2 * kPreviewPadDip);
    CHECK(music.previous.right <= music.playPause.left && music.playPause.right <= music.next.left);
    CHECK(music.next.right <= music.media.right && music.previous.left >= music.media.left);
    CHECK(music.mediaText.right <= music.previous.left && music.mediaText.left >= music.media.left);
    CHECK(music.heightDip >= music.media.bottom + kPreviewPadDip - 0.01f);
    // Media with no window (a player that has no window of its own) is only the strip.
    const PreviewLayout alone = ComputePreviewLayout({}, true, 1920.0f);
    CHECK(alone.cards.empty() && alone.hasMedia);
    CHECK_NEAR(alone.heightDip, kPreviewMediaHDip + 2 * kPreviewPadDip, 0.01f);

    // Hit testing: buttons and close marks win over the card, a card is a card, the pad is nothing.
    const auto centre = [](const D2D1_RECT_F& r, float& x, float& y) {
        x = (r.left + r.right) / 2.0f;
        y = (r.top + r.bottom) / 2.0f;
    };
    float x = 0, y = 0;
    centre(music.previous, x, y);
    CHECK(music.HitTest(x, y).kind == PreviewHit::Previous);
    centre(music.playPause, x, y);
    CHECK(music.HitTest(x, y).kind == PreviewHit::PlayPause);
    centre(music.next, x, y);
    CHECK(music.HitTest(x, y).kind == PreviewHit::Next);
    centre(music.cards[0].close, x, y);
    CHECK(music.HitTest(x, y).kind == PreviewHit::Close && music.HitTest(x, y).index == 0);
    centre(music.cards[0].thumb, x, y);
    CHECK(music.HitTest(x, y).kind == PreviewHit::Card && music.HitTest(x, y).index == 0);
    CHECK(music.HitTest(2.0f, 2.0f).kind == PreviewHit::None);
    CHECK(music.HitTest(-5.0f, 20.0f).kind == PreviewHit::None);
    // Without media the button rectangles mean nothing.
    CHECK(one.HitTest(one.widthDip - 20.0f, one.heightDip - 20.0f).kind != PreviewHit::PlayPause);
    centre(row.cards[2].card, x, y);
    CHECK(row.HitTest(x, y).index == 2);
}
