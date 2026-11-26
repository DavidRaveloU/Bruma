#include "core/media.h"

#include <cwchar>

namespace bruma::core {

std::wstring MediaCaption(const MediaState& state) {
    if (state.title.empty()) return state.artist;
    if (state.artist.empty()) return state.title;
    return state.title + L" – " + state.artist;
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
