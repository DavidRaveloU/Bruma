#include "core/nav_history.h"

#include <algorithm>
#include <cwctype>

namespace bruma::core {
namespace {

bool SamePath(const std::wstring& a, const std::wstring& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::towlower(a[i]) != std::towlower(b[i])) return false;
    }
    return true;
}

std::wstring TrimEnd(std::wstring path) {
    while (!path.empty() && path.back() == L'\\') path.pop_back();
    return path;
}

bool IsUnc(const std::wstring& path) { return path.size() > 2 && path[0] == L'\\' && path[1] == L'\\'; }

// Length of "\\server\share" at the start of a UNC path (the whole path when there is no more).
std::size_t UncRootLength(const std::wstring& path) {
    const std::size_t server = path.find(L'\\', 2);
    if (server == std::wstring::npos) return path.size();
    const std::size_t share = path.find(L'\\', server + 1);
    return share == std::wstring::npos ? path.size() : share;
}

bool IsDriveRoot(const std::wstring& trimmed) { return trimmed.size() == 2 && trimmed[1] == L':'; }

std::wstring Trim(const std::wstring& text, const wchar_t* chars) {
    const std::size_t first = text.find_first_not_of(chars);
    if (first == std::wstring::npos) return {};
    return text.substr(first, text.find_last_not_of(chars) - first + 1);
}

} // namespace

void NavHistory::Visit(const std::wstring& path) {
    if (SamePath(path, entries_[at_])) return;
    entries_.resize(at_ + 1);
    entries_.push_back(path);
    ++at_;
}

bool NavHistory::Back() {
    if (!CanBack()) return false;
    --at_;
    return true;
}

bool NavHistory::Forward() {
    if (!CanForward()) return false;
    ++at_;
    return true;
}

std::wstring ParentPath(const std::wstring& path) {
    const std::wstring trimmed = TrimEnd(path);
    if (trimmed.empty() || IsDriveRoot(trimmed)) return {};
    if (IsUnc(trimmed) && trimmed.size() <= UncRootLength(trimmed)) return {};
    const std::size_t last = trimmed.find_last_of(L'\\');
    if (last == std::wstring::npos) return {};
    if (last == 2 && trimmed[1] == L':') return trimmed.substr(0, 3); // "C:\a" -> "C:\"
    return trimmed.substr(0, last);
}

std::vector<Crumb> Breadcrumbs(const std::wstring& path) {
    std::vector<Crumb> crumbs;
    const std::wstring trimmed = TrimEnd(path);
    if (trimmed.empty()) return crumbs;

    std::size_t pos = 0; // where the folders after the root begin
    std::wstring prefix;
    if (IsUnc(trimmed)) {
        pos = UncRootLength(trimmed);
        prefix = trimmed.substr(0, pos);
        crumbs.push_back({prefix, prefix});
    } else if (trimmed.size() >= 2 && trimmed[1] == L':') {
        pos = 2;
        crumbs.push_back({trimmed.substr(0, 2), trimmed.substr(0, 2) + L"\\"});
        prefix = trimmed.substr(0, 2) + L"\\";
    }
    while (pos < trimmed.size()) {
        if (trimmed[pos] == L'\\') {
            ++pos;
            continue;
        }
        std::size_t end = trimmed.find(L'\\', pos);
        if (end == std::wstring::npos) end = trimmed.size();
        const std::wstring label = trimmed.substr(pos, end - pos);
        const bool separated = prefix.empty() || prefix.back() == L'\\';
        prefix += (separated ? L"" : L"\\") + label;
        crumbs.push_back({label, prefix});
        pos = end;
    }
    return crumbs;
}

std::wstring ExpandPath(const std::wstring& typed, const std::wstring& home,
                        const std::function<std::wstring(const std::wstring&)>& env) {
    std::wstring text = Trim(typed, L" \t\r\n");
    text = Trim(text, L"\"");
    text = Trim(text, L" \t");
    std::replace(text.begin(), text.end(), L'/', L'\\');

    std::wstring out;
    for (std::size_t i = 0; i < text.size();) {
        if (text[i] == L'%') {
            const std::size_t close = text.find(L'%', i + 1);
            if (close != std::wstring::npos && close > i + 1) {
                const std::wstring value = env(text.substr(i + 1, close - i - 1));
                if (!value.empty()) {
                    out += value;
                    i = close + 1;
                    continue;
                }
            }
        }
        out += text[i++];
    }

    if (!out.empty() && out[0] == L'~' && (out.size() == 1 || out[1] == L'\\')) out = home + out.substr(1);
    return out;
}

} // namespace bruma::core
