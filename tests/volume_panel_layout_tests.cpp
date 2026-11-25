#include "check.h"
#include "ui/volume_panel_layout.h"

using bruma::ui::ComputeVolumePanelLayout;

void RunVolumePanelLayoutTests() {
    {
        // No output at all: the panel stays the bare slider.
        const auto layout = ComputeVolumePanelLayout(0);
        CHECK(layout.rows.empty());
        CHECK_NEAR(layout.widthDip, bruma::ui::kVolumePanelWidthDip, 0.01);
        CHECK_NEAR(layout.heightDip, bruma::ui::kVolumeSliderHeightDip, 0.01);
        CHECK(layout.RowAt(20.0f, 20.0f) == -1);
    }
    {
        // A single output still gets its row, so the panel shows where sound goes.
        const auto layout = ComputeVolumePanelLayout(1);
        CHECK(layout.rows.size() == 1);
        CHECK_NEAR(layout.widthDip, bruma::ui::kVolumeListWidthDip, 0.01);
        CHECK(layout.heightDip > layout.rows[0].bottom);
    }
    {
        // Several outputs: a row each, stacked under the slider, inside the panel.
        const auto layout = ComputeVolumePanelLayout(3);
        CHECK(layout.rows.size() == 3);
        CHECK_NEAR(layout.widthDip, bruma::ui::kVolumeListWidthDip, 0.01);
        CHECK(layout.rows[0].top >= bruma::ui::kVolumeSliderHeightDip);
        CHECK(layout.rows[1].top >= layout.rows[0].bottom);
        CHECK(layout.rows[2].top >= layout.rows[1].bottom);
        CHECK(layout.heightDip > layout.rows[2].bottom);
        for (const auto& row : layout.rows) {
            CHECK(row.left >= 0.0f && row.right <= layout.widthDip);
        }
        // The slider keeps working inside the wider panel.
        CHECK(layout.track.right <= layout.widthDip);
        CHECK(layout.track.left > layout.mute.right);
    }
    {
        const auto layout = ComputeVolumePanelLayout(2);
        const auto& second = layout.rows[1];
        CHECK(layout.RowAt(second.left + 1.0f, second.top + 1.0f) == 1);
        CHECK(layout.RowAt(layout.rows[0].left + 1.0f, layout.rows[0].top + 1.0f) == 0);
        // The slider row, the side gap and the bottom padding are not rows.
        CHECK(layout.RowAt(layout.track.left, layout.track.top) == -1);
        CHECK(layout.RowAt(0.5f, second.top + 1.0f) == -1);
        CHECK(layout.RowAt(second.left + 1.0f, layout.heightDip - 0.5f) == -1);
    }
}
