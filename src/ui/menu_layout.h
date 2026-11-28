#pragma once
#include <d2d1.h>

#include <vector>

namespace bruma::ui {

inline constexpr float kMenuPadDip = 8.0f;
inline constexpr float kMenuRowHDip = 32.0f;
inline constexpr float kMenuSeparatorHDip = 9.0f;
inline constexpr float kMenuMinWDip = 200.0f;
inline constexpr float kMenuInsetDip = 12.0f; // between a row's edge and its text
inline constexpr float kMenuRadiusDip = 16.0f;
inline constexpr float kMenuRowRadiusDip = 9.0f;

// The compact density (the explorer's menus): tighter rows, padding and corners, as File Pilot's.
inline constexpr float kMenuCompactPadDip = 4.0f;
inline constexpr float kMenuCompactRowHDip = 24.0f;
inline constexpr float kMenuCompactSeparatorHDip = 7.0f;
inline constexpr float kMenuCompactMinWDip = 150.0f;
inline constexpr float kMenuCompactInsetDip = 8.0f;
inline constexpr float kMenuCompactRadiusDip = 10.0f;
inline constexpr float kMenuCompactRowRadiusDip = 6.0f;

struct MenuRowSpec {
    bool separator = false;
    bool enabled = true;
    bool selectable() const { return !separator && enabled; }
};

// A context menu's rows, from the top. Pure geometry in DIPs, no window or GPU; the window
// measures its longest label and passes the width in.
struct MenuLayout {
    float widthDip = 0.0f;
    float heightDip = 0.0f;
    std::vector<D2D1_RECT_F> rows;
    std::vector<bool> selectable;

    // The row at the point, or -1 for a separator, a disabled row, the padding or outside.
    int RowAt(float x, float y) const;
};

// `textWidthDip` is the widest label; the menu is never narrower than kMenuMinWDip.
MenuLayout ComputeMenuLayout(const std::vector<MenuRowSpec>& rows, float textWidthDip, bool compact = false);

// The row an arrow key moves to from `current` (-1 for none): the next selectable one in the
// direction (+1 down, -1 up), wrapping round; -1 when no row can be selected.
int NextSelectable(const std::vector<MenuRowSpec>& rows, int current, int direction);

} // namespace bruma::ui
