#include "core/explorer_choose.h"

#include <cwctype>

namespace bruma::core {

namespace {

wchar_t Fold(wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); }

bool MatchOne(const wchar_t* p, const wchar_t* s) {
    while (*p) {
        if (*p == L'*') {
            while (*p == L'*') ++p;
            if (!*p) return true;
            for (; *s; ++s) {
                if (MatchOne(p, s)) return true;
            }
            return MatchOne(p, s);
        }
        if (!*s || (*p != L'?' && Fold(*p) != Fold(*s))) return false;
        ++p;
        ++s;
    }
    return !*s;
}

std::wstring Escape(const std::wstring& s) {
    std::wstring out;
    for (wchar_t c : s) {
        if (c == L'\\') out += L"\\\\";
        else if (c == L'\t') out += L"\\t";
        else if (c == L'\n') out += L"\\n";
        else if (c == L'\r') continue;
        else out += c;
    }
    return out;
}

std::wstring Unescape(const std::wstring& s) {
    std::wstring out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\\' && i + 1 < s.size()) {
            ++i;
            out += s[i] == L't' ? L'\t' : s[i] == L'n' ? L'\n' : s[i];
        } else {
            out += s[i];
        }
    }
    return out;
}

std::vector<std::wstring> Split(const std::wstring& s, wchar_t sep) {
    std::vector<std::wstring> parts;
    std::size_t start = 0;
    for (;;) {
        const std::size_t at = s.find(sep, start);
        if (at == std::wstring::npos) {
            parts.push_back(s.substr(start));
            return parts;
        }
        parts.push_back(s.substr(start, at - start));
        start = at + 1;
    }
}

const wchar_t* KindName(ChooseKind kind) {
    switch (kind) {
    case ChooseKind::OpenMany: return L"openmany";
    case ChooseKind::Folder: return L"folder";
    case ChooseKind::Save: return L"save";
    default: return L"open";
    }
}

} // namespace

bool MatchesPatterns(const std::wstring& name, const std::wstring& patterns) {
    bool any = false;
    for (std::wstring pattern : Split(patterns, L';')) {
        while (!pattern.empty() && pattern.front() == L' ') pattern.erase(pattern.begin());
        while (!pattern.empty() && pattern.back() == L' ') pattern.pop_back();
        if (pattern.empty()) continue;
        any = true;
        if (pattern == L"*" || pattern == L"*.*" || MatchOne(pattern.c_str(), name.c_str())) return true;
    }
    return !any;
}

bool ValidFileName(const std::wstring& name) {
    if (name.empty() || name.back() == L' ' || name.back() == L'.') return false;
    for (wchar_t c : name) {
        if (c < 32 || std::wstring(L"\\/:*?\"<>|").find(c) != std::wstring::npos) return false;
    }
    return true;
}

std::wstring WithDefaultExt(const std::wstring& name, const std::wstring& ext) {
    if (ext.empty() || name.empty()) return name;
    const std::size_t dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos && dot > 0 && dot + 1 < name.size()) return name;
    return name + (name.back() == L'.' ? L"" : L".") + ext;
}

std::wstring SerializeRequest(const ChooseRequest& r) {
    std::wstring out = std::wstring(L"kind\t") + KindName(r.kind) + L"\n";
    out += L"title\t" + Escape(r.title) + L"\n";
    out += L"start\t" + Escape(r.startDir) + L"\n";
    out += L"name\t" + Escape(r.fileName) + L"\n";
    out += L"ext\t" + Escape(r.defaultExt) + L"\n";
    out += L"index\t" + std::to_wstring(r.filterIndex) + L"\n";
    out += L"owner\t" + std::to_wstring(r.owner) + L"\n";
    for (const ChooseFilter& f : r.filters) out += L"filter\t" + Escape(f.label) + L"\t" + Escape(f.patterns) + L"\n";
    return out;
}

bool ParseRequest(const std::wstring& text, ChooseRequest& r) {
    r = ChooseRequest{};
    bool kind = false;
    for (const std::wstring& line : Split(text, L'\n')) {
        const std::vector<std::wstring> f = Split(line, L'\t');
        if (f.size() < 2) continue;
        const std::wstring v = Unescape(f[1]);
        if (f[0] == L"kind") {
            kind = true;
            r.kind = v == L"openmany" ? ChooseKind::OpenMany : v == L"folder" ? ChooseKind::Folder : v == L"save" ? ChooseKind::Save
                                                                                                                  : ChooseKind::Open;
        } else if (f[0] == L"title") r.title = v;
        else if (f[0] == L"start") r.startDir = v;
        else if (f[0] == L"name") r.fileName = v;
        else if (f[0] == L"ext") r.defaultExt = v;
        else if (f[0] == L"index") r.filterIndex = static_cast<int>(std::wcstol(v.c_str(), nullptr, 10));
        else if (f[0] == L"owner") r.owner = std::wcstoull(v.c_str(), nullptr, 10);
        else if (f[0] == L"filter") r.filters.push_back({v, f.size() > 2 ? Unescape(f[2]) : L""});
    }
    if (r.filterIndex < 0 || static_cast<std::size_t>(r.filterIndex) >= r.filters.size()) r.filterIndex = 0;
    return kind;
}

std::wstring SerializeResult(const std::vector<std::wstring>& paths, int filterIndex) {
    std::wstring out;
    if (filterIndex >= 0) out += L"filter\t" + std::to_wstring(filterIndex) + L"\n";
    for (const std::wstring& p : paths) out += Escape(p) + L"\n";
    return out;
}

std::vector<std::wstring> ParseResult(const std::wstring& text, int* filterIndex) {
    std::vector<std::wstring> paths;
    for (const std::wstring& line : Split(text, L'\n')) {
        if (line.rfind(L"filter\t", 0) == 0) { // a path never holds a tab
            if (filterIndex) *filterIndex = _wtoi(line.c_str() + 7);
            continue;
        }
        if (!line.empty()) paths.push_back(Unescape(line));
    }
    return paths;
}

} // namespace bruma::core
