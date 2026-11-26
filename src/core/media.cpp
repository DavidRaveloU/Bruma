#include "core/media.h"

#include <algorithm>
#include <cwchar>
#include <cwctype>

namespace bruma::core {

std::wstring MediaCaption(const MediaState& state) {
    if (state.title.empty()) return state.artist;
    if (state.artist.empty()) return state.title;
    return state.title + L" – " + state.artist;
}

std::wstring SourceName(const std::wstring& appId) {
    std::wstring name = appId;
    // A packaged app is "Package_publisherhash!AppId": the package is the name.
    const size_t bang = name.find(L'!');
    if (bang != std::wstring::npos) name.erase(bang);
    const size_t hash = name.find(L'_');
    if (hash != std::wstring::npos) name.erase(hash);
    // A desktop app is its executable.
    if (name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".exe") == 0) {
        name.erase(name.size() - 4);
    }
    // "Publisher.Product" keeps the product. A browser reports "Name.HASH" instead,
    // where the tail is a long run of capitals and digits: then the name is the head.
    // shortcut: any all-caps tail of 20+ characters counts as a hash, upgrade if a real
    // product name ever looks like that.
    const size_t dot = name.rfind(L'.');
    if (dot != std::wstring::npos && dot + 1 < name.size()) {
        const std::wstring tail = name.substr(dot + 1);
        const bool isHash = tail.size() >= 20 &&
                          std::all_of(tail.begin(), tail.end(), [](wchar_t c) {
                              return (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9');
                          });
        if (isHash) {
            name.erase(dot);
        } else {
            name.erase(0, dot + 1);
        }
    }
    if (!name.empty()) name[0] = static_cast<wchar_t>(towupper(name[0]));
    return name;
}

int ChooseSource(const std::vector<MediaSource>& sources, const std::wstring& pinnedId,
                 int systemChoice) {
    if (sources.empty()) return -1;
    const int count = static_cast<int>(sources.size());
    if (!pinnedId.empty()) {
        for (int i = 0; i < count; ++i) {
            if (sources[static_cast<size_t>(i)].id == pinnedId) return i;
        }
    }
    int latest = -1;
    for (int i = 0; i < count; ++i) {
        const unsigned long long at = sources[static_cast<size_t>(i)].startedAt;
        if (at > 0 && (latest < 0 || at > sources[static_cast<size_t>(latest)].startedAt)) latest = i;
    }
    if (latest >= 0) return latest;
    return systemChoice >= 0 && systemChoice < count ? systemChoice : 0;
}

std::wstring FormatClock(long long ms) {
    const long long total = ms > 0 ? ms / 1000 : 0;
    const long long hours = total / 3600;
    const long long minutes = (total / 60) % 60;
    const long long seconds = total % 60;
    wchar_t text[32];
    if (hours > 0) {
        swprintf_s(text, L"%lld:%02lld:%02lld", hours, minutes, seconds);
    } else {
        swprintf_s(text, L"%lld:%02lld", minutes, seconds);
    }
    return text;
}

float MediaProgress(const MediaTimeline& timeline) {
    if (timeline.durationMs <= 0) return 0.0f;
    const float progress =
        static_cast<float>(timeline.positionMs) / static_cast<float>(timeline.durationMs);
    return progress < 0.0f ? 0.0f : (progress > 1.0f ? 1.0f : progress);
}

} // namespace bruma::core
