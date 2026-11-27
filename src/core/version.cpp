#include "core/version.h"

namespace bruma::core {

namespace {

constexpr int kMaxPart = 1000000;

bool ReadPart(const std::string& text, size_t& at, int& out) {
    if (at >= text.size() || text[at] < '0' || text[at] > '9') return false;
    long value = 0;
    while (at < text.size() && text[at] >= '0' && text[at] <= '9') {
        value = value * 10 + (text[at] - '0');
        if (value > kMaxPart) return false;
        ++at;
    }
    out = static_cast<int>(value);
    return true;
}

} // namespace

bool ParseVersion(const std::string& text, Version& out) {
    size_t at = 0;
    if (at < text.size() && (text[at] == 'v' || text[at] == 'V')) ++at;
    Version version;
    if (!ReadPart(text, at, version.major)) return false;
    int* rest[] = {&version.minor, &version.patch};
    for (int* part : rest) {
        if (at < text.size() && text[at] == '.') {
            ++at;
            if (!ReadPart(text, at, *part)) return false;
        }
    }
    if (at < text.size()) {
        // Only "-suffix" may follow, and the suffix must not be empty.
        if (text[at] != '-' || at + 1 >= text.size()) return false;
        version.prerelease = true;
    }
    out = version;
    return true;
}

int CompareVersions(const Version& a, const Version& b) {
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
    if (a.prerelease != b.prerelease) return a.prerelease ? -1 : 1;
    return 0;
}

bool IsUpdate(const std::string& installed, const std::string& released) {
    Version have;
    Version offered;
    if (!ParseVersion(installed, have) || !ParseVersion(released, offered)) return false;
    if (offered.prerelease) return false;
    return CompareVersions(offered, have) > 0;
}

std::string FormatVersion(const Version& version) {
    return std::to_string(version.major) + "." + std::to_string(version.minor) + "." + std::to_string(version.patch);
}

} // namespace bruma::core
