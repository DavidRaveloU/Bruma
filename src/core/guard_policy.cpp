#include "core/guard_policy.h"

namespace bruma::core {

bool IsCrashExit(unsigned long exitCode) { return exitCode >= 0xC0000000UL; }

bool AllowRestart(const std::vector<long long>& earlierCrashesMs, long long nowMs) {
    int recent = 0;
    for (const long long at : earlierCrashesMs) {
        if (nowMs - at < kCrashWindowMs) ++recent;
    }
    // The crash being handled is one more than those already recorded.
    return recent + 1 < kMaxCrashes;
}

} // namespace bruma::core
