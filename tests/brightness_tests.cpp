#include "check.h"
#include "core/brightness.h"

using bruma::core::BrightnessFromRaw;
using bruma::core::BrightnessToRaw;
using bruma::core::ClampBrightness;
using bruma::core::kMinBrightness;

void RunBrightnessTests() {
    {
        // The slider never reaches black, and never exceeds the top.
        CHECK_NEAR(ClampBrightness(0.0f), kMinBrightness, 1e-6);
        CHECK_NEAR(ClampBrightness(-3.0f), kMinBrightness, 1e-6);
        CHECK_NEAR(ClampBrightness(0.5f), 0.5f, 1e-6);
        CHECK_NEAR(ClampBrightness(7.0f), 1.0f, 1e-6);
    }
    {
        // A 0-100 monitor.
        CHECK_NEAR(BrightnessFromRaw(0, 0, 100), 0.0f, 1e-6);
        CHECK_NEAR(BrightnessFromRaw(50, 0, 100), 0.5f, 1e-6);
        CHECK_NEAR(BrightnessFromRaw(100, 0, 100), 1.0f, 1e-6);
        // A monitor whose range does not start at zero: its minimum is the slider's 0.
        CHECK_NEAR(BrightnessFromRaw(20, 20, 80), 0.0f, 1e-6);
        CHECK_NEAR(BrightnessFromRaw(50, 20, 80), 0.5f, 1e-6);
        // A reading outside the reported range does not escape 0..1.
        CHECK_NEAR(BrightnessFromRaw(5, 20, 80), 0.0f, 1e-6);
        CHECK_NEAR(BrightnessFromRaw(200, 20, 80), 1.0f, 1e-6);
        // No usable range reads as zero rather than dividing by zero.
        CHECK_NEAR(BrightnessFromRaw(50, 50, 50), 0.0f, 1e-6);
        CHECK_NEAR(BrightnessFromRaw(50, 80, 20), 0.0f, 1e-6);
    }
    {
        CHECK(BrightnessToRaw(0.0f, 0, 100) == 0);
        CHECK(BrightnessToRaw(0.5f, 0, 100) == 50);
        CHECK(BrightnessToRaw(1.0f, 0, 100) == 100);
        CHECK(BrightnessToRaw(0.5f, 20, 80) == 50);
        // Rounds to the nearest raw step, and stays in range.
        CHECK(BrightnessToRaw(0.333f, 0, 255) == 85);
        CHECK(BrightnessToRaw(-1.0f, 20, 80) == 20);
        CHECK(BrightnessToRaw(9.0f, 20, 80) == 80);
        CHECK(BrightnessToRaw(0.7f, 40, 40) == 40);
        // A level taken out of a raw value goes back to the same raw value.
        for (unsigned raw = 20; raw <= 80; ++raw) {
            CHECK(BrightnessToRaw(BrightnessFromRaw(raw, 20, 80), 20, 80) == raw);
        }
    }
}
