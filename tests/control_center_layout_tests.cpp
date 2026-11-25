#include "check.h"
#include "core/control_center_model.h"
#include "ui/control_center_layout.h"

namespace {

using bruma::core::ControlId;
using bruma::core::ControlKind;
using bruma::core::ControlModule;
using bruma::ui::ComputeControlCenterLayout;

bool Overlap(const D2D1_RECT_F& a, const D2D1_RECT_F& b) {
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

} // namespace

void RunControlCenterLayoutTests() {
    {
        // Default controls: two tiles per row, then a full-width tile and the slider.
        const auto controls = bruma::core::DefaultControls();
        const auto layout = ComputeControlCenterLayout(controls.data(),
                                                       static_cast<int>(controls.size()));
        CHECK(layout.modules.size() == 7);
        CHECK(layout.modules[5].top > layout.modules[4].bottom);
        CHECK(layout.modules[6].top > layout.modules[5].bottom);
        CHECK_NEAR(layout.modules[0].left, bruma::ui::kControlPaddingDip, 0.01);
        CHECK_NEAR(layout.modules[0].top, bruma::ui::kControlPaddingDip, 0.01);
        CHECK(layout.modules[1].left > layout.modules[0].right);
        CHECK_NEAR(layout.modules[1].top, layout.modules[0].top, 0.01);
        CHECK(layout.modules[2].top > layout.modules[0].bottom);
        CHECK(layout.modules[4].top > layout.modules[2].bottom);
        CHECK_NEAR(layout.modules[4].right - layout.modules[4].left,
                   layout.widthDip - 2.0f * bruma::ui::kControlPaddingDip, 0.01);

        for (size_t i = 0; i < layout.modules.size(); ++i) {
            CHECK(layout.modules[i].left >= 0.0f && layout.modules[i].right <= layout.widthDip);
            CHECK(layout.modules[i].bottom <= layout.heightDip);
            for (size_t j = i + 1; j < layout.modules.size(); ++j) {
                CHECK(!Overlap(layout.modules[i], layout.modules[j]));
            }
        }
    }
    {
        // Hit testing: a module, a gap, the padding.
        const auto controls = bruma::core::DefaultControls();
        const auto layout = ComputeControlCenterLayout(controls.data(),
                                                       static_cast<int>(controls.size()));
        const D2D1_RECT_F& wifi = layout.modules[0];
        CHECK(layout.ModuleAt(wifi.left + 1.0f, wifi.top + 1.0f) == 0);
        CHECK(layout.ModuleAt(wifi.right + 1.0f, wifi.top + 1.0f) == -1);
        CHECK(layout.ModuleAt(1.0f, 1.0f) == -1);
    }
    {
        // First free spot: a 1x1 tile after a 2x1 and a 3x1 drops into the hole.
        const ControlModule modules[] = {{ControlId::Wifi, ControlKind::Tile, 2, 1},
                                         {ControlId::Bluetooth, ControlKind::Tile, 3, 1},
                                         {ControlId::Mic, ControlKind::Tile, 1, 1}};
        const auto layout = ComputeControlCenterLayout(modules, 3);
        CHECK(layout.modules[1].top > layout.modules[0].top);
        CHECK_NEAR(layout.modules[2].top, layout.modules[0].top, 0.01);
        CHECK(layout.modules[2].left > layout.modules[0].right);
    }
    {
        // An oversized module is clamped to the grid instead of vanishing.
        const ControlModule modules[] = {{ControlId::Volume, ControlKind::Slider, 9, 1}};
        const auto layout = ComputeControlCenterLayout(modules, 1);
        CHECK_NEAR(layout.modules[0].right - layout.modules[0].left,
                   layout.widthDip - 2.0f * bruma::ui::kControlPaddingDip, 0.01);
    }
    {
        const auto layout = ComputeControlCenterLayout(nullptr, 0);
        CHECK(layout.modules.empty());
        CHECK(layout.heightDip > 0.0f);
    }
}
