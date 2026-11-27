#include "ui/menu_layout.h"

#include <algorithm>

namespace bruma::ui {

int MenuLayout::RowAt(float x, float y) const {
    if (x < 0.0f || x >= widthDip) return -1;
    for (size_t i = 0; i < rows.size(); ++i) {
        if (selectable[i] && y >= rows[i].top && y < rows[i].bottom) return static_cast<int>(i);
    }
    return -1;
}

MenuLayout ComputeMenuLayout(const std::vector<MenuRowSpec>& rows, float textWidthDip) {
    MenuLayout layout;
    if (rows.empty()) return layout;
    layout.widthDip = std::max(kMenuMinWDip, textWidthDip + 2.0f * kMenuInsetDip + 2.0f * kMenuPadDip);
    float y = kMenuPadDip;
    for (const MenuRowSpec& row : rows) {
        const float height = row.separator ? kMenuSeparatorHDip : kMenuRowHDip;
        layout.rows.push_back({kMenuPadDip, y, layout.widthDip - kMenuPadDip, y + height});
        layout.selectable.push_back(row.selectable());
        y += height;
    }
    layout.heightDip = y + kMenuPadDip;
    return layout;
}

int NextSelectable(const std::vector<MenuRowSpec>& rows, int current, int direction) {
    const int count = static_cast<int>(rows.size());
    if (count == 0) return -1;
    const int step = direction < 0 ? -1 : 1;
    int index = current;
    if (index < 0 || index >= count) index = step > 0 ? -1 : count;
    for (int tried = 0; tried < count; ++tried) {
        index = ((index + step) % count + count) % count;
        if (rows[static_cast<size_t>(index)].selectable()) return index;
    }
    return -1;
}

} // namespace bruma::ui
