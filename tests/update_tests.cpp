#include "check.h"

#include <string>

#include "core/release_info.h"
#include "core/version.h"

using namespace bruma::core;

namespace {

const std::string kDigest = "sha256:0123456789ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef";

std::string Release(const std::string& extra = "") {
    return R"({"tag_name":"v0.2.0","draft":false,"prerelease":false,"body":"Fixes\nand é more",)"
           R"("assets":[{"name":"notes.txt","browser_download_url":"https://github.com/o/r/releases/download/v0.2.0/notes.txt"},)"
           R"({"name":"Bruma-0.2.0.zip","size":123456,"digest":")" + kDigest +
           R"(","browser_download_url":"https://github.com/o/r/releases/download/v0.2.0/Bruma-0.2.0.zip"}])" + extra + "}";
}

} // namespace

void RunUpdateTests() {
    // Versions: parsing.
    Version v;
    CHECK(ParseVersion("v1.2.3", v) && v.major == 1 && v.minor == 2 && v.patch == 3 && !v.prerelease);
    CHECK(ParseVersion("0.1", v) && v.minor == 1 && v.patch == 0);
    CHECK(ParseVersion("2", v) && v.major == 2);
    CHECK(ParseVersion("1.0.0-rc1", v) && v.prerelease);
    CHECK(!ParseVersion("", v));
    CHECK(!ParseVersion("v", v));
    CHECK(!ParseVersion("build-17", v));
    CHECK(!ParseVersion("1..2", v));
    CHECK(!ParseVersion("1.2.3.4", v));
    CHECK(!ParseVersion("1.2.x", v));
    CHECK(!ParseVersion("1.2.3-", v));
    CHECK(!ParseVersion("99999999.0.0", v));
    CHECK(FormatVersion({1, 2, 3, false}) == "1.2.3");

    // Newer means newer, by numbers and not by text.
    CHECK(IsUpdate("0.1.0", "v0.2.0"));
    CHECK(IsUpdate("0.9.0", "0.10.0"));
    CHECK(IsUpdate("1.9.9", "2.0.0"));
    CHECK(IsUpdate("0.1.0", "0.1.1"));
    // Equal, older and unreadable tags are not updates; neither is a prerelease.
    CHECK(!IsUpdate("0.2.0", "v0.2.0"));
    CHECK(!IsUpdate("0.2.0", "0.1.9"));
    CHECK(!IsUpdate("0.1.0", "build-18"));
    CHECK(!IsUpdate("unknown", "0.2.0"));
    CHECK(!IsUpdate("0.1.0", "0.2.0-rc1"));
    // A prerelease installed is older than its final.
    CHECK(IsUpdate("0.2.0-rc1", "0.2.0"));
    CHECK(CompareVersions({1, 0, 0, true}, {1, 0, 0, false}) < 0);

    // A release: the tag, the notes (escapes decoded), and the zip with its digest.
    ReleaseInfo info;
    CHECK(ParseRelease(Release(), info));
    CHECK(info.tag == "v0.2.0");
    CHECK(info.notes == "Fixes\nand \xC3\xA9 more");
    CHECK(info.assetName == "Bruma-0.2.0.zip");
    CHECK(info.assetUrl == "https://github.com/o/r/releases/download/v0.2.0/Bruma-0.2.0.zip");
    CHECK(info.assetSize == 123456);
    CHECK(info.sha256 == "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");

    // No digest still parses (the installer refuses it with a reason); a bad one reads as none.
    {
        std::string json = Release();
        json.replace(json.find(kDigest), kDigest.size(), "sha256:xyz");
        ReleaseInfo bad;
        CHECK(ParseRelease(json, bad) && bad.sha256.empty());
    }
    // Not usable: drafts, prereleases, no zip, a zip outside GitHub, broken or foreign JSON.
    {
        ReleaseInfo none;
        CHECK(!ParseRelease(R"({"tag_name":"v1.0.0","draft":true,"assets":[]})", none));
        CHECK(!ParseRelease(R"({"tag_name":"v1.0.0","prerelease":true,"assets":[]})", none));
        CHECK(!ParseRelease(R"({"tag_name":"v1.0.0","assets":[{"name":"readme.zip","browser_download_url":"https://github.com/x/readme.zip"}]})", none));
        CHECK(!ParseRelease(R"({"tag_name":"v1.0.0","assets":[{"name":"Bruma-1.0.0.zip","browser_download_url":"https://evil.example/Bruma-1.0.0.zip"}]})", none));
        CHECK(!ParseRelease(R"({"tag_name":"v1.0.0","assets":[{"name":"Bruma-1.0.0.zip","browser_download_url":"http://github.com/Bruma-1.0.0.zip"}]})", none));
        CHECK(!ParseRelease(R"({"tag_name":"v1.0.0","assets":[{"name":"Bruma-..\\x.zip","browser_download_url":"https://github.com/x/a.zip"}]})", none));
        CHECK(!ParseRelease(R"({"tag_name":"v1.0.0","assets":[{"name":"Bruma-a/b.zip","browser_download_url":"https://github.com/x/a.zip"}]})", none));
        CHECK(!ParseRelease(R"({"message":"Not Found"})", none));
        CHECK(!ParseRelease("", none));
        CHECK(!ParseRelease("[1,2", none));
        CHECK(!ParseRelease(R"({"tag_name":"v1.0.0",)", none));
        CHECK(!ParseRelease(Release() + " trailing", none));
        CHECK(none.tag.empty());
    }
    // Release notes become plain lines: headings and marks go, bullets get a dot, blank runs collapse.
    {
        const auto lines = ReleaseNoteLines("## What's new\r\n\r\n\r\n- **feat**: a `thing`\n* fix: \xC3\xA9\n\nplain\n\n");
        CHECK(lines.size() == 6);
        CHECK(lines[0] == L"What's new");
        CHECK(lines[1].empty());
        CHECK(lines[2] == L"\u2022 feat: a thing");
        CHECK(lines[3] == L"\u2022 fix: \u00E9");
        CHECK(lines[4].empty());
        CHECK(lines[5] == L"plain");
        CHECK(ReleaseNoteLines("").empty());
        CHECK(ReleaseNoteLines("\n \n").empty());
        CHECK(ReleaseNoteLines("a - b *c*").front() == L"a - b *c*"); // a dash inside a line is not a bullet
    }
    // Digests: GitHub's "sha256:" prefix, either case, exactly 64 digits.
    CHECK(NormaliseSha256(kDigest) == "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    CHECK(NormaliseSha256("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef").size() == 64);
    CHECK(NormaliseSha256("sha256:abc").empty());
    CHECK(NormaliseSha256("").empty());
    CHECK(NormaliseSha256("sha1:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef").empty());
}
