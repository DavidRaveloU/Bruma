#include "core/tour.h"

namespace bruma::core {

const std::vector<TourStep>& TourSteps() {
    static const std::vector<TourStep> steps = {TourStep::Welcome, TourStep::Bar,        TourStep::Dock,  TourStep::Island,
                                                TourStep::Search,  TourStep::Appearance, TourStep::Finish};
    return steps;
}

const std::vector<const char*>& TourKeys(TourStep step) {
    static const std::vector<const char*> none;
    static const std::vector<const char*> bar = {"bar.enabled", "bar.icons", "bar.spacing", "bar.app_name", "bar.desktop_dots"};
    static const std::vector<const char*> dock = {"dock.enabled", "dock.size", "dock.magnify"};
    static const std::vector<const char*> island = {"island.enabled", "island.media",     "island.weather",
                                                    "island.timers",  "island.clipboard", "island.wallpaper"};
    static const std::vector<const char*> search = {"spotlight.win_key", "explorer.enabled"};
    static const std::vector<const char*> look = {"appearance.theme", "appearance.accent", "appearance.corners", "appearance.surfaces"};
    static const std::vector<const char*> finish = {"startup.run"};
    switch (step) {
    case TourStep::Bar: return bar;
    case TourStep::Dock: return dock;
    case TourStep::Island: return island;
    case TourStep::Search: return search;
    case TourStep::Appearance: return look;
    case TourStep::Finish: return finish;
    case TourStep::Welcome: break;
    }
    return none;
}

bool ShouldOpenTour(bool tourDone, bool freshInstall, bool forced) { return forced || (freshInstall && !tourDone); }

} // namespace bruma::core
