#include "core/lyrics.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cwchar>
#include <cwctype>

namespace bruma::core {

namespace {

// ---- UTF-8 and JSON -------------------------------------------------------------------

void AppendUtf8(std::string& out, unsigned long code) {
    if (code < 0x80) {
        out.push_back(static_cast<char>(code));
    } else if (code < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (code >> 6)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else if (code < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (code >> 12)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (code >> 18)));
        out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    }
}

int HexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool ReadHex4(std::string_view text, size_t at, unsigned long& out) {
    if (at + 4 > text.size()) return false;
    unsigned long value = 0;
    for (size_t i = 0; i < 4; ++i) {
        const int digit = HexValue(text[at + i]);
        if (digit < 0) return false;
        value = value * 16 + static_cast<unsigned long>(digit);
    }
    out = value;
    return true;
}

size_t SkipSpace(std::string_view text, size_t at) {
    while (at < text.size() && (text[at] == ' ' || text[at] == '\t' || text[at] == '\r' ||
                                text[at] == '\n')) {
        ++at;
    }
    return at;
}

// Where the value of "key" starts in an object, or npos.
size_t FindValue(std::string_view json, std::string_view key) {
    const std::string needle = "\"" + std::string(key) + "\"";
    size_t at = 0;
    while ((at = json.find(needle, at)) != std::string_view::npos) {
        size_t value = SkipSpace(json, at + needle.size());
        if (value < json.size() && json[value] == ':') return SkipSpace(json, value + 1);
        at += needle.size();
    }
    return std::string_view::npos;
}

// The string value of "key", unescaped, as UTF-8. False when absent or null.
bool FindString(std::string_view json, std::string_view key, std::string& out) {
    size_t at = FindValue(json, key);
    if (at == std::string_view::npos || at >= json.size() || json[at] != '"') return false;
    out.clear();
    for (++at; at < json.size(); ++at) {
        const char c = json[at];
        if (c == '"') return true;
        if (c != '\\') {
            out.push_back(c);
            continue;
        }
        if (++at >= json.size()) return false;
        switch (json[at]) {
        case 'n': out.push_back('\n'); break;
        case 'r': out.push_back('\r'); break;
        case 't': out.push_back('\t'); break;
        case 'b': out.push_back('\b'); break;
        case 'f': out.push_back('\f'); break;
        case 'u': {
            unsigned long code = 0;
            if (!ReadHex4(json, at + 1, code)) return false;
            at += 4;
            // A high surrogate and the low one after it make one character.
            if (code >= 0xD800 && code <= 0xDBFF && at + 6 < json.size() && json[at + 1] == '\\' &&
                json[at + 2] == 'u') {
                unsigned long low = 0;
                if (ReadHex4(json, at + 3, low) && low >= 0xDC00 && low <= 0xDFFF) {
                    code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                    at += 6;
                }
            }
            AppendUtf8(out, code);
            break;
        }
        default: out.push_back(json[at]); break; // \" \\ \/ and anything else as itself
        }
    }
    return false; // never closed
}

bool FindNumber(std::string_view json, std::string_view key, double& out) {
    const size_t at = FindValue(json, key);
    if (at == std::string_view::npos || at >= json.size()) return false;
    const char c = json[at];
    if (c != '-' && (c < '0' || c > '9')) return false;
    const std::string text(json.substr(at, 32));
    out = std::strtod(text.c_str(), nullptr);
    return true;
}

bool FindTrue(std::string_view json, std::string_view key) {
    const size_t at = FindValue(json, key);
    return at != std::string_view::npos && json.compare(at, 4, "true") == 0;
}

// The objects of a top-level array, respecting nested braces and quoted strings.
std::vector<std::string_view> SplitObjects(std::string_view json) {
    std::vector<std::string_view> objects;
    int depth = 0;
    bool inString = false;
    bool escaped = false;
    size_t start = 0;
    for (size_t i = 0; i < json.size(); ++i) {
        const char c = json[i];
        if (inString) {
            if (escaped) escaped = false;
            else if (c == '\\') escaped = true;
            else if (c == '"') inString = false;
            continue;
        }
        if (c == '"') {
            inString = true;
        } else if (c == '{') {
            if (depth++ == 0) start = i;
        } else if (c == '}') {
            if (--depth == 0) objects.push_back(json.substr(start, i - start + 1));
            if (depth < 0) depth = 0;
        }
    }
    return objects;
}

// ---- LRC ------------------------------------------------------------------------------

// "mm:ss", "mm:ss.f", "mm:ss.ff" or "mm:ss.fff" into milliseconds.
bool ParseStamp(std::wstring_view stamp, long long& ms) {
    size_t colon = stamp.find(L':');
    if (colon == std::wstring_view::npos || colon == 0) return false;
    long long minutes = 0;
    for (size_t i = 0; i < colon; ++i) {
        if (stamp[i] < L'0' || stamp[i] > L'9') return false;
        minutes = minutes * 10 + (stamp[i] - L'0');
    }
    size_t i = colon + 1;
    long long seconds = 0;
    size_t digits = 0;
    for (; i < stamp.size() && stamp[i] >= L'0' && stamp[i] <= L'9'; ++i, ++digits) {
        seconds = seconds * 10 + (stamp[i] - L'0');
    }
    if (digits == 0) return false;
    long long fraction = 0;
    if (i < stamp.size()) {
        if (stamp[i] != L'.' && stamp[i] != L':') return false;
        long long scale = 100;
        size_t fractionDigits = 0;
        for (++i; i < stamp.size(); ++i) {
            if (stamp[i] < L'0' || stamp[i] > L'9') return false;
            if (scale > 0) fraction += (stamp[i] - L'0') * scale;
            scale /= 10;
            ++fractionDigits;
        }
        if (fractionDigits == 0) return false;
    }
    ms = minutes * 60000 + seconds * 1000 + fraction;
    return true;
}

// The text of an LRC line: enhanced-LRC word stamps ("<00:12.34>") are dropped, and
// the ends trimmed.
std::wstring LineText(std::wstring_view raw) {
    std::wstring text;
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == L'<') {
            const size_t close = raw.find(L'>', i);
            long long ignored = 0;
            if (close != std::wstring_view::npos && ParseStamp(raw.substr(i + 1, close - i - 1), ignored)) {
                i = close;
                continue;
            }
        }
        text.push_back(raw[i]);
    }
    const size_t first = text.find_first_not_of(L" \t\r");
    if (first == std::wstring::npos) return std::wstring();
    const size_t last = text.find_last_not_of(L" \t\r");
    return text.substr(first, last - first + 1);
}

