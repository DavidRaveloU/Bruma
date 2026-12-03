#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace bruma::core {

// What Bruma needs of a GitHub release ("GET /repos/<owner>/<repo>/releases/latest"). Pure, so
// the parsing and the choice of the file to download are tested.
struct ReleaseInfo {
    std::string tag;       // "v0.2.0"
    std::string notes;     // the release body, as written
    std::string assetName; // "Bruma-0.2.0.zip"
    std::string assetUrl;  // https://github.com/.../Bruma-0.2.0.zip
    std::string sha256;    // 64 lowercase hex digits; empty when GitHub gave no digest
    long long assetSize = 0;
};

// The newest usable release in `json`. False when it is not a release, is a draft or a
// prerelease, or has no "Bruma-*.zip" asset on https://github.com. The digest is optional here:
// the installer refuses to install without it, and says why.
bool ParseRelease(std::string_view json, ReleaseInfo& out);

// The release notes as plain lines to show in a window: Markdown headings, bullets, bold and code marks
// turn into text ("- fix: x" becomes "(dot) fix: x"), blank runs collapse to one blank line, and the
// ends are trimmed. Both kinds of line break separate lines.
std::vector<std::wstring> ReleaseNoteLines(std::string_view notes);

// A SHA-256 as hex: 64 digits, either case, with an optional "sha256:" prefix (how GitHub
// writes it). Returns the 64 lowercase digits, or "" when `text` is not one.
std::string NormaliseSha256(std::string_view text);

} // namespace bruma::core
