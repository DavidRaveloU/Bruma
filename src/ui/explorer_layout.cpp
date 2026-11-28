#include "ui/explorer_layout.h"

#include <algorithm>

namespace bruma::ui {
namespace {

D2D1_RECT_F Rect(float l, float t, float r, float b) { return D2D1::RectF(l, t, std::max(l, r), std::max(t, b)); }

} // namespace

ExplorerLayout ComputeExplorerLayout(float w, float h, bool sidebarWanted, float footerH) {
    ExplorerLayout l;
    const float m = kExplorerMarginDip, g = kExplorerGapDip;
    const float right = w - m;

    const float cw = kExplorerCaptionBtnWDip;
    l.minimize = Rect(w - 3 * cw, 0, w - 2 * cw, kExplorerCaptionHDip);
    l.maximize = Rect(w - 2 * cw, 0, w - cw, kExplorerCaptionHDip);
    l.closeBtn = Rect(w - cw, 0, w, kExplorerCaptionHDip);
    l.tabs = Rect(m, m, w - 3 * cw - 6.0f, m + kExplorerTabHDip);

    const float tbTop = l.tabs.bottom + g;
    const float tbBottom = tbTop + kExplorerToolbarHDip;
    const float by = tbTop + (kExplorerToolbarHDip - kExplorerButtonDip) * 0.5f;
    float x = m;
    l.back = Rect(x, by, x + kExplorerButtonDip, by + kExplorerButtonDip);
    x += kExplorerButtonDip + 2.0f;
    l.forward = Rect(x, by, x + kExplorerButtonDip, by + kExplorerButtonDip);
    x += kExplorerButtonDip + 2.0f;
    l.up = Rect(x, by, x + kExplorerButtonDip, by + kExplorerButtonDip);
    x += kExplorerButtonDip + g;

    l.menu = Rect(right - kExplorerButtonDip, by, right, by + kExplorerButtonDip);
    l.address = Rect(x, by, l.menu.left - 2.0f, by + kExplorerButtonDip);

    const float bodyTop = tbBottom + g;
    const float bodyBottom = h - m - (footerH > 0.0f ? footerH + g : 0.0f);
    l.sidebarShown = sidebarWanted && w >= kExplorerSidebarMinWindowDip;
    float contentLeft = m;
    if (l.sidebarShown) {
        l.sidebar = Rect(m, bodyTop, m + kExplorerSidebarWDip, bodyBottom);
        contentLeft = l.sidebar.right + g;
    }
    l.content = Rect(contentLeft, bodyTop, right, bodyBottom);
    l.header = Rect(l.content.left, l.content.top, l.content.right,
                    std::min(l.content.bottom, l.content.top + kExplorerHeaderHDip));
    l.status = Rect(l.content.left, std::max(l.header.bottom, l.content.bottom - kExplorerStatusHDip), l.content.right,
                    l.content.bottom);
    l.list = Rect(l.content.left, l.header.bottom, l.content.right, l.status.top);

    // The bottom bar: the filter at the left, the counts and the view button at the right.
    const float pad = 6.0f, gap = 8.0f;
    const float top = l.status.top + 4.0f, bottom = l.status.bottom - 4.0f;
    l.filterShown = l.status.right - l.status.left >= kExplorerStatusFullMinWDip;
    const float viewW = l.filterShown ? kExplorerViewBtnWDip : kExplorerViewBtnNarrowWDip;
    l.view = Rect(l.status.right - pad - viewW, top, l.status.right - pad, bottom);
    if (l.filterShown) {
        l.filter = Rect(l.status.left + pad, top, l.status.left + pad + kExplorerFilterWDip, bottom);
        l.counts = Rect(l.view.left - gap - kExplorerCountsWDip, l.status.top, l.view.left - gap, l.status.bottom);
        l.info = Rect(l.filter.right + gap, l.status.top, l.counts.left - gap, l.status.bottom);
    } else {
        l.info = Rect(l.status.left + gap, l.status.top, l.view.left - gap, l.status.bottom);
    }

    if (footerH > 0.0f) {
        l.footer = Rect(m, h - m - footerH, right, h - m);
        const float ft = l.footer.top + 3.0f, fb = l.footer.bottom - 3.0f;
        l.chooseCancel = Rect(right - kExplorerFooterCancelWDip, ft, right, fb);
        l.chooseOk = Rect(l.chooseCancel.left - 6.0f - kExplorerFooterOkWDip, ft, l.chooseCancel.left - 6.0f, fb);
        float nameRight = l.chooseOk.left - 8.0f;
        if (w >= kExplorerFooterTypeMinWindowDip) {
            l.chooseType = Rect(nameRight - kExplorerFooterTypeWDip, ft, nameRight, fb);
            nameRight = l.chooseType.left - 8.0f;
        }
        l.chooseName = Rect(m, ft, nameRight, fb);
    }
    return l;
}

void AddCarouselCovers(ExplorerLayout& l) {
    l.cover = Rect(l.content.left, l.content.top, l.content.right, l.status.top);
    l.header = Rect(l.content.left, l.status.top, l.content.right, l.status.top);
    l.list = l.header;
}

DetailColumns ComputeDetailColumns(float width) {
    constexpr float kModified = 150, kType = 120, kSize = 90, kNameMin = 160;
    DetailColumns c;
    float rest = width;
    if (rest - kSize >= kNameMin + kModified + kType) { // everything fits
        c.size = kSize;
        rest -= kSize;
    }
    if (rest - kType >= kNameMin + kModified) {
        c.type = kType;
        rest -= kType;
    }
    if (rest - kModified >= kNameMin) {
        c.modified = kModified;
        rest -= kModified;
    }
    c.name = std::max(0.0f, rest);
    return c;
}

} // namespace bruma::ui
