#pragma once
#include <vector>

namespace bruma::core {

// When BrumaGuard brings Bruma back. Pure, so the rules are tested; the guard only feeds it.

// Whether a process exit code is a crash (an NTSTATUS error such as an access violation or a
// stack overflow). A clean exit, and the 1 of "End task" in Task Manager, are the user's choice
// and are left alone.
bool IsCrashExit(unsigned long exitCode);

// Whether to restart after a crash, given when the earlier crashes happened (milliseconds, any
// monotonic origin) and `nowMs`. A shell that crashes on start would otherwise loop forever:
// three crashes inside the window stop the restarts.
inline constexpr int kMaxCrashes = 3;
inline constexpr long long kCrashWindowMs = 60 * 1000;
bool AllowRestart(const std::vector<long long>& earlierCrashesMs, long long nowMs);

} // namespace bruma::core
