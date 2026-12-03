#include <cstdio>

#include "check.h"

namespace testing {

int g_checks = 0;
int g_failures = 0;

void Report(const char* expression, const char* file, int line, bool ok) {
    ++g_checks;
    if (ok) return;
    ++g_failures;
    std::printf("FAIL %s:%d  %s\n", file, line, expression);
    // A failing suite is usually re-run by a human or an agent; a crash later in
    // the run must not swallow the failures already found.
    std::fflush(stdout);
}

void ReportNear(const char* expression, const char* file, int line, double actual,
                double expected, double tolerance) {
    const double delta = actual > expected ? actual - expected : expected - actual;
    ++g_checks;
    if (delta <= tolerance) return;
    ++g_failures;
    std::printf("FAIL %s:%d  %s -> actual %.4f, expected %.4f (tol %.4f)\n", file, line,
                expression, actual, expected, tolerance);
    std::fflush(stdout);
}

} // namespace testing

void RunBatteryTests();
void RunI18nTests();
void RunSettingsSchemaTests();
void RunSystemIconsTests();
void RunTourTests();
void RunThemeModeTests();
void RunI18nSourceTests();
void RunCalendarTests();
void RunNamesTests();
void RunDesktopsTests();
void RunWindowMenuTests();
void RunAccountPanelLayoutTests();
void RunBannerSkyTests();
void RunClipboardHistoryTests();
void RunTimersTests();
void RunWeatherTests();
void RunTimerLayoutTests();
void RunWeatherLayoutTests();
void RunMediaTests();
void RunMediaPanelLayoutTests();
void RunLyricsTests();
void RunPrivacyTests();
void RunWallpaperTests();
void RunSpectrumTests();
void RunSpotifyTests();
void RunHotkeyTests();
void RunChordTextTests();
void RunFolderVerbTests();
void RunSetupWizardTests();
void RunSnipTests();
void RunSpotlightTests();
void RunExplorerTests();
void RunUpdateTests();
void RunColorPickTests();
void RunGuardPolicyTests();
void RunTaskbarStateTests();
void RunDockModelTests();
void RunSourceForEntryTests();
void RunDockLayoutTests();
void RunPreviewLayoutTests();
void RunMenuLayoutTests();
void RunIslandNoticeTests();
void RunMarqueeTests();
void RunCoverTests();
void RunTransportIconTests();
void RunIslandLayoutTests();
void RunClipboardLayoutTests();
void RunCalendarLayoutTests();
void RunBatteryIconTests();
void RunBatteryPanelLayoutTests();
void RunBluetoothDeviceTests();
void RunBluetoothPanelLayoutTests();
void RunBluetoothPanelTests();
void RunBluetoothRefreshTests();
void RunBrightnessTests();
void RunVolumePanelLayoutTests();
void RunPowerTests();
void RunSettingsTests();
void RunTrayRegistryTests();
void RunTrayGlyphTests();
void RunTrayChoiceTests();
void RunTrayPanelLayoutTests();
void RunControlCenterLayoutTests();
void RunLayoutTests();
void RunLinkStateTests();
void RunNotificationListLayoutTests();
void RunNotificationTests();
void RunPanelHostTests();
void RunWifiOrderTests();
void RunWifiConnectionTests();

int main() {
    RunBatteryTests();
    RunI18nTests();
    RunSettingsSchemaTests();
    RunSystemIconsTests();
    RunTourTests();
    RunThemeModeTests();
    RunI18nSourceTests();
    RunCalendarTests();
    RunNamesTests();
    RunDesktopsTests();
    RunWindowMenuTests();
    RunAccountPanelLayoutTests();
    RunBannerSkyTests();
    RunClipboardHistoryTests();
    RunTimersTests();
    RunWeatherTests();
    RunTimerLayoutTests();
    RunWeatherLayoutTests();
    RunMediaTests();
    RunMediaPanelLayoutTests();
    RunLyricsTests();
    RunPrivacyTests();
    RunWallpaperTests();
    RunSpectrumTests();
    RunSpotifyTests();
    RunHotkeyTests();
    RunChordTextTests();
    RunFolderVerbTests();
    RunSetupWizardTests();
    RunSnipTests();
    RunSpotlightTests();
    RunExplorerTests();
    RunUpdateTests();
    RunColorPickTests();
    RunGuardPolicyTests();
    RunTaskbarStateTests();
    RunDockModelTests();
    RunSourceForEntryTests();
    RunDockLayoutTests();
    RunPreviewLayoutTests();
    RunMenuLayoutTests();
    RunIslandNoticeTests();
    RunMarqueeTests();
    RunCoverTests();
    RunTransportIconTests();
    RunIslandLayoutTests();
    RunClipboardLayoutTests();
    RunCalendarLayoutTests();
    RunBatteryIconTests();
    RunBatteryPanelLayoutTests();
    RunBluetoothDeviceTests();
    RunBluetoothPanelTests();
    RunBluetoothPanelLayoutTests();
    RunBluetoothRefreshTests();
    RunBrightnessTests();
    RunVolumePanelLayoutTests();
    RunPowerTests();
    RunSettingsTests();
    RunTrayRegistryTests();
    RunTrayGlyphTests();
    RunTrayChoiceTests();
    RunTrayPanelLayoutTests();
    RunControlCenterLayoutTests();
    RunLayoutTests();
    RunLinkStateTests();
    RunNotificationListLayoutTests();
    RunNotificationTests();
    RunPanelHostTests();
    RunWifiOrderTests();
    RunWifiConnectionTests();

    std::printf("%d checks, %d failures\n", testing::g_checks, testing::g_failures);
    return testing::g_failures == 0 ? 0 : 1;
}
