#pragma once
#include <string>

namespace bruma::core {

// A release version, "1.2.3". Pure, so what counts as newer is tested.
struct Version {
    int major = 0;
    int minor = 0;
    int patch = 0;
    bool prerelease = false; // "1.2.3-rc1": a version that is not final
    bool operator==(const Version&) const = default;
};

// "v1.2.3", "1.2" (patch 0) or "1.2.3-rc1" (a prerelease). False for anything else: empty text,
// letters where a number goes, a number too large for a build counter.
bool ParseVersion(const std::string& text, Version& out);

// -1, 0 or 1. A prerelease is older than its final ("1.2.3-rc1" < "1.2.3").
int CompareVersions(const Version& a, const Version& b);

// A release is an update only when it is a final version strictly newer than the installed one;
// an older or equal tag (or an unreadable one) never is, so a downgrade is never offered.
bool IsUpdate(const std::string& installed, const std::string& released);

std::string FormatVersion(const Version& version);

} // namespace bruma::core
