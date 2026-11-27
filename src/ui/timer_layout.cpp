#include "ui/timer_layout.h"

#include <algorithm>

#include "ui/island_layout.h"

namespace bruma::ui {

namespace {
constexpr float kInset = 12.0f;
constexpr float kTop = 8.0f;
constexpr float kBottom = 12.0f;

constexpr float kRowHeight = 56.0f;
constexpr float kRowGap = 4.0f;
constexpr float kRingSize = 40.0f;
constexpr float kRowPad = 6.0f;
constexpr float kRemoveSize = 24.0f;
constexpr float kChipWidth = 34.0f;
constexpr float kChipHeight = 26.0f;
constexpr float kChipGap = 4.0f;
constexpr float kTextGap = 8.0f;
constexpr float kTimeHeight = 26.0f;
constexpr float kLabelHeight = 16.0f;

constexpr float kSectionGap = 10.0f;
constexpr float kDisplayHeight = 44.0f;
constexpr float kPresetHeight = 28.0f;
constexpr float kPresetGap = 6.0f;
constexpr float kFieldHeight = 28.0f;
constexpr float kStartHeight = 32.0f;
constexpr float kBlockGap = 6.0f;
constexpr float kHintHeight = 14.0f;
} // namespace

TimerLayout ComputeTimerLayout(int timers, bool composer) {
    TimerLayout layout;
    layout.widthDip = kIslandWidthDip;
    const float left = kInset;
    const float right = layout.widthDip - kInset;

    layout.rowCount = std::clamp(timers, 0, kTimerRows);
    float y = kTop;
    for (int i = 0; i < layout.rowCount; ++i) {
        TimerRowRects& r = layout.row[i];
        r.row = D2D1::RectF(left, y, right, y + kRowHeight);
        const float midY = y + kRowHeight * 0.5f;

        r.ring = D2D1::RectF(left + kRowPad, midY - kRingSize * 0.5f, left + kRowPad + kRingSize,
                             midY + kRingSize * 0.5f);
        r.remove = D2D1::RectF(right - kRowPad - kRemoveSize, midY - kRemoveSize * 0.5f,
                               right - kRowPad, midY + kRemoveSize * 0.5f);
        r.plus = D2D1::RectF(r.remove.left - kChipGap - kChipWidth, midY - kChipHeight * 0.5f,
                             r.remove.left - kChipGap, midY + kChipHeight * 0.5f);
        r.minus = D2D1::RectF(r.plus.left - kChipGap - kChipWidth, r.plus.top,
                              r.plus.left - kChipGap, r.plus.bottom);
        r.snooze = D2D1::RectF(r.minus.left, r.minus.top, r.plus.right, r.plus.bottom);

        const float textLeft = r.ring.right + kTextGap;
        const float textRight = r.minus.left - kTextGap;
        r.time = D2D1::RectF(textLeft, y + 8.0f, textRight, y + 8.0f + kTimeHeight);
        r.label = D2D1::RectF(textLeft, r.time.bottom, textRight, r.time.bottom + kLabelHeight);

        y += kRowHeight + kRowGap;
    }
    if (layout.rowCount > 0) y -= kRowGap;

    if (composer) {
        layout.hasComposer = true;
        TimerComposerRects& c = layout.composer;
        if (layout.rowCount > 0) y += kSectionGap;

        c.display = D2D1::RectF(left, y, right, y + kDisplayHeight);
        c.hint = D2D1::RectF(left, c.display.bottom + 2.0f, right, c.display.bottom + 2.0f + kHintHeight);
        const float third = (c.display.right - c.display.left) / 3.0f;
        for (int i = 0; i < 3; ++i) {
            c.segment[i] = D2D1::RectF(c.display.left + third * static_cast<float>(i) + 4.0f,
                                       c.display.top + 5.0f,
                                       c.display.left + third * static_cast<float>(i + 1) - 4.0f,
                                       c.display.bottom - 5.0f);
        }
        y = c.hint.bottom + kBlockGap;

        const float chip = (right - left - kPresetGap * (kTimerPresets - 1)) / kTimerPresets;
        for (int i = 0; i < kTimerPresets; ++i) {
            const float x = left + (chip + kPresetGap) * static_cast<float>(i);
            c.preset[i] = D2D1::RectF(x, y, x + chip, y + kPresetHeight);
        }
        y += kPresetHeight + kBlockGap;

        c.labelField = D2D1::RectF(left, y, right, y + kFieldHeight);
        y += kFieldHeight + kBlockGap;

        c.start = D2D1::RectF(left, y, right, y + kStartHeight);
        y += kStartHeight;
    }

    layout.heightDip = y + kBottom;
    return layout;
}

} // namespace bruma::ui
