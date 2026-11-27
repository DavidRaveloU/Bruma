#pragma once
#include <string>

namespace bruma::core {

// Windows records, per app and per capability (microphone, camera), when the app started
// using it and when it stopped, in the registry under CapabilityAccessManager\ConsentStore.
// While an app uses it the stop time is 0. That is the whole signal, and it lies in one
// case: when the machine loses power, or the app is killed, nothing writes the stop, and
// the entry then says "in use" until that app uses the device again, which may be never.
// Times are FILETIME values (100 ns ticks since 1601).

// Whether an entry means "in use now": it has a start, no stop, and the start is not
// older than `since`, the moment the current session began. Anything started before
// that cannot still be running, so it is a leftover.
bool CapabilityInUse(unsigned long long start, unsigned long long stop,
                     unsigned long long since);

// The key of a desktop app in the store is its executable's path with the backslashes
// written as '#': "C:#Program Files#App#app.exe" is "C:\Program Files\App\app.exe".
std::wstring ConsentKeyToPath(const std::wstring& key);

// What to call the app: the file name without its folder or extension for a desktop app
// ("C:#Tools#obs64.exe" is "obs64"), and for a packaged one the name before the publisher
// hash ("MSTeams_8wekyb3d8bbwe" is "MSTeams").
std::wstring ConsentAppName(const std::wstring& key);

// A packaged app's name made readable: "Microsoft.WindowsSoundRecorder_8wekyb3d8bbwe" is
// "Windows Sound Recorder". The publisher goes, and a capital after a lower-case letter
// starts a new word; a run of capitals ("MSTeams") stays as it is.
std::wstring ConsentPackageTitle(const std::wstring& key);

// What the bar says about the app: "Helium is using the microphone".
std::wstring MicUsageText(const std::wstring& app);

} // namespace bruma::core
