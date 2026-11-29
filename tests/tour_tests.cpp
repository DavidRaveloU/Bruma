#include "check.h"
#include "core/settings_schema.h"
#include "core/tour.h"

void RunTourTests() {
    using namespace bruma::core;

    // Welcome first, Finish last, the steps of the plan in between.
    const std::vector<TourStep>& steps = TourSteps();
    CHECK(steps.size() == 7 && steps.front() == TourStep::Welcome && steps.back() == TourStep::Finish);
    CHECK(TourKeys(TourStep::Welcome).empty());

    // Every key a step offers is a real setting that a change can write; the bar has no on/off key.
    for (const TourStep step : steps) {
        for (const char* key : TourKeys(step)) CHECK(FindSetting(key) != nullptr);
    }
    CHECK(FindSetting("bar.enabled") == nullptr);

    // The tour is a setting that is saved, off until it is finished.
    const SettingDef* done = FindSetting("tour.done");
    CHECK(done && done->kind == SettingKind::Bool && std::string(done->def) == "0" && std::string(done->group) == "general");

    // It opens by itself only on a fresh install that has not finished it; --tour always opens it.
    CHECK(ShouldOpenTour(false, true, false));
    CHECK(!ShouldOpenTour(true, true, false));
    CHECK(!ShouldOpenTour(false, false, false));
    CHECK(ShouldOpenTour(true, false, true));
}
