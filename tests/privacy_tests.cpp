#include "check.h"

#include "core/privacy.h"

using namespace bruma::core;

void RunPrivacyTests() {
    constexpr unsigned long long kHour = 3600ULL * 10000000ULL;
    const unsigned long long since = 1000 * kHour; // when this session began

    // In use: started during this session and not stopped.
    CHECK(CapabilityInUse(since + kHour, 0, since));
    CHECK(CapabilityInUse(since, 0, since));
    // Stopped, or never used (both zero), is not in use.
    CHECK(!CapabilityInUse(since + kHour, since + 2 * kHour, since));
    CHECK(!CapabilityInUse(0, 0, since));
    CHECK(!CapabilityInUse(0, since + kHour, since));
    // The power was cut while it was in use: started before this session, never stopped.
    // It cannot still be running, so it is a leftover and not in use.
    CHECK(!CapabilityInUse(since - 1, 0, since));
    CHECK(!CapabilityInUse(since - 30 * 24 * kHour, 0, since));
    // Without a known session start (0) everything started counts.
    CHECK(CapabilityInUse(5, 0, 0));

    CHECK(ConsentKeyToPath(L"C:#Program Files#App#app.exe") == L"C:\\Program Files\\App\\app.exe");
    CHECK(ConsentKeyToPath(L"MSTeams_8wekyb3d8bbwe") == L"MSTeams_8wekyb3d8bbwe");
    CHECK(ConsentKeyToPath(L"").empty());

    CHECK(ConsentAppName(L"C:#Program Files#obs-studio#bin#64bit#obs64.exe") == L"obs64");
    CHECK(ConsentAppName(L"C:#Users#David#AppData#Local#Discord#app-1.0.9267#Discord.exe") == L"Discord");
    CHECK(ConsentAppName(L"MSTeams_8wekyb3d8bbwe") == L"MSTeams");
    CHECK(ConsentAppName(L"Microsoft.WindowsSoundRecorder_8wekyb3d8bbwe") ==
          L"Microsoft.WindowsSoundRecorder");
    CHECK(ConsentAppName(L"plain") == L"plain");

    CHECK(ConsentPackageTitle(L"Microsoft.WindowsSoundRecorder_8wekyb3d8bbwe") == L"Windows Sound Recorder");
    CHECK(ConsentPackageTitle(L"MSTeams_8wekyb3d8bbwe") == L"MSTeams");
    CHECK(ConsentPackageTitle(L"Raycast.Raycast_qypenmj9wpt2a") == L"Raycast");
    CHECK(ConsentPackageTitle(L"").empty());

    CHECK(MicUsageText(L"Helium") == L"Helium is using the microphone");
    CHECK(MicUsageText(L"") == L"Microphone in use");
}
