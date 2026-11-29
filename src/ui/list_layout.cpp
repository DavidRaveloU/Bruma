#include "ui/list_layout.h"

#include <algorithm>
#include <cmath>

namespace bruma::ui {
namespace {

int Cols(const ListMetrics& m) { return std::max(1, m.columns); }

} // namespace

int ColumnsFor(float viewportWidth, float cellWidth) {
    if (cellWidth <= 0) return 1;
    return std::max(1, static_cast<int>(std::floor(viewportWidth / cellWidth)));
}

std::size_t RowCount(const ListMetrics& m) {
    const std::size_t c = static_cast<std::size_t>(Cols(m));
    return (m.count + c - 1) / c;
}

float ContentHeight(const ListMetrics& m) { return static_cast<float>(RowCount(m)) * m.cellHeight + m.tail; }

float MaxScroll(const ListMetrics& m) { return std::max(0.0f, ContentHeight(m) - m.viewportHeight); }

float ClampScroll(const ListMetrics& m, float scroll) { return std::clamp(scroll, 0.0f, MaxScroll(m)); }

Range VisibleRange(const ListMetrics& m, float scroll) {
    if (m.count == 0 || m.cellHeight <= 0 || m.viewportHeight <= 0) return {};
    scroll = ClampScroll(m, scroll);
    const std::size_t c = static_cast<std::size_t>(Cols(m));
    const std::size_t firstRow = static_cast<std::size_t>(scroll / m.cellHeight);
    const std::size_t lastRow = static_cast<std::size_t>(std::ceil((scroll + m.viewportHeight) / m.cellHeight));
    return {std::min(firstRow * c, m.count), std::min(lastRow * c, m.count)};
}

float CellTop(const ListMetrics& m, std::size_t index, float scroll) {
    return static_cast<float>(index / static_cast<std::size_t>(Cols(m))) * m.cellHeight - scroll;
}

float CellLeft(const ListMetrics& m, std::size_t index) {
    if (Cols(m) == 1) return 0;
    return static_cast<float>(index % static_cast<std::size_t>(Cols(m))) * m.cellWidth;
}

long HitCell(const ListMetrics& m, float x, float y, float scroll) {
    if (m.cellHeight <= 0 || x < 0 || y < 0 || x >= m.viewportWidth || y >= m.viewportHeight) return -1;
    const std::size_t row = static_cast<std::size_t>((y + ClampScroll(m, scroll)) / m.cellHeight);
    std::size_t col = 0;
    if (Cols(m) > 1) {
        if (m.cellWidth <= 0 || x >= m.cellWidth * static_cast<float>(Cols(m))) return -1; // the gap at the right
        col = static_cast<std::size_t>(x / m.cellWidth);
    }
    const std::size_t index = row * static_cast<std::size_t>(Cols(m)) + col;
    return index < m.count ? static_cast<long>(index) : -1;
}

std::vector<std::size_t> CellsInRect(const ListMetrics& m, float x0, float y0, float x1, float y1) {
    std::vector<std::size_t> out;
    if (m.count == 0 || m.cellHeight <= 0) return out;
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    const std::size_t cols = static_cast<std::size_t>(Cols(m));
    const float width = cols == 1 ? m.viewportWidth : m.cellWidth * static_cast<float>(cols);
    if (x1 < 0 || x0 >= width || y1 < 0) return out;
    const std::size_t firstRow = static_cast<std::size_t>(std::max(0.0f, y0) / m.cellHeight);
    const std::size_t lastRow = static_cast<std::size_t>(y1 / m.cellHeight);
    std::size_t firstCol = 0, lastCol = 0;
    if (cols > 1) {
        firstCol = static_cast<std::size_t>(std::max(0.0f, x0) / m.cellWidth);
        lastCol = std::min(cols - 1, static_cast<std::size_t>(x1 / m.cellWidth));
    }
    for (std::size_t row = firstRow; row <= lastRow && row * cols < m.count; ++row) {
        for (std::size_t col = firstCol; col <= lastCol; ++col) {
            const std::size_t index = row * cols + col;
            if (index < m.count) out.push_back(index);
        }
    }
    return out;
}

float ScrollToReveal(const ListMetrics& m, std::size_t index, float scroll) {
    scroll = ClampScroll(m, scroll);
    if (index >= m.count) return scroll;
    const float top = CellTop(m, index, 0);
    if (top < scroll) return ClampScroll(m, top);
    if (top + m.cellHeight > scroll + m.viewportHeight) return ClampScroll(m, top + m.cellHeight - m.viewportHeight);
    return scroll;
}

long PageStep(const ListMetrics& m) {
    const long rows = m.cellHeight > 0 ? static_cast<long>(m.viewportHeight / m.cellHeight) : 1;
    return std::max(1L, rows) * Cols(m);
}

Thumb ScrollThumb(const ListMetrics& m, float scroll, float minThumb) {
    const float content = ContentHeight(m);
    const float max = MaxScroll(m);
    if (max <= 0 || content <= 0) return {};
    const float height = std::clamp(m.viewportHeight * m.viewportHeight / content, std::min(minThumb, m.viewportHeight),
                                    m.viewportHeight);
    const float travel = m.viewportHeight - height;
    return {travel * ClampScroll(m, scroll) / max, height};
}

float ScrollFromThumb(const ListMetrics& m, float thumbTop, float minThumb) {
    const Thumb t = ScrollThumb(m, 0, minThumb);
    const float travel = m.viewportHeight - t.height;
    if (t.height <= 0 || travel <= 0) return 0;
    return ClampScroll(m, std::clamp(thumbTop, 0.0f, travel) / travel * MaxScroll(m));
}

} // namespace bruma::ui
