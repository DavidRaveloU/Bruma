#include "check.h"
#include "ui/battery_icon.h"

using bruma::ui::BatteryParts;
using bruma::ui::ComputeBatteryParts;

void RunBatteryIconTests() {
    const D2D1_RECT_F slot = D2D1::RectF(100.0f, 10.0f, 130.0f, 25.0f);
    {
        // The outline and its terminal fill the slot, the terminal on the right.
        const BatteryParts parts = ComputeBatteryParts(slot, 50);
        CHECK_NEAR(parts.body.left, slot.left, 0.001);
        CHECK_NEAR(parts.nub.right, slot.right, 0.001);
        CHECK_NEAR(parts.body.right, parts.nub.left, 0.001);
        CHECK(parts.nub.top > slot.top && parts.nub.bottom < slot.bottom);
        // Inside the outline, with room around it.
        CHECK(parts.fill.left > parts.body.left && parts.fill.right < parts.body.right);
        CHECK(parts.fill.top > parts.body.top && parts.fill.bottom < parts.body.bottom);
    }
    {
        // The charge grows with the percentage, never past the outline.
        float previous = -1.0f;
        for (int percent = 0; percent <= 100; percent += 5) {
            const BatteryParts parts = ComputeBatteryParts(slot, percent);
            CHECK(parts.fill.right >= previous);
            previous = parts.fill.right;
            CHECK(parts.fill.right <= parts.body.right);
        }
        // Empty is empty; any charge shows a sliver; full touches the inner edge.
        const BatteryParts empty = ComputeBatteryParts(slot, 0);
        CHECK_NEAR(empty.fill.right, empty.fill.left, 0.001);
        const BatteryParts one = ComputeBatteryParts(slot, 1);
        CHECK(one.fill.right - one.fill.left >= 1.49f);
        const BatteryParts full = ComputeBatteryParts(slot, 100);
        CHECK_NEAR(full.fill.right, full.body.right - 2.2f, 0.001);
        // Out-of-range values clamp.
        CHECK_NEAR(ComputeBatteryParts(slot, 400).fill.right, full.fill.right, 0.001);
        CHECK_NEAR(ComputeBatteryParts(slot, -5).fill.right, empty.fill.right, 0.001);
    }
    {
        // The bolt is a square inside the slot, centred on the body.
        const BatteryParts parts = ComputeBatteryParts(slot, 50);
        CHECK_NEAR(parts.bolt.right - parts.bolt.left, parts.bolt.bottom - parts.bolt.top, 0.001);
        CHECK(parts.bolt.top >= slot.top && parts.bolt.bottom <= slot.bottom);
        CHECK_NEAR((parts.bolt.left + parts.bolt.right) * 0.5f,
                   (parts.body.left + parts.body.right) * 0.5f, 0.001);
    }
}
