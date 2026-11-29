#pragma once
#include <string>

namespace bruma::platform {

// Writes a minidump to %LOCALAPPDATA%\Bruma\crashes when Bruma dies from an unhandled exception.
// The guard then starts Bruma again, and HasNewCrash tells the new one about it.
void InstallCrashHandler();

// True once for each crash dump nobody was told about yet (it is then marked as told).
bool HasNewCrash();

// Packs the log, the crash history, any dumps and a short system summary into
// %LOCALAPPDATA%\Bruma\reports\bruma-report-<date>.zip. Returns its path, or empty when it failed.
// Runs tar.exe and waits for it, so call it off the UI thread.
std::wstring BuildReport();

// The GitHub page for a new issue, with the right template and this version already filled in.
std::wstring IssueUrl(bool crash);

} // namespace bruma::platform
