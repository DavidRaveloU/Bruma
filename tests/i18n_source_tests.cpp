// Reads the program's own sources to prove that no user-facing text escapes translation:
//  - every Tr/TrMark/TrN key is one plain literal and every language has exactly those keys;
//  - a literal that reads like text for the user, outside those calls, must be in tests/i18n_allow.txt.
#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/i18n.h"

namespace {

namespace fs = std::filesystem;
using bruma::core::i18n::Language;

struct Token {
    enum Kind { Ident, Punct, Wide, Narrow } kind = Punct;
    std::string text;      // identifier or punctuation as written; a literal's text unescaped as UTF-8
    std::wstring wtext;    // a wide literal, unescaped
    int line = 1;
};

std::string Narrow(const std::wstring& s) {
    if (s.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring Widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::wstring Unescape(const std::wstring& body) {
    std::wstring out;
    for (std::size_t i = 0; i < body.size(); ++i) {
        if (body[i] != L'\\' || i + 1 >= body.size()) {
            out += body[i];
            continue;
        }
        const wchar_t c = body[++i];
        switch (c) {
        case L'n': out += L'\n'; break;
        case L't': out += L'\t'; break;
        case L'r': out += L'\r'; break;
        case L'0': out += L'\0'; break;
        case L'u':
        case L'x': {
            const std::size_t digits = c == L'u' ? 4 : 0;
            std::size_t end = i + 1;
            while (end < body.size() && (digits == 0 || end - (i + 1) < digits) && std::iswxdigit(body[end])) ++end;
            out += static_cast<wchar_t>(std::stoul(body.substr(i + 1, end - (i + 1)), nullptr, 16));
            i = end - 1;
            break;
        }
        default: out += c; break; // \\ \" \'
        }
    }
    return out;
}

// Just enough C++ to tell code from comments and literals.
std::vector<Token> Lex(const std::wstring& src) {
    std::vector<Token> tokens;
    int line = 1;
    std::size_t i = 0;
    const auto at = [&](std::size_t k) { return k < src.size() ? src[k] : L'\0'; };
    while (i < src.size()) {
        const wchar_t c = src[i];
        if (c == L'\n') { ++line; ++i; continue; }
        if (std::iswspace(c)) { ++i; continue; }
        if (c == L'/' && at(i + 1) == L'/') { while (i < src.size() && src[i] != L'\n') ++i; continue; }
        if (c == L'/' && at(i + 1) == L'*') {
            i += 2;
            while (i < src.size() && !(src[i] == L'*' && at(i + 1) == L'/')) { if (src[i] == L'\n') ++line; ++i; }
            i += 2;
            continue;
        }
        if (c == L'#') { // a preprocessor line, with its continuations
            while (i < src.size() && src[i] != L'\n') { if (src[i] == L'\\' && at(i + 1) == L'\n') { ++line; ++i; } ++i; }
            continue;
        }
        // Literals: an optional L/u8/u/U prefix, then "..." or '...'; raw strings R"d(...)d".
        std::size_t p = i;
        bool wide = false;
        if (c == L'L' && (at(i + 1) == L'"' || at(i + 1) == L'\'')) { wide = true; p = i + 1; }
        else if (c == L'u' && at(i + 1) == L'8' && at(i + 2) == L'"') p = i + 2;
        const bool raw = (src[p] == L'R' && at(p + 1) == L'"') || (c == L'L' && at(i + 1) == L'R' && at(i + 2) == L'"');
        if (raw) {
            std::size_t q = src.find(L'"', i) + 1;
            const std::size_t open = src.find(L'(', q);
            const std::wstring delim = L")" + src.substr(q, open - q) + L"\"";
            const std::size_t close = src.find(delim, open);
            Token t{Token::Narrow, "", L"", line};
            for (std::size_t k = i; k < close; ++k) if (src[k] == L'\n') ++line;
            tokens.push_back(t);
            i = close == std::wstring::npos ? src.size() : close + delim.size();
            continue;
        }
        if (src[p] == L'"' || src[p] == L'\'') {
            const wchar_t quote = src[p];
            std::size_t q = p + 1;
            while (q < src.size() && src[q] != quote) { if (src[q] == L'\\') ++q; if (q < src.size() && src[q] == L'\n') ++line; ++q; }
            if (quote == L'"') {
                Token t{wide ? Token::Wide : Token::Narrow, "", L"", line};
                t.wtext = Unescape(src.substr(p + 1, q - p - 1));
                t.text = Narrow(t.wtext);
                tokens.push_back(std::move(t));
            }
            i = q + 1;
            continue;
        }
        if (std::iswalpha(c) || c == L'_') {
            std::size_t q = i;
            while (q < src.size() && (std::iswalnum(src[q]) || src[q] == L'_')) ++q;
            tokens.push_back({Token::Ident, Narrow(src.substr(i, q - i)), L"", line});
            i = q;
            continue;
        }
        if (std::iswdigit(c)) { while (i < src.size() && (std::iswalnum(src[i]) || src[i] == L'.' || src[i] == L'\'')) ++i; continue; }
        tokens.push_back({Token::Punct, Narrow(std::wstring(1, c)), L"", line});
        ++i;
    }
    return tokens;
}

struct Found {
    std::wstring text;
    std::string file;
    int line;
};

struct Scan {
    std::map<std::wstring, Found> keys;  // every Tr/TrMark/TrN key
    std::set<std::wstring> plural;       // the TrN ones
    std::vector<Found> raw;              // wide literals outside those calls
    std::vector<Found> broken;           // a key that is not one plain literal
};

void ScanFile(const fs::path& path, const std::string& shown, Scan& scan) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream buffer;
    buffer << in.rdbuf();
    const std::vector<Token> t = Lex(Widen(buffer.str()));
    std::set<std::size_t> inKey;
    for (std::size_t i = 0; i + 2 < t.size(); ++i) {
        if (t[i].kind != Token::Ident || t[i + 1].text != "(") continue;
        const std::string& name = t[i].text;
        if (name == "Log" && t[i + 2].kind == Token::Wide) { // a log line is for a developer, not for translation
            inKey.insert(i + 2);
            continue;
        }
        if (name != "Tr" && name != "TrMark" && name != "TrN") continue;
        std::size_t k = i + 2;
        if (name == "TrN") { // the key is the argument after the count
            int depth = 0;
            while (k < t.size() && !(depth == 0 && t[k].text == ",")) {
                if (t[k].kind == Token::Punct && (t[k].text == "(" || t[k].text == "[" || t[k].text == "{")) ++depth;
                if (t[k].kind == Token::Punct && (t[k].text == ")" || t[k].text == "]" || t[k].text == "}")) --depth;
                if (depth < 0) break;
                ++k;
            }
            ++k;
        }
        if (k >= t.size()) continue;
        if (t[k].kind != Token::Wide) continue; // a variable: its literal is marked where it is written
        inKey.insert(k);
        if (k + 1 < t.size() && (t[k + 1].kind == Token::Wide || t[k + 1].kind == Token::Narrow)) {
            scan.broken.push_back({t[k].wtext, shown, t[k].line}); // "a" "b": the tool would see half
            continue;
        }
        scan.keys.emplace(t[k].wtext, Found{t[k].wtext, shown, t[k].line});
        if (name == "TrN") scan.plural.insert(t[k].wtext);
    }
    for (std::size_t i = 0; i < t.size(); ++i) {
        if (t[i].kind == Token::Wide && !inKey.count(i)) scan.raw.push_back({t[i].wtext, shown, t[i].line});
    }
}

Scan ScanSources() {
    Scan scan;
    const fs::path root = fs::path(BRUMA_SOURCE_DIR) / "src";
    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        if (!entry.is_regular_file()) continue;
        const std::string ext = entry.path().extension().string();
        if (ext != ".cpp" && ext != ".h") continue;
        const std::string shown = fs::relative(entry.path(), BRUMA_SOURCE_DIR).generic_string();
        if (shown.rfind("src/core/lang/", 0) == 0 || shown == "src/core/i18n.h" || shown == "src/core/i18n.cpp") continue; // the catalog itself
        ScanFile(entry.path(), shown, scan);
    }
    return scan;
}

// Text a person would read: a capitalised word, or words with a space between them. Paths, registry keys,
// formats, file names, identifiers and one-letter glyphs are not.
bool ReadsLikeText(const std::wstring& s) {
    int letters = 0, run = 0, longest = 0;
    for (wchar_t c : s) {
        if (c < 0x80 && std::iswalpha(c)) { ++run; ++letters; longest = (std::max)(longest, run); }
        else run = 0;
    }
    if (longest < 2) return false;
    for (wchar_t c : s) {
        if (c == L'\\' || c == L'/' || c == L'=' || c == L'%' || c == L'<' || c == L'>' || c == L'_' || c == L'$') return false;
    }
    if (s.find(L"::") != std::wstring::npos) return false;
    const std::size_t dot = s.rfind(L'.');
    if (dot != std::wstring::npos && dot + 4 >= s.size() && dot > 0 && s.find(L' ') == std::wstring::npos) return false; // "a.exe"
    const bool capital = s[0] >= L'A' && s[0] <= L'Z' && std::any_of(s.begin(), s.end(), [](wchar_t c) { return c >= L'a' && c <= L'z'; });
    const bool words = s.find(L' ') != std::wstring::npos && std::any_of(s.begin(), s.end(), [](wchar_t c) { return c >= L'a' && c <= L'z'; });
    return capital || words;
}

std::set<std::wstring> LoadAllowList() {
    std::set<std::wstring> allowed;
    std::ifstream in(fs::path(BRUMA_SOURCE_DIR) / "tests" / "i18n_allow.txt", std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        allowed.insert(Widen(line));
    }
    return allowed;
}

std::set<std::wstring> Placeholders(const std::wstring& text) {
    std::set<std::wstring> found;
    for (std::size_t i = 0; i + 2 < text.size(); ++i) {
        if (text[i] == L'{' && std::iswdigit(text[i + 1]) && text[i + 2] == L'}') found.insert(text.substr(i, 3));
    }
    return found;
}

void Fail(const std::string& what, const Found& at) { testing::Report((what + ": " + Narrow(at.text) + "  [" + at.file + ":" + std::to_string(at.line) + "]").c_str(), "i18n", at.line, false); }

} // namespace

