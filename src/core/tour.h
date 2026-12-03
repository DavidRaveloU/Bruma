#pragma once
#include <vector>

namespace bruma::core {

// The first-run tour: its steps in order, and the settings each one offers.
enum class TourStep { Welcome, Bar, Dock, Island, Search, Appearance, Finish };

const std::vector<TourStep>& TourSteps();

// The setting keys (core/settings_schema) a step lets the user change, in the order they are shown. The bar has
// no on/off setting, so none is offered for it.
const std::vector<const char*>& TourKeys(TourStep step);

// The tour opens by itself only on a fresh install (no settings file before this launch) that has not finished it.
// `forced` is the --tour switch.
bool ShouldOpenTour(bool tourDone, bool freshInstall, bool forced);

} // namespace bruma::core
