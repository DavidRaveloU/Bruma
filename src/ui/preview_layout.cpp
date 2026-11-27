#include "ui/preview_layout.h"

#include <algorithm>
#include <cmath>

namespace bruma::ui {

namespace {

bool Inside(const D2D1_RECT_F& r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }

// The window's shape fitted into the thumbnail box.
D2D1_SIZE_F Fit(const PreviewWindowSize& window) {
    float w = window.width, h = window.height;
    if (w <= 0.0f || h <= 0.0f) {
        w = 16.0f;
        h = 10.0f;
    }
    const float scale = std::min({kPreviewThumbWDip / w, kPreviewThumbHDip / h, 1.5f});
    return {w * scale, h * scale};
}

} // namespace

PreviewTarget PreviewLayout::HitTest(float x, float y) const {
    if (hasMedia) {
        if (Inside(previous, x, y)) return {PreviewHit::Previous, -1};
        if (Inside(playPause, x, y)) return {PreviewHit::PlayPause, -1};
        if (Inside(next, x, y)) return {PreviewHit::Next, -1};
    }
    for (size_t i = 0; i < cards.size(); ++i) {
        if (Inside(cards[i].close, x, y)) return {PreviewHit::Close, static_cast<int>(i)};
    }
    for (size_t i = 0; i < cards.size(); ++i) {
        if (Inside(cards[i].card, x, y)) return {PreviewHit::Card, static_cast<int>(i)};
    }
    return {};
}

PreviewLayout ComputePreviewLayout(const std::vector<PreviewWindowSize>& windows, bool media, float availableWidthDip) {
    PreviewLayout layout;
    if (windows.empty() && !media) return layout;

    const float rowHeight = kPreviewThumbHDip + kPreviewTitleHDip;
    const int perRow = std::max(1, static_cast<int>(std::floor((availableWidthDip - 2.0f * kPreviewPadDip + kPreviewGapDip) /
                                                                  (kPreviewThumbWDip + kPreviewGapDip))));

    // Widths first, so each row can be centred in the widest one.
    std::vector<float> cardWidth;
    for (const PreviewWindowSize& window : windows) cardWidth.push_back(std::max(kPreviewMinCardWDip, Fit(window).width));
    const int rows = static_cast<int>((windows.size() + perRow - 1) / perRow);
    std::vector<float> rowWidth(static_cast<size_t>(rows), 0.0f);
    float widest = media ? kPreviewMediaMinWDip : 0.0f;
    for (int r = 0; r < rows; ++r) {
        const int first = r * perRow, last = std::min(static_cast<int>(windows.size()), first + perRow);
        float total = 0.0f;
        for (int i = first; i < last; ++i) total += cardWidth[static_cast<size_t>(i)] + (i > first ? kPreviewGapDip : 0.0f);
        rowWidth[static_cast<size_t>(r)] = total;
        widest = std::max(widest, total);
    }
    layout.widthDip = widest + 2.0f * kPreviewPadDip;

    for (int r = 0; r < rows; ++r) {
        const float y = kPreviewPadDip + r * (rowHeight + kPreviewGapDip);
        float x = (layout.widthDip - rowWidth[static_cast<size_t>(r)]) / 2.0f;
        const int first = r * perRow, last = std::min(static_cast<int>(windows.size()), first + perRow);
        for (int i = first; i < last; ++i) {
            const float cw = cardWidth[static_cast<size_t>(i)];
            const D2D1_SIZE_F fit = Fit(windows[static_cast<size_t>(i)]);
            PreviewCard card;
            card.card = {x, y, x + cw, y + rowHeight};
            const float tx = x + (cw - fit.width) / 2.0f, ty = y + (kPreviewThumbHDip - fit.height) / 2.0f;
            card.thumb = {tx, ty, tx + fit.width, ty + fit.height};
            card.title = {x, y + kPreviewThumbHDip, x + cw - kPreviewCloseDip - 8.0f, y + rowHeight};
            const float cy = y + kPreviewThumbHDip + (kPreviewTitleHDip - kPreviewCloseDip) / 2.0f;
            card.close = {x + cw - kPreviewCloseDip - 2.0f, cy, x + cw - 2.0f, cy + kPreviewCloseDip};
            layout.cards.push_back(card);
            x += cw + kPreviewGapDip;
        }
    }

    float bottom = rows > 0 ? kPreviewPadDip + rows * rowHeight + (rows - 1) * kPreviewGapDip : kPreviewPadDip;
    if (media) {
        layout.hasMedia = true;
        const float top = bottom + (rows > 0 ? kPreviewGapDip : 0.0f);
        layout.media = {kPreviewPadDip, top, layout.widthDip - kPreviewPadDip, top + kPreviewMediaHDip};
        const float by = top + (kPreviewMediaHDip - kPreviewButtonDip) / 2.0f;
        float right = layout.media.right - 10.0f;
        layout.next = {right - kPreviewButtonDip, by, right, by + kPreviewButtonDip};
        right = layout.next.left - 6.0f;
        layout.playPause = {right - kPreviewButtonDip, by, right, by + kPreviewButtonDip};
        right = layout.playPause.left - 6.0f;
        layout.previous = {right - kPreviewButtonDip, by, right, by + kPreviewButtonDip};
        layout.mediaText = {layout.media.left + 14.0f, top, layout.previous.left - 10.0f, top + kPreviewMediaHDip};
        bottom = layout.media.bottom;
    }
    layout.heightDip = bottom + kPreviewPadDip;
    return layout;
}

} // namespace bruma::ui
