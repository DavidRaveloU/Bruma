#pragma once
#include <cstddef>
#include <vector>

namespace bruma::ui {

// Geometry of a scrolling list or grid of equal cells, in DIPs. Only the cells in view are ever
// drawn, so a folder of a million files costs the same as one of ten. `columns` is 1 for a details
// list and more for an icon grid. Pure, so it is tested.
struct ListMetrics {
    std::size_t count = 0;
    int columns = 1;
    float cellWidth = 0;  // ignored when columns == 1 (a row spans the viewport)
    float cellHeight = 24;
    float viewportWidth = 0;
    float viewportHeight = 0;
    float tail = 0;  // empty room kept under the last row, so there is always a place to right-click the folder itself
};

// How many columns of `cellWidth` fit in `viewportWidth` (at least 1).
int ColumnsFor(float viewportWidth, float cellWidth);

std::size_t RowCount(const ListMetrics& m);
float ContentHeight(const ListMetrics& m);
float MaxScroll(const ListMetrics& m);
// `scroll` limited to [0, MaxScroll].
float ClampScroll(const ListMetrics& m, float scroll);

// The cells at least partly in view: indexes [first, last). Empty when nothing is shown.
struct Range {
    std::size_t first = 0;
    std::size_t last = 0;
};
Range VisibleRange(const ListMetrics& m, float scroll);

// Top-left of cell `index` relative to the viewport (it can be negative or past the bottom).
float CellTop(const ListMetrics& m, std::size_t index, float scroll);
float CellLeft(const ListMetrics& m, std::size_t index);

// The cell under (x, y) in viewport DIPs, or -1 for the gap, past the last cell, or outside.
long HitCell(const ListMetrics& m, float x, float y, float scroll);

// The cells a rubber band touches. The rectangle is in content coordinates (x from the left of
// the viewport, y from the top of the whole list, so it does not move when the list scrolls);
// its corners may come in any order. Cells that do not exist are not returned.
std::vector<std::size_t> CellsInRect(const ListMetrics& m, float x0, float y0, float x1, float y1);

// The scroll that brings `index` fully into view with the least movement; `scroll` itself when it
// already is.
float ScrollToReveal(const ListMetrics& m, std::size_t index, float scroll);

// Cells to move for PageUp / PageDown: a whole number of rows, at least one row.
long PageStep(const ListMetrics& m);

// The scrollbar thumb for the current scroll: its top and height in viewport DIPs, never shorter
// than `minThumb`. height == 0 when everything fits (no scrollbar).
struct Thumb {
    float top = 0;
    float height = 0;
};
Thumb ScrollThumb(const ListMetrics& m, float scroll, float minThumb = 24);
// The inverse: the scroll that puts the thumb's top at `thumbTop`.
float ScrollFromThumb(const ListMetrics& m, float thumbTop, float minThumb = 24);

} // namespace bruma::ui
