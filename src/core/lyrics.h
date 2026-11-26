#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace bruma::core {

// One line of a song. `timeMs` is when it starts, or -1 for a line with no timing.
struct LyricLine {
    long long timeMs = -1;
    std::wstring text;
};

// Parses synced lyrics in LRC form: "[mm:ss.xx] text", one or more stamps per line
// ("[00:12.00][01:30.50] chorus"), the fraction optional and of two or three digits.
// Tags that are not timings ("[ar:Artist]", "[offset:+200]") are not lines; the offset
// tag shifts every line, as the format says. The result is sorted by time. Blank
// lines with a stamp are kept (an instrumental break), with empty text.
std::vector<LyricLine> ParseSyncedLyrics(std::wstring_view lrc);

// Lyrics with no timing: one entry per non-blank line.
std::vector<LyricLine> ParsePlainLyrics(std::wstring_view text);

// What the lookup works with. Titles and artists as the player reports them are noisy
// ("Song (feat. X) - Remastered 2011", "A, B & C"), so searches use the cleaned ones.
std::wstring CleanLyricsTitle(std::wstring title);
std::wstring PrimaryLyricsArtist(std::wstring artist);

// The best lyrics found so far among the candidates a lookup sees.
struct LyricsPick {
    bool found = false;
    bool synced = false;
    int score = -1;
    std::vector<LyricLine> lines;
};

// Reads an LRCLIB answer (one object, or an array of them), scores every candidate
// against the song wanted and keeps the best in `best`. `trusted` is for the exact
// lookup, whose answer is the song asked for, so its title and artist are not compared.
// Candidates that are instrumental, empty, a different song or a different cut (the
// length differs by more than ten seconds, so the timing would be off) are skipped.
void ConsiderLyricsBody(std::string_view body, const std::wstring& wantTitle,
                        const std::wstring& wantArtist, int wantDurationSec, bool trusted,
                        LyricsPick& best);

// UTF-8 to UTF-16, replacing what is not valid with U+FFFD.
std::wstring Utf8ToWide(std::string_view utf8);

// The line being sung at `positionMs`, or -1 before the first line starts.
int CurrentLyricLine(const std::vector<LyricLine>& lines, long long positionMs);

// How much of line `index` has been sung at `positionMs`, 0 to 1, for the karaoke sweep.
// A line is sung over roughly the time its text takes to sing (a little under 90 ms a
// character), but never past the start of the next line, so a long instrumental gap
// does not stretch a short line across it.
float LyricLineProgress(const std::vector<LyricLine>& lines, int index, long long positionMs);

} // namespace bruma::core
