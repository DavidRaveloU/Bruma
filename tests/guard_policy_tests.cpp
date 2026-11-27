#include "check.h"

#include "core/guard_policy.h"

using namespace bruma::core;

void RunGuardPolicyTests() {
    // Crashes are NTSTATUS errors; a clean exit and Task Manager's "End task" (1) are not.
    CHECK(IsCrashExit(0xC0000005UL)); // access violation
    CHECK(IsCrashExit(0xC00000FDUL)); // stack overflow
    CHECK(IsCrashExit(0xC0000409UL)); // fast fail
    CHECK(!IsCrashExit(0));
    CHECK(!IsCrashExit(1));
    CHECK(!IsCrashExit(0xC0000000UL - 1));

    // The first and second crash in a minute restart; the third does not.
    CHECK(AllowRestart({}, 1000));
    CHECK(AllowRestart({1000}, 5000));
    CHECK(!AllowRestart({1000, 5000}, 9000));
    // Old crashes fall out of the window.
    CHECK(AllowRestart({1000, 5000}, 1000 + kCrashWindowMs + 1));
    CHECK(AllowRestart({1000, 5000}, 5000 + kCrashWindowMs));
}