// ---- Matching -------------------------------------------------------------------------

std::wstring Lower(std::wstring text) {
    for (wchar_t& c : text) c = static_cast<wchar_t>(std::towlower(c));
    return text;
}

std::wstring Trim(const std::wstring& text) {
    const size_t first = text.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return std::wstring();
    const size_t last = text.find_last_not_of(L" \t\r\n");
    return text.substr(first, last - first + 1);
}

bool HasNoiseWord(const std::wstring& text) {
    static const wchar_t* const kNoise[] = {
        L"feat", L"ft.", L"featuring", L"with ", L"remaster", L"version", L"edit",
        L"mix", L"live", L"from ", L"official", L"video", L"audio", L"lyric", L"explicit",
        L"deluxe", L"bonus", L"mono", L"stereo", L"single", L"radio", L"soundtrack",
        L"anniversary"};
    const std::wstring lower = Lower(text);
    for (const wchar_t* word : kNoise) {
        if (lower.find(word) != std::wstring::npos) return true;
    }
    return false;
}

// Letters and digits only, lower case, single spaces: what "same song" compares.
std::wstring Normalize(const std::wstring& text) {
    std::wstring out;
    bool space = false;
    for (wchar_t c : text) {
        if (std::iswalnum(c)) {
            if (space && !out.empty()) out.push_back(L' ');
            space = false;
            out.push_back(static_cast<wchar_t>(std::towlower(c)));
        } else {
            space = true;
        }
    }
    return out;
}

// 2 same, 1 one contains the other, 0 unrelated.
int TextMatch(const std::wstring& a, const std::wstring& b) {
    const std::wstring na = Normalize(a);
    const std::wstring nb = Normalize(b);
    if (na.empty() || nb.empty()) return 0;
    if (na == nb) return 2;
    if (na.find(nb) != std::wstring::npos || nb.find(na) != std::wstring::npos) return 1;
    return 0;
}

} // namespace

