#include "ui/weather_layout.h"

#include <algorithm>

#include "ui/island_layout.h"

namespace bruma::ui {

namespace {
constexpr float kInset = 16.0f;
constexpr float kTop = 14.0f;
constexpr float kSymbolSize = 48.0f;
constexpr float kTemperatureWidth = 88.0f;
constexpr float kTextGap = 8.0f;
constexpr float kLineHeight = 24.0f;

constexpr float kSectionGap = 10.0f;
constexpr float kStatHeight = 40.0f;
constexpr float kStatLabelHeight = 16.0f;

constexpr float kBoxInset = 8.0f;
constexpr float kBoxPad = 4.0f;
constexpr float kCellPadTop = 6.0f;
constexpr float kCellLabelHeight = 16.0f;
constexpr float kCellSymbolHeight = 28.0f;
constexpr float kCellValueHeight = 20.0f;
constexpr float kBoxHeight = kCellPadTop * 2.0f + kCellLabelHeight + kCellSymbolHeight + kCellValueHeight;
constexpr float kBottomInset = 12.0f;

// A cell of `width` at (x, y), split into label, symbol and value bands.
WeatherCell MakeCell(float x, float y, float width) {
    WeatherCell cell;
    cell.whole = D2D1::RectF(x, y, x + width, y + kBoxHeight);
    float top = y + kCellPadTop;
    cell.label = D2D1::RectF(x, top, x + width, top + kCellLabelHeight);
    top = cell.label.bottom;
    cell.symbol = D2D1::RectF(x, top, x + width, top + kCellSymbolHeight);
    top = cell.symbol.bottom;
    cell.value = D2D1::RectF(x, top, x + width, top + kCellValueHeight);
    return cell;
}

} // namespace

WeatherLayout ComputeWeatherLayout(bool stats, int hours, int days) {
    WeatherLayout layout;
    layout.widthDip = kIslandWidthDip;
    const float left = kInset;
    const float right = layout.widthDip - kInset;

    layout.symbol = D2D1::RectF(left, kTop, left + kSymbolSize, kTop + kSymbolSize);
    layout.temperature = D2D1::RectF(layout.symbol.right + kTextGap, kTop,
                                     layout.symbol.right + kTextGap + kTemperatureWidth,
                                     kTop + kSymbolSize);
    const float textLeft = layout.temperature.right + kTextGap;
    const float textTop = kTop + (kSymbolSize - kLineHeight * 2.0f) * 0.5f;
    layout.condition = D2D1::RectF(textLeft, textTop, right, textTop + kLineHeight);
    layout.place = D2D1::RectF(textLeft, layout.condition.bottom, right,
                               layout.condition.bottom + kLineHeight);

    float y = kTop + kSymbolSize;

    if (stats) {
        layout.hasStats = true;
        y += kSectionGap;
        const float width = (right - left) / static_cast<float>(kWeatherStats);
        for (int i = 0; i < kWeatherStats; ++i) {
            WeatherCell& cell = layout.stat[i];
            const float x = left + width * static_cast<float>(i);
            cell.whole = D2D1::RectF(x, y, x + width, y + kStatHeight);
            cell.label = D2D1::RectF(x, y, x + width, y + kStatLabelHeight);
            cell.value = D2D1::RectF(x, cell.label.bottom, x + width, y + kStatHeight);
        }
        y += kStatHeight;
    }

    // A strip of cells in a rounded box: the hours, then the days.
    const auto strip = [&](int count, D2D1_RECT_F& box, WeatherCell* cells) {
        y += kSectionGap;
        box = D2D1::RectF(kBoxInset, y, layout.widthDip - kBoxInset, y + kBoxHeight);
        const float width = (box.right - box.left - kBoxPad * 2.0f) / static_cast<float>(count);
        for (int i = 0; i < count; ++i) {
            cells[i] = MakeCell(box.left + kBoxPad + width * static_cast<float>(i), y, width);
        }
        y += kBoxHeight;
    };

    layout.hourCount = std::clamp(hours, 0, core::kWeatherHours);
    if (layout.hourCount > 0) strip(layout.hourCount, layout.hoursBox, layout.hour);
    layout.dayCount = std::clamp(days, 0, core::kWeatherDays);
    if (layout.dayCount > 0) strip(layout.dayCount, layout.daysBox, layout.day);

    layout.heightDip = y + kBottomInset;
    return layout;
}

} // namespace bruma::ui
