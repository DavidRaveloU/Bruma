#include "core/media.h"

namespace bruma::core {

std::wstring MediaCaption(const MediaState& state) {
    if (state.title.empty()) return state.artist;
    if (state.artist.empty()) return state.title;
    return state.title + L" – " + state.artist;
}

} // namespace bruma::core