std::wstring Utf8ToWide(std::string_view utf8) {
    std::wstring out;
    out.reserve(utf8.size());
    size_t i = 0;
    while (i < utf8.size()) {
        const unsigned char lead = static_cast<unsigned char>(utf8[i]);
        unsigned long code = 0xFFFD;
        size_t length = 1;
        if (lead < 0x80) {
            code = lead;
        } else if (lead >= 0xC2 && lead < 0xE0) {
            length = 2;
            code = lead & 0x1F;
        } else if (lead >= 0xE0 && lead < 0xF0) {
            length = 3;
            code = lead & 0x0F;
        } else if (lead >= 0xF0 && lead < 0xF5) {
            length = 4;
            code = lead & 0x07;
        }
        if (length > 1) {
            bool valid = i + length <= utf8.size();
            for (size_t k = 1; valid && k < length; ++k) {
                const unsigned char next = static_cast<unsigned char>(utf8[i + k]);
                if ((next & 0xC0) != 0x80) valid = false;
                else code = (code << 6) | (next & 0x3F);
            }
            if (!valid) {
                code = 0xFFFD;
                length = 1;
            }
        }
        if (code >= 0x10000) {
            code -= 0x10000;
            out.push_back(static_cast<wchar_t>(0xD800 + (code >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00 + (code & 0x3FF)));
        } else {
            out.push_back(static_cast<wchar_t>(code));
        }
        i += length;
    }
    return out;
}

std::vector<LyricLine> ParseSyncedLyrics(std::wstring_view lrc) {
    std::vector<LyricLine> lines;
    long long offsetMs = 0;
    size_t start = 0;
    while (start <= lrc.size()) {
        size_t end = lrc.find(L'\n', start);
        if (end == std::wstring_view::npos) end = lrc.size();
        std::wstring_view line = lrc.substr(start, end - start);
        start = end + 1;

        std::vector<long long> stamps;
        size_t at = 0;
        while (at < line.size() && line[at] == L'[') {
            const size_t close = line.find(L']', at);
            if (close == std::wstring_view::npos) break;
            const std::wstring_view tag = line.substr(at + 1, close - at - 1);
            long long ms = 0;
            if (ParseStamp(tag, ms)) {
                stamps.push_back(ms);
                at = close + 1;
                continue;
            }
            if (tag.size() > 7 && tag.substr(0, 7) == L"offset:") {
                offsetMs = std::wcstol(std::wstring(tag.substr(7)).c_str(), nullptr, 10);
            }
            break; // a tag that is not a timing: the line is metadata
        }
        if (stamps.empty()) continue;
        const std::wstring text = LineText(line.substr(at));
        for (const long long stamp : stamps) lines.push_back({stamp, text});
    }
    if (offsetMs != 0) {
        // Positive means the lyrics show earlier, so each line moves back.
        for (LyricLine& line : lines) line.timeMs = (std::max)(0LL, line.timeMs - offsetMs);
    }
    std::stable_sort(lines.begin(), lines.end(),
                     [](const LyricLine& a, const LyricLine& b) { return a.timeMs < b.timeMs; });
    return lines;
}

std::vector<LyricLine> ParsePlainLyrics(std::wstring_view text) {
    std::vector<LyricLine> lines;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring_view::npos) end = text.size();
        const std::wstring line = Trim(std::wstring(text.substr(start, end - start)));
        if (!line.empty()) lines.push_back({-1, line});
        start = end + 1;
    }
    return lines;
}

std::wstring CleanLyricsTitle(std::wstring title) {
    // Brackets that hold a version note go: "(feat. X)", "[Remastered 2011]".
    for (size_t i = 0; i < title.size();) {
        const wchar_t open = title[i];
        if (open == L'(' || open == L'[') {
            const wchar_t close = open == L'(' ? L')' : L']';
            const size_t end = title.find(close, i + 1);
            if (end != std::wstring::npos && HasNoiseWord(title.substr(i + 1, end - i - 1))) {
                size_t from = i;
                while (from > 0 && title[from - 1] == L' ') --from;
                title.erase(from, end - from + 1);
                i = from;
                continue;
            }
        }
        ++i;
    }
    const size_t bar = title.find(L" | ");
    if (bar != std::wstring::npos && bar > 0) title.resize(bar);
    // So do dash suffixes that hold one: "Song - Remastered 2011".
    for (;;) {
        const size_t dash = title.rfind(L" - ");
        if (dash == std::wstring::npos || dash == 0) break;
        if (!HasNoiseWord(title.substr(dash + 3))) break;
        title.resize(dash);
    }
    return Trim(title);
}