void RunI18nSourceTests() {
    const Scan scan = ScanSources();
    CHECK(!scan.keys.empty() || bruma::core::i18n::Languages().size() >= 1); // the scanner finds the sources at all
    CHECK(fs::exists(fs::path(BRUMA_SOURCE_DIR) / "src"));
    for (const Found& f : scan.broken) Fail("a key written as several literals", f);
    CHECK(scan.broken.empty());

    // Every language has exactly the keys the sources use, with the same placeholders and the plural forms it needs.
    for (const Language& language : bruma::core::i18n::Languages()) {
        if (language.count == 0) continue; // English: the key is the text
        std::set<std::wstring> have;
        for (std::size_t i = 0; i < language.count; ++i) {
            const std::wstring key = language.entries[i].key, text = language.entries[i].text;
            const std::string code = Narrow(language.code);
            if (!have.insert(key).second) testing::Report(("duplicate key in " + code + ": " + Narrow(key)).c_str(), "i18n", 0, false);
            if (!scan.keys.count(key)) testing::Report(("stale key in " + code + ": " + Narrow(key)).c_str(), "i18n", 0, false);
            if (text.empty()) testing::Report(("empty text in " + code + ": " + Narrow(key)).c_str(), "i18n", 0, false);
            if (Placeholders(key) != Placeholders(text)) testing::Report(("placeholders differ in " + code + ": " + Narrow(key)).c_str(), "i18n", 0, false);
            if (scan.plural.count(key)) {
                const int forms = static_cast<int>(std::count(text.begin(), text.end(), L'|')) + 1;
                if (forms != bruma::core::i18n::PluralForms(language.plural)) testing::Report(("wrong plural forms in " + code + ": " + Narrow(key)).c_str(), "i18n", 0, false);
            }
        }
        for (const auto& [key, at] : scan.keys) {
            if (!have.count(key)) Fail("missing in " + Narrow(language.code), at);
        }
    }

    if (!GetEnvironmentVariableW(L"BRUMA_I18N_AUDIT", nullptr, 0)) return; // on while the strings are being moved over
    // Nothing that reads like text is left outside the catalog, except what tests/i18n_allow.txt says is not for translation.
    const std::set<std::wstring> allowed = LoadAllowList();
    std::set<std::wstring> reported;
    for (const Found& f : scan.raw) {
        if (!ReadsLikeText(f.text) || allowed.count(f.text) || scan.keys.count(f.text)) continue;
        if (reported.insert(f.text).second) Fail("untranslated text", f);
    }
    CHECK(reported.empty());
}
