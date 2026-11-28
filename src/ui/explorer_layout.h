#pragma once
#include <d2d1.h>

namespace bruma::ui {

// The explorer window as floating cards on a quiet background, in DIPs: a strip of tab chips on
// top (with the window buttons at its right end, since the frame is our own), a toolbar with a pill address field, a sidebar card on the left and the folder card beside
// it, whose header row holds the column titles. The window passes its client size and gets every
// rectangle back; painting and hit-testing both read these, so the two never disagree.
inline constexpr float kExplorerMarginDip = 6.0f;      // window edge to the cards
inline constexpr float kExplorerGapDip = 4.0f;         // between cards
inline constexpr float kExplorerTabHDip = 28.0f;
inline constexpr float kExplorerToolbarHDip = 32.0f;
inline constexpr float kExplorerButtonDip = 26.0f;     // back / forward / up
inline constexpr float kExplorerSidebarWDip = 176.0f;
inline constexpr float kExplorerSidebarMinWindowDip = 640.0f; // narrower windows drop the sidebar
inline constexpr float kExplorerHeaderHDip = 24.0f;
inline constexpr float kExplorerStatusHDip = 34.0f; // the bottom bar: filter, counts and the view button
inline constexpr float kExplorerFilterWDip = 200.0f;
inline constexpr float kExplorerCountsWDip = 150.0f;
inline constexpr float kExplorerViewBtnWDip = 112.0f;
inline constexpr float kExplorerViewBtnNarrowWDip = 32.0f; // icon only, when the bar is too narrow for the rest
inline constexpr float kExplorerStatusFullMinWDip = 580.0f; // a narrower bar drops the filter and the counts
inline constexpr float kExplorerAddressMinWDip = 96.0f;
inline constexpr float kExplorerCaptionBtnWDip = 40.0f; // minimize / maximize / close, flush with the top-right corner
inline constexpr float kExplorerCaptionHDip = kExplorerMarginDip + kExplorerTabHDip;

struct ExplorerLayout {
    D2D1_RECT_F tabs{};
    D2D1_RECT_F minimize{}, maximize{}, closeBtn{}; // the window buttons: the window has no system title bar
    D2D1_RECT_F back{}, forward{}, up{};
    D2D1_RECT_F view{};       // bottom bar, right: the button that picks how the folder is shown
    D2D1_RECT_F address{};
    D2D1_RECT_F filter{};     // bottom bar, left: empty (zero width) when the bar is too narrow
    D2D1_RECT_F info{};       // bottom bar, middle: notes and what is selected
    D2D1_RECT_F counts{};     // bottom bar: folders and files; empty when narrow
    D2D1_RECT_F sidebar{};    // empty when hidden
    D2D1_RECT_F content{};    // the folder card
    D2D1_RECT_F header{};     // column titles, top of the card
    D2D1_RECT_F list{};       // rows or grid: the card between header and status
    D2D1_RECT_F cover{};      // carousel view only (see AddCarouselCovers): the strip of covers above the header
    D2D1_RECT_F status{};     // bottom of the card
    bool sidebarShown = false;
    bool filterShown = false;
};

ExplorerLayout ComputeExplorerLayout(float widthDip, float heightDip, bool sidebarWanted);

// The carousel view: carves a strip of covers off the top of the folder card and pushes the header and
// the rows below it. Does nothing when the card is too short to keep a few rows beside the covers.
inline constexpr float kExplorerCoverMinHDip = 110.0f;
inline constexpr float kExplorerCoverMaxHDip = 300.0f;
inline constexpr float kExplorerCarouselRowsMinHDip = 96.0f;
void AddCarouselCovers(ExplorerLayout& layout);

// Column widths of the details list, from the list width: Name takes what is left, the others
// keep their size until the list is too narrow to show them (Size first, then Type, then Date).
struct DetailColumns {
    float name = 0, modified = 0, type = 0, size = 0; // widths; 0 for a hidden column
};
DetailColumns ComputeDetailColumns(float listWidthDip);

} // namespace bruma::ui
