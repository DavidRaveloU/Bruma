#include <algorithm>

#include "check.h"
#include "core/power_action.h"
#include "ui/power_panel_layout.h"

using bruma::core::NeedsConfirmation;
using bruma::core::PowerAction;
using bruma::core::PowerMenu;
using bruma::ui::ComputePowerPanelLayout;

void RunPowerTests() {
    {
        // What can lose work, or ends the session, asks first.
        CHECK(NeedsConfirmation(PowerAction::Restart));
        CHECK(NeedsConfirmation(PowerAction::ShutDown));
        CHECK(NeedsConfirmation(PowerAction::SignOut));
        CHECK(!NeedsConfirmation(PowerAction::Lock));
        CHECK(!NeedsConfirmation(PowerAction::Sleep));
        CHECK(!NeedsConfirmation(PowerAction::Hibernate));
    }
    {
        const auto without = PowerMenu(false);
        const auto with = PowerMenu(true);
        const auto has = [](const std::vector<PowerAction>& menu, PowerAction action) {
            return std::find(menu.begin(), menu.end(), action) != menu.end();
        };
        // Hibernate is offered only when the machine can do it.
        CHECK(!has(without, PowerAction::Hibernate));
        CHECK(has(with, PowerAction::Hibernate));
        CHECK(with.size() == without.size() + 1);
        // Every other action is always there, once, and shutting down comes last.
        for (const auto action : {PowerAction::Lock, PowerAction::Sleep, PowerAction::SignOut,
                                  PowerAction::Restart, PowerAction::ShutDown}) {
            CHECK(std::count(without.begin(), without.end(), action) == 1);
        }
        CHECK(without.back() == PowerAction::ShutDown);
        CHECK(with.back() == PowerAction::ShutDown);
        CHECK(without.front() == PowerAction::Lock);
    }
    {
        // The list view: a row per action, stacked inside the panel.
        const auto layout = ComputePowerPanelLayout(5, false);
        CHECK(layout.rows.size() == 5);
        CHECK_NEAR(layout.widthDip, bruma::ui::kPowerPanelWidthDip, 0.01);
        for (size_t i = 0; i < layout.rows.size(); ++i) {
            CHECK(layout.rows[i].left >= 0.0f && layout.rows[i].right <= layout.widthDip);
            CHECK(layout.rows[i].bottom <= layout.heightDip);
            if (i > 0) CHECK(layout.rows[i].top >= layout.rows[i - 1].bottom);
        }
        CHECK(layout.RowAt(layout.rows[2].left + 1.0f, layout.rows[2].top + 1.0f) == 2);
        CHECK(layout.RowAt(0.5f, layout.rows[0].top + 1.0f) == -1);
        CHECK(layout.RowAt(layout.rows[0].left + 1.0f, layout.heightDip - 0.5f) == -1);
    }
    {
        // The confirmation view: two buttons side by side under the question.
        const auto layout = ComputePowerPanelLayout(5, true);
        CHECK(layout.rows.empty());
        CHECK(layout.cancel.top >= layout.title.bottom);
        CHECK_NEAR(layout.cancel.top, layout.confirm.top, 0.01);
        CHECK(layout.confirm.left > layout.cancel.right);
        CHECK(layout.confirm.right <= layout.widthDip);
        CHECK(layout.confirm.bottom <= layout.heightDip);
        CHECK(layout.heightDip < ComputePowerPanelLayout(6, false).heightDip);
    }
}
