#pragma once
#include <d2d1.h>

namespace bruma::ui {

// The explorer window as floating cards on a quiet background, in DIPs: a strip of tab chips on
// top (with the window buttons at its right end, since the frame is our own), a toolbar with a pill address field, a sidebar card on the left and the folder card beside
// it, whose header row holds the column titles. The window passes its client size and gets every
// rectangle back; painting and hit-testing both read these, so the two never disagree.
inline constexpr float kExplorerMarginDip = 6.0f;      // window edge to the cards
inline constexpr float kExplorerGapDip = 4.0f;         // between cards
inline constexpr float kExplorerTabHDip = 22.0f;
inline constexpr float kExplorerToolbarHDip = 32.0f;
inline constexpr float kExplorerButtonDip = 26.0f;     // back / forward / up
inline constexpr float kExplorerSidebarWDip = 176.0f;
inline constexpr float kExplorerSidebarMinWindowDip = 640.0f; // narrower windows drop the sidebar
inline constexpr float kExplorerHeaderHDip = 24.0f;
inline constexpr float kExplorerStatusHDip = 34.0f; // the bottom bar: filter, counts and the view button
inline constexpr float kExplorerFilterWDip = 200.0f;
inline constexpr float kExplorerCountsWDip = 150.0f;
inline constexpr float kExplorerFooterHDip = 36.0f;      // the choose state: name, type and the buttons
inline constexpr float kExplorerFooterTypeWDip = 170.0f;
inline constexpr float kExplorerFooterOkWDip = 84.0f;
inline constexpr float kExplorerFooterCancelWDip = 72.0f;
inline constexpr float kExplorerFooterTypeMinWindowDip = 520.0f; // narrower windows drop the type field
inline constexpr float kExplorerViewBtnWDip = 112.0f;
inline constexpr float kExplorerViewBtnNarrowWDip = 32.0f; // icon only, when the bar is too narrow for the rest
inline constexpr float kExplorerStatusFullMinWDip = 580.0f; // a narrower bar drops the filter and the counts
inline constexpr float kExplorerAddressMinWDip = 96.0f;
inline constexpr float kExplorerCaptionBtnWDip = 32.0f; // minimize / maximize / close, flush with the top-right corner
inline constexpr float kExplorerCaptionHDip = kExplorerMarginDip + kExplorerTabHDip;

struct ExplorerLayout {
    D2D1_RECT_F tabs{};
    D2D1_RECT_F minimize{}, maximize{}, closeBtn{}; // the window buttons: the window has no system title bar
    D2D1_RECT_F back{}, forward{}, up{};
    D2D1_RECT_F view{};       // bottom bar, right: the button that picks how the folder is shown
    D2D1_RECT_F footer{};       // choose state only: under the cards
    D2D1_RECT_F chooseName{};   // the file name, left
    D2D1_RECT_F chooseType{};   // the file type filter; empty (zero width) when the window is narrow
    D2D1_RECT_F chooseOk{};
    D2D1_RECT_F chooseCancel{};
    D2D1_RECT_F menu{};       // the options button, at the right end of the toolbar
    D2D1_RECT_F address{};
    D2D1_RECT_F filter{};     // bottom bar, left: empty (zero width) when the bar is too narrow
    D2D1_RECT_F info{};       // bottom bar, middle: notes and what is selected
    D2D1_RECT_F counts{};     // bottom bar: folders and files; empty when narrow
    D2D1_RECT_F sidebar{};    // empty when hidden
    D2D1_RECT_F content{};    // the folder card
    D2D1_RECT_F header{};     // column titles, top of the card
    D2D1_RECT_F list{};       // rows or grid: the card between header and status
    D2D1_RECT_F cover{};      // carousel view only (see AddCarouselCovers): the covers fill the folder card
    D2D1_RECT_F status{};     // bottom of the card
    bool sidebarShown = false;
    bool filterShown = false;
};

// `footerH` > 0 reserves a footer row under the cards (the choose state).
ExplorerLayout ComputeExplorerLayout(float w, float h, bool sidebarWanted, float footerH = 0.0f);

// The carousel view gives the whole folder card (above the bottom bar) to the covers: no header and no
// rows, so `header` and `list` end up empty.
void AddCarouselCovers(ExplorerLayout& layout);

// Column widths of the details list, from the list width: Name takes what is left, the others
// keep their size until the list is too narrow to show them (Size first, then Type, then Date).
struct DetailColumns {
    float name = 0, modified = 0, type = 0, size = 0; // widths; 0 for a hidden column
};
DetailColumns ComputeDetailColumns(float listWidthDip);

} // namespace bruma::ui
