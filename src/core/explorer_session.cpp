#include "core/explorer_session.h"

#include <algorithm>

namespace bruma::core {
namespace {

std::vector<std::wstring> Split(const std::wstring& text, wchar_t sep) {
    std::vector<std::wstring> out;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = text.find(sep, start);
        out.push_back(text.substr(start, end == std::wstring::npos ? end : end - start));
        if (end == std::wstring::npos) return out;
        start = end + 1;
    }
}

// A whole number in [0, max], or `fallback` for anything else.
int Small(const std::wstring& text, int max, int fallback) {
    if (text.empty() || text.size() > 6 || !std::all_of(text.begin(), text.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; })) {
        return fallback;
    }
    const int value = std::stoi(text);
    return value <= max ? value : fallback;
}

} // namespace

std::wstring SerializeSession(const SessionState& session) {
    std::wstring out = L"active=" + std::to_wstring(session.active) + L"\n";
    for (const TabState& tab : session.tabs) {
        out += L"tab=" + tab.path + L"\t" + std::to_wstring(static_cast<int>(tab.sort.key)) + L"\t" + (tab.sort.ascending ? L"1" : L"0") +
               L"\t" + std::to_wstring(static_cast<int>(tab.view)) + L"\t" + (tab.showHidden ? L"1" : L"0") + L"\n";
    }
    return out;
}

SessionState ParseSession(const std::wstring& text) {
    SessionState session;
    long active = 0;
    for (std::wstring line : Split(text, L'\n')) {
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        if (line.rfind(L"active=", 0) == 0) {
            const std::wstring value = line.substr(7);
            active = value.rfind(L'-', 0) == 0 ? 0 : Small(value, 1000000, 0);
        } else if (line.rfind(L"tab=", 0) == 0 && session.tabs.size() < kMaxSessionTabs) {
            const std::vector<std::wstring> f = Split(line.substr(4), L'\t');
            TabState tab;
            tab.path = f[0];
            if (f.size() > 1) tab.sort.key = static_cast<SortKey>(Small(f[1], static_cast<int>(SortKey::Size), 0));
            if (f.size() > 2) tab.sort.ascending = f[2] != L"0";
            if (f.size() > 3) tab.view = static_cast<ViewMode>(Small(f[3], static_cast<int>(ViewMode::Carousel), 0));
            if (f.size() > 4) tab.showHidden = f[4] == L"1";
            session.tabs.push_back(std::move(tab));
        }
    }
    session.active = session.tabs.empty() ? 0 : std::min<std::size_t>(static_cast<std::size_t>(active), session.tabs.size() - 1);
    return session;
}

SessionState CaptureSession(const ExplorerTabs& tabs) {
    SessionState session;
    session.active = tabs.ActiveIndex();
    for (std::size_t i = 0; i < tabs.Count(); ++i) {
        const ExplorerTab& t = tabs.At(i);
        session.tabs.push_back({t.history.Current(), t.sort, t.view, t.showHidden});
    }
    return session;
}

ExplorerTabs RestoreSession(const SessionState& session, const std::wstring& fallbackPath) {
    ExplorerTabs tabs(session.tabs.empty() ? fallbackPath : session.tabs[0].path);
    for (std::size_t i = 0; i < session.tabs.size(); ++i) {
        if (i > 0) tabs.Open(session.tabs[i].path);
        ExplorerTab& t = tabs.Active();
        t.sort = session.tabs[i].sort;
        t.view = session.tabs[i].view;
        t.showHidden = session.tabs[i].showHidden;
    }
    tabs.Activate(session.active);
    return tabs;
}

} // namespace bruma::core
