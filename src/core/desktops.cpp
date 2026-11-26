#include "core/desktops.h"

#include <algorithm>

namespace bruma::core {

namespace {
constexpr size_t kGuidBytes = 16;
}

DesktopState DesktopsFromRegistry(const std::vector<std::uint8_t>& ids,
                                  const std::vector<std::uint8_t>& current) {
    DesktopState state;
    if (ids.empty() || ids.size() % kGuidBytes != 0) return state;

    state.count = static_cast<int>(ids.size() / kGuidBytes);
    if (current.size() != kGuidBytes) return state;

    for (int i = 0; i < state.count; ++i) {
        const auto first = ids.begin() + static_cast<std::ptrdiff_t>(i * kGuidBytes);
        if (std::equal(current.begin(), current.end(), first)) {
            state.active = i;
            break;
        }
    }
    return state;
}

} // namespace bruma::core
