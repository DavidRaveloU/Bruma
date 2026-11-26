#include "check.h"
#include "core/desktops.h"

using bruma::core::DesktopsFromRegistry;

namespace {

// Desktops whose GUIDs differ in their first byte.
std::vector<std::uint8_t> Ids(int count) {
    std::vector<std::uint8_t> ids(static_cast<size_t>(count) * 16, 0);
    for (int i = 0; i < count; ++i) ids[static_cast<size_t>(i) * 16] = static_cast<std::uint8_t>(i + 1);
    return ids;
}

std::vector<std::uint8_t> Guid(std::uint8_t first) {
    std::vector<std::uint8_t> guid(16, 0);
    guid[0] = first;
    return guid;
}

} // namespace

void RunDesktopsTests() {
    const auto three = DesktopsFromRegistry(Ids(3), Guid(2));
    CHECK(three.count == 3);
    CHECK(three.active == 1);

    CHECK(DesktopsFromRegistry(Ids(3), Guid(3)).active == 2);
    CHECK(DesktopsFromRegistry(Ids(10), Guid(10)).active == 9);

    // A current desktop Explorer does not list counts as the first.
    CHECK(DesktopsFromRegistry(Ids(3), Guid(9)).active == 0);
    CHECK(DesktopsFromRegistry(Ids(3), Guid(9)).count == 3);

    // Missing or truncated values are unknown, never a guess.
    CHECK(DesktopsFromRegistry({}, Guid(1)).count == 0);
    CHECK(DesktopsFromRegistry(std::vector<std::uint8_t>(20, 1), Guid(1)).count == 0);
    CHECK(DesktopsFromRegistry(Ids(3), {}).count == 3);
    CHECK(DesktopsFromRegistry(Ids(3), {}).active == 0);
}