std::wstring PrimaryLyricsArtist(std::wstring artist) {
    artist = Trim(artist);
    const auto endsWith = [](const std::wstring& lower, const wchar_t* suffix) {
        const size_t n = std::wcslen(suffix);
        return lower.size() > n && lower.compare(lower.size() - n, n, suffix) == 0;
    };
    std::wstring lower = Lower(artist);
    if (endsWith(lower, L" - topic")) artist.resize(artist.size() - 8);
    else if (endsWith(lower, L"vevo")) artist.resize(artist.size() - 4);
    lower = Lower(artist);

    static const wchar_t* const kSeparators[] = {L",", L";", L"/", L" feat", L" ft.", L" ft ",
                                                 L" featuring ", L" x ", L" × ", L" & "};
    size_t cut = std::wstring::npos;
    for (const wchar_t* separator : kSeparators) {
        const size_t at = lower.find(separator);
        if (at != std::wstring::npos && at > 0) cut = (std::min)(cut, at);
    }
    if (cut != std::wstring::npos) artist.resize(cut);
    return Trim(artist);
}

void ConsiderLyricsBody(std::string_view body, const std::wstring& wantTitle,
                        const std::wstring& wantArtist, int wantDurationSec, bool trusted,
                        LyricsPick& best) {
    if (body.empty()) return;
    std::vector<std::string_view> candidates;
    const size_t first = SkipSpace(body, 0);
    if (first < body.size() && body[first] == '[') candidates = SplitObjects(body);
    else candidates.push_back(body);

    for (const std::string_view candidate : candidates) {
        if (FindTrue(candidate, "instrumental")) continue;

        std::string synced;
        std::string plain;
        const bool hasSynced = FindString(candidate, "syncedLyrics", synced) && !synced.empty();
        const bool hasPlain = FindString(candidate, "plainLyrics", plain) && !plain.empty();
        if (!hasSynced && !hasPlain) continue;

        std::vector<LyricLine> lines;
        bool isSynced = false;
        if (hasSynced) {
            lines = ParseSyncedLyrics(Utf8ToWide(synced));
            isSynced = !lines.empty();
        }
        if (!isSynced && hasPlain) lines = ParsePlainLyrics(Utf8ToWide(plain));
        if (lines.empty()) continue;

        std::string name;
        std::string artist;
        FindString(candidate, "trackName", name);
        FindString(candidate, "artistName", artist);

        int durationDiff = -1;
        double duration = 0.0;
        if (wantDurationSec > 0 && FindNumber(candidate, "duration", duration) && duration > 0.0) {
            durationDiff = std::abs(static_cast<int>(duration + 0.5) - wantDurationSec);
        }

        int score = 0;
        if (!trusted) {
            const int titleMatch = TextMatch(Utf8ToWide(name), wantTitle);
            if (titleMatch == 0) continue;     // another song
            if (durationDiff > 10) continue;   // another cut: the timing would be off
            const int artistMatch =
                wantArtist.empty() ? 1 : TextMatch(Utf8ToWide(artist), wantArtist);
            // A different artist may be a cover, unless the length says it is the same song.
            if (artistMatch == 0 && !(durationDiff >= 0 && durationDiff <= 3)) continue;
            score += titleMatch * 30 + artistMatch * 20;
        }
        if (durationDiff >= 0) score += durationDiff <= 2 ? 40 : (durationDiff <= 5 ? 25 : 5);
        if (isSynced) score += 20;

        if (!best.found || score > best.score) {
            best.found = true;
            best.synced = isSynced;
            best.score = score;
            best.lines = std::move(lines);
        }
    }
}

int CurrentLyricLine(const std::vector<LyricLine>& lines, long long positionMs) {
    const auto after = std::upper_bound(
        lines.begin(), lines.end(), positionMs,
        [](long long position, const LyricLine& line) { return position < line.timeMs; });
    return static_cast<int>(after - lines.begin()) - 1;
}

float LyricLineProgress(const std::vector<LyricLine>& lines, int index, long long positionMs) {
    if (index < 0 || index >= static_cast<int>(lines.size())) return 0.0f;
    const LyricLine& line = lines[static_cast<size_t>(index)];
    if (line.text.empty()) return 0.0f;
    const long long start = line.timeMs;
    const long long next = index + 1 < static_cast<int>(lines.size())
                               ? lines[static_cast<size_t>(index) + 1].timeMs
                               : start + 5000;
    const long long span = next - start;
    const long long window = std::clamp<long long>(static_cast<long long>(line.text.size()) * 85, 700, 6000);
    const double sung = (std::min)(static_cast<double>(window), static_cast<double>(span) * 0.92);
    if (sung <= 0.0) return positionMs >= start ? 1.0f : 0.0f;
    const double progress = static_cast<double>(positionMs - start) / sung;
    return static_cast<float>(std::clamp(progress, 0.0, 1.0));
}

} // namespace bruma::core
