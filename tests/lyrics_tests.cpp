#include "check.h"

#include <string>

#include "core/lyrics.h"

using namespace bruma::core;

namespace {

void CheckParsing() {
    // Stamps, with and without a fraction, of two or three digits; the text is trimmed.
    auto lines = ParseSyncedLyrics(L"[00:12.50] First line\n[01:02.5]Second\n[00:03] Zero\n[10:00.123]  Last  \n");
    CHECK(lines.size() == 4);
    // Sorted by time, whatever the order in the file.
    CHECK(lines[0].timeMs == 3000 && lines[0].text == L"Zero");
    CHECK(lines[1].timeMs == 12500 && lines[1].text == L"First line");
    CHECK(lines[2].timeMs == 62500 && lines[2].text == L"Second");
    CHECK(lines[3].timeMs == 600123 && lines[3].text == L"Last");

    // Several stamps on one line repeat it (a chorus); windows line ends are fine.
    lines = ParseSyncedLyrics(L"[00:10.00][00:50.00]Chorus\r\n[00:20.00]Verse\r\n");
    CHECK(lines.size() == 3);
    CHECK(lines[0].timeMs == 10000 && lines[0].text == L"Chorus");
    CHECK(lines[1].timeMs == 20000 && lines[1].text == L"Verse");
    CHECK(lines[2].timeMs == 50000 && lines[2].text == L"Chorus");

    // Metadata tags are not lines; a stamped blank line is an instrumental break.
    lines = ParseSyncedLyrics(L"[ar:Someone]\n[ti:Song]\n[by:me]\n[00:05.00]\n[00:09.00]Sing\n");
    CHECK(lines.size() == 2);
    CHECK(lines[0].timeMs == 5000 && lines[0].text.empty());
    CHECK(lines[1].text == L"Sing");

    // The offset tag moves every line (positive: earlier), and never below zero.
    lines = ParseSyncedLyrics(L"[offset:+1000]\n[00:00.50]a\n[00:05.00]b\n");
    CHECK(lines.size() == 2);
    CHECK(lines[0].timeMs == 0 && lines[1].timeMs == 4000);

    // Enhanced word stamps are dropped from the text; junk lines are skipped.
    lines = ParseSyncedLyrics(L"[00:01.00]<00:01.00>Hel<00:01.40>lo\nnot a lyric\n[bad]x\n[00:xx]y\n");
    CHECK(lines.size() == 1 && lines[0].text == L"Hello");
    CHECK(ParseSyncedLyrics(L"").empty());
    CHECK(ParseSyncedLyrics(L"just words").empty());

    auto plain = ParsePlainLyrics(L"one\n\n  two  \r\nthree");
    CHECK(plain.size() == 3 && plain[1].text == L"two" && plain[0].timeMs == -1);
}

void CheckCleaning() {
    CHECK(CleanLyricsTitle(L"Song (feat. Someone)") == L"Song");
    CHECK(CleanLyricsTitle(L"Song [Remastered 2011]") == L"Song");
    CHECK(CleanLyricsTitle(L"Song - Remastered 2011") == L"Song");
    CHECK(CleanLyricsTitle(L"Song | Official Channel") == L"Song");
    // What is part of the name stays.
    CHECK(CleanLyricsTitle(L"Song (Part 2)") == L"Song (Part 2)");
    CHECK(CleanLyricsTitle(L"Rock - Roll") == L"Rock - Roll");
    CHECK(CleanLyricsTitle(L"Ya Hit (feat. Drake, Travis Scott & Lo...)") == L"Ya Hit");

    CHECK(PrimaryLyricsArtist(L"Drake, Future") == L"Drake");
    CHECK(PrimaryLyricsArtist(L"Drake feat. Future") == L"Drake");
    CHECK(PrimaryLyricsArtist(L"Drake & Future") == L"Drake");
    CHECK(PrimaryLyricsArtist(L"Artist - Topic") == L"Artist");
    CHECK(PrimaryLyricsArtist(L"ArtistVEVO") == L"Artist");
    CHECK(PrimaryLyricsArtist(L"  Solo  ") == L"Solo");
}

// An LRCLIB answer for one song.
std::string Entry(const char* name, const char* artist, int duration, const char* synced,
                  const char* plain, bool instrumental = false) {
    std::string body = "{\"id\":1,\"trackName\":\"";
    body += name;
    body += "\",\"artistName\":\"";
    body += artist;
    body += "\",\"duration\":";
    body += std::to_string(duration);
    body += ",\"instrumental\":";
    body += instrumental ? "true" : "false";
    body += ",\"plainLyrics\":";
    body += plain ? std::string("\"") + plain + "\"" : "null";
    body += ",\"syncedLyrics\":";
    body += synced ? std::string("\"") + synced + "\"" : "null";
    body += "}";
    return body;
}

void CheckPicking() {
    // An exact answer is trusted as is; the lyrics are decoded from JSON, escapes and all.
    LyricsPick pick;
    ConsiderLyricsBody(Entry("Ni\\u00f1a", "X", 200, "[00:01.00]Hola \\\"mundo\\\"\\n[00:04.00]Adi\\u00f3s", nullptr),
                       L"anything", L"", 200, true, pick);
    CHECK(pick.found && pick.synced && pick.lines.size() == 2);
    CHECK(pick.lines[0].text == L"Hola \"mundo\"");
    CHECK(pick.lines[1].text == L"Adiós");

    // An emoji arrives as a surrogate pair and leaves as one.
    pick = {};
    ConsiderLyricsBody(Entry("T", "A", 100, "[00:01.00]go \\ud83d\\ude80", nullptr), L"t", L"a", 100, true, pick);
    CHECK(pick.found && pick.lines[0].text == L"go \U0001F680");

    // With only plain lyrics the pick is not synced.
    pick = {};
    ConsiderLyricsBody(Entry("T", "A", 100, nullptr, "one\\ntwo"), L"t", L"a", 100, false, pick);
    CHECK(pick.found && !pick.synced && pick.lines.size() == 2);

    // Instrumentals, empty entries and bodies with nothing are skipped.
    pick = {};
    ConsiderLyricsBody(Entry("T", "A", 100, nullptr, nullptr, true), L"t", L"a", 100, true, pick);
    ConsiderLyricsBody("", L"t", L"a", 100, true, pick);
    ConsiderLyricsBody("{\"statusCode\":404,\"message\":\"nope\"}", L"t", L"a", 100, true, pick);
    CHECK(!pick.found);

    // A search answer is an array: the right song wins over the others, and a different
    // cut (length off by more than ten seconds) or another song is not considered.
    const std::string many =
        "[" + Entry("Other Song", "A", 200, "[00:01.00]no", nullptr) + "," +
        Entry("Song", "A", 260, "[00:01.00]long cut", nullptr) + "," +
        Entry("Song", "A", 201, nullptr, "plain only") + "," +
        Entry("Song", "A", 199, "[00:01.00]right", nullptr) + "]";
    pick = {};
    ConsiderLyricsBody(many, L"song", L"a", 200, false, pick);
    CHECK(pick.found && pick.synced && pick.lines[0].text == L"right");

    // The same title by another artist is a cover, unless the length is the same song's.
    pick = {};
    ConsiderLyricsBody(Entry("Song", "Cover Band", 230, "[00:01.00]cover", nullptr), L"song", L"a", 200, false, pick);
    CHECK(!pick.found);
    ConsiderLyricsBody(Entry("Song", "Cover Band", 201, "[00:01.00]same", nullptr), L"song", L"a", 200, false, pick);
    CHECK(pick.found);

    // A search can be told only by the title, with no length to compare.
    pick = {};
    ConsiderLyricsBody(Entry("Song (Remastered)", "A", 200, "[00:01.00]x", nullptr), L"song", L"a", 0, false, pick);
    CHECK(pick.found);
}

void CheckFollowing() {
    const auto lines = ParseSyncedLyrics(L"[00:10.00]first line here\n[00:20.00]second\n[00:21.00]third\n");
    CHECK(CurrentLyricLine(lines, 0) == -1);
    CHECK(CurrentLyricLine(lines, 9999) == -1);
    CHECK(CurrentLyricLine(lines, 10000) == 0);
    CHECK(CurrentLyricLine(lines, 19999) == 0);
    CHECK(CurrentLyricLine(lines, 20000) == 1);
    CHECK(CurrentLyricLine(lines, 999999) == 2);
    CHECK(CurrentLyricLine({}, 5000) == -1);

    // The sweep starts at zero, ends at one, and takes about as long as the text does
    // to sing: 15 characters is 1.3 s here.
    CHECK(LyricLineProgress(lines, 0, 10000) == 0.0f);
    const float middle = LyricLineProgress(lines, 0, 10000 + 640);
    CHECK(middle > 0.45f && middle < 0.55f);
    CHECK(LyricLineProgress(lines, 0, 12000) == 1.0f);
    CHECK(LyricLineProgress(lines, 0, 5000) == 0.0f);
    // Never past the next line: "second" is cut short by "third" a second later, so it
    // is fully sung just before it, not stretched across the gap.
    CHECK(LyricLineProgress(lines, 1, 20000 + 900) == 1.0f);
    // A line with no text, or a bad index, has nothing to sweep.
    const auto gap = ParseSyncedLyrics(L"[00:01.00]\n[00:05.00]x\n");
    CHECK(LyricLineProgress(gap, 0, 3000) == 0.0f);
    CHECK(LyricLineProgress(lines, -1, 3000) == 0.0f);
    CHECK(LyricLineProgress(lines, 9, 3000) == 0.0f);
}

void CheckUtf8() {
    CHECK(Utf8ToWide("plain") == L"plain");
    CHECK(Utf8ToWide("\xC3\xB1") == L"ñ");
    CHECK(Utf8ToWide("\xE2\x82\xAC") == L"€");
    CHECK(Utf8ToWide("\xF0\x9F\x9A\x80") == L"\U0001F680");
    // Invalid bytes become the replacement character and decoding goes on.
    CHECK(Utf8ToWide("a\xFF" "b") == L"a�b");
    CHECK(Utf8ToWide("\xC3") == L"�");
    CHECK(Utf8ToWide("").empty());
}

} // namespace

void RunLyricsTests() {
    CheckParsing();
    CheckCleaning();
    CheckPicking();
    CheckFollowing();
    CheckUtf8();
}
